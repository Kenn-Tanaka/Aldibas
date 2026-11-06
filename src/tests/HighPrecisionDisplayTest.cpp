#include "gfx/Canvas.h"
#include "gfx/ScreenQuantization.h"
#include "ui/ScreenImage.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <chrono>
#include <psapi.h>

namespace aldibas {struct HighPrecisionDisplayTestAccess {
    static void reset(Canvas& c){c.reset();}
    static void software(Canvas& c){c.softwareOnly_=true;}
    static std::vector<BYTE> frame(Canvas& c){
        const auto size=c.target_->GetPixelSize();
        const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,c.target_->GetPixelFormat(),96,96);
        ComPtr<ID2D1Bitmap1> cpu;check(c.context_->CreateBitmap(size,nullptr,0,&props,&cpu),"readback create");check(cpu->CopyFromBitmap(nullptr,c.target_.Get(),nullptr),"readback copy");
        D2D1_MAPPED_RECT mapped{};check(cpu->Map(D2D1_MAP_OPTIONS_READ,&mapped),"readback map");std::vector<BYTE> out(size_t(size.width)*size.height*4);
        for(UINT y=0;y<size.height;++y)memcpy(out.data()+size_t(y)*size.width*4,mapped.bits+size_t(y)*mapped.pitch,size.width*4);check(cpu->Unmap(),"readback unmap");return out;
    }
    static bool precise(Canvas& c){return c.highTarget_->GetPixelFormat().format==DXGI_FORMAT_R16G16B16A16_UNORM && c.tiles_.begin()->second->GetPixelFormat().format==DXGI_FORMAT_R16G16B16A16_UNORM;}
    static size_t tiles(Canvas& c){return c.tiles_.size();}
};}
using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::vector<BYTE> pixels(IWICBitmapSource* src){UINT w{},h{};check(src->GetSize(&w,&h),"size");std::vector<BYTE> out(size_t(w)*h*8);check(src->CopyPixels(nullptr,w*8,UINT(out.size()),out.data()),"pixels");return out;}
unsigned rankReference(int x,int y){unsigned n{};for(int scale=4;scale;scale/=2){const int xbit=(x/scale)%2,ybit=(y/scale)%2;const unsigned digit=ybit?(xbit?1:3):(xbit?2:0);n=n/4+digit*16;}return n;}
BYTE quantReference(unsigned v,int x,int y){return BYTE(std::floor(double(v)/257+(rankReference(x&7,y&7)+.5)/64));}
PngImage image(int w,int h,int depth,bool alpha){
    PngImage result{ImageBuffer(w,h,depth),alpha,{}};result.resolution=ImageResolution{300,150};
    for(int y=0;y<h;++y)for(int x=0;x<w;++x){WORD values[]{WORD((x*13+y*37)%65536),WORD((x*13+y*37)%65536),WORD((x*13+y*37)%65536),WORD(alpha?(x%3==0?0:x%3==1?32768:65535):65535)};auto* p=result.buffer.row(y)+size_t(x)*result.buffer.pixelBytes();for(int c=0;c<4;++c){WORD v=depth==8?WORD((unsigned(values[c])+128)/257):values[c];memcpy(p+c*depth/8,&v,depth/8);}}
    return result;
}
void math(){
    std::set<unsigned> ranks;for(int y=0;y<8;++y)for(int x=0;x<8;++x){require(screenDitherRank(x,y)==rankReference(x,y),"Bayer orientation");ranks.insert(screenDitherRank(x,y));}require(ranks.size()==64,"Bayer rank permutation");
    for(unsigned v=0;v<65536;++v){unsigned sum{};for(int y=0;y<8;++y)for(int x=0;x<8;++x){const auto q=quantizeScreen16(WORD(v),x,y);require(q==quantReference(v,x,y),"screen quantization reference");sum+=q;}require(std::abs(sum/64.-v/257.)<=1./128+1e-9,"dither mean bias");}
    for(unsigned v=0;v<256;++v)for(int y=0;y<8;++y)for(int x=0;x<8;++x)require(quantizeScreen16(WORD(v*257),x,y)==v,"8bit colors changed");
    DisplayGamma16 gamma;DisplayCorrection settings{true,{200,50,100}};std::vector<BYTE> samples(65536*8+16,0x79);for(unsigned v=0;v<65536;++v){WORD p[]{WORD(v),WORD(v),WORD(v),WORD(v)};memcpy(samples.data()+v*8,p,8);}const auto before=samples;
    gamma.apply(samples,65536*8+16,65536,1,settings);for(unsigned v=0;v<65536;++v){WORD p[4]{};memcpy(p,samples.data()+v*8,8);for(int c=0;c<3;++c)require(p[c]==std::lround(std::pow(v/65535.,100./settings.gamma[c])*65535),"16bit gamma reference");require(p[3]==v,"gamma changed alpha");}require(std::equal(samples.end()-16,samples.end(),before.end()-16),"gamma changed padding");
}
void gdi(){
    auto dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),80,-80,1,32,BI_RGB};void* memory{};auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&memory,nullptr,0);require(bitmap!=nullptr,"GDI test surface");auto old=SelectObject(dc,bitmap);
    WORD rgba[]{12345,23456,5000,32768};
    memset(memory,0x19,80*80*4);drawScreenPixels(dc,{-5,-3,64,64},{4,6,32,33},{reinterpret_cast<const BYTE*>(rgba),8},1,1);GdiFlush();
    for(int y=0;y<80;++y)for(int x=0;x<80;++x){const auto* p=static_cast<BYTE*>(memory)+(y*80+x)*4;if(x>=4&&x<32&&y>=6&&y<33){for(int c=0;c<3;++c)require(p[2-c]==quantReference(rgba[c]+65535-rgba[3],x,y),"GDI resize/clip/alpha/dither order");require(p[3]==255,"GDI output opacity");}else require(p[0]==0x19,"GDI modified pixels outside clip");}
    SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
}
void nativeAlpha(){
    WicImageIO io([](HMONITOR){return MonitorProfile{};});
    for(int depth:{8,16}){
        auto src=image(1031,7,depth,true);const auto before=src.buffer.pixels;
        const auto straight=pixels(io.screenTile16(src,{0,0,1031,7},GetDesktopWindow(),false).Get());const auto premul=pixels(io.screenTile16(src,{0,0,1031,7},GetDesktopWindow(),true).Get());
        for(size_t i=0;i<straight.size();i+=8){WORD a[4]{},b[4]{};memcpy(a,straight.data()+i,8);memcpy(b,premul.data()+i,8);require(a[3]==b[3],"native alpha changed");for(int c=0;c<3;++c)require(std::abs(int(b[c])-int((uint64_t(a[c])*a[3]+32767)/65535))<=1,"premultiplication quantized before 16-bit");}
        require(src.buffer.pixels==before,"native alpha conversion modified source");
    }
}
void gpu(int depth,bool alpha,bool software){
    auto hwnd=CreateWindowExW(0,L"STATIC",L"Aldibas precision test",WS_POPUP,0,0,1104,96,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);require(hwnd!=nullptr,"test window");
    {Canvas canvas;if(software)HighPrecisionDisplayTestAccess::software(canvas);WicImageIO io([](HMONITOR){return MonitorProfile{};});auto source=image(2051,64,depth,alpha);const auto original=source.buffer.pixels;
    for(View view: {View{3,5,1},View{-1020,5,1},View{3,5,.5f},View{-2035,5,2}}){
        canvas.clearImage();canvas.draw(hwnd,io,source,view,{});canvas.draw(hwnd,io,source,view,{});require(HighPrecisionDisplayTestAccess::precise(canvas),"GPU prematurely quantized tiles/frame");
        const auto actual=HighPrecisionDisplayTestAccess::frame(canvas);const auto bounds=view.tileBounds({0,0,2051,64});
        for(int y=6;y<std::min(95,int(bounds.bottom)-1);++y)for(int x=std::max(0,int(bounds.left)+1);x<std::min(1104,int(bounds.right)-1);++x){
            // The established seam-free renderer rounds each shared tile edge
            // to a destination pixel, including a short final tile.
            int sx{};
            for(int start=0;start<2051;start+=1024){const int end=std::min(start+1024,2051);const int left=int(std::round(view.x+start*view.scale)),right=int(std::round(view.x+end*view.scale));if(x>=left && x<right){sx=std::clamp(start+int((x+.5-left)*(end-start)/(right-left)),start,end-1);break;}}
            const int sy=std::clamp(int((y+.5-bounds.top)*64/(bounds.bottom-bounds.top)),0,63);
            WORD native[4]{};const auto* p=source.buffer.row(sy)+size_t(sx)*source.buffer.pixelBytes();for(int c=0;c<4;++c){memcpy(&native[c],p+c*depth/8,depth/8);if(depth==8)native[c]*=257;}
            const unsigned premul=unsigned((uint64_t(native[0])*native[3]+32767)/65535);const auto expected=quantReference(std::min(65535u,premul+65535-native[3]),x,y);
            const auto* q=actual.data()+(size_t(y)*1104+x)*4;
            if(!(std::abs(int(q[0])-expected)<=1 && q[0]==q[1] && q[1]==q[2] && q[3]==255)){
                fprintf(stderr,"depth=%d alpha=%d view=(%.2f,%.2f,%.2f) screen=(%d,%d) source=(%d,%d) native=%u A=%u actual=(%u,%u,%u,%u) expected=%u\n",depth,alpha,view.x,view.y,view.scale,x,y,sx,sy,native[0],native[3],q[0],q[1],q[2],q[3],expected);
                throw std::runtime_error("GPU alpha/scale/tile/dither mismatch");
            }
        }
        const auto first=actual;canvas.draw(hwnd,io,source,view,{});canvas.draw(hwnd,io,source,view,{});require(HighPrecisionDisplayTestAccess::frame(canvas)==first,"temporal dither flicker");
    }
    auto color=image(16,16,depth,false);for(size_t i=0;i<color.buffer.pixels.size();i+=color.buffer.pixelBytes()){WORD p[]{WORD(depth==8?32:32*257),WORD(depth==8?128:128*257),WORD(depth==8?192:192*257),WORD(depth==8?255:65535)};for(int c=0;c<4;++c)memcpy(color.buffer.pixels.data()+i+c*depth/8,p+c,depth/8);}
    canvas.clearImage();canvas.draw(hwnd,io,color,{0,0,1},{});canvas.draw(hwnd,io,color,{0,0,1},{});auto colors=HighPrecisionDisplayTestAccess::frame(canvas);require(colors[0]==32 && colors[1]==128 && colors[2]==192,"RGBA/BGRA GPU channel order");
    if(depth==16){
        for(size_t i=0;i<color.buffer.pixels.size();i+=8){WORD p[]{32768,32768,32768,65535};memcpy(color.buffer.pixels.data()+i,p,8);}
        canvas.clearImage();canvas.draw(hwnd,io,color,{0,0,1},{});canvas.draw(hwnd,io,color,{0,0,1},{});const auto fractional=HighPrecisionDisplayTestAccess::frame(canvas);unsigned sum{},minimum=255,maximum{};
        for(int y=0;y<8;++y)for(int x=0;x<8;++x){const unsigned v=fractional[(size_t(y)*1104+x)*4];require(v==quantReference(32768,x,y),"GPU quantization phase disagrees with CPU reference");sum+=v;minimum=std::min(minimum,v);maximum=std::max(maximum,v);}
        require(minimum<maximum && std::abs(sum/64.-32768/257.)<=1./128,"GPU skipped final dithering");
    }
    HighPrecisionDisplayTestAccess::reset(canvas);canvas.draw(hwnd,io,source,{3,5,1},{});canvas.draw(hwnd,io,source,{3,5,1},{});
    SetWindowPos(hwnd,nullptr,0,0,777,77,SWP_NOMOVE|SWP_NOZORDER);canvas.resize();canvas.draw(hwnd,io,source,{3,5,1},{});
    require(source.buffer.pixels==original,"GPU wrote display pixels into source");require(canvas.drawMessage(hwnd,L"空のキャンバス"),"empty GPU frame after resize/reset");}
    DestroyWindow(hwnd);
}
void performance(int width,int height,int depth,bool alpha,int viewportWidth,int viewportHeight){
    auto hwnd=CreateWindowExW(0,L"STATIC",L"Aldibas precision benchmark",WS_POPUP,0,0,viewportWidth,viewportHeight,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);require(hwnd!=nullptr,"benchmark window");
    {Canvas canvas;WicImageIO io([](HMONITOR){return MonitorProfile{};});auto src=image(width,height,depth,alpha);View view;view.fit(src.buffer,viewportWidth,viewportHeight);
    auto measure=[&]{const auto start=std::chrono::steady_clock::now();canvas.draw(hwnd,io,src,view,{});const auto frame=HighPrecisionDisplayTestAccess::frame(canvas);require(frame.size()==size_t(viewportWidth)*viewportHeight*4,"benchmark frame size");return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();};
    const auto cold=measure();std::vector<double> times;for(int i=0;i<12;++i)times.push_back(measure());std::sort(times.begin(),times.end());
    PROCESS_MEMORY_COUNTERS_EX memory{};GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory));
    printf("{\"source\":[%d,%d],\"depth\":%d,\"alpha\":%d,\"viewport\":[%d,%d],\"cold_ms\":%.3f,\"p95_ms\":%.3f,\"max_ms\":%.3f,\"tiles\":%zu,\"private_bytes\":%zu,\"intermediate_bytes\":%llu}\n",width,height,depth,alpha,viewportWidth,viewportHeight,cold,times[11],times.back(),HighPrecisionDisplayTestAccess::tiles(canvas),size_t(memory.PrivateUsage),uint64_t(viewportWidth)*viewportHeight*8);
    require(cold<10000 && times[11]<250 && times.back()<500,"display benchmark budget");}
    DestroyWindow(hwnd);
}
}
int wmain(int argc,wchar_t** argv){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        if(argc==8 && std::wstring(argv[1])==L"--perf")performance(_wtoi(argv[2]),_wtoi(argv[3]),_wtoi(argv[4]),_wtoi(argv[5])!=0,_wtoi(argv[6]),_wtoi(argv[7]));
        else if(argc==6 && std::wstring(argv[1])==L"--convert"){
            auto target=loadMonitorProfileFile(argv[3]);require(target.status==MonitorProfileStatus::Ready,"target profile");WicImageIO io([&](HMONITOR){return target;});auto source=io.load(argv[2]);
            const DisplayCorrection correction{_wtoi(argv[5])!=0,{200,50,100}};auto bitmap=io.screenTile16(source,{0,0,source.buffer.width,source.buffer.height},GetDesktopWindow(),false,correction);auto rgba=pixels(bitmap.Get());PngImage out{ImageBuffer(source.buffer.width,source.buffer.height,16),true,{}};
            for(size_t i=0;i<rgba.size();i+=8){memcpy(out.buffer.pixels.data()+i,rgba.data()+i+4,2);memcpy(out.buffer.pixels.data()+i+2,rgba.data()+i+2,2);memcpy(out.buffer.pixels.data()+i+4,rgba.data()+i,2);memcpy(out.buffer.pixels.data()+i+6,rgba.data()+i+6,2);}io.save(argv[4],out);
        }else{
            math();gdi();nativeAlpha();WicImageIO io([](HMONITOR){return MonitorProfile{};});
            auto ramp=image(65536,1,16,false);for(unsigned x=0;x<65536;++x){WORD p[]{WORD(x),WORD(x),WORD(x),65535};memcpy(ramp.buffer.row(0)+size_t(x)*8,p,8);}auto converted=pixels(io.screenTile16(ramp,{0,0,65536,1},GetDesktopWindow(),false).Get());require(converted==ramp.buffer.pixels,"16bit ramp precision lost");
            for(int depth:{8,16})for(bool alpha:{false,true})for(bool software:{false,true})gpu(depth,alpha,software);
            puts("65536-level precision/gamma, dither mean/identity, GPU alpha, pan/zoom, tile seams, stability and reset/resize passed.");
        }
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

#include "io/WicImageIO.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <cmath>

using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::vector<BYTE> pixels(IWICBitmapSource* source) {
    UINT width{},height{};check(source->GetSize(&width,&height),"bitmap size");
    std::vector<BYTE> result(size_t(width)*height*4);
    check(source->CopyPixels(nullptr,width*4,UINT(result.size()),result.data()),"bitmap pixels");return result;
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc<3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try {
        const std::filesystem::path root=argv[2];
        if(std::wstring(argv[1])==L"--convert") {
            require(argc==6,"conversion args");const auto target=loadMonitorProfileFile(argv[3]);require(target.status==MonitorProfileStatus::Ready,"output ICC invalid");
            WicImageIO io([&](HMONITOR){return target;});auto image=io.load(root);
            const auto original=image.buffer.pixels;
            DisplayCorrection gamma{_wtoi(argv[5])!=0,{200,50,100}};
            auto tile=io.screenTile(image,{0,0,image.buffer.width,image.buffer.height},GetDesktopWindow(),false,gamma);
            PngImage output{ImageBuffer(image.buffer.width,image.buffer.height,8),true,{}};output.buffer.pixels=pixels(tile.Get());
            io.save(argv[4],output);require(image.buffer.pixels==original,"screen conversion mutated input");
        } else {
            auto a=loadMonitorProfileFile(root/L"linear.icc"),b=loadMonitorProfileFile(root/L"gamma.icc");
            require(a.status==MonitorProfileStatus::Ready && b.status==MonitorProfileStatus::Ready && a.icc!=b.icc,"valid RGB monitor profiles");
            for(auto name:{L"absent.icc",L"bad.icc",L"gray.icc",L"bad-tags.icc",L"oversized.icc"}){
                auto bad=loadMonitorProfileFile(root/name);require(bad.status==MonitorProfileStatus::InvalidProfile && bad.icc.empty(),"bad monitor ICC did not fall back");
            }
            int loads{};MonitorProfile selected=a;
            WicImageIO io([&](HMONITOR){++loads;return selected;});const auto window=GetDesktopWindow();
            const auto first=io.screenProfile(window);require(first->icc==a.icc && io.screenProfile(window)==first && loads==1,"monitor cache");
            selected=b;require(io.screenProfile(window)==first && loads==1,"unexpected profile reload");
            io.invalidateScreenProfiles();require(io.screenProfile(window)->icc==b.icc && first->icc==a.icc && loads==2,"profile replacement lifetime");
            for(int depth:{8,16})for(bool alpha:{false,true}) {
                PngImage image{ImageBuffer(1031,7,depth),alpha,a.icc};image.resolution=ImageResolution{300,150};
                for(int y=0;y<7;++y)for(int x=0;x<1031;++x){
                    const WORD values[]{WORD(32*257),WORD(128*257),WORD(192*257),WORD(alpha?(x%3)*32767:65535)};
                    auto* p=image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes();
                    for(int c=0;c<4;++c){const WORD value=depth==8?WORD((unsigned(values[c])+128)/257):values[c];std::memcpy(p+c*depth/8,&value,depth/8);}
                }
                const auto original=image;
                selected={};io.invalidateScreenProfiles();
                const auto srgb=pixels(io.exportTileSrgb(image,{0,0,1031,7},false).Get());
                require(pixels(io.screenTile(image,{0,0,1031,7},window,false).Get())==srgb,"no profile differs from legacy sRGB");
                selected=b;io.invalidateScreenProfiles();
                DisplayCorrection gamma{true,{200,50,100}};
                const auto straight=pixels(io.screenTile(image,{0,0,1031,7},window,false).Get());
                auto expected=straight;correctDisplayBgra(expected,1031*4,1031,7,gamma);
                const auto corrected=pixels(io.screenTile(image,{0,0,1031,7},window,false,gamma).Get());
                require(straight!=srgb && corrected==expected,"ICC/gamma order");
                const auto premultiplied=pixels(io.screenTile(image,{0,0,1031,7},window,true,gamma).Get());
                for(size_t i=0;i<corrected.size();i+=4){
                    require(corrected[i+3]==srgb[i+3] && premultiplied[i+3]==corrected[i+3],"alpha changed");
                    for(int c=0;c<3;++c)require(std::abs(int(premultiplied[i+c])-int((unsigned(corrected[i+c])*corrected[i+3]+127)/255))<=1,"premultiplication order");
                }
                for(Rect rect: {Rect{0,0,1024,7},Rect{1024,0,1031,7}}){const auto part=pixels(io.screenTile(image,rect,window,false,gamma).Get());for(int y=0;y<7;++y)require(!std::memcmp(part.data()+size_t(y)*rect.width()*4,corrected.data()+(size_t(y)*1031+rect.left)*4,size_t(rect.width())*4),"tile seam");}
                io.save(root/L"roundtrip.png",image);const auto restored=io.load(root/L"roundtrip.png");
                require(restored.buffer.pixels==original.buffer.pixels && restored.icc==original.icc && image.buffer.pixels==original.buffer.pixels && image.resolution==original.resolution,"monitor ICC leaked into native PNG");
                require(restored.resolution && std::abs(restored.resolution->x-300)<.02 && std::abs(restored.resolution->y-150)<.02,"PNG pixels/metre resolution");
                require(pixels(io.exportTileSrgb(image,{0,0,1031,7},false).Get())==srgb,"monitor ICC leaked into export conversion");
            }
            const auto real=loadMonitorProfile(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST));
            wprintf(L"Read-only monitor query: status=%d, ICC=%zu bytes, path=%ls\n",int(real.status),real.icc.size(),real.path.c_str());
            puts("Monitor profiles, fallback, cache, alpha, gamma, split tiles and native export protection passed.");
        }
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

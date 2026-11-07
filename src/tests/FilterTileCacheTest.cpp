#include "gfx/Canvas.h"
#include <cstdio>
#include <cstring>
#include <fstream>
namespace aldibas {struct HighPrecisionDisplayTestAccess {
    static const auto& base(const Canvas& c){return c.tiles_;}
    static const auto& filtered(const Canvas& c){return c.filterTiles_;}
    static void reset(Canvas& c){c.reset();}
    static std::vector<BYTE> frame(Canvas& c){auto size=c.target_->GetPixelSize();auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,c.target_->GetPixelFormat(),96,96);ComPtr<ID2D1Bitmap1> cpu;check(c.context_->CreateBitmap(size,nullptr,0,&props,&cpu),"readback create");check(cpu->CopyFromBitmap(nullptr,c.target_.Get(),nullptr),"readback copy");D2D1_MAPPED_RECT m{};check(cpu->Map(D2D1_MAP_OPTIONS_READ,&m),"readback map");std::vector<BYTE> out(size_t(size.width)*size.height*4);for(UINT y=0;y<size.height;++y)memcpy(out.data()+size_t(y)*size.width*4,m.bits+size_t(y)*m.pitch,size.width*4);check(cpu->Unmap(),"readback unmap");return out;}
};}
using namespace aldibas;
namespace {
void require(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
PngImage source(int depth,bool alpha){PngImage img{ImageBuffer(2051,96,depth),alpha,{}};for(int y=0;y<96;++y)for(int x=0;x<2051;++x){uint16_t p[]{uint16_t((x*41+y*13)%65536),uint16_t((x*17+y*37)%65536),uint16_t((x*23+y*11)%65536),uint16_t(alpha?(x%3==0?0:x%3==1?32768:65535):65535)};for(int c=0;c<4;++c){uint16_t q=depth==8?uint16_t(p[c]>>8):p[c];memcpy(img.buffer.row(y)+size_t(x)*img.buffer.pixelBytes()+c*depth/8,&q,depth/8);}}return img;}
PngImage patch(int depth,bool alpha,int seed){PngImage img{ImageBuffer(100,80,depth),alpha,{}};for(size_t i=0;i<img.buffer.pixels.size();++i)img.buffer.pixels[i]=BYTE(i*31+seed);return img;}
void render(Canvas& c,HWND h,WicImageIO& io,const PngImage& src,View view,const PngImage* p,Rect r,DisplayChannel ch){for(int i=0;i<2;++i)c.draw(h,io,src,view,{}, {},{},0,0,{}, {},{},false,-1,nullptr,{}, {},-1,p,ch,r);}
void run(int depth,bool alpha,DisplayChannel ch){auto h=CreateWindowExW(0,L"STATIC",L"preview tile test",WS_POPUP,0,0,1104,96,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);require(h,"window");
    {Canvas c;MonitorProfile selected;WicImageIO io([&](HMONITOR){return selected;});auto img=source(depth,alpha);const auto original=img.buffer.pixels;auto first=patch(depth,alpha,43);auto second=patch(depth,alpha,67);View view{-980,0,1};Rect region{1000,8,1100,88};
    render(c,h,io,img,view,nullptr,{},ch);auto clean=HighPrecisionDisplayTestAccess::frame(c);auto base=HighPrecisionDisplayTestAccess::base(c);require(base.size()>=2,"missing source tiles");
    c.invalidateFilterPreview();render(c,h,io,img,view,&first,region,ch);require(HighPrecisionDisplayTestAccess::filtered(c).size()==2,"boundary preview tiles missing");
    for(auto& [key,tile]:base)if(key.first>=2)require(HighPrecisionDisplayTestAccess::base(c).at(key).Get()==tile.Get(),"unaffected source tile replaced");
    auto firstFrame=HighPrecisionDisplayTestAccess::frame(c);auto old=HighPrecisionDisplayTestAccess::filtered(c);c.invalidateFilterPreview();render(c,h,io,img,view,&second,region,ch);
    for(auto& [key,tile]:base)if(key.first>=2)require(HighPrecisionDisplayTestAccess::base(c).at(key).Get()==tile.Get(),"unaffected source tile replaced on update");
    for(auto& [key,tile]:old)require(HighPrecisionDisplayTestAccess::filtered(c).at(key).Get()!=tile.Get(),"stale preview tile");
    auto updated=HighPrecisionDisplayTestAccess::frame(c);require(updated!=firstFrame,"preview update not visible");
    Rect moved{1500,8,1600,88};c.invalidateFilterPreview();render(c,h,io,img,view,&first,moved,ch);require(HighPrecisionDisplayTestAccess::filtered(c).size()==1,"moved preview tile count");
    for(auto& [key,tile]:base)if(key.first>=2)require(HighPrecisionDisplayTestAccess::base(c).at(key).Get()==tile.Get(),"source replaced when preview region moved");
    auto movedFrame=HighPrecisionDisplayTestAccess::frame(c);
    c.invalidateFilterPreview();render(c,h,io,img,view,nullptr,{},ch);require(HighPrecisionDisplayTestAccess::frame(c)==clean,"cancel failed to restore source");
    c.clearImage();render(c,h,io,img,view,&second,region,ch);require(HighPrecisionDisplayTestAccess::frame(c)==updated,"cached preview differs from full rebuild");
    c.clearImage();render(c,h,io,img,view,nullptr,{},ch);require(HighPrecisionDisplayTestAccess::frame(c)==clean,"source invalidation changed pixels");
    c.clearImage();render(c,h,io,img,view,&first,moved,ch);require(HighPrecisionDisplayTestAccess::frame(c)==movedFrame,"moved preview differs from full rebuild");
    c.clearImage();render(c,h,io,img,view,nullptr,{},ch);auto newBase=HighPrecisionDisplayTestAccess::base(c);c.invalidateFilterPreview();render(c,h,io,img,view,&first,moved,ch);require(HighPrecisionDisplayTestAccess::filtered(c).size()==1,"moved preview tile count");
    for(auto& [key,tile]:newBase)if(key.first!=1)require(HighPrecisionDisplayTestAccess::base(c).at(key).Get()==tile.Get(),"unaffected source replaced after region move");
    c.clearImage();render(c,h,io,img,view,&first,moved,ch);require(HighPrecisionDisplayTestAccess::frame(c)==movedFrame,"moved preview differs from full rebuild");
    DisplayCorrection correction;correction.enabled=true;correction.gamma={120,100,100};c.setDisplayCorrection(correction);require(HighPrecisionDisplayTestAccess::base(c).empty()&&HighPrecisionDisplayTestAccess::filtered(c).empty(),"display correction retained tiles");
    if(depth==8 && !alpha && ch==DisplayChannel::Normal){
        c.setDisplayCorrection({});render(c,h,io,img,view,&first,moved,ch);auto prior=HighPrecisionDisplayTestAccess::filtered(c).begin()->second;
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);selected.icc.assign(std::istreambuf_iterator<char>(profile),{});require(selected.icc.size()>128,"monitor ICC fixture");io.invalidateScreenProfiles();
        render(c,h,io,img,view,&first,moved,ch);require(HighPrecisionDisplayTestAccess::filtered(c).begin()->second.Get()!=prior.Get(),"monitor profile left stale preview");
        HighPrecisionDisplayTestAccess::reset(c);require(HighPrecisionDisplayTestAccess::base(c).empty()&&HighPrecisionDisplayTestAccess::filtered(c).empty(),"device reset retained tiles");render(c,h,io,img,view,&first,moved,ch);require(!HighPrecisionDisplayTestAccess::filtered(c).empty(),"device reset did not restore preview");
        require(c.drawMessage(h,L"empty"),"empty canvas draw failed");require(HighPrecisionDisplayTestAccess::base(c).empty()&&HighPrecisionDisplayTestAccess::filtered(c).empty(),"empty canvas retained tiles");
    }
    require(img.buffer.pixels==original,"source modified");}
    DestroyWindow(h);
}
}
int wmain(){if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{for(int depth:{8,16})for(bool alpha:{false,true})for(auto ch:{DisplayChannel::Normal,DisplayChannel::R})run(depth,alpha,ch);CoUninitialize();return 0;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}

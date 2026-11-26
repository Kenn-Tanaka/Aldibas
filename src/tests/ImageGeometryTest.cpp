#include "core/ImageGeometry.h"
#include "core/BackgroundJob.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <format>
#include <fstream>
#include <limits>
#include <numbers>
using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
template<class F>void rejects(F f){bool threw{};try{f();}catch(const std::exception&){threw=true;}require(threw,"invalid geometry accepted");}
uint16_t get(const ImageBuffer& b,int x,int y,int c){uint16_t v{};memcpy(&v,b.row(y)+size_t(x)*b.pixelBytes()+c*(b.depth/8),b.depth/8);return v;}
void put(ImageBuffer& b,int x,int y,int c,uint16_t v){memcpy(b.row(y)+size_t(x)*b.pixelBytes()+c*(b.depth/8),&v,b.depth/8);}
PngImage fixture(int depth,bool alpha,int width=7,int height=5){PngImage im{ImageBuffer(width,height,depth),alpha,{}};for(int y=0;y<height;++y)for(int x=0;x<width;++x)for(int c=0;c<4;++c)put(im.buffer,x,y,c,uint16_t(c==3?(alpha?((x+2*y)%4)*(depth==16?21845:85):(depth==16?65535:255)):((x*47+y*31+c*19)%256)*(depth==16?257:1)+(depth==16?(x+y+c)%17:0)));im.resolution=ImageResolution{300,150};wchar_t root[MAX_PATH]{};GetWindowsDirectoryW(root,MAX_PATH);std::ifstream f(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);im.icc.assign(std::istreambuf_iterator<char>(f),{});require(im.icc.size()>128,"ICC fixture");return im;}
double weight(double x,Resampling m){
    x=std::abs(x);if(m==Resampling::Bilinear)return x<1?1-x:0;
    if(m==Resampling::Bicubic){const double a=-.5;if(x<=1)return (a+2)*std::pow(x,3)-(a+3)*x*x+1;if(x<2)return a*std::pow(x,3)-5*a*x*x+8*a*x-4*a;return 0;}
    if(x==0)return 1;if(x>=3)return 0;auto sinc=[](double t){return std::sin(std::numbers::pi*t)/(std::numbers::pi*t);};return sinc(x)*sinc(x/3);
}
using Values=std::array<double,4>;
Values source(const PngImage& im,int x,int y,const Values& bg,bool clamp){if(clamp){x=std::clamp(x,0,im.buffer.width-1);y=std::clamp(y,0,im.buffer.height-1);}else if(x<0||y<0||x>=im.buffer.width||y>=im.buffer.height)return bg;Values v{};for(int c=0;c<4;++c)v[c]=get(im.buffer,x,y,c);if(!im.hasAlpha)v[3]=(1<<im.buffer.depth)-1;return v;}
Values reference(const PngImage& im,double x,double y,Resampling method,double scaleX,double scaleY,bool clamp,Values background={}){
    const int radius=method==Resampling::Bilinear?1:method==Resampling::Bicubic?2:3;
    const int x0=int(std::ceil(x-radius*scaleX)),x1=int(std::floor(x+radius*scaleX)),y0=int(std::ceil(y-radius*scaleY)),y1=int(std::floor(y+radius*scaleY));
    double sum{},a{},rgb[3]{},hidden[3]{};
    for(int py=y0;py<=y1;++py)for(int px=x0;px<=x1;++px){auto w=weight((x-px)/scaleX,method)*weight((y-py)/scaleY,method);if(w==0)continue;auto v=source(im,px,py,background,clamp);sum+=w;a+=w*v[3];for(int c=0;c<3;++c){rgb[c]+=w*v[c]*v[3];hidden[c]+=w*v[c];}}
    const double maximum=(1<<im.buffer.depth)-1;Values out{};out[3]=std::round(std::clamp(a/sum,0.,maximum));for(int c=0;c<3;++c)out[c]=std::round(std::clamp(out[3]>0&&a>0?rgb[c]/a:hidden[c]/sum,0.,maximum));return out;
}
void compare(const PngImage& im,int x,int y,Values expected){for(int c=0;c<4;++c)require(std::abs(get(im.buffer,x,y,c)-expected[c])<=1,"independent 2D resampling mismatch");}
void resized(const PngImage& im){
    for(auto method:{Resampling::Nearest,Resampling::Smooth,Resampling::Bilinear,Resampling::Bicubic,Resampling::Lanczos3}){auto same=renderResize(im,im.buffer.width,im.buffer.height,method);require(same.buffer.pixels==im.buffer.pixels&&same.icc==im.icc&&same.resolution==im.resolution,"identity lost raw samples");}
    for(auto method:{Resampling::Bilinear,Resampling::Bicubic,Resampling::Lanczos3})for(auto size:{GeometrySize{4,3},GeometrySize{11,9},GeometrySize{4,11}}){auto result=renderResize(im,size.width,size.height,method);require(result.buffer.depth==im.buffer.depth&&result.hasAlpha==im.hasAlpha&&result.icc==im.icc&&result.resolution==im.resolution,"resize metadata");for(int y=0;y<size.height;++y)for(int x=0;x<size.width;++x)compare(result,x,y,reference(im,(x+.5)*im.buffer.width/size.width-.5,(y+.5)*im.buffer.height/size.height-.5,method,std::max(1.,double(im.buffer.width)/size.width),std::max(1.,double(im.buffer.height)/size.height),true));}
    auto tall=fixture(im.buffer.depth,im.hasAlpha,9,97);auto cache=renderResize(tall,21,139,Resampling::Lanczos3);for(int y=0;y<139;++y)for(int x=0;x<21;++x)compare(cache,x,y,reference(tall,(x+.5)*9/21-.5,(y+.5)*97/139-.5,Resampling::Lanczos3,1,1,true));
    auto checker=fixture(im.buffer.depth,false,32,32);const int maximum=(1<<im.buffer.depth)-1;for(int y=0;y<32;++y)for(int x=0;x<32;++x)for(int c=0;c<3;++c)put(checker.buffer,x,y,c,uint16_t(((x+y)%2)*maximum));
    for(auto m:{Resampling::Bilinear,Resampling::Bicubic,Resampling::Lanczos3}){auto filtered=renderResize(checker,8,8,m);require(std::abs(get(filtered.buffer,3,3,0)-maximum/2.)<=1,"downscale alias suppression");}
}
void rotated(const PngImage& im){
    for(double angle:{0.,90.,-90.,180.,-180.,270.,-270.,360.})for(auto method:{Resampling::Nearest,Resampling::Bilinear,Resampling::Bicubic}){
        auto result=renderRotation(im,{angle,method,true,{0,0,0}});ImageDocument expected(im,{});auto norm=normalizedRotation(angle);if(norm==90)expected.transform(Transform::Right90);else if(norm== -90)expected.transform(Transform::Left90);else if(std::abs(norm)==180)expected.transform(Transform::HalfTurn);
        require(result.buffer.width==expected.image().buffer.width&&result.buffer.height==expected.image().buffer.height&&result.buffer.pixels==expected.image().buffer.pixels&&result.resolution==expected.image().resolution&&result.hasAlpha==im.hasAlpha,"cardinal rotation lost pixels / dpi");
    }
    for(auto method:{Resampling::Nearest,Resampling::Bilinear,Resampling::Bicubic})for(bool transparent:{false,true}){
        RotationOptions options{33,method,transparent,{0x1234,0xabcd,0x5678}};auto result=renderRotation(im,options);require(result.buffer.width==9&&result.buffer.height==9&&result.hasAlpha==(im.hasAlpha||transparent)&&result.icc==im.icc&&result.resolution==im.resolution,"expanded rotation metadata");const double a=33*std::numbers::pi/180;Values bg{};for(int c=0;c<3;++c)bg[c]=im.buffer.depth==16?options.background[2-c]:std::round(options.background[2-c]/257.);bg[3]=transparent?0:(1<<im.buffer.depth)-1;
        for(int y=0;y<9;++y)for(int x=0;x<9;++x){const double dx=x+.5-4.5,dy=y+.5-4.5,sx=std::cos(a)*dx+std::sin(a)*dy+3.5-.5,sy=-std::sin(a)*dx+std::cos(a)*dy+2.5-.5;auto value=method==Resampling::Nearest?source(im,int(std::floor(sx+.5)),int(std::floor(sy+.5)),bg,false):reference(im,sx,sy,method,1,1,false,bg);compare(result,x,y,value);}
    }
    auto solid=im;solid.hasAlpha=true;const int maximum=(1<<im.buffer.depth)-1;for(int y=0;y<5;++y)for(int x=0;x<7;++x){for(int c=0;c<3;++c)put(solid.buffer,x,y,c,uint16_t(maximum/3));put(solid.buffer,x,y,3,uint16_t(maximum));}
    auto edge=renderRotation(solid,{23,Resampling::Bicubic,true,{65535,0,0}});for(int y=0;y<edge.buffer.height;++y)for(int x=0;x<edge.buffer.width;++x)if(get(edge.buffer,x,y,3)>0)for(int c=0;c<3;++c)require(std::abs(int(get(edge.buffer,x,y,c))-maximum/3)<=1,"transparent border contaminated RGB");
}
void depthPromotion(const PngImage& im,const std::filesystem::path& folder){
    PngImage ramp{ImageBuffer(256,1,8),true,{}};
    for(int x=0;x<256;++x)for(int c=0;c<4;++c)put(ramp.buffer,x,0,c,uint16_t((x+c*31)%256));
    ImageDocument rampDoc(ramp,{});
    require(rampDoc.promoteTo16Bit(),"promotion ramp commit");
    for(int x=0;x<256;++x)for(int c=0;c<4;++c)require(get(rampDoc.image().buffer,x,0,c)==get(ramp.buffer,x,0,c)*257,"promotion ramp sample");
    ImageDocument d(im,folder/L"source.png");
    const auto path=d.path();
    require(d.promoteTo16Bit(),"16bit promotion commit");
    const auto promoted=d.image();
    require(promoted.buffer.depth==16&&promoted.hasAlpha==im.hasAlpha&&promoted.icc==im.icc&&promoted.resolution==im.resolution&&d.path()==path&&d.dirty(),"promotion metadata");
    for(int y=0;y<im.buffer.height;++y)for(int x=0;x<im.buffer.width;++x)for(int c=0;c<4;++c)
        require(get(promoted.buffer,x,y,c)==get(im.buffer,x,y,c)*257,"promotion sample");
    const auto revision=d.revision();
    require(!d.promoteTo16Bit()&&d.revision()==revision,"16bit promotion should be no-op");
    require(d.undo()&&d.image().buffer.depth==8&&d.image().buffer.pixels==im.buffer.pixels&&!d.dirty(),"promotion undo");
    require(d.redo()&&d.image().buffer.depth==16&&d.image().buffer.pixels==promoted.buffer.pixels&&d.dirty(),"promotion redo");
    require(d.undo(),"promotion second undo");
    std::stop_source preStop;preStop.request_stop();bool preCancelled{};
    try{d.promoteTo16Bit(preStop.get_token());}catch(const OperationCancelled&){preCancelled=true;}
    require(preCancelled&&d.canRedo()&&d.image().buffer.pixels==im.buffer.pixels,"cancelled promotion lost redo");
    d.setHistoryLimit(im.buffer.pixels.size());
    const auto oldRevision=d.revision();
    rejects([&]{d.promoteTo16Bit();});
    require(d.image().buffer.pixels==im.buffer.pixels&&d.revision()==oldRevision&&!d.dirty(),"promotion budget changed image");
    d.setHistoryLimit(512ull*1024*1024);
    std::stop_source stop;stop.request_stop();bool cancelled{};
    try{d.promoteTo16Bit(stop.get_token());}catch(const OperationCancelled&){cancelled=true;}
    require(cancelled&&d.image().buffer.pixels==im.buffer.pixels&&d.revision()==oldRevision&&!d.dirty(),"promotion cancellation");
    require(d.adjust({0,0,2,2},10,0),"promotion prior patch");
    auto adjusted=d.image().buffer.pixels;
    require(d.promoteTo16Bit()&&d.undo()&&d.image().buffer.pixels==adjusted&&d.undo()&&d.image().buffer.pixels==im.buffer.pixels,"patch undo across depth change");
    require(d.redo()&&d.image().buffer.pixels==adjusted&&d.redo()&&d.image().buffer.depth==16,"patch redo across depth change");
    ImageDocument limited(im,folder/L"limited.png",im.buffer.pixels.size()*2-1);
    require(limited.adjust({0,0,2,2},10,0)&&limited.undo()&&limited.canRedo(),"limited history setup");
    rejects([&]{limited.promoteTo16Bit();});
    require(limited.canRedo()&&limited.image().buffer.pixels==im.buffer.pixels&&!limited.dirty(),"budget failure lost redo");
}
void history(const PngImage& im,const std::filesystem::path& folder){
    if(im.buffer.depth==8)depthPromotion(im,folder);
    for(auto method:{Resampling::Nearest,Resampling::Smooth,Resampling::Bilinear,Resampling::Bicubic,Resampling::Lanczos3}){ImageDocument d(im,folder/L"source.png");require(d.resize(4,9,method),"resize commit");auto after=d.image();require(d.undo()&&d.image().buffer.pixels==im.buffer.pixels&&d.image().resolution==im.resolution&&!d.canUndo()&&d.canRedo(),"resize undo");require(d.redo()&&d.image().buffer.pixels==after.buffer.pixels&&!d.canRedo(),"resize redo");}
    ImageDocument d(im,folder/L"source.png");d.transform(Transform::FlipH);d.undo();auto revision=d.revision();require(!d.resize(7,5,Resampling::Lanczos3)&&!d.rotate({360})&&d.revision()==revision&&d.canRedo(),"identity destroyed redo");
    d.setHistoryLimit(im.buffer.pixels.size());rejects([&]{d.rotate({45});});rejects([&]{d.resize(INT_MAX,INT_MAX,Resampling::Lanczos3);});require(d.image().buffer.pixels==im.buffer.pixels&&d.canRedo()&&d.revision()==revision&&!d.dirty(),"budget failure changed document");
    d.setHistoryLimit(512ull*1024*1024);require(d.rotate({33,Resampling::Bicubic,true}),"rotation commit");auto after=d.image();require(d.undo()&&d.image().hasAlpha==im.hasAlpha&&d.image().buffer.pixels==im.buffer.pixels&&d.image().resolution==im.resolution,"rotation undo");require(d.redo()&&d.image().buffer.pixels==after.buffer.pixels&&d.image().hasAlpha==after.hasAlpha,"rotation redo");
    WicImageIO io;auto path=folder/L"geometry.png";io.save(path,d.image());auto read=io.load(path);require(read.buffer.pixels==after.buffer.pixels&&read.icc==after.icc&&read.hasAlpha==after.hasAlpha&&std::abs(read.resolution->x-after.resolution->x)<.02&&std::abs(read.resolution->y-after.resolution->y)<.02,"geometry PNG roundtrip");
    std::stop_source stop;stop.request_stop();bool cancelled{};try{renderResize(im,9,9,Resampling::Lanczos3,stop.get_token());}catch(const OperationCancelled&){cancelled=true;}require(cancelled,"resize cancellation");cancelled=false;try{renderRotation(im,{33},stop.get_token());}catch(const OperationCancelled&){cancelled=true;}require(cancelled,"rotation cancellation");
    rejects([&]{renderRotation(im,{std::numeric_limits<double>::quiet_NaN()});});rejects([&]{renderRotation(im,{361});});rejects([&]{renderRotation(im,{10,Resampling::Lanczos3});});rejects([&]{renderResize(im,0,3,Resampling::Bicubic);});rejects([&]{renderResize(im,4,4,Resampling(99));});
    ImageDocument workspace(im,{});workspace.transform(Transform::FlipH);workspace.undo();rejects([&]{workspace.resize(200000,1,Resampling::Lanczos3);});require(workspace.image().buffer.pixels==im.buffer.pixels&&workspace.canRedo(),"workspace-limit failure lost source/history");
}
}
int wmain(){if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{auto folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-geometry-core-{}",GetCurrentProcessId());std::filesystem::create_directories(folder);struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};for(int depth:{8,16})for(bool alpha:{false,true}){auto im=fixture(depth,alpha);resized(im);rotated(im);history(im,folder);if(alpha){auto transparent=im;for(int y=0;y<5;++y)for(int x=0;x<7;++x)put(transparent.buffer,x,y,3,0);resized(transparent);rotated(transparent);}}CoUninitialize();puts("Geometry independent 2D kernels, anti-alias, alpha, cardinal/expanded rotation, metadata and history passed");return 0;}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}

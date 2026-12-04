#include "core/Composite.h"
#include "core/ImageGeometry.h"
#include "io/WicImageIO.h"
#include <icm.h>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <climits>

using namespace aldibas;
namespace {
void require(bool value,const char* text) { if(!value) throw std::runtime_error(text); }
void set(PngImage& im,int x,int y,int c,unsigned value) { std::memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,&value,im.buffer.depth/8); }
unsigned get(const PngImage& im,int x,int y,int c) { unsigned value{}; std::memcpy(&value,im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,im.buffer.depth/8); return value; }
PngImage fixture(int depth,bool alpha,int w,int h,int seed) {
    PngImage im{ImageBuffer(w,h,depth),alpha,{}}; const unsigned max=depth==16?65535:255;
    for(int y=0;y<h;++y) for(int x=0;x<w;++x) for(int c=0;c<4;++c)
        set(im,x,y,c,c==3?(!alpha?max:((x+y)%3==0?0:(x+y)%3==1?max:max/2)):unsigned((x*71+y*19+c*31+seed)*137u)%(max+1));
    return im;
}
long double blend(long double b,long double s,int mode) {
    switch(mode) { case 1:return std::min(1.L,b+s); case 2:return std::max(0.L,b-s); case 3:return b*s;
    case 4:return std::abs(b-s); case 5:return std::max(b,s); case 6:return std::min(b,s); default:return s; }
}
void matrix(int depth,bool da,bool sa) {
    auto d=fixture(depth,da,7,5,17),s=fixture(depth,sa,4,3,123);
    const auto original=s.buffer.pixels; const long double max=depth==16?65535:255;
    for(int mode=0;mode<7;++mode) for(int opacity:{0,37,100}) for(bool expand:{false,true}) {
        CompositeOptions o{-1,3,opacity,BlendMode(mode),expand};
        const auto bounds=compositeBounds(d,s,o); auto preview=compositeTile(d,s,o,bounds);
        for(int y=bounds.top;y<bounds.bottom;++y) for(int x=bounds.left;x<bounds.right;++x) {
            const bool inside=x>=0 && x<7 && y>=0 && y<5,source=x+1>=0 && x+1<4 && y-3>=0 && y-3<3;
            const long double ab=inside?(da?get(d,x,y,3)/max:1):0;
            const long double as=source?(sa?get(s,x+1,y-3,3)/max:1)*opacity/100:0;
            const auto a=as+ab*(1-as);
            for(int c=0;c<4;++c) {
                long double expected{};
                if(!as) expected=inside?get(d,x,y,c):0;
                else if(c==3) expected=std::round(a*max);
                else {
                    const long double b=inside?get(d,x,y,c)/max:0,v=get(s,x+1,y-3,c)/max;
                    // Independent covered/uncovered-area calculation, before unpremultiplication.
                    expected=std::round((ab*(1-as)*b+as*(1-ab)*v+as*ab*blend(b,v,mode))/a*max);
                }
                require(std::abs(long(get(preview,x-bounds.left,y-bounds.top,c))-long(expected))<=1,"alpha-aware blend reference mismatch");
            }
        }
        ImageDocument doc(d,{});
        const bool changed=doc.composite(s,o);
        require(changed==(preview.buffer.pixels!=d.buffer.pixels || preview.buffer.width!=d.buffer.width || preview.buffer.height!=d.buffer.height),"no-op history");
        require(doc.image().buffer.pixels==preview.buffer.pixels,"preview/commit mismatch");
        if(changed) {
            const auto alpha=doc.image().hasAlpha;
            require(doc.undo() && doc.image().buffer.pixels==d.buffer.pixels && doc.image().hasAlpha==da && !doc.dirty(),"undo pixels/alpha/revision");
            require(doc.redo() && doc.image().buffer.pixels==preview.buffer.pixels && doc.image().hasAlpha==alpha,"redo composite");
            require(!doc.canRedo(),"one operation");
        }
        // Tile coordinates include a negative origin; all partitions must equal final output.
        for(int y=bounds.top;y<bounds.bottom;y+=2) for(int x=bounds.left;x<bounds.right;x+=3) {
            Rect region{x,y,std::min(x+3,bounds.right),std::min(y+2,bounds.bottom)};
            auto tile=compositeTile(d,s,o,region);
            for(int py=y;py<region.bottom;++py) require(std::memcmp(tile.buffer.row(py-y),preview.buffer.row(py-bounds.top)+size_t(x-bounds.left)*preview.buffer.pixelBytes(),tile.buffer.stride())==0,"tile/final seam");
        }
    }
    require(s.buffer.pixels==original,"source mutated");
}
void opaqueFastPath() {
    for(int depth:{8,16})for(bool destinationAlpha:{false,true})for(bool expand:{false,true})
    for(int x:{-6,-1,0,3,9})for(int y:{-4,0,4,8}){
        auto d=fixture(depth,destinationAlpha,7,5,17),source=fixture(depth,false,4,3,123);
        const unsigned max=depth==16?65535:255;
        // Opaque buffers may carry arbitrary, non-authoritative alpha bytes.
        for(int py=0;py<source.buffer.height;++py)for(int px=0;px<source.buffer.width;++px)set(source,px,py,3,(px+py)%3);
        if(!destinationAlpha)for(int py=0;py<d.buffer.height;++py)for(int px=0;px<d.buffer.width;++px)set(d,px,py,3,(px+py)%3);
        auto reference=source;reference.hasAlpha=true;
        for(int py=0;py<reference.buffer.height;++py)for(int px=0;px<reference.buffer.width;++px)set(reference,px,py,3,max);
        CompositeOptions options{x,y,100,BlendMode::Normal,expand};
        const auto bounds=compositeBounds(d,source,options);
        for(int top=bounds.top;top<bounds.bottom;top+=3)for(int left=bounds.left;left<bounds.right;left+=3){
            Rect region{left,top,std::min(left+3,bounds.right),std::min(top+3,bounds.bottom)};
            const auto fast=compositeTile(d,source,options,region),slow=compositeTile(d,reference,options,region);
            require(fast.buffer.pixels==slow.buffer.pixels && fast.hasAlpha==slow.hasAlpha,"opaque fast path differs from generic composition");
        }
    }
}
void resizePreview() {
    for(int depth:{8,16}) for(bool alpha:{false,true}) {
        const auto destination=fixture(depth,true,7,5,17);
        const auto source=fixture(depth,alpha,4,3,123);
        const GeometrySize proposed{9,2};
        const auto resized=renderResize(source,proposed.width,proposed.height,Resampling::Nearest);
        for(int mode=0;mode<7;++mode) for(bool selected:{false,true}) {
            CompositeOptions options{-2,4,37,BlendMode(mode),true};
            if(selected) options.mask={{1,1,6,5},true};
            const auto bounds=compositeBounds(destination,resized,options);
            const auto reference=compositeTile(destination,resized,options,bounds);
            const auto full=compositeResizePreview(destination,source,proposed,options,bounds,{bounds.width(),bounds.height()});
            require(full.buffer.pixels==reference.buffer.pixels && full.hasAlpha==reference.hasAlpha,
                "live resize preview differs from nearest-neighbor composite");
            const Rect region{bounds.left+1,bounds.top+1,bounds.right,bounds.bottom};
            const auto reduced=compositeResizePreview(destination,source,proposed,options,region,{2,2});
            for(int y=0;y<2;++y) for(int x=0;x<2;++x) for(int c=0;c<4;++c) {
                const int sx=region.left-bounds.left+(2*x+1)*region.width()/4;
                const int sy=region.top-bounds.top+(2*y+1)*region.height()/4;
                require(get(reduced,x,y,c)==get(reference,sx,sy,c),"bounded preview sampled the wrong region");
            }
        }
    }
}
void safety() {
    auto d=fixture(16,true,7,5,17),s=fixture(16,true,4,3,123);
    ImageDocument doc(d,{},d.buffer.pixels.size()); doc.transform(Transform::FlipH); doc.undo();
    bool rejected=false; try { doc.composite(s,{7,5,100,BlendMode::Normal,true}); } catch(const std::length_error&) { rejected=true; }
    require(rejected && doc.canRedo() && !doc.canUndo() && doc.image().buffer.pixels==d.buffer.pixels && !doc.dirty(),"budget rejection changes document/redo");
    for(int x:{INT_MIN,INT_MAX}) { rejected=false; try { compositeBounds(d,s,{x,0,100,BlendMode::Normal,true}); } catch(const std::length_error&) { rejected=true; } require(rejected,"overflow/size guard"); }
    require(!doc.composite(s,{INT_MAX,INT_MIN,100,BlendMode::Normal,false}) && doc.canRedo(),"fully clipped operation");
    require(!doc.composite(s,{INT_MIN,0,0,BlendMode::Normal,true}) && doc.canRedo(),"zero opacity expansion");
    ImageDocument limited(d,{},1); rejected=false;
    try { limited.composite(s,{}); } catch(const std::length_error&) { rejected=true; }
    require(rejected && !limited.canUndo() && limited.image().buffer.pixels==d.buffer.pixels,"patch budget rejection");
    CompositeOptions tiny; tiny.mask={{1,1,2,2}};
    ImageDocument patchDocument(d,{},8);
    require(patchDocument.composite(s,tiny) && patchDocument.undo() && patchDocument.image().buffer.pixels==d.buffer.pixels,"selection patch history budget");
    CompositeOptions selected{-1,3,100,BlendMode::Add,true}; selected.mask={{1,1,6,5},true};
    auto tile=compositeTile(d,s,selected,{0,0,7,5});
    require(tile.buffer.width==7 && tile.buffer.height==5,"selection permits expansion");
    for(int y=0;y<5;++y) for(int x=0;x<7;++x) if(!selected.mask.contains(x,y))
        require(std::memcmp(tile.buffer.row(y)+size_t(x)*8,d.buffer.row(y)+size_t(x)*8,8)==0,"selection outside modified");
    s.icc={1,2}; rejected=false; try { doc.composite(s,{}); } catch(const std::invalid_argument&) { rejected=true; } require(rejected,"unconverted ICC accepted");
}
void conversion() {
    for(int from:{8,16}) for(int to:{8,16}) {
        auto s=fixture(from,true,7,5,123),d=fixture(to,false,3,3,1);
        auto converted=prepareCompositeSource(s,d);
        for(int y=0;y<5;++y) for(int x=0;x<7;++x) for(int c=0;c<4;++c) {
            const auto value=get(s,x,y,c),expected=from==to?value:to==16?value*257:(value+128)/257;
            require(get(converted,x,y,c)==expected,"depth conversion/hidden RGB/alpha");
        }
    }
    DWORD bytes{}; GetStandardColorSpaceProfileW(nullptr,LCS_sRGB,nullptr,&bytes); require(bytes>0,"standard profile path");
    std::vector<wchar_t> path((bytes+1)/sizeof(wchar_t)); require(GetStandardColorSpaceProfileW(nullptr,LCS_sRGB,path.data(),&bytes)!=FALSE,"standard profile");
    std::ifstream file(std::filesystem::path(path.data()),std::ios::binary);
    std::vector<uint8_t> icc((std::istreambuf_iterator<char>(file)),{}); require(icc.size()>128,"read ICC");
    auto s=fixture(16,true,7,5,123),d=fixture(16,false,3,3,1); d.icc=icc;
    auto converted=prepareCompositeSource(s,d);
    require(converted.icc==icc,"destination ICC");
    long difference=0;
    for(int y=0;y<5;++y) for(int x=0;x<7;++x) for(int c=0;c<4;++c) {
        const long delta=std::abs(long(get(converted,x,y,c))-long(get(s,x,y,c)));
        if(c==3) require(delta==0,"ICC alpha changed"); else difference=std::max(difference,delta);
    }
    require(difference==0,"equivalent sRGB profiles must preserve exact RGB");
    // A small matrix/TRC RGB profile with linear transfer, rather than sRGB transfer.
    std::vector<uint8_t> linear(128+4+9*12);
    auto be32=[&](size_t at,uint32_t value){for(int b=0;b<4;++b) linear[at+b]=uint8_t(value>>(24-b*8));};
    auto tag=[&](size_t at,const char* value){std::memcpy(linear.data()+at,value,4);};
    be32(8,0x02100000); tag(12,"mntr"); tag(16,"RGB "); tag(20,"XYZ "); tag(36,"acsp");
    be32(24,(2026u<<16)|1); be32(28,1u<<16); tag(40,"MSFT"); be32(64,1);
    be32(68,uint32_t(.9642*65536)); be32(72,65536); be32(76,uint32_t(.8249*65536)); be32(128,9);
    const std::array<std::array<double,3>,4> xyz{{{.4360747,.2225045,.0139322},{.3850649,.7168786,.0971045},{.1430804,.0606169,.7141733},{.9642,1,.8249}}};
    const char* tags[]{"rXYZ","gXYZ","bXYZ","wtpt","rTRC","gTRC","bTRC","desc","cprt"};
    for(int i=0;i<9;++i) {
        const size_t offset=linear.size(),size=i<4?20:i<7?16:i==7?100:32; linear.resize(offset+size);
        tag(132+size_t(i)*12,tags[i]); be32(136+size_t(i)*12,uint32_t(offset)); be32(140+size_t(i)*12,uint32_t(size));
        if(i<4) {tag(offset,"XYZ "); for(int c=0;c<3;++c) be32(offset+8+c*4,uint32_t(xyz[i][c]*65536));}
        else if(i<7) {tag(offset,"curv"); be32(offset+8,1); linear[offset+12]=1;}
        else if(i==7) {tag(offset,"desc"); be32(offset+8,7); std::memcpy(linear.data()+offset+12,"Linear",7);}
        else {tag(offset,"text"); std::memcpy(linear.data()+offset+8,"Public domain fixture",22);}
    }
    be32(0,uint32_t(linear.size())); s.icc=linear;
    converted=prepareCompositeSource(s,d);
    for(int y=0;y<5;++y) for(int x=0;x<7;++x) for(int c=0;c<4;++c) {
        const double value=get(s,x,y,c)/65535.0;
        const double expected=c==3?value:value<=.0031308?value*12.92:1.055*std::pow(value,1/2.4)-.055;
        require(std::abs(get(converted,x,y,c)/65535.0-expected)<=(c==3?0:.025),"linear RGB ICC conversion/reference");
    }
    d.icc={1,2,3}; bool rejected=false; try { prepareCompositeSource(s,d); } catch(const std::exception&) { rejected=true; }
    require(rejected,"invalid ICC should fail");
    WicImageIO io; auto result=prepareCompositeSource(s,s);
    auto pathPng=std::filesystem::temp_directory_path()/(L"aldibas-composite-"+std::to_wstring(GetCurrentProcessId())+L".png");
    io.save(pathPng,result); auto loaded=io.load(pathPng); std::filesystem::remove(pathPng);
    require(loaded.buffer.pixels==result.buffer.pixels && loaded.hasAlpha==result.hasAlpha && loaded.icc==result.icc,"PNG/ICC roundtrip");
}
}
int wmain() {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    try { for(int depth:{8,16}) for(bool da:{false,true}) for(bool sa:{false,true}) matrix(depth,da,sa); opaqueFastPath(); resizePreview(); safety(); conversion(); std::cout<<"composite precision, tiles, history, conversion: passed\n"; }
    catch(const std::exception& ex) { std::cerr<<ex.what()<<'\n'; return 1; }
    CoUninitialize(); return 0;
}

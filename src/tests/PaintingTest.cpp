#include "core/PaintStroke.h"
#include "core/SelectionOperations.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstdio>
#include <fstream>

using namespace aldibas;
namespace {
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
unsigned sample(const PngImage& image,int x,int y,int c) {
    std::uint16_t value{}; std::memcpy(&value,image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(image.buffer.depth/8),image.buffer.depth/8); return value;
}
void exercise(int depth,bool alpha) {
    PngImage image{ImageBuffer(13,11,depth),alpha,{}};
    wchar_t windows[MAX_PATH]{}; demand(GetWindowsDirectoryW(windows,MAX_PATH)>0,"Windows directory");
    std::ifstream profile(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary|std::ios::ate);
    demand(bool(profile),"ICC fixture"); image.icc.resize(size_t(profile.tellg())); profile.seekg(0);
    demand(bool(profile.read(reinterpret_cast<char*>(image.icc.data()),std::streamsize(image.icc.size()))),"ICC read");
    const unsigned maximum=(1u<<depth)-1;
    for(int y=0;y<11;++y) for(int x=0;x<13;++x) for(int c=0;c<4;++c) {
        std::uint16_t value=std::uint16_t(c==3?(alpha?unsigned((x+y)%3)*maximum/2:maximum):unsigned(x*113+y*137+c*997)%maximum);
        std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),&value,depth/8);
    }
    const auto original=image.buffer.pixels;
    RgbColor color{{54321,23456,12345}};
    for(int opacity:{0,1,50,100}) for(int shape=0;shape<4;++shape) {
        SelectionMask mask=shape==0?SelectionMask{}:shape==1?SelectionMask{{1,1,12,10},true}:shape==2?SelectionMask{{1,1,12,10},false,{{1,1},{12,1},{1,10}}}:invertSelection({{3,2,9,8}},13,11);
        PaintStroke stroke(13,11,color,{3,opacity,true},mask);
        stroke.segment({2,5},{10,5}); stroke.segment({10,5},{2,5});
        PngImage preview=image; const bool changed=stroke.apply(preview.buffer,0,0,alpha);
        for(int y=0;y<11;++y) for(int x=0;x<13;++x) {
            const bool inside=x>=1 && x<=11 && y>=4 && y<=6 && mask.contains(x,y) && opacity>0;
            demand(stroke.contains(x,y)==inside,"square stroke coverage / overlap union");
            const long double p=opacity/100.L,a=(alpha?sample(image,x,y,3):maximum)/static_cast<long double>(maximum),out=p+a*(1-p);
            for(int c=0;c<4;++c) {
                unsigned expected=sample(image,x,y,c);
                if(inside) expected=c==3?unsigned(std::llround(out*maximum)):unsigned(std::llround((color.sample(2-c,depth)*p+sample(image,x,y,c)*a*(1-p))/out));
                demand(std::abs(int(sample(preview,x,y,c))-int(expected))<=1,"straight-alpha source-over differs from reference");
                if(!inside) demand(sample(preview,x,y,c)==sample(image,x,y,c),"unselected pixel changed");
            }
        }
        demand(image.buffer.pixels==original,"preview mutated source");
        ImageDocument doc(image,L"source.png");
        demand(doc.paint(stroke)==changed,"preview/commit changed result");
        demand(doc.image().buffer.pixels==preview.buffer.pixels && doc.image().icc==image.icc && doc.image().hasAlpha==alpha,"preview/commit pixels or metadata");
        if(changed) {
            demand(doc.undo() && !doc.canUndo() && doc.image().buffer.pixels==original && doc.redo() && doc.image().buffer.pixels==preview.buffer.pixels,"one-stroke history");
            WicImageIO io; ComPtr<IStream> stream; check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"PNG stream");
            io.encodePng(stream.Get(),doc.image()); check(stream->Seek({},STREAM_SEEK_SET,nullptr),"PNG rewind"); auto loaded=io.decode(stream.Get());
            demand(loaded.buffer.pixels==preview.buffer.pixels && loaded.icc==image.icc,"painted PNG/ICC roundtrip");
        } else demand(!doc.canUndo() && !doc.dirty(),"no-op created history");
    }
    for(int width=1;width<=6;++width) {
        PaintStroke round(13,11,color,{width,100,false}); round.segment({6,5},{6,5});
        const double cx=6-width/2+width/2.,cy=5-width/2+width/2.;
        for(int y=0;y<11;++y) for(int x=0;x<13;++x) demand(round.contains(x,y)==((x+.5-cx)*(x+.5-cx)+(y+.5-cy)*(y+.5-cy)<=width*width/4.),"round pen diameter / even width alignment");
    }
    PaintStroke diagonal(13,11,color,{1,100,false}); diagonal.segment({0,0},{10,10});
    for(int y=0;y<11;++y) for(int x=0;x<13;++x) demand(diagonal.contains(x,y)==(x==y),"diagonal gaps");
    ImageDocument limited(image,L"source.png",1);
    try { limited.paint(diagonal); demand(false,"paint ignored history limit"); } catch(const std::length_error&) {}
    demand(!limited.canUndo() && limited.image().buffer.pixels==original,"failed paint changed source");
    PaintStroke budget(13,11,color,{1,100,false},{},1); budget.segment({0,0},{0,0});
    try { budget.segment({0,0},{2,0}); demand(false,"stroke ignored history budget"); } catch(const std::length_error&) {}
    PngImage flat{ImageBuffer(9,5,depth),alpha,image.icc};
    for(int y=0;y<5;++y) for(int x=0;x<9;++x) for(int c=0;c<4;++c) {
        std::uint16_t value=std::uint16_t(c==3?(alpha?maximum/2:maximum):maximum);
        std::memcpy(flat.buffer.row(y)+size_t(x)*flat.buffer.pixelBytes()+c*(depth/8),&value,depth/8);
    }
    auto islands=combineSelections({{0,0,3,5}},{{6,0,9,5}},SelectionOperation::Add,9,5);
    ImageDocument filled(flat,L"flat.png"); demand(filled.fill(1,2,RgbColor{},100,100,islands),"fill did not change connected island");
    for(int y=0;y<5;++y) for(int x=0;x<9;++x) {
        demand(sample(filled.image(),x,y,0)==(x<3?0:maximum),"fill escaped mask through unselected pixels");
        demand(sample(filled.image(),x,y,3)==(x<3?maximum:sample(flat,x,y,3)),"fill alpha / outside protection");
    }
    demand(filled.undo() && !filled.canUndo() && filled.image().buffer.pixels==flat.buffer.pixels && filled.redo(),"one-fill history");
    demand(!filled.fill(4,2,color,100,100,islands) && !filled.fill(-1,2,color,100,100,islands) && !filled.fill(1,2,color,0,0,islands),"outside / zero-opacity fill");
    ImageDocument noOp=ImageDocument::create(3,3,depth,false);
    demand(!noOp.fill(1,1,RgbColor{{65535,65535,65535}},100,0) && !noOp.canUndo(),"same-color fill created Undo");
    ImageDocument fillLimited(flat,L"flat.png",1);
    try { fillLimited.fill(1,2,color,100,0); demand(false,"fill ignored history limit"); } catch(const std::length_error&) {}
    demand(fillLimited.image().buffer.pixels==flat.buffer.pixels && !fillLimited.canUndo(),"failed fill changed source");
    PngImage split=flat;
    for(int y=0;y<5;++y) {
        auto* pixel=split.buffer.row(y)+4*split.buffer.pixelBytes();
        std::uint16_t zero{}; for(int c=0;c<3;++c) std::memcpy(pixel+c*(depth/8),&zero,depth/8);
    }
    ImageDocument exact(split,L"split.png"); demand(exact.fill(0,2,color,100,0),"exact fill failed");
    demand(sample(exact.image(),3,2,0)==color.sample(2,depth) && sample(exact.image(),5,2,0)==maximum,"fill crossed different color boundary");
}
}
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    int result{};
    try {
        for(int depth:{8,16}) for(bool alpha:{false,true}) exercise(depth,alpha);
        std::puts("painting: stroke coverage, source-over, preview, selection barriers, PNG/ICC, history and failure protection passed");
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); result=1; }
    CoUninitialize(); return result;
}

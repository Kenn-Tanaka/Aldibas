#include "core/SelectionOperations.h"
#include "core/Histogram.h"
#include "io/WicImageIO.h"
#include <cstdio>
#include <cstring>
#include <queue>
#include <stdexcept>

using namespace aldibas;
namespace {
void demand(bool ok,const char* text) { if (!ok) throw std::runtime_error(text); }
unsigned sample(const PngImage& image,int x,int y,int channel) {
    std::uint16_t value{};
    std::memcpy(&value,image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+channel*(image.buffer.depth/8),image.buffer.depth/8);
    return value;
}
void pixel(PngImage& image,int x,int y,std::array<unsigned,4> values) {
    for(int c=0;c<4;++c) {
        auto value=std::uint16_t(values[c]);
        std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(image.buffer.depth/8),&value,image.buffer.depth/8);
    }
}
void exercise(int depth,bool alpha) {
    PngImage image{ImageBuffer(11,9,depth),alpha,{}};
    const unsigned max=(1u<<depth)-1,unit=depth==16?257:1;
    // Repeated colours, diagonal-only contacts, holes and alpha boundaries.
    for(int y=0;y<9;++y) for(int x=0;x<11;++x)
        pixel(image,x,y,{unsigned((x/2+y/3)%4)*64*unit,unsigned((x+y)%3)*64*unit,unsigned((x/3+y)%4)*64*unit,alpha?unsigned((x+y/2)%4)*64*unit:max});
    const auto original=image.buffer.pixels;
    for(int percent:{0,10,30,60,100}) for(bool contiguous:{false,true}) for(auto seed:{SelectionPoint{0,0},SelectionPoint{5,4},SelectionPoint{10,8}}) {
        auto actual=similarColorSelection(image,seed.x,seed.y,percent,contiguous);
        const auto threshold=(max*percent+50)/100;
        auto matches=[&](int x,int y) {
            if(percent==100) return true;
            unsigned distance{};
            const auto a=alpha?sample(image,seed.x,seed.y,3):max,b=alpha?sample(image,x,y,3):max;
            distance=a>b?a-b:b-a;
            if(a && b) for(int c=0;c<3;++c) {
                auto p=sample(image,seed.x,seed.y,c),q=sample(image,x,y,c);
                distance=std::max(distance,p>q?p-q:q-p);
            }
            return distance<=threshold;
        };
        std::vector<bool> expected(99);
        if(contiguous) {
            std::queue<SelectionPoint> queue; queue.push(seed); expected[seed.y*11+seed.x]=true;
            while(!queue.empty()) {
                auto p=queue.front(); queue.pop();
                for(auto q:{SelectionPoint{p.x-1,p.y},SelectionPoint{p.x+1,p.y},SelectionPoint{p.x,p.y-1},SelectionPoint{p.x,p.y+1}})
                    if(q.x>=0 && q.y>=0 && q.x<11 && q.y<9 && !expected[q.y*11+q.x] && matches(q.x,q.y)) {
                        expected[q.y*11+q.x]=true; queue.push(q);
                    }
            }
        } else for(int y=0;y<9;++y) for(int x=0;x<11;++x) expected[y*11+x]=matches(x,y);
        for(int y=0;y<9;++y) for(int x=0;x<11;++x) demand(actual.contains(x,y)==expected[y*11+x],"scanline flood differs from reference BFS");
    }
    demand(image.buffer.pixels==original,"selection modified source pixels");
    const SelectionMask rectangle{{1,1,10,8}},ellipse{{0,0,9,9},true},triangle{{0,0,11,9},false,{{0,0},{11,0},{0,9}}};
    auto mask=combineSelections(rectangle,ellipse,SelectionOperation::Subtract,11,9);
    demand(bool(mask.raster),"irregular difference lost raster mask");
    for(auto a:{rectangle,ellipse,triangle,mask}) for(auto b:{rectangle,ellipse,triangle,mask})
        for(auto op:{SelectionOperation::Replace,SelectionOperation::Add,SelectionOperation::Subtract,SelectionOperation::Intersect}) {
            auto result=combineSelections(a,b,op,11,9);
            for(int y=0;y<9;++y) for(int x=0;x<11;++x) {
                const bool p=a.contains(x,y),q=b.contains(x,y);
                demand(result.contains(x,y)==(op==SelectionOperation::Replace?q:op==SelectionOperation::Add?p||q:op==SelectionOperation::Subtract?p&&!q:p&&q),"boolean selection truth table");
            }
        }
    auto inverse=invertSelection(mask,11,9),twice=invertSelection(inverse,11,9);
    for(int y=0;y<9;++y) for(int x=0;x<11;++x) demand(inverse.contains(x,y)!=mask.contains(x,y) && twice.contains(x,y)==mask.contains(x,y),"selection inversion");
    auto empty=combineSelections(rectangle,rectangle,SelectionOperation::Subtract,11,9);
    demand(!empty.active() && empty.raster && !empty.contains(0,0),"empty mask interpreted as entire image");
    demand(statistics(Histogram(image.buffer,{0,0,11,9},empty).channel(0)).total==0,"empty histogram counted pixels");
    auto emptyCopy=copySelection(image,{0,0,11,9},empty);
    for(int y=0;y<9;++y) for(int x=0;x<11;++x) demand(sample(emptyCopy,x,y,3)==0,"empty copy not transparent");
    auto copied=copySelection(image,mask.region,mask);
    ImageDocument edited(image,L"fixture.png");
    demand(edited.adjust(mask.region,20,-10,120,17,23,mask),"masked correction no-op");
    Histogram preview(image,mask.region,mask);
    preview.updateColor(image,mask.region,toneCurve(depth,20,-10,120),17,23,mask);
    Histogram actual(edited.image(),mask.region,mask);
    for(int c=0;c<4;++c) demand(preview.channel(c)==actual.channel(c),"irregular preview/adjustment histogram");
    for(int y=0;y<9;++y) for(int x=0;x<11;++x) for(int c=0;c<4;++c) {
        if(!mask.contains(x,y) || c==3 || (alpha && sample(image,x,y,3)==0))
            demand(sample(edited.image(),x,y,c)==sample(image,x,y,c),"correction changed unselected pixel, alpha, or hidden RGB");
        if(x>=mask.region.left && x<mask.region.right && y>=mask.region.top && y<mask.region.bottom)
            demand(sample(copied,x-mask.region.left,y-mask.region.top,c)==(c==3 && !mask.contains(x,y)?0:sample(image,x,y,c)),"irregular copy coverage");
    }
    demand(edited.undo() && edited.image().buffer.pixels==original,"irregular correction Undo");
    demand(edited.crop(mask.region,mask) && edited.image().hasAlpha && edited.image().buffer.pixels==copied.buffer.pixels,"irregular crop differs from copy");
    demand(edited.undo() && edited.image().hasAlpha==alpha && edited.image().buffer.pixels==original && edited.redo(),"irregular crop history");
    WicImageIO io;
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"PNG stream");
    io.encodePng(stream.Get(),edited.image());
    check(stream->Seek({},STREAM_SEEK_SET,nullptr),"rewind PNG");
    auto loaded=io.decode(stream.Get());
    demand(loaded.hasAlpha && loaded.buffer.depth==depth && loaded.buffer.pixels==copied.buffer.pixels,"irregular cutout PNG roundtrip");
    PngImage boundary{ImageBuffer(3,1,depth),true,{}};
    const unsigned threshold=(max*10+50)/100;
    pixel(boundary,0,0,{0,0,0,max}); pixel(boundary,1,0,{threshold,0,0,max}); pixel(boundary,2,0,{threshold+1,0,0,max});
    auto exact=similarColorSelection(boundary,0,0,10,false);
    demand(exact.contains(1,0) && !exact.contains(2,0),"tolerance boundary");
    pixel(boundary,0,0,{0,0,0,0}); pixel(boundary,1,0,{max,max,max,0}); pixel(boundary,2,0,{0,0,0,max});
    auto transparent=similarColorSelection(boundary,0,0,0,false);
    demand(transparent.contains(1,0) && !transparent.contains(2,0),"transparent hidden RGB / alpha comparison");
    pixel(boundary,1,0,{max,max,max,threshold}); pixel(boundary,2,0,{0,0,0,threshold+1});
    auto lowAlpha=similarColorSelection(boundary,0,0,10,false);
    demand(lowAlpha.contains(1,0) && !lowAlpha.contains(2,0),"transparent seed vs low-alpha hidden RGB independence");
}
}
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    int result{};
    try {
        for(int depth:{8,16}) for(bool alpha:{false,true}) exercise(depth,alpha);
        PngImage diagonal{ImageBuffer(2,2,8),false,{}};
        pixel(diagonal,0,0,{0,0,0,255}); pixel(diagonal,1,1,{0,0,0,255});
        pixel(diagonal,1,0,{255,255,255,255}); pixel(diagonal,0,1,{255,255,255,255});
        demand(!similarColorSelection(diagonal,0,0,0,true).contains(1,1) && similarColorSelection(diagonal,0,0,0,false).contains(1,1),"diagonal pixels connected");
        for(auto values:{std::array<int,3>{-1,0,0},{0,2,0},{0,0,-1},{0,0,101}}) {
            try { similarColorSelection(diagonal,values[0],values[1],values[2],true); demand(false,"invalid parameters accepted"); }
            catch(const std::invalid_argument&) {}
        }
        try { invertSelection({{0,0,1,1}},INT_MAX,INT_MAX); demand(false,"mask allocation limit ignored"); }
        catch(const std::length_error&) {}
        demand(invertSelection({},2,2).contains(1,1),"inverting no selection should select all");
        std::puts("selection operations: flood/global, 8/16bit alpha, boolean masks, correction and crop history passed");
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); result=1; }
    CoUninitialize(); return result;
}

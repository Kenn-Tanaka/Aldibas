#include "core/Filter.h"
#include "core/Histogram.h"
#include <atomic>
#include <latch>
#include <iostream>
#include <string_view>

using namespace aldibas;
namespace {
void require(bool v,const char* message) {if(!v) throw std::runtime_error(message);}
template<class T> T finish(BackgroundJob<T>& job) {
    const auto end=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while(std::chrono::steady_clock::now()<end) {
        if(auto result=job.poll()) return std::move(*result);
        std::this_thread::yield();
    }
    throw std::runtime_error("job timeout");
}
void scheduler() {
    BackgroundJob<int> job;
    std::latch entered(1),release(1);
    std::atomic_int active{},peak{},middle{};
    job.request([&](std::stop_token) {peak=++active; entered.count_down(); release.wait(); --active; throw std::runtime_error("stale failure"); return 1;});
    entered.wait();
    job.request([&](std::stop_token) {++middle; return 2;});
    job.request([&](std::stop_token) {peak=std::max(int(peak),++active); --active; return 3;});
    release.count_down();
    require(finish(job)==3 && !middle && peak==1,"stale result/exception, latest request or concurrency");
    job.request([](std::stop_token)->int {throw std::bad_alloc{};});
    bool failed=false;
    try {finish(job);} catch(const std::bad_alloc&) {failed=true;}
    require(failed,"current worker failure lost");
    job.request([](std::stop_token) {return 4;});
    require(finish(job)==4,"failure recovery");
    std::latch started(1);
    job.request([&](std::stop_token stop) {started.count_down(); while(!stop.stop_requested()) std::this_thread::yield(); return 5;});
    started.wait(); job.cancel();
    while(job.busy()) {require(!job.poll(),"cancelled job published"); std::this_thread::yield();}
}
void processing(int depth) {
    PngImage image{ImageBuffer(65,41,depth),true,{1,2,3}};
    for(size_t i=0;i<image.buffer.pixels.size();++i) image.buffer.pixels[i]=uint8_t(i*71+13);
    const auto original=image.buffer.pixels;
    const Rect region{2,3,63,39};
    SelectionMask mask{region,true};
    for(auto kind:{FilterKind::Gaussian,FilterKind::Median,FilterKind::Mosaic,FilterKind::Custom}) {
        FilterOptions options; options.kind=kind; options.size=7; options.mask=mask; resetFilterKernel(options);
        auto expected=filterTile(image,options,region);
        BackgroundJob<PngImage> job;
        job.request([&](std::stop_token stop) {return filterTile(image,options,region,stop);});
        auto result=finish(job);
        require(result.buffer.pixels==expected.buffer.pixels && result.icc==image.icc,"worker filter differs");
        ImageDocument document(image,{});
        document.transform(Transform::FlipH); document.undo();
        require(document.canRedo(),"redo setup");
        auto cancelled=std::stop_source{}; cancelled.request_stop();
        bool stopped=false;
        try {filterTile(image,options,region,cancelled.get_token());} catch(const OperationCancelled&) {stopped=true;}
        require(stopped && document.canRedo() && image.buffer.pixels==original,"filter cancellation mutates original");
        document.commitFilter(options,std::move(result.buffer));
        if(document.canUndo()) {document.undo(); require(document.image().buffer.pixels==original,"prepared filter undo");}
    }
    auto curve=toneCurve(depth,13,-17,145);
    auto patch=toneTile(image,region,curve,45,25,mask);
    ImageDocument reference(image,{}),prepared(image,{});
    reference.adjust(region,13,-17,145,45,25,mask);
    prepared.commitAdjustment(region,std::move(patch.buffer));
    require(prepared.image().buffer.pixels==reference.image().buffer.pixels,"worker tone differs from established adjustment");
    require(prepared.undo() && prepared.image().buffer.pixels==original && prepared.redo(),"prepared tone history");
    Histogram baseline(image.buffer,region,mask); baseline.updateColor(image.buffer,region,curve,45,25,mask);
    BackgroundJob<Histogram> job;
    job.request([&](std::stop_token stop) {Histogram h(image.buffer,region,mask,stop); h.updateColor(image.buffer,region,curve,45,25,mask,stop); return h;});
    require(finish(job).adjusted==baseline.adjusted,"worker histogram differs");
    std::stop_source stop; stop.request_stop();
    bool stopped=false;
    try {Histogram h(image.buffer,region,mask,stop.get_token());} catch(const OperationCancelled&) {stopped=true;}
    require(stopped,"histogram cancellation ignored");
    prepared.setHistoryLimit(1);
    const auto saved=prepared.image().buffer.pixels;
    bool refused=false;
    try {prepared.commitAdjustment(region,ImageBuffer(region.width(),region.height(),depth));} catch(const std::length_error&) {refused=true;}
    require(refused && saved==prepared.image().buffer.pixels,"prepared patch budget protection");
}
void commitTiming() {
    using Clock=std::chrono::steady_clock;
    auto elapsed=[](auto start){return std::chrono::duration<double,std::milli>(Clock::now()-start).count();};
    for(int width:{3840,7680}) for(int depth:{8,16}) {
        const int height=width==3840?2160:4320;
        ImageDocument document(PngImage{ImageBuffer(width,height,depth),true,{}},{},512ull<<20);
        ImageBuffer patch(width,height,depth);
        patch.pixels[0]=1;
        auto start=Clock::now(); require(document.commitAdjustment({0,0,width,height},std::move(patch)),"large commit"); const auto commit=elapsed(start);
        start=Clock::now(); require(document.undo() && document.image().buffer.pixels[0]==0,"large undo"); const auto undo=elapsed(start);
        start=Clock::now(); require(document.redo() && document.image().buffer.pixels[0]==1,"large redo"); const auto redo=elapsed(start);
        std::cout<<"width="<<width<<" depth="<<depth<<" commit_ms="<<commit<<" undo_ms="<<undo<<" redo_ms="<<redo<<'\n';
        require(commit<250 && undo<250 && redo<250,"large history exchange exceeded 250 ms");
    }
}
}
int main(int argc,char** argv) {
    try {if(argc==2 && std::string_view(argv[1])=="--commit-benchmark") commitTiming();
        else {scheduler(); processing(8); processing(16);} std::cout<<"Background processing passed\n"; return 0;}
    catch(const std::exception& ex) {std::cerr<<ex.what()<<'\n'; return 1;}
}

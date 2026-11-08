#include "ui/Clipboard.h"
#include "gfx/Canvas.h"
#include "io/ProcessMemory.h"
#include <dxgi1_4.h>
#include <psapi.h>
#include <atomic>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstring>
#include <algorithm>

using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
PROCESS_MEMORY_COUNTERS_EX memory(){
    PROCESS_MEMORY_COUNTERS_EX result{};result.cb=sizeof(result);
    require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&result),sizeof(result))!=FALSE,"process memory");
    return result;
}
struct Sample {
    std::atomic_bool stop{};
    uint64_t peakPrivate{},peakWorking{};
    std::jthread worker;
    Sample(){
        auto initial=memory();peakPrivate=initial.PrivateUsage;peakWorking=initial.WorkingSetSize;
        worker=std::jthread([this]{
            while(!stop){
                const auto current=memory();
                peakPrivate=std::max(peakPrivate,uint64_t(current.PrivateUsage));
                peakWorking=std::max(peakWorking,uint64_t(current.WorkingSetSize));
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        });
    }
    void finish(){
        if(!worker.joinable())return;
        stop=true;worker.join();
        const auto current=memory();
        peakPrivate=std::max(peakPrivate,uint64_t(current.PrivateUsage));
        peakWorking=std::max(peakWorking,uint64_t(current.WorkingSetSize));
    }
    ~Sample(){finish();}
};
void fill(PngImage& image){
    const auto& b=image.buffer;
    for(int y=0;y<b.height;++y)for(int x=0;x<b.width;++x){
        const uint16_t value=uint16_t((x*17+y*13)&65535),alpha=uint16_t((x+y)%3==0?0:65535);
        auto pixel=image.buffer.row(y)+size_t(x)*b.pixelBytes();
        for(int channel=0;channel<4;++channel){
            const uint16_t sample=channel==3?alpha:value;
            if(b.depth==16)memcpy(pixel+channel*2,&sample,2);
            else pixel[channel]=BYTE(sample>>8);
        }
    }
}
uint64_t hash(const PngImage& image){
    uint64_t result=14695981039346656037ull;
    for(auto value:image.buffer.pixels){result^=value;result*=1099511628211ull;}
    return result;
}
void isolate(){
    auto station=CreateWindowStationW(nullptr,0,WINSTA_ALL_ACCESS,nullptr);
    require(station && SetProcessWindowStation(station),"isolated window station");
    auto desktop=CreateDesktopW(L"InputMemory",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    require(desktop && SetThreadDesktop(desktop),"isolated desktop");
}
}
namespace aldibas {
struct TabTestAccess {
    static uint64_t tileBytes(const Canvas& canvas){
        uint64_t bytes{};
        for(const auto& [key,tile]:canvas.tiles_){auto size=tile->GetPixelSize();bytes+=uint64_t(size.width)*size.height*8;}
        return bytes;
    }
    static uint64_t gpuUsage(const Canvas& canvas){
        ComPtr<ID3D11Device> device;
        check(canvas.swap_->GetDevice(IID_PPV_ARGS(&device)),"GPU device");
        ComPtr<IDXGIDevice> dxgi;check(device.As(&dxgi),"DXGI device");
        ComPtr<IDXGIAdapter> adapter;check(dxgi->GetAdapter(&adapter),"GPU adapter");
        ComPtr<IDXGIAdapter3> modern;
        if(FAILED(adapter.As(&modern)))return 0;
        DXGI_QUERY_VIDEO_MEMORY_INFO local{},shared{};
        if(FAILED(modern->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&local)) ||
           FAILED(modern->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL,&shared)))return 0;
        return local.CurrentUsage+shared.CurrentUsage;
    }
};
}
int wmain(int argc,wchar_t** argv){
    MEMORYSTATUSEX status{sizeof(status)};
    if(!GlobalMemoryStatusEx(&status))return 2;
    if(argc==1){
        printf("{\"physical\":%llu,\"available_physical\":%llu,\"available_commit\":%llu}\n",
            status.ullTotalPhys,status.ullAvailPhys,status.ullAvailPageFile);
        return 0;
    }
    if(argc!=5)return 2;
    const bool fallback=std::wstring_view(argv[1])==L"fallback";
    const bool clipboard=fallback || std::wstring_view(argv[1])==L"clipboard";
    try{
        if(clipboard)isolate();
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
        struct ComGuard {~ComGuard(){CoUninitialize();}} com;
        const int width=_wtoi(argv[2]),height=_wtoi(argv[3]),depth=_wtoi(argv[4]);
        const uint64_t pixelBytes=uint64_t(width)*height*(depth/2);
        require(pixelBytes*5+1024ull*1024*1024<status.ullAvailPhys,"insufficient physical memory for benchmark");
        auto source=ImageDocument::create(width,height,depth,true);
        auto image=source.image();fill(image);
        source=ImageDocument(std::move(image),{});
        const auto original=hash(source.image());
        HWND window=CreateWindowW(L"STATIC",L"",WS_POPUP,0,0,1280,720,nullptr,nullptr,nullptr,nullptr);
        require(window!=nullptr,"benchmark window");
        WicImageIO io;
        if(clipboard){
            copyImage(window,io,source.image(),{});
            if(fallback){
                require(OpenClipboard(window)!=FALSE,"fallback clipboard");
                auto v5=OleDuplicateData(GetClipboardData(CF_DIBV5),CF_DIBV5,0);
                auto dib=OleDuplicateData(GetClipboardData(CF_DIB),CF_DIB,0);
                auto invalid=GlobalAlloc(GMEM_MOVEABLE,3);
                require(v5 && dib && invalid,"fallback fixture allocation");
                auto bytes=GlobalLock(invalid);require(bytes!=nullptr,"fallback fixture lock");
                memcpy(bytes,"bad",3);GlobalUnlock(invalid);
                require(EmptyClipboard() && SetClipboardData(RegisterClipboardFormatW(L"PNG"),invalid) &&
                    SetClipboardData(CF_DIBV5,v5) && SetClipboardData(CF_DIB,dib),"fallback fixture");
                CloseClipboard();
            }
        }
        const auto baseline=memory();
        InputMemoryScope admission(checkProcessInputMemory);
        Sample sample;
        const auto start=Clock::now();
        uint64_t historyBytes{},tileBytes{},gpuBytes{};
        double elapsed{};
        ClipboardReadMetrics metrics;
        if(clipboard){
            auto pasted=pasteImage(window,io,&metrics);
            elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            sample.finish();
            require(metrics.acquisitions==(fallback?2u:1u),"unexpected clipboard acquisitions");
            if(fallback){
                ImageBuffer expected(width,height,8);
                auto converted=io.exportTileSrgb(source.image(),{0,0,width,height},false);
                check(converted->CopyPixels(nullptr,UINT(expected.stride()),UINT(expected.pixels.size()),expected.pixels.data()),"fallback reference");
                require(pasted.buffer.depth==8 && pasted.buffer.pixels==expected.pixels,"DIB fallback pixels");
            }else require(pasted.buffer.depth==depth && hash(pasted)==original,"clipboard pixels");
        }else{
            std::vector<ImageDocument> documents;
            documents.push_back(source.duplicate());
            documents.push_back(source.duplicate());
            const Rect region{0,0,std::min(width,256),std::min(height,256)};
            for(auto* document:{&source,&documents[0],&documents[1]}){
                document->adjust(region,10,0);
                document->adjust(region,20,0);
                require(document->undo() && document->canUndo() && document->canRedo(),"benchmark history");
            }
            historyBytes=uint64_t(region.width())*region.height()*(depth/2)*6;
            Canvas canvas;
            View view;view.fit(source.image().buffer,1280,720);
            canvas.draw(window,io,source.image(),view,{});
            tileBytes=TabTestAccess::tileBytes(canvas);
            gpuBytes=TabTestAccess::gpuUsage(canvas);
            elapsed=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            sample.finish();
            require(documents[0].undo() && hash(documents[0].image())==original,"other tab history");
        }
        printf("{\"mode\":\"%s\",\"width\":%d,\"height\":%d,\"depth\":%d,\"pixel_bytes\":%llu,\"history_bytes\":%llu,\"baseline_private\":%llu,\"sampled_peak_private\":%llu,\"sampled_peak_working\":%llu,\"process_peak_private\":%llu,\"tile_bytes\":%llu,\"gpu_usage\":%llu,\"wall_ms\":%.3f,\"clipboard_locked_ms\":%.3f,\"clipboard_max_lock_ms\":%.3f}\n",
            fallback?"fallback":clipboard?"clipboard":"documents",width,height,depth,pixelBytes,historyBytes,uint64_t(baseline.PrivateUsage),
            sample.peakPrivate,sample.peakWorking,uint64_t(memory().PeakPagefileUsage),tileBytes,gpuBytes,elapsed,metrics.lockedMilliseconds,metrics.maximumLockMilliseconds);
        DestroyWindow(window);
        return 0;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());return 1;}
}

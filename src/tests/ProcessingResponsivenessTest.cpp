// Exercise the real modal dialogs without GPU upload, so CPU work and UI dispatch
// are measured separately from the display-driver acceptance tests.
#include "ui/ToneDialog.h"
#include <objbase.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <stdexcept>
#include <vector>
#include "ui/FilterDialog.h"
#include <psapi.h>
#include <cstdio>

using namespace aldibas;
namespace {
using Clock=std::chrono::steady_clock;
HWND active{};
ToneSettings* tone{};
bool published{},cancelMode{},failed{};
int stage{};
double gap{},cancelMs{};
Clock::time_point previous,cancelStart;
double ms(Clock::duration value) {return std::chrono::duration<double,std::milli>(value).count();}
void require(bool v,const char* message) {if(!v) throw std::runtime_error(message);}
BOOL CALLBACK find(HWND window,LPARAM) {
    wchar_t title[80]{}; GetWindowTextW(window,title,80);
    if(wcscmp(title,L"フィルタ")==0 || wcscmp(title,L"色調整")==0) active=window;
    return TRUE;
}
uint64_t hash(const std::vector<uint8_t>& bytes) {
    uint64_t value=1469598103934665603ull;
    for(auto b:bytes) {value^=b; value*=1099511628211ull;}
    return value;
}
void CALLBACK drive(HWND,UINT,UINT_PTR,DWORD) {
    const auto now=Clock::now(); gap=std::max(gap,ms(now-previous)); previous=now;
    active=nullptr; EnumThreadWindows(GetCurrentThreadId(),find,0); if(!active) return;
    try {
        if(cancelMode) {if(tone && stage++==0) return; cancelStart=Clock::now(); SendMessageW(active,WM_CLOSE,0,0); return;}
        if(stage<2) {
            if(tone) {
                SetDlgItemInt(active,115,stage?45:90,TRUE);
                SetDlgItemInt(active,116,25,TRUE);
            } else SetDlgItemInt(active,103,stage?100:37,FALSE);
            SendMessageW(active,WM_TIMER,1,0); ++stage;
            require(!published && (!tone || !tone->histogramReady),"stale result published during new input");
            return;
        }
        if((tone && tone->histogramReady) || (!tone && published)) {
            SendMessageW(active,WM_COMMAND,IDOK,0); return;
        }
    } catch(const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what()); failed=true; EndDialog(active,IDCANCEL);
    }
}
UINT_PTR start(bool cancel=false) {
    stage=0; published=false; failed=false; cancelMode=cancel; gap=0; previous=Clock::now();
    auto timer=SetTimer(nullptr,0,20,drive); require(timer!=0,"timer creation"); return timer;
}
size_t peak() {PROCESS_MEMORY_COUNTERS info{sizeof(info)}; GetProcessMemoryInfo(GetCurrentProcess(),&info,sizeof(info)); return info.PeakWorkingSetSize;}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=3) return 2;
    const int width=_wtoi(argv[1]),depth=_wtoi(argv[2]),height=width==3840?2160:4320;
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    try {
        PngImage image{ImageBuffer(width,height,depth),true,{}};
        for(size_t i=0;i<image.buffer.pixels.size();++i) image.buffer.pixels[i]=uint8_t(i*71+13);
        const auto sourceHash=hash(image.buffer.pixels);
        const Rect region{0,0,width,height};
        FilterOptions options; options.size=7; options.kind=FilterKind::Gaussian;
        const auto before=Clock::now(); uint64_t expected;
        {auto result=filterTile(image,options,region); expected=hash(result.buffer.pixels);}
        const auto syncMs=ms(Clock::now()-before);
        const auto histogramStart=Clock::now();
        Histogram reference(image.buffer,region); auto curve=toneCurve(depth,0,0,100);
        reference.updateColor(image.buffer,region,curve,45,25);
        const auto histogramMs=ms(Clock::now()-histogramStart);
        const auto syncPeak=peak();
        auto timer=start(); const auto begin=Clock::now();
        auto result=editFilter(nullptr,image,512ull<<20,options,[](const PngImage* patch,Rect){published=patch!=nullptr;});
        KillTimer(nullptr,timer);
        const auto asyncMs=ms(Clock::now()-begin),filterGap=gap;
        require(!failed && result && hash(result->buffer.pixels)==expected,"latest filter result differs from synchronous control");
        result.reset();
        timer=start(true);
        result=editFilter(nullptr,image,512ull<<20,options,[](const PngImage*,Rect){});
        cancelMs=ms(Clock::now()-cancelStart); KillTimer(nullptr,timer);
        require(!result && !failed && cancelMs<250,"filter close/cancellation exceeded budget");
        const auto filterCancel=cancelMs;
        ToneSettings settings(image,region,false,512ull<<20); tone=&settings;
        timer=start(); const auto toneBegin=Clock::now();
        const auto accepted=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(123),nullptr,toneDialog,reinterpret_cast<LPARAM>(&settings));
        settings.job.shutdown(); KillTimer(nullptr,timer);
        const auto toneMs=ms(Clock::now()-toneBegin),toneGap=gap;
        require(!failed && accepted==IDOK && settings.patch && settings.histogramReady,"tone dialog did not complete");
        require(settings.histogram->adjusted==reference.adjusted,"latest histogram differs");
        const auto asyncPeak=peak();
        const auto toneHash=hash(settings.patch->buffer.pixels);
        settings.patch.reset();
        // Independent established document operation checks the worker's native pixels.
        {ImageDocument check(image,{}); check.adjust(region,0,0,100,45,25); require(toneHash==hash(check.image().buffer.pixels),"tone preview/final native pixels differ");}
        ToneSettings closing(image,region,false,512ull<<20); tone=&closing;
        timer=start(true);
        const auto closed=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(123),nullptr,toneDialog,reinterpret_cast<LPARAM>(&closing));
        closing.job.shutdown(); KillTimer(nullptr,timer);
        const auto toneCancel=ms(Clock::now()-cancelStart);
        require(closed==IDCANCEL && toneCancel<250,"histogram close/cancellation exceeded budget");
        require(filterGap<250 && toneGap<250,"UI dispatch gap exceeded 250 ms");
        require(hash(image.buffer.pixels)==sourceHash,"source changed");
        std::printf("width=%d depth=%d sync_filter_ms=%.1f sync_histogram_ms=%.1f async_filter_ms=%.1f async_tone_ms=%.1f filter_ui_gap_ms=%.1f tone_ui_gap_ms=%.1f filter_cancel_ms=%.1f tone_cancel_ms=%.1f sync_peak_MiB=%.1f cumulative_async_peak_MiB=%.1f\n",
            width,depth,syncMs,histogramMs,asyncMs,toneMs,filterGap,toneGap,filterCancel,toneCancel,double(syncPeak)/(1<<20),double(asyncPeak)/(1<<20));
        CoUninitialize(); return 0;
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); CoUninitialize(); return 1;}
}

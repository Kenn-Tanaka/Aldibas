#include "ui/GeometryDialog.h"
#include <windows.h>
#include <psapi.h>
#include <objbase.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <algorithm>

using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
bool cancelRun{},cancelSent{},found{}; HWND dialog{}; Clock::time_point start,lastTick,cancelAt;
double maxGap{},cancelAck{}; int ticks{};
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
uint64_t hash(const std::vector<uint8_t>& data){uint64_t h=14695981039346656037ull;for(auto x:data){h^=x;h*=1099511628211ull;}return h;}
PROCESS_MEMORY_COUNTERS_EX memory(){PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"memory query");return m;}
BOOL CALLBACK findDialog(HWND h,LPARAM){wchar_t title[64]{};GetWindowTextW(h,title,64);if(wcscmp(title,L"16bitに変換")==0&&GetDlgItem(h,100)&&GetDlgItem(h,IDCANCEL))dialog=h;return TRUE;}
void CALLBACK tick(HWND,UINT,UINT_PTR,DWORD){
    const auto now=Clock::now();maxGap=std::max(maxGap,ms(now-lastTick));lastTick=now;++ticks;
    if(!dialog)EnumThreadWindows(GetCurrentThreadId(),findDialog,0);
    if(dialog&&IsWindow(dialog)){found=true;if(cancelRun&&!cancelSent){cancelAt=Clock::now();SendMessageW(dialog,WM_CLOSE,0,0);cancelAck=ms(Clock::now()-cancelAt);cancelSent=true;}}
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=4||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        const int width=_wtoi(argv[1]),height=_wtoi(argv[2]);cancelRun=_wtoi(argv[3])!=0;
        PngImage input{ImageBuffer(width,height,8),true,{1,2,3,4}};input.resolution=ImageResolution{300,150};
        for(size_t i=0;i<input.buffer.pixels.size();++i)input.buffer.pixels[i]=uint8_t(i*37+11);
        ImageDocument document(std::move(input),L"source.png",1024ull*1024*1024);
        require(document.adjust({0,0,2,2},10,0)&&document.undo()&&document.canRedo(),"redo setup");
        const auto original=hash(document.image().buffer.pixels);const auto initialRevision=document.revision();const auto baseline=memory().PeakPagefileUsage;
        start=lastTick=Clock::now();const auto timer=SetTimer(nullptr,0,20,tick);require(timer!=0,"timer setup");
        auto result=prepare16BitPromotion(nullptr,document);const auto end=Clock::now();KillTimer(nullptr,timer);
        maxGap=std::max(maxGap,ms(end-lastTick));const auto peak=memory().PeakPagefileUsage;const auto extra=peak>baseline?peak-baseline:0;
        require(document.image().buffer.depth==8&&document.image().hasAlpha&&document.image().icc==std::vector<uint8_t>({1,2,3,4})&&document.image().resolution==ImageResolution{300,150}&&document.path()==L"source.png"&&hash(document.image().buffer.pixels)==original&&document.revision()==initialRevision&&document.canRedo()&&!document.canUndo()&&!document.dirty(),"precommit document changed");
        if(cancelRun){require(found&&cancelSent&&!result,"cancel did not reach active dialog");}
        else {
            require(result.has_value()&&result->depth==16,"promotion result missing");
            const auto& in=document.image().buffer.pixels;for(size_t i=0;i<in.size();++i){uint16_t v{};memcpy(&v,result->pixels.data()+i*2,2);require(v==uint16_t(in[i])*257,"promotion sample mismatch");}
            require(document.commit16BitPromotion(std::move(*result))&&document.image().icc==std::vector<uint8_t>({1,2,3,4})&&document.image().resolution==ImageResolution{300,150}&&document.path()==L"source.png","commit metadata");
            require(document.undo()&&document.image().buffer.depth==8&&hash(document.image().buffer.pixels)==original&&document.redo()&&document.image().buffer.depth==16,"promotion undo/redo");
        }
        printf("METRIC width=%d height=%d cancel=%d dialog=%d ticks=%d wall_ms=%.3f max_gap_ms=%.3f cancel_ack_ms=%.3f cancel_wait_ms=%.3f extra_peak=%llu output_bytes=%llu\n",width,height,cancelRun,found,ticks,ms(end-start),maxGap,cancelAck,cancelSent?ms(end-cancelAt):0.,static_cast<unsigned long long>(extra),static_cast<unsigned long long>(uint64_t(width)*height*8));
        require(maxGap<=250&&cancelAck<=250,"UI response exceeded 250ms");
        CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"depth promotion: %s\n",e.what());CoUninitialize();return 1;}
}

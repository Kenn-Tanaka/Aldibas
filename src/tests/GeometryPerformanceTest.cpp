#include "ui/GeometryDialog.h"
#include <commctrl.h>
#include <psapi.h>
#include <objbase.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <algorithm>
using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
int width{},height{},depth{},ticks{};bool rotation{},cancelRun{},started{},cancelSent{},failed{};HWND dialog{};
Clock::time_point began,lastTick,cancelAt;double maximumGap{},cancelAck{};uint64_t baselinePeak{},cpuStart{};
void require(bool v,const char* text){if(!v)throw std::runtime_error(text);}
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
PROCESS_MEMORY_COUNTERS_EX memory(){PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"memory query");return m;}
uint64_t cpu(){FILETIME a{},b{},k{},u{};require(GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u)!=FALSE,"CPU query");auto n=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};return n(k)+n(u);}
uint64_t hash(const std::vector<uint8_t>& values){uint64_t h=14695981039346656037ull;for(auto v:values){h^=v;h*=1099511628211ull;}return h;}
BOOL CALLBACK find(HWND h,LPARAM){if(GetDlgItem(h,111)&&GetDlgItem(h,110)&&GetDlgItem(h,104))dialog=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){try{
    require(++ticks<7000,"geometry performance timeout");EnumThreadWindows(GetCurrentThreadId(),find,0);if(!dialog)return;
    if(!started){
        if(rotation){SetDlgItemTextW(dialog,101,L"13.5");SendDlgItemMessageW(dialog,104,CB_SETCURSEL,cancelRun?2:1,0);}
        else{SendMessageW(GetDlgItem(dialog,103),BM_CLICK,0,0);SetDlgItemInt(dialog,101,width/2,FALSE);SetDlgItemInt(dialog,102,height/2,FALSE);SendDlgItemMessageW(dialog,104,CB_SETCURSEL,4,0);}
        SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(104,CBN_SELCHANGE),0);require(IsWindowEnabled(GetDlgItem(dialog,IDOK))!=FALSE,"benchmark parameters rejected");
        baselinePeak=memory().PeakPagefileUsage;cpuStart=cpu();began=lastTick=Clock::now();started=true;SendMessageW(dialog,WM_COMMAND,IDOK,0);return;
    }
    auto now=Clock::now();maximumGap=std::max(maximumGap,ms(now-lastTick));lastTick=now;
    if(cancelRun&&!cancelSent){cancelAt=Clock::now();SendMessageW(dialog,WM_CLOSE,0,0);cancelAck=ms(Clock::now()-cancelAt);cancelSent=true;}
}catch(const std::exception& e){fprintf(stderr,"geometry performance: %s\n",e.what());failed=true;KillTimer(nullptr,timer);PostQuitMessage(1);}}
}
int wmain(int argc,wchar_t** argv){if(argc!=6||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    width=_wtoi(argv[1]);height=_wtoi(argv[2]);depth=_wtoi(argv[3]);rotation=_wtoi(argv[4])!=0;cancelRun=_wtoi(argv[5])!=0;SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_UPDOWN_CLASS|ICC_STANDARD_CLASSES};InitCommonControlsEx(&controls);
    PngImage source{ImageBuffer(width,height,depth),true,{}};for(size_t i=0;i<source.buffer.pixels.size();++i)source.buffer.pixels[i]=uint8_t(i*37+11);source.resolution=ImageResolution{300,150};ImageDocument document(std::move(source),{},1024ull*1024*1024);const auto original=hash(document.image().buffer.pixels);const auto size=rotation?rotationSize(width,height,13.5):GeometrySize{width/2,height/2};const uint64_t outputBytes=uint64_t(size.width)*size.height*(depth/2);
    const auto timer=SetTimer(nullptr,0,20,drive);require(timer!=0,"UI timer");auto result=editGeometry(nullptr,document,rotation);const auto end=Clock::now();KillTimer(nullptr,timer);require(!failed&&started,"geometry benchmark did not run");maximumGap=std::max(maximumGap,ms(end-lastTick));const auto m=memory();const auto extra=m.PeakPagefileUsage>baselinePeak?m.PeakPagefileUsage-baselinePeak:0;const auto cpuMs=double(cpu()-cpuStart)/10000;double commit{};
    if(cancelRun){require(cancelSent&&!result&&!document.canUndo()&&!document.canRedo()&&hash(document.image().buffer.pixels)==original,"cancellation changed document/history");}
    else{require(result.has_value(),"geometry benchmark cancelled");auto before=Clock::now();require(document.commitGeometry(std::move(*result)),"geometry commit");commit=ms(Clock::now()-before);require(document.canUndo()&&document.undo()&&hash(document.image().buffer.pixels)==original&&!document.canUndo(),"geometry commit undo failed");}
    printf("METRIC {\"width\":%d,\"height\":%d,\"depth\":%d,\"rotation\":%s,\"cancel\":%s,\"method\":%d,\"wall_ms\":%.3f,\"cpu_ms\":%.3f,\"ui_max_ms\":%.3f,\"cancel_ack_ms\":%.3f,\"cancel_wait_ms\":%.3f,\"commit_ms\":%.3f,\"peak_private\":%llu,\"extra_peak\":%llu,\"output_bytes\":%llu}\n",width,height,depth,rotation?"true":"false",cancelRun?"true":"false",rotation?(cancelRun?3:2):4,ms(end-began),cpuMs,maximumGap,cancelAck,cancelSent?ms(end-cancelAt):0,commit,uint64_t(m.PeakPagefileUsage),uint64_t(extra),outputBytes);fflush(stdout);
    require(maximumGap<=250&&cancelAck<=250,"geometry UI response exceeded 250ms");require(commit<=250,"geometry commit exceeded 250ms");require(extra<=outputBytes+80ull*1024*1024,"geometry additional memory exceeded output + 80MiB");CoUninitialize();return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}

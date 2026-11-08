#include "ui/IndexedSaveDialogInternal.h"
#include <commctrl.h>
#include <objbase.h>
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include <fstream>

using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
bool cancelRun{},sent{},failed{};int ticks{};double maxGap{},ack{};Clock::time_point lastTick,cancelAt;
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
void require(bool v,const char* m){if(!v)throw std::runtime_error(m);}
PROCESS_MEMORY_COUNTERS_EX memory(){PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"memory query");return m;}
uint64_t hash(const std::vector<BYTE>& p){uint64_t h=14695981039346656037ull;for(auto b:p){h^=b;h*=1099511628211ull;}return h;}
BOOL CALLBACK findDialog(HWND h,LPARAM p){wchar_t c[32]{};GetClassNameW(h,c,32);if(!wcscmp(c,L"#32770")&&GetDlgItem(h,109)&&GetDlgItem(h,110)&&IsWindowVisible(h)){*reinterpret_cast<HWND*>(p)=h;return FALSE;}return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){HWND dialog{};EnumThreadWindows(GetCurrentThreadId(),findDialog,reinterpret_cast<LPARAM>(&dialog));
    try{require(++ticks<30000,"preview performance timeout");const auto now=Clock::now();maxGap=std::max(maxGap,ms(now-lastTick));lastTick=now;if(!dialog)return;
        auto* s=reinterpret_cast<IndexedDialogState*>(GetWindowLongPtrW(dialog,DWLP_USER));require(s,"dialog state missing");
        if(cancelRun&&!sent&&s->job.valid()&&s->job.wait_for(std::chrono::seconds(0))!=std::future_status::ready){cancelAt=Clock::now();sent=true;SendMessageW(dialog,WM_CLOSE,0,0);ack=ms(Clock::now()-cancelAt);return;}
        if(!cancelRun&&IsWindowEnabled(GetDlgItem(dialog,IDOK))){require(s->decoded&&s->ready==s->generation,"preview not current");KillTimer(nullptr,timer);SendMessageW(dialog,WM_COMMAND,IDOK,0);}
    }catch(const std::exception& e){std::fprintf(stderr,"indexed preview performance: %s\n",e.what());failed=true;KillTimer(nullptr,timer);if(dialog)PostMessageW(dialog,WM_CLOSE,0,0);}
}
}
int wmain(int argc,wchar_t** argv){if((argc<6||argc>9)||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{int width=_wtoi(argv[1]),height=_wtoi(argv[2]),depth=_wtoi(argv[3]);bool gif=_wtoi(argv[4])!=0;cancelRun=_wtoi(argv[5])!=0;const int method=argc>=7?_wtoi(argv[6]):2;require(method>=0&&method<=2,"invalid dither method");
        INITCOMMONCONTROLSEX init{sizeof(init),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&init);
        WicImageIO io;PngImage image=argc==9?io.load(std::filesystem::path(argv[8])):PngImage{ImageBuffer(width,height,depth),true,{}};
        if(argc==9)require(image.buffer.width==width&&image.buffer.height==height&&image.buffer.depth==depth,"input dimensions or depth mismatch");
        else for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*37+11);
        if(argc==8){std::ifstream profile(std::filesystem::path(argv[7]),std::ios::binary);require(bool(profile),"ICC fixture missing");image.icc.assign(std::istreambuf_iterator<char>(profile),{});require(image.icc.size()>128,"ICC fixture invalid");}
        const auto originalIcc=image.icc;
        const auto before=hash(image.buffer.pixels);IndexedOptions o;o.png8=true;o.monochrome=true;o.dither=method;const auto original=o;
        const auto baseline=memory().PrivateUsage;const auto began=Clock::now();lastTick=began;const auto timer=SetTimer(nullptr,0,20,drive);require(timer!=0,"timer");
        const int result=showIndexedSaveDialog(nullptr,o,gif,&image,&io);const auto ended=Clock::now();KillTimer(nullptr,timer);
        const auto peak=memory().PeakPagefileUsage;const auto extra=peak>baseline?peak-baseline:0;
        require(!failed&&hash(image.buffer.pixels)==before&&image.icc==originalIcc,"preview changed source or ICC");
        if(cancelRun)require(sent&&result==IDCANCEL&&o.monochrome==original.monochrome&&o.dither==original.dither&&o.threshold==original.threshold,"cancel failed or job finished before request");
        else require(result==IDOK&&o.monochrome&&o.dither==method,"preview did not complete");
        std::printf("METRIC {\"width\":%d,\"height\":%d,\"depth\":%d,\"format\":\"%s\",\"method\":%d,\"icc\":%s,\"cancel\":%s,\"wall_ms\":%.3f,\"ui_max_ms\":%.3f,\"cancel_ack_ms\":%.3f,\"cancel_wait_ms\":%.3f,\"extra_peak_bytes\":%llu}\n",width,height,depth,gif?"gif":"png",method,!image.icc.empty()?"true":"false",cancelRun?"true":"false",ms(ended-began),maxGap,ack,sent?ms(ended-cancelAt):0,static_cast<unsigned long long>(extra));
    }catch(const std::exception& e){std::fprintf(stderr,"indexed preview performance: %s\n",e.what());CoUninitialize();return 1;}CoUninitialize();return 0;
}

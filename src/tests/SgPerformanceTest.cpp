#include "ui/FilterDialog.h"
#include <commctrl.h>
#include <objbase.h>
#include <psapi.h>
#include <chrono>
#include <cstdio>

using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
bool cancelling{},started{},sent{},failed{};HWND dialog{};int ticks{};Clock::time_point lastTick,cancelAt;double maxGap{},ack{};
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
PROCESS_MEMORY_COUNTERS_EX memory(){PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"memory query");return m;}
uint64_t cpu(){FILETIME a{},b{},k{},u{};GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u);return ((uint64_t(k.dwHighDateTime)<<32)|k.dwLowDateTime)+((uint64_t(u.dwHighDateTime)<<32)|u.dwLowDateTime);}
uint64_t hash(const std::vector<uint8_t>& bytes){uint64_t h=14695981039346656037ull;for(auto b:bytes){h^=b;h*=1099511628211ull;}return h;}
BOOL CALLBACK find(HWND h,LPARAM){if(GetDlgItem(h,123)&&GetDlgItem(h,1000))dialog=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){try{
    require(++ticks<30000,"SG performance timeout");const auto now=Clock::now();maxGap=std::max(maxGap,ms(now-lastTick));lastTick=now;
    dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!dialog||!IsWindowVisible(dialog))return;
    if(!started){started=true;if(!cancelling)SendMessageW(dialog,WM_COMMAND,IDOK,0);return;}
    if(cancelling&&!sent){cancelAt=Clock::now();SendMessageW(dialog,WM_CLOSE,0,0);ack=ms(Clock::now()-cancelAt);sent=true;}
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());failed=true;KillTimer(nullptr,timer);if(dialog)SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);}}
}
int wmain(int argc,wchar_t** argv){if((argc!=6&&argc!=7)||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    const int width=_wtoi(argv[1]),height=_wtoi(argv[2]),depth=_wtoi(argv[3]),degree=_wtoi(argv[4]);cancelling=_wtoi(argv[5])!=0;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
    PngImage image{ImageBuffer(width,height,depth),true,{}};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=uint8_t(i*37+11);
    ImageDocument document(std::move(image),{},1024ull*1024*1024);const auto before=hash(document.image().buffer.pixels);FilterOptions options;setSgSmoothing(options,SgDegree(degree));
    if(argc==7)setSgDetail(options,SgOperation(_wtoi(argv[6])),SgDegree(degree));
    const auto baseline=memory().PrivateUsage;const auto cpuStart=cpu();const auto began=Clock::now();lastTick=began;const auto timer=SetTimer(nullptr,0,20,drive);require(timer!=0,"timer");
    auto result=editFilter(nullptr,document.image(),document.historyLimit(),options,[](const PngImage*,Rect){});const auto ended=Clock::now();KillTimer(nullptr,timer);const auto peak=memory().PeakPagefileUsage;const auto extra=peak>baseline?peak-baseline:0;
    if(!started||failed||maxGap>=250){
        fprintf(stderr,"SG response diagnostic: started=%d callback_failed=%d ticks=%d max_gap_ms=%.3f wall_ms=%.3f cancel=%d sent=%d result=%d\n",
            int(started),int(failed),ticks,maxGap,ms(ended-began),int(cancelling),int(sent),int(result.has_value()));
    }
    require(started,"SG dialog did not start");
    require(!failed,"SG timer callback failed");
    require(maxGap<250,"SG UI response exceeds 250ms");const auto bytes=uint64_t(width)*height*(depth/2);
    require(extra<=bytes+64ull*1024*1024,"SG scratch exceeds output plus 64MiB");
    if(cancelling)require(sent&&!result&&!document.canUndo()&&hash(document.image().buffer.pixels)==before&&ack<250,"SG cancel protection");
    else{require(result.has_value(),"SG result missing");require(document.commitFilter(options,std::move(result->buffer))&&document.undo()&&hash(document.image().buffer.pixels)==before&&!document.canUndo(),"SG commit/Undo");}
    printf("METRIC {\"width\":%d,\"height\":%d,\"depth\":%d,\"degree\":%d,\"operation\":%d,\"cancel\":%s,\"wall_ms\":%.3f,\"cpu_ms\":%.3f,\"ui_max_ms\":%.3f,\"cancel_ack_ms\":%.3f,\"cancel_wait_ms\":%.3f,\"extra_peak\":%llu,\"output_bytes\":%llu}\n",width,height,depth,degree,argc==7?int(options.sgOperation):-1,cancelling?"true":"false",ms(ended-began),double(cpu()-cpuStart)/10000,maxGap,ack,sent?ms(ended-cancelAt):0,extra,bytes);
}catch(const std::exception& e){fprintf(stderr,"SG performance: %s\n",e.what());CoUninitialize();return 1;}CoUninitialize();}

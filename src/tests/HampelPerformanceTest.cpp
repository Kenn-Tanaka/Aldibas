#include "ui/FilterDialog.h"
#include <commctrl.h>
#include <objbase.h>
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include <cstring>
using namespace aldibas;
using Clock=std::chrono::steady_clock;
namespace {
bool cancelling{},started{},sent{},failed{};HWND dialog{};int ticks{};Clock::time_point lastTick,cancelAt;double maxGap{},ack{};
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
PROCESS_MEMORY_COUNTERS_EX memory(){PROCESS_MEMORY_COUNTERS_EX m{};m.cb=sizeof(m);require(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m))!=FALSE,"memory query");return m;}
uint64_t hash(const std::vector<uint8_t>& b){uint64_t h=14695981039346656037ull;for(auto value:b){h^=value;h*=1099511628211ull;}return h;}
uint64_t cpu(){FILETIME a{},b{},k{},u{};GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u);return ((uint64_t(k.dwHighDateTime)<<32)|k.dwLowDateTime)+((uint64_t(u.dwHighDateTime)<<32)|u.dwLowDateTime);}
BOOL CALLBACK find(HWND h,LPARAM){if(GetDlgItem(h,137)&&GetDlgItem(h,1000))dialog=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){try{
    require(++ticks<30000,"Hampel performance timeout");const auto now=Clock::now();maxGap=std::max(maxGap,ms(now-lastTick));lastTick=now;dialog=nullptr;EnumThreadWindows(GetCurrentThreadId(),find,0);if(!dialog||!IsWindowVisible(dialog))return;
    if(!started){started=true;if(!cancelling)SendMessageW(dialog,WM_COMMAND,IDOK,0);return;}
    if(cancelling&&!sent){cancelAt=Clock::now();SendMessageW(dialog,WM_CLOSE,0,0);ack=ms(Clock::now()-cancelAt);sent=true;}
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());failed=true;KillTimer(nullptr,timer);if(dialog)SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);}}
}
int wmain(int argc,wchar_t** argv){if(argc!=7||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    const int width=_wtoi(argv[1]),height=_wtoi(argv[2]),depth=_wtoi(argv[3]),side=_wtoi(argv[4]),color=_wtoi(argv[5]);cancelling=_wtoi(argv[6])!=0;INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES};InitCommonControlsEx(&controls);
    PngImage image{ImageBuffer(width,height,depth),true,{}};const unsigned scale=depth==8?1:257;
    for(int y=0;y<height;++y)for(int x=0;x<width;++x)for(int c=0;c<4;++c){const bool impulse=x%97==0&&y%61==0;unsigned value=c==3?((x+11*y)%131?255:0):impulse?((x+y)%2?255:0):30+40*c+unsigned(x%17)+unsigned(y%11)*3;value*=scale;memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*depth/8,&value,depth/8);}
    ImageDocument document(std::move(image),{},1024ull*1024*1024);const auto original=hash(document.image().buffer.pixels);FilterOptions o;o.kind=FilterKind::Hampel;o.size=side;o.hampel.color=HampelColor(color);
    const auto baseline=memory().PrivateUsage,startCpu=cpu();const auto began=Clock::now();lastTick=began;auto timer=SetTimer(nullptr,0,20,drive);require(timer!=0,"timer");auto result=editFilter(nullptr,document.image(),document.historyLimit(),o,[](const PngImage*,Rect){});const auto ended=Clock::now();KillTimer(nullptr,timer);const auto peak=memory().PeakPagefileUsage,extra=peak>baseline?peak-baseline:0;const auto bytes=uint64_t(width)*height*(depth/2);double commitMs=0;
    require(!failed&&started&&maxGap<250&&extra<=bytes+64ull*1024*1024,"Hampel responsiveness/memory gate");
    if(cancelling)require(sent&&!result&&!document.canUndo()&&hash(document.image().buffer.pixels)==original&&ack<250&&ms(ended-cancelAt)<250,"Hampel cancellation protection");
    else{require(result.has_value(),"missing result");const auto commitAt=Clock::now();require(document.commitFilter(o,std::move(result->buffer)),"expected impulse replacement");commitMs=ms(Clock::now()-commitAt);require(commitMs<250&&document.undo()&&!document.canUndo()&&hash(document.image().buffer.pixels)==original,"Hampel commit/Undo");}
    printf("METRIC {\"width\":%d,\"height\":%d,\"depth\":%d,\"side\":%d,\"color\":%d,\"cancel\":%s,\"wall_ms\":%.3f,\"cpu_ms\":%.3f,\"ui_max_ms\":%.3f,\"cancel_ack_ms\":%.3f,\"cancel_wait_ms\":%.3f,\"commit_ms\":%.3f,\"extra_peak\":%llu,\"output_bytes\":%llu}\n",width,height,depth,side,color,cancelling?"true":"false",ms(ended-began),double(cpu()-startCpu)/10000,maxGap,ack,sent?ms(ended-cancelAt):0,commitMs,uint64_t(extra),bytes);
}catch(const std::exception& e){fprintf(stderr,"Hampel performance: %s\n",e.what());CoUninitialize();return 1;}CoUninitialize();}

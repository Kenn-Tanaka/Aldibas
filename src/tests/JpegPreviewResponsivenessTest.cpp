// R12 baseline: production JPEG dialog cancellation before cooperative stopping.
#include "ui/JpegDialogInternal.h"
#include <commctrl.h>
#include <algorithm>
#include <format>
#include <chrono>
#include <cstdio>
using namespace aldibas;
namespace {
using Clock=std::chrono::steady_clock;
JpegDialogState* state{};HWND dialog{};Clock::time_point lastTick,cancelAt;double maxGap{};int ticks{};bool requested{},failed{},supersede{};
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
INT_PTR CALLBACK wrapper(HWND h,UINT m,WPARAM w,LPARAM l){if(m==WM_INITDIALOG)dialog=h;return jpegDialog(h,m,w,l);}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    auto now=Clock::now();maxGap=std::max(maxGap,ms(now-lastTick));lastTick=now;
    if(++ticks>1000){failed=true;KillTimer(nullptr,timer);if(dialog)EndDialog(dialog,IDCANCEL);return;}
    if(supersede && requested && state->decoded && state->ready==state->generation && IsWindowEnabled(GetDlgItem(dialog,IDOK))){
        if(state->options.quality!=43){failed=true;EndDialog(dialog,IDCANCEL);KillTimer(nullptr,timer);return;}
        cancelAt=Clock::now();SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);KillTimer(nullptr,timer);return;
    }
    if(!dialog || !state->job.valid() || state->job.wait_for(std::chrono::seconds(0))==std::future_status::ready)return;
    if(supersede){if(!requested){requested=true;SetDlgItemInt(dialog,101,43,FALSE);if(IsWindowEnabled(GetDlgItem(dialog,IDOK)))failed=true;}return;}
    requested=true;cancelAt=Clock::now();SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);KillTimer(nullptr,timer);
}
uint64_t hash(const std::vector<BYTE>& data){uint64_t h=1469598103934665603ull;for(auto b:data){h^=b;h*=1099511628211ull;}return h;}
}
int wmain(int argc,wchar_t** argv){
    if((argc!=2 && argc!=3) || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        supersede=argc==3;
        int w=_wtoi(argv[1]),h=w==3840?2160:w==7680?4320:0;if(!h)throw std::runtime_error("invalid image size");
        auto folder=std::filesystem::temp_directory_path()/(L"aldibas-jpeg-responsiveness-"+std::to_wstring(GetCurrentProcessId()));
        if(!std::filesystem::create_directory(folder))throw std::runtime_error("fixture exists");
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};
        PngImage image{ImageBuffer(w,h,8),false,{}};
        for(int y=0;y<h;++y){auto* p=image.buffer.row(y);for(int x=0;x<w;++x,p+=4){p[0]=BYTE(x+y);p[1]=BYTE(x*3+y);p[2]=BYTE(x+y*3);p[3]=255;}}
        const auto original=hash(image.buffer.pixels);WicImageIO io;Clock::time_point dialogEnd,releaseAt;
        {
            JpegDialogState current{image,io,{}};current.temporary=folder/L"preview.jpg";state=&current;
            lastTick=Clock::now();auto timer=SetTimer(nullptr,0,20,drive);if(!timer)throw std::runtime_error("timer");
            auto result=DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(206),nullptr,wrapper,reinterpret_cast<LPARAM>(&current));
            dialogEnd=Clock::now();KillTimer(nullptr,timer);
            if(failed || !requested || result!=IDCANCEL)throw std::runtime_error("cancel did not occur during active job");
        }
        releaseAt=Clock::now();
        if(hash(image.buffer.pixels)!=original)throw std::runtime_error("source changed");
        if(std::filesystem::directory_iterator(folder)!=std::filesystem::directory_iterator{})throw std::runtime_error("temporary file leaked");
        std::printf("width=%d height=%d depth=8 ui_gap_ms=%.3f cancel_to_dialog_return_ms=%.3f post_dialog_worker_wait_ms=%.3f cancel_to_release_ms=%.3f\n",w,h,maxGap,ms(dialogEnd-cancelAt),ms(releaseAt-dialogEnd),ms(releaseAt-cancelAt));
        CoUninitialize();return 0;
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

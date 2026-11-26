// Measure production Ctrl+S dispatch and UI timer gaps for large WebP documents.
#include "ui/MainFrame.h"
#include <commctrl.h>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <cstring>
using namespace aldibas;
namespace aldibas {
struct TabTestAccess {
    static void seed(MainFrame& app,ImageDocument image){app.addDocument(std::move(image),true);}
    static const ImageDocument& doc(MainFrame& app){return *app.document_;}
};
}
namespace {
using Clock=std::chrono::steady_clock;
MainFrame* app{};HWND frame{};std::optional<ImageDocument> document;std::filesystem::path target;
Clock::time_point lastTick,saveStart,cancelStart;double gap{},saveMs{},cancelMs{};int phase{},ticks{},cancelDelay{},expectedDepth{};bool passed{},failed{},cancelMode{},cancelSent{},lockChecked{};
double ms(Clock::duration d){return std::chrono::duration<double,std::milli>(d).count();}
uint64_t hash(const std::vector<uint8_t>& data){uint64_t h=1469598103934665603ull;for(auto b:data){h^=b;h*=1099511628211ull;}return h;}
uint64_t original{};std::vector<BYTE> originalIcc;
BOOL CALLBACK findFrame(HWND h,LPARAM){wchar_t cls[64]{};GetClassNameW(h,cls,64);if(wcscmp(cls,L"Aldibas.Frame")==0)frame=h;return TRUE;}
BOOL CALLBACK findProgress(HWND h,LPARAM result){wchar_t title[80]{};GetWindowTextW(h,title,80);if(wcscmp(title,L"WebPを保存")==0)*reinterpret_cast<HWND*>(result)=h;return TRUE;}
LRESULT CALLBACK subclass(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR){
    if(msg==WM_COMMAND && LOWORD(w)==105){saveStart=Clock::now();auto result=DefSubclassProc(h,msg,w,l);saveMs=ms(Clock::now()-saveStart);if(cancelSent)cancelMs=ms(Clock::now()-cancelStart);phase=2;return result;}
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(h,subclass,1);
    return DefSubclassProc(h,msg,w,l);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    auto now=Clock::now();if(phase)gap=std::max(gap,ms(now-lastTick));lastTick=now;
    try{
        if(++ticks>1000)throw std::runtime_error("test timeout");
        if(!frame){EnumThreadWindows(GetCurrentThreadId(),findFrame,0);if(!frame)return;}
        if(phase==0){
            TabTestAccess::seed(*app,std::move(*document));document.reset();
            if(!SetWindowSubclass(frame,subclass,1,0))throw std::runtime_error("subclass");
            gap=0;lastTick=Clock::now();phase=1;PostMessageW(frame,WM_COMMAND,105,0);
        }else if(phase==1){
            if(expectedDepth==16 && !lockChecked) {
                const auto warning=GetLastActivePopup(frame);
                wchar_t title[80]{};
                GetWindowTextW(warning,title,80);
                if(warning!=frame && wcscmp(title,L"保存時の出力精度")==0 && GetDlgItem(warning,IDYES)) {
                    SendMessageW(warning,WM_COMMAND,IDYES,0);
                    saveStart=lastTick=Clock::now();
                    gap=0;
                    return;
                }
            }
            HWND progress{};EnumThreadWindows(GetCurrentThreadId(),findProgress,reinterpret_cast<LPARAM>(&progress));
            if(progress && !lockChecked){if(IsWindowEnabled(frame))throw std::runtime_error("source window enabled while saving");SendMessageW(frame,WM_COMMAND,130,0);lockChecked=true;}
            if(progress && cancelMode && !cancelSent && ms(now-saveStart)>=cancelDelay){cancelSent=true;cancelStart=Clock::now();SendMessageW(progress,WM_COMMAND,IDCANCEL,0);}
        }else if(phase==2){
            const auto& d=TabTestAccess::doc(*app);
            if(!lockChecked)throw std::runtime_error("save dialog not observed");
            if(d.path()!=target || hash(d.image().buffer.pixels)!=original || d.image().buffer.depth!=expectedDepth || d.image().icc!=originalIcc || d.image().resolution!=ImageResolution{300,150} || d.image().hasAlpha || !std::filesystem::exists(target))throw std::runtime_error("save damaged document or output");
            if(cancelMode){std::ifstream in(target,std::ios::binary);std::string bytes{std::istreambuf_iterator<char>(in),{}};if(!cancelSent || bytes!="original target" || !d.dirty() || !d.canUndo() || !d.canRedo())throw std::runtime_error("cancel damaged document or target");}
            else if(d.dirty())throw std::runtime_error("save did not mark document saved");
            for(const auto& e:std::filesystem::directory_iterator(target.parent_path()))if(e.path().extension()==L".tmp")throw std::runtime_error("temporary leaked");
            passed=true;KillTimer(nullptr,timer);DestroyWindow(frame);
        }
    }catch(const std::exception& e){fprintf(stderr,"phase %d: %s\n",phase,e.what());failed=true;KillTimer(nullptr,timer);if(frame)DestroyWindow(frame);}
}
}
int wmain(int argc,wchar_t** argv){
    if((argc!=2 && argc!=3) || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        cancelMode=argc==3;cancelDelay=(cancelMode && wcscmp(argv[2],L"late")==0)?300:0;
        int w=_wtoi(argv[1]),h=w==3840?2160:w==7680?4320:0;if(!h)throw std::runtime_error("invalid size");
        auto folder=std::filesystem::temp_directory_path()/(L"aldibas-webp-responsiveness-"+std::to_wstring(GetCurrentProcessId()));
        if(!std::filesystem::create_directory(folder))throw std::runtime_error("fixture exists");
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}}cleanup{folder};
        const int depth=cancelMode && wcscmp(argv[2],L"cancel16")==0?16:8;expectedDepth=depth;
        target=folder/L"save.webp";PngImage image{ImageBuffer(w,h,depth),false,{}};
        for(int y=0;y<h;++y){auto* p=image.buffer.row(y);for(int x=0;x<w;++x,p+=4*(depth/8)){if(depth==8){p[0]=BYTE(x+y);p[1]=BYTE(x*3+y);p[2]=BYTE(x+y*3);p[3]=255;}else{uint16_t v[4]{uint16_t(x+y),uint16_t(x*3+y),uint16_t(x+y*3),65535};std::memcpy(p,v,sizeof(v));}}}
        std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);image.icc.assign(std::istreambuf_iterator<char>(profile),{});if(image.icc.size()<128)throw std::runtime_error("ICC fixture");image.resolution=ImageResolution{300,150};originalIcc=image.icc;
        document.emplace(std::move(image),target);document->webpOptions={75,4,false};
        if(cancelMode){std::ofstream out(target,std::ios::binary);out<<"original target";if(!out)throw std::runtime_error("target fixture");document->adjust({0,0,1,1},10,0);document->adjust({0,0,1,1},20,0);if(!document->undo())throw std::runtime_error("history fixture");}
        original=hash(document->image().buffer.pixels);
        MainFrame main;app=&main;if(!SetTimer(nullptr,0,20,drive))throw std::runtime_error("timer");
        main.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
        if(!passed || failed)throw std::runtime_error("save failed");
        std::printf("width=%d height=%d depth=%d lossless=0 quality=75 method=4 cancelled=%d save_command_ms=%.3f ui_timer_gap_ms=%.3f cancel_to_release_ms=%.3f\n",w,h,depth,cancelMode?1:0,saveMs,gap,cancelMs);
        CoUninitialize();return 0;
    }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

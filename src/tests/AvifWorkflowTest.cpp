#include "ui/MainFrame.h"
#include "ui/ImageInfoDialog.h"
#include <shellapi.h>
#include <shlobj.h>
#include <cstdio>
#include <cstring>

namespace aldibas {struct AvifWorkflowTestAccess {
    static ImageDocument& doc(MainFrame& a){return *a.document_;}
    static void open(MainFrame& a,const std::filesystem::path& p){a.open(p);}
    static size_t count(MainFrame& a){return a.tabStore_.size();}
    static void tab(MainFrame& a,size_t n){a.switchTab(n);}
};}
using namespace aldibas;
namespace {
MainFrame* app{};HWND window{};int step{},ticks{};bool passed{};std::filesystem::path data;std::optional<PngImage> initial;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
BOOL CALLBACK find(HWND h,LPARAM){wchar_t name[64]{};GetClassNameW(h,name,64);if(wcscmp(name,L"Aldibas.Frame")==0)window=h;return TRUE;}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD){
    EnumThreadWindows(GetCurrentThreadId(),find,0);if(!window)return;
    try{require(++ticks<200,"AVIF workflow timeout");switch(step++){
    case 0:{
        auto& d=AvifWorkflowTestAccess::doc(*app);require(AvifWorkflowTestAccess::count(*app)==1 && d.image().buffer.depth==16 && d.image().hasAlpha && d.image().buffer.pixels==initial->buffer.pixels,"initial AVIF native/tab state");
        d.transform(Transform::FlipH);d.undo();bool rejected=false;
        try{AvifWorkflowTestAccess::open(*app,data/L"colors_hdr_srgb.avif");}catch(const std::exception&){rejected=true;}
        require(rejected && AvifWorkflowTestAccess::count(*app)==1 && d.canRedo() && d.image().buffer.pixels==initial->buffer.pixels,"failed AVIF changed active document/history");
        const auto name=(data/L"paris_icc_exif_xmp.avif").wstring();auto memory=GlobalAlloc(GHND,sizeof(DROPFILES)+(name.size()+2)*sizeof(wchar_t));require(memory!=nullptr,"drop allocation");
        auto drop=static_cast<DROPFILES*>(GlobalLock(memory));drop->pFiles=sizeof(DROPFILES);drop->fWide=TRUE;memcpy(reinterpret_cast<BYTE*>(drop)+sizeof(DROPFILES),name.c_str(),(name.size()+1)*sizeof(wchar_t));GlobalUnlock(memory);
        SendMessageW(window,WM_DROPFILES,reinterpret_cast<WPARAM>(memory),0);break;
    }
    case 1:{
        require(AvifWorkflowTestAccess::count(*app)==2 && AvifWorkflowTestAccess::doc(*app).image().icc.size()==596,"AVIF drop/ICC/tab");
        AvifWorkflowTestAccess::tab(*app,0);auto& d=AvifWorkflowTestAccess::doc(*app);require(d.canRedo() && d.image().buffer.pixels==initial->buffer.pixels,"AVIF tab lost native pixels/history");
        // Ctrl+S on the original AVIF must request another output format.
        PostMessageW(window,WM_COMMAND,105,0);break;
    }
    case 2:{
        auto dialog=GetLastActivePopup(window);if(dialog==window){--step;break;}SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);break;
    }
    case 3:{
        auto& d=AvifWorkflowTestAccess::doc(*app);require(d.path()==data/L"clop_irot_imor.avif" && d.canRedo() && !d.dirty(),"Save As cancel changed AVIF source/history");
        AvifWorkflowTestAccess::open(*app,data/L"colors-animated-12bpc-keyframes-0-2-3.avif");auto& sequence=AvifWorkflowTestAccess::doc(*app);
        require(sequence.image().buffer.depth==16 && sequence.image().multiplePages && imageInformation(sequence).find(L"先頭画像のみ")!=std::wstring::npos,"AVIF sequence first-frame protection/info");SendMessageW(window,WM_COMMAND,199,0);break;
    }
    case 4:{
        const auto& d=AvifWorkflowTestAccess::doc(*app);require(AvifWorkflowTestAccess::count(*app)==4 && d.path().empty() && !d.image().multiplePages && d.image().buffer.depth==16 && !d.canUndo(),"AVIF duplicate state");
        passed=true;KillTimer(nullptr,timer);DestroyWindow(window);puts("AVIF initial open, drop, tabs, failed load, Save As cancellation and duplicate passed.");break;
    }
    default:throw std::runtime_error("AVIF workflow timeout");
    }}catch(const std::exception& e){fprintf(stderr,"AVIF workflow step %d: %s\n",step,e.what());KillTimer(nullptr,timer);PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv){if(argc!=2 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);data=argv[1];WicImageIO io;initial=io.load(data/L"clop_irot_imor.avif");MainFrame main;app=&main;require(SetTimer(nullptr,0,100,drive)!=0,"workflow timer");auto result=main.run(GetModuleHandleW(nullptr),SW_HIDE,(data/L"clop_irot_imor.avif").c_str());if(!passed)fprintf(stderr,"AVIF run=%d step=%d Win32=%lu\n",result,step,GetLastError());CoUninitialize();return passed?result:1;}
    catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

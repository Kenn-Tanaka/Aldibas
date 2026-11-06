#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <stdexcept>

namespace {
int step{};
bool success{};
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
struct Windows { HWND frame{},panel{}; };
BOOL CALLBACK find(HWND window,LPARAM data) {
    auto& result=*reinterpret_cast<Windows*>(data);
    wchar_t name[64]{},title[64]{};
    GetClassNameW(window,name,64); GetWindowTextW(window,title,64);
    if(wcscmp(name,L"Aldibas.Frame")==0) result.frame=window;
    if(wcscmp(title,L"選択範囲")==0) result.panel=window;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    Windows windows; EnumThreadWindows(GetCurrentThreadId(),find,reinterpret_cast<LPARAM>(&windows));
    auto [frame,panel]=windows;
    if(!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto command=[&](int id){ SendMessageW(frame,WM_COMMAND,id,0); };
    auto enabled=[&](int id){ return !(GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&MF_GRAYED); };
    auto clean=[&](){ demand(!enabled(116),"selection changed image history"); };
    auto fields=[&](int x,int y,int width,int height){
        const int values[]{x,y,width,height};
        demand(panel!=nullptr,"selection panel missing");
        for(int i=0;i<4;++i) demand(GetDlgItemInt(panel,101+i,nullptr,FALSE)==UINT(values[i]),"selection bounding box");
    };
    RECT r{}; GetClientRect(canvas,&r);
    const int ox=(r.right-9)/2,oy=(r.bottom-9)/2;
    auto mouse=[&](UINT message,int x,int y,WPARAM keys=0){ SendMessageW(canvas,message,keys,MAKELPARAM(ox+x,oy+y)); };
    auto click=[&](int x,int y,WPARAM keys=0){ mouse(WM_LBUTTONDOWN,x,y,keys|MK_LBUTTON); mouse(WM_LBUTTONUP,x,y); };
    auto drag=[&](int x,int y,int right,int bottom){ mouse(WM_LBUTTONDOWN,x,y,MK_LBUTTON); mouse(WM_MOUSEMOVE,right,bottom,MK_LBUTTON); mouse(WM_LBUTTONUP,right,bottom); };
    auto dimensions=[&](int width,int height){
        wchar_t text[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),text,512);
        demand(std::wstring_view(text).starts_with(std::format(L"{} × {} ",width,height)),"document dimensions");
    };
    try {
        switch(step++) {
        case 0: command(905); PostMessageW(frame,WM_COMMAND,906,0); break;
        case 1: {
            auto dialog=GetLastActivePopup(frame);
            demand(dialog!=frame && dialog!=panel && GetDlgItem(dialog,201),"similar colour dialog missing");
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==10 && IsDlgButtonChecked(dialog,102)==BST_CHECKED,"similar defaults");
            SendDlgItemMessageW(dialog,201,UDM_SETPOS32,0,11);
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==11,"tolerance spinner did not update numeric input");
            SetDlgItemInt(dialog,101,0,FALSE); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        }
        case 2:
            click(1,1); fields(1,1,5,5); clean();
            demand(!IsWindowEnabled(GetDlgItem(panel,101)) && IsWindowEnabled(GetDlgItem(panel,111)),"irregular panel should be read-only with actions");
            mouse(WM_LBUTTONDBLCLK,1,1); dimensions(9,9);
            click(7,7,MK_CONTROL|MK_SHIFT); fields(1,1,7,7);
            click(7,7,MK_CONTROL); fields(1,1,5,5);
            command(914); fields(0,0,9,9); command(914); fields(1,1,5,5); clean();
            InvalidateRect(canvas,nullptr,FALSE); SendMessageW(canvas,WM_PAINT,0,0); dimensions(9,9);
            PostMessageW(frame,WM_COMMAND,123,0); break;
        case 3: {
            auto dialog=GetLastActivePopup(frame);
            demand(dialog!=frame && GetDlgItem(dialog,103),"tone preview missing");
            demand(!IsWindowEnabled(panel),"modeless panel active during preview");
            SetDlgItemInt(dialog,103,25,TRUE); InvalidateRect(canvas,nullptr,FALSE); UpdateWindow(canvas);
            SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        }
        case 4:
            clean(); fields(1,1,5,5); demand(IsWindowEnabled(panel),"panel not restored after preview");
            PostMessageW(frame,WM_COMMAND,906,0); break;
        case 5: {
            auto dialog=GetLastActivePopup(frame);
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==0 && IsDlgButtonChecked(dialog,102)==BST_CHECKED,"similar settings not retained");
            CheckDlgButton(dialog,102,BST_UNCHECKED); SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        }
        case 6:
            click(1,1); fields(1,1,7,7);
            click(1,1,MK_CONTROL); demand(!enabled(120),"empty difference retained a selection");
            click(1,1); fields(1,1,7,7);
            // Menu modes combine different tool shapes, while Esc restores the previous mask.
            command(911);
            demand((GetMenuState(GetMenu(frame),911,MF_BYCOMMAND)&MF_CHECKED)!=0,"selection operation menu checkmark missing");
            command(902); fields(1,1,7,7);
            drag(6,0,9,2); fields(1,0,8,8);
            mouse(WM_LBUTTONDOWN,0,0,MK_LBUTTON);
            demand(enabled(122),"Esc disabled before dragging");
            mouse(WM_MOUSEMOVE,3,3,MK_LBUTTON);
            command(122); fields(1,0,8,8); clean();
            command(912); drag(6,0,9,2); fields(1,1,7,7);
            command(913); drag(1,1,6,3); fields(1,1,5,2);
            demand(!IsWindowEnabled(GetDlgItem(panel,101)),"intersection lost nonrectangular shape");
            clean(); SendMessageW(GetDlgItem(panel,111),BM_CLICK,0,0); break;
        case 7:
            dimensions(5,2); clean(); command(900); dimensions(9,9); clean();
            // An ellipse remains an ellipse when the active tool changes in Add mode.
            command(910); command(903); drag(0,0,9,9);
            command(911); command(902); fields(0,0,9,9);
            InvalidateRect(canvas,nullptr,FALSE); UpdateWindow(canvas);
            command(120); dimensions(9,9); demand(enabled(116),"preserved ellipse treated as rectangular no-op");
            command(116); dimensions(9,9); clean();
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("similar selection workflow timeout");
        }
    } catch(const std::exception& error) {
        std::fprintf(stderr,"similar selection step %d: %s\n",step,error.what()); KillTimer(nullptr,timer); PostQuitMessage(1);
    }
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    wchar_t temp[32768]{}; GetTempPathW(32768,temp);
    auto path=std::filesystem::path(temp)/std::format(L"aldibas-similar-{}.png",GetCurrentProcessId());
    struct Cleanup { std::filesystem::path path; ~Cleanup(){DeleteFileW(path.c_str());} } cleanup{path};
    int result=1;
    try {
        const int depth=_wtoi(argv[1]); const bool alpha=_wtoi(argv[2])!=0;
        aldibas::PngImage image{aldibas::ImageBuffer(9,9,depth),alpha,{}};
        const unsigned maximum=(1u<<depth)-1;
        for(int y=0;y<9;++y) for(int x=0;x<9;++x) {
            const bool red=(x>=1 && x<=5 && y>=1 && y<=5 && (x==1 || x==5 || y==1 || y==5)) || (x==7 && y==7);
            std::uint16_t values[]{std::uint16_t(red?0:maximum),0,std::uint16_t(red?maximum:0),std::uint16_t(maximum)};
            for(int c=0;c<4;++c) std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),values+c,depth/8);
        }
        aldibas::WicImageIO io; io.save(path,image);
        demand(SetTimer(nullptr,0,100,drive)!=0,"workflow timer");
        { aldibas::MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str()); }
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); }
    CoUninitialize(); return success?result:1;
}

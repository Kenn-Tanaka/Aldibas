#include "ui/MainFrame.h"
#include <commctrl.h>
#include <cstdio>
#include <format>
#include <fstream>
#include <stdexcept>

namespace {
int step{},depth{},waits{};
bool success{};
BYTE originalKeys[256]{};
void demand(bool value,const char* text) { if (!value) throw std::runtime_error(text); }
struct Windows { HWND frame{},panel{}; };
void capturePanel(HWND panel) {
    wchar_t path[32768]{};
    if (!GetEnvironmentVariableW(L"ALDIBAS_PANEL_CAPTURE",path,32768)) return;
    RECT rect{}; GetWindowRect(panel,&rect);
    const int width=rect.right-rect.left,height=rect.bottom-rect.top;
    auto screen=GetDC(nullptr); auto dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels{};
    auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    demand(bitmap && dc,"panel capture bitmap");
    auto previous=SelectObject(dc,bitmap);
    const bool printed=PrintWindow(panel,dc,PW_RENDERFULLCONTENT)!=FALSE;
    GdiFlush();
    BITMAPFILEHEADER file{}; file.bfType=0x4d42;
    file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER); file.bfSize=file.bfOffBits+width*height*4;
    bool written=false;
    if (printed) {
        std::ofstream output(std::filesystem::path(path),std::ios::binary);
        written=bool(output.write(reinterpret_cast<char*>(&file),sizeof(file)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4));
    }
    SelectObject(dc,previous); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen);
    demand(printed && written,"panel capture failed");
}
BOOL CALLBACK findWindows(HWND hwnd,LPARAM data) {
    auto& result=*reinterpret_cast<Windows*>(data);
    wchar_t name[80]{},title[80]{};
    GetClassNameW(hwnd,name,80); GetWindowTextW(hwnd,title,80);
    if (wcscmp(name,L"Aldibas.Frame")==0) result.frame=hwnd;
    if (wcscmp(name,L"#32770")==0 && wcscmp(title,L"選択範囲")==0) result.panel=hwnd;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    Windows windows; EnumThreadWindows(GetCurrentThreadId(),findWindows,reinterpret_cast<LPARAM>(&windows));
    auto [frame,panel]=windows;
    if (!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto status=FindWindowExW(frame,nullptr,L"STATIC",nullptr);
    auto enabled=[&](UINT id){ return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&(MF_GRAYED|MF_DISABLED))==0; };
    auto dims=[&](int w,int h){
        wchar_t text[512]{}; SendMessageW(canvas,WM_PAINT,0,0); GetWindowTextW(status,text,512);
        demand(std::wstring_view(text).starts_with(std::format(L"{} × {}   {} bit",w,h,depth)),"dimensions/depth or render error");
    };
    auto fields=[&](int x,int y,int w,int h){
        demand(panel!=nullptr,"selection panel missing");
        int values[]{x,y,w,h};
        for(int i=0;i<4;++i) demand(GetDlgItemInt(panel,101+i,nullptr,FALSE)==UINT(values[i]),"panel coordinates");
    };
    auto clean=[&]{ wchar_t title[256]{}; GetWindowTextW(frame,title,256); demand(title[0]!=L'*',"selection changed pixels/history"); };
    auto vertex=[&](int x,int y){
        demand(panel && IsWindowEnabled(GetDlgItem(panel,121)),"vertex editor disabled");
        demand(GetDlgItemInt(panel,121,nullptr,FALSE)==UINT(x) && GetDlgItemInt(panel,122,nullptr,FALSE)==UINT(y),"vertex coordinates");
    };
    auto pickVertex=[&](int index){
        SendDlgItemMessageW(panel,120,LB_SETCURSEL,index,0);
        SendMessageW(panel,WM_COMMAND,MAKEWPARAM(120,LBN_SELCHANGE),reinterpret_cast<LPARAM>(GetDlgItem(panel,120)));
    };
    auto polygon=[&](std::initializer_list<POINT> points){
        SendMessageW(frame,WM_COMMAND,904,0);
        RECT r{}; GetClientRect(canvas,&r);
        int x=(r.right-9)/2,y=(r.bottom-9)/2;
        for (auto p:points) {
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x+p.x,y+p.y));
            SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+p.x,y+p.y));
        }
        SendMessageW(frame,WM_COMMAND,120,0);
    };
    try {
        switch(step++) {
        case 0: dims(9,9); demand(enabled(905),"numeric panel menu disabled"); PostMessageW(frame,WM_COMMAND,905,0); break;
        case 1: {
            fields(0,0,9,9);
            SetDlgItemTextW(panel,103,L"");
            demand(!IsWindowEnabled(GetDlgItem(panel,110)),"empty width allowed crop");
            SetDlgItemInt(panel,103,5,FALSE); SetDlgItemInt(panel,104,3,FALSE);
            SetDlgItemInt(panel,101,2,FALSE); SetDlgItemInt(panel,102,1,FALSE);
            fields(2,1,5,3); clean(); demand(!enabled(116),"numeric edits created Undo");
            SetDlgItemTextW(panel,102,L"999999999999999999999");
            demand(!enabled(120) && !IsWindowEnabled(GetDlgItem(panel,111)),"overflow accepted");
            SendMessageW(frame,WM_COMMAND,120,0); dims(9,9);
            SetDlgItemInt(panel,102,1,FALSE);
            NMUPDOWN change{}; change.hdr={GetDlgItem(panel,203),203,UDN_DELTAPOS}; change.iDelta=1;
            SendMessageW(panel,WM_NOTIFY,203,reinterpret_cast<LPARAM>(&change)); fields(2,1,6,3);
            change.iDelta=-1; SendMessageW(panel,WM_NOTIFY,203,reinterpret_cast<LPARAM>(&change)); fields(2,1,5,3);
            SetDlgItemTextW(panel,103,L"0");
            SendDlgItemMessageW(panel,103,EM_SETSEL,1,1);
            SendDlgItemMessageW(panel,103,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(L"5"));
            wchar_t edited[16]{}; GetDlgItemTextW(panel,103,edited,16);
            DWORD caretStart{},caretEnd{};
            SendDlgItemMessageW(panel,103,EM_GETSEL,reinterpret_cast<WPARAM>(&caretStart),reinterpret_cast<LPARAM>(&caretEnd));
            demand(wcscmp(edited,L"05")==0 && caretStart==2 && caretEnd==2,"live update disturbed typing/caret");
            SetDlgItemInt(panel,103,5,FALSE);
            BYTE keys[256]{}; SetKeyboardState(keys);
            SetFocus(GetDlgItem(panel,103)); PostMessageW(GetDlgItem(panel,103),WM_KEYDOWN,VK_RETURN,1);
            break;
        }
        case 2:
            dims(9,9); clean(); fields(2,1,5,3);
            SendMessageW(GetDlgItem(panel,107),BM_CLICK,0,0);
            SendMessageW(GetDlgItem(panel,105),BM_CLICK,0,0);
            for(int i=0;i<10;++i) {
                SetDlgItemInt(panel,103,6,FALSE); fields(1,0,6,4);
                SetDlgItemInt(panel,103,5,FALSE); fields(2,1,5,3);
            }
            SendMessageW(GetDlgItem(panel,106),BM_CLICK,0,0); fields(2,0,5,5);
            SendMessageW(GetDlgItem(panel,106),BM_CLICK,0,0);
            SendMessageW(GetDlgItem(panel,107),BM_CLICK,0,0);
            SetDlgItemInt(panel,101,0,FALSE); SetDlgItemInt(panel,102,0,FALSE);
            SetDlgItemInt(panel,103,3,FALSE); SetDlgItemInt(panel,104,2,FALSE);
            SendMessageW(GetDlgItem(panel,108),BM_CLICK,0,0);
            dims(9,9); clean();
            capturePanel(panel);
            break;
        case 3: {
            fields(0,0,3,2);
            POINT screen{20,20}; ClientToScreen(canvas,&screen);
            SendMessageW(canvas,WM_MOUSEWHEEL,MAKEWPARAM(0,WHEEL_DELTA),MAKELPARAM(screen.x,screen.y)); fields(0,0,3,2);
            SendMessageW(frame,WM_COMMAND,141,0);
            SendMessageW(frame,WM_COMMAND,903,0); fields(0,0,9,9);
            RECT r{}; GetClientRect(canvas,&r);
            int x=(r.right-9)/2+1,y=(r.bottom-9)/2+2;
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
            SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+5,y+3));
            SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+5,y+3)); fields(1,2,5,3);
            SendMessageW(GetDlgItem(panel,111),BM_CLICK,0,0);
            break;
        }
        case 4:
            dims(5,3); fields(0,0,5,3); demand(!enabled(116),"cutout inherited history");
            SendMessageW(frame,WM_COMMAND,904,0);
            demand(!IsWindowEnabled(GetDlgItem(panel,101)) && !enabled(905),"polygon numerical editing enabled prematurely");
            SendMessageW(frame,WM_COMMAND,903,0); fields(0,0,5,3);
            PostMessageW(frame,WM_COMMAND,900,0); break;
        case 5:
            dims(9,9); fields(1,2,5,3); clean(); demand(!enabled(116),"source changed after cutout");
            SetDlgItemInt(panel,103,3,FALSE); SetDlgItemInt(panel,104,3,FALSE);
            SetDlgItemInt(panel,101,1,FALSE); SetDlgItemInt(panel,102,1,FALSE);
            SendMessageW(GetDlgItem(panel,110),BM_CLICK,0,0); break;
        case 6:
            dims(3,3); fields(0,0,3,3); demand(enabled(116),"crop missing Undo");
            SendMessageW(frame,WM_COMMAND,116,0); dims(9,9); fields(0,0,9,9); clean();
            PostMessageW(frame,WM_COMMAND,132,0); break;
        case 7: {
            auto dlg=GetLastActivePopup(frame);
            if ((dlg==frame || dlg==panel) && ++waits<50) { --step; return; }
            waits=0;
            demand(dlg!=frame && dlg!=panel,"resize dialog");
            demand(!IsWindowEnabled(panel),"panel remained active during modal editing");
            SendMessageW(GetDlgItem(dlg,103),BM_CLICK,0,0);
            SetDlgItemInt(dlg,101,5,FALSE); SetDlgItemInt(dlg,102,7,FALSE);
            SendMessageW(dlg,WM_COMMAND,IDOK,0); break;
        }
        case 8:
            if (!IsWindowEnabled(frame) && ++waits<50) { --step; return; }
            waits=0;
            dims(5,7); fields(0,0,5,7);
            SendMessageW(frame,WM_COMMAND,116,0); dims(9,9); fields(0,0,9,9); clean();
            SetDlgItemInt(panel,103,4,FALSE); SetDlgItemInt(panel,104,4,FALSE);
            SendMessageW(panel,WM_COMMAND,112,0);
            demand(enabled(120),"closing panel removed selection");
            SendMessageW(frame,WM_COMMAND,905,0);
            windows={}; EnumThreadWindows(GetCurrentThreadId(),findWindows,reinterpret_cast<LPARAM>(&windows)); panel=windows.panel;
            fields(0,0,4,4);
            SetDlgItemTextW(panel,103,L""); SendMessageW(panel,WM_CLOSE,0,0);
            demand(enabled(120),"closing invalid input left crop disabled");
            SendMessageW(frame,WM_COMMAND,905,0);
            windows={}; EnumThreadWindows(GetCurrentThreadId(),findWindows,reinterpret_cast<LPARAM>(&windows)); panel=windows.panel;
            polygon({{0,0},{9,0},{0,9},{0,0}}); // Closing-point duplicate is normalized.
            demand(enabled(905) && SendDlgItemMessageW(panel,120,LB_GETCOUNT,0,0)==3,"polygon editor activation/vertices");
            demand(!IsWindowVisible(GetDlgItem(panel,101)),"rectangle fields remained visible for polygon");
            pickVertex(2); vertex(0,9);
            SetDlgItemInt(panel,121,1,FALSE); vertex(1,9);
            break;
        case 9:
            dims(9,9); clean(); demand(!enabled(116),"vertex edit created image history");
            SetDlgItemInt(panel,122,0,FALSE);
            demand(!enabled(120) && !IsWindowEnabled(GetDlgItem(panel,111)),"collinear vertex accepted");
            pickVertex(1); vertex(9,0);
            {
                wchar_t label[80]{};
                SendDlgItemMessageW(panel,120,LB_GETTEXT,2,reinterpret_cast<LPARAM>(label));
                demand(wcscmp(label,L"3: (1, 9)")==0,"invalid edit changed selection");
            }
            pickVertex(2); vertex(1,9);
            SetDlgItemInt(panel,121,10,FALSE);
            demand(!enabled(120),"outside vertex accepted");
            SetDlgItemInt(panel,121,1,FALSE);
            SetDlgItemTextW(panel,121,L"999999999999999999999");
            demand(!enabled(120),"overflow vertex accepted");
            SendMessageW(panel,WM_CLOSE,0,0);
            demand(enabled(120),"closing invalid vertex left crop disabled");
            SendMessageW(frame,WM_COMMAND,905,0);
            windows={}; EnumThreadWindows(GetCurrentThreadId(),findWindows,reinterpret_cast<LPARAM>(&windows)); panel=windows.panel;
            vertex(1,9);
            {
                NMUPDOWN change{}; change.hdr={GetDlgItem(panel,221),221,UDN_DELTAPOS}; change.iDelta=1;
                SendMessageW(panel,WM_NOTIFY,221,reinterpret_cast<LPARAM>(&change)); vertex(2,9);
            }
            SetDlgItemInt(panel,121,1,FALSE);
            SetFocus(GetDlgItem(panel,121)); PostMessageW(GetDlgItem(panel,121),WM_KEYDOWN,VK_RETURN,1);
            break;
        case 10:
            dims(9,9); clean(); vertex(1,9);
            capturePanel(panel);
            pickVertex(0); vertex(0,0);
            SetDlgItemInt(panel,121,2,FALSE); vertex(2,0);
            SendMessageW(GetDlgItem(panel,111),BM_CLICK,0,0);
            break;
        case 11:
            dims(8,9); demand(!enabled(116),"polygon cutout inherited history");
            demand(!IsWindowEnabled(GetDlgItem(panel,121)),"new document reused old vertices");
            PostMessageW(frame,WM_COMMAND,104,0); break;
        case 12: {
            auto prompt=GetLastActivePopup(frame);
            demand(prompt!=frame && prompt!=panel && GetDlgItem(prompt,IDNO),"polygon cutout close confirmation");
            SendMessageW(prompt,WM_COMMAND,IDNO,0); break;
        }
        case 13:
            dims(5,3); // Closing the last tab selects its left neighbor in display order.
            SendMessageW(frame,WM_COMMAND,901,0);
            dims(9,9); clean(); demand(!enabled(116),"source changed after polygon cutout");
            polygon({{2,0},{9,0},{1,9}});
            SendMessageW(GetDlgItem(panel,110),BM_CLICK,0,0);
            break;
        case 14:
            dims(8,9); demand(enabled(116),"polygon crop missing Undo");
            SendMessageW(frame,WM_COMMAND,116,0); dims(9,9); clean();
            SendMessageW(frame,WM_COMMAND,903,0); fields(0,0,9,9);
            demand(!IsWindowVisible(GetDlgItem(panel,120)),"polygon list remained visible for ellipse");
            PostMessageW(frame,WM_COMMAND,104,0); break;
        case 15:
            dims(5,3); fields(0,0,5,3);
            PostMessageW(frame,WM_COMMAND,104,0); break;
        case 16: {
            auto prompt=GetLastActivePopup(frame);
            demand(prompt!=frame && prompt!=panel && GetDlgItem(prompt,IDNO),"unsaved cutout close confirmation");
            SendMessageW(prompt,WM_COMMAND,IDNO,0); break;
        }
        case 17:
            demand(!IsWindowEnabled(GetDlgItem(panel,101)) && !IsWindowEnabled(GetDlgItem(panel,110)),"no-image panel remained editable");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("selection panel workflow timeout");
        }
    } catch (const std::exception& error) {
        std::fprintf(stderr,"selection panel step %d: %s\n",step,error.what());
        KillTimer(nullptr,timer); PostQuitMessage(1);
    }
}
}
int wmain(int argc,wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    depth=_wtoi(argv[2]); GetKeyboardState(originalKeys);
    if(!SetTimer(nullptr,0,100,drive)) { CoUninitialize(); return 2; }
    int result{};
    { aldibas::MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,argv[1]); }
    SetKeyboardState(originalKeys); CoUninitialize(); return success?result:1;
}

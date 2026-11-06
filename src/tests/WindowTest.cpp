// Drive the production window, drop handler, canvas and accelerator loop on their UI thread.
#include "ui/MainFrame.h"
#include <shellapi.h>
#include <shlobj.h>
#include <cstdio>
#include <stdexcept>

namespace {
std::wstring path;
int step{};
bool success{};
BYTE originalKeys[256]{};
void demand(bool value, const char* msg) { if (!value) throw std::runtime_error(msg); }

BOOL CALLBACK findFrame(HWND hwnd, LPARAM out) {
    wchar_t cls[80]{};
    GetClassNameW(hwnd, cls, 80);
    if (wcscmp(cls, L"Aldibas.Frame") != 0) return TRUE;
    *reinterpret_cast<HWND*>(out) = hwnd;
    return FALSE;
}

void dropFile(HWND hwnd) {
    const SIZE_T bytes = sizeof(DROPFILES) + (path.size()+2)*sizeof(wchar_t);
    auto mem = GlobalAlloc(GHND, bytes);
    demand(mem != nullptr, "drop allocation");
    auto drop = static_cast<DROPFILES*>(GlobalLock(mem));
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::memcpy(reinterpret_cast<BYTE*>(drop)+sizeof(DROPFILES),path.c_str(),(path.size()+1)*sizeof(wchar_t));
    GlobalUnlock(mem);
    SendMessageW(hwnd,WM_DROPFILES,reinterpret_cast<WPARAM>(mem),0);
}

void key(HWND hwnd, UINT vk, bool ctrl = false, bool shift = false) {
    BYTE state[256]{};
    state[VK_CONTROL] = ctrl ? 0x80 : 0;
    state[VK_SHIFT] = shift ? 0x80 : 0;
    demand(SetKeyboardState(state) != 0, "keyboard state");
    PostMessageW(hwnd,WM_KEYDOWN,vk,1);
}

void CALLBACK drive(HWND, UINT, UINT_PTR timer, DWORD) {
    HWND frame{};
    EnumThreadWindows(GetCurrentThreadId(),findFrame,reinterpret_cast<LPARAM>(&frame));
    if (!frame) return;
    HWND canvas = FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    HWND status = FindWindowExW(frame,nullptr,L"STATIC",nullptr);
    try {
        wchar_t text[512]{};
        auto dims = [&](const wchar_t* expected) {
            SendMessageW(canvas,WM_PAINT,0,0);
            GetWindowTextW(status,text,512);
            if (!std::wstring_view(text).starts_with(expected)) {
                std::fwprintf(stderr,L"status: %ls\n",text);
                throw std::runtime_error("unexpected dimensions or display error");
            }
        };
        switch (step++) {
        case 0: {
            dropFile(frame);
            dims(L"6 × 4");
            RECT r{};
            GetClientRect(canvas,&r);
            const int x=(r.right-6)/2, y=(r.bottom-4)/2;
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x+1,y+1));
            SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+6,y+4));
            SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+6,y+4));
            key(canvas,VK_RETURN);
            break;
        }
        case 1: dims(L"5 × 3"); key(canvas,'Z',true); break;
        case 2: dims(L"6 × 4"); key(canvas,'Z',true,true); break;
        case 3: dims(L"5 × 3"); key(canvas,'S',true); break;
        case 4:
            GetWindowTextW(frame,text,512);
            demand(text[0] != L'*', "Ctrl+S did not clear modified state");
            dropFile(frame);
            dims(L"5 × 3");
            PostMessageW(frame,WM_COMMAND,132,0);
            break;
        case 5: {
            HWND dialog = GetLastActivePopup(frame);
            demand(dialog != frame && GetDlgItem(dialog,103), "resize dialog");
            SetDlgItemInt(dialog,101,3,FALSE);
            demand(GetDlgItemInt(dialog,102,nullptr,FALSE)==2,"round height");
            SetDlgItemInt(dialog,102,1,FALSE);
            demand(GetDlgItemInt(dialog,101,nullptr,FALSE)==2,"round width from original ratio");
            SendMessageW(GetDlgItem(dialog,103),BM_CLICK,0,0);
            SetDlgItemInt(dialog,101,8,FALSE);
            demand(GetDlgItemInt(dialog,102,nullptr,FALSE)==1,"unlocked height");
            SendMessageW(GetDlgItem(dialog,103),BM_CLICK,0,0);
            demand(GetDlgItemInt(dialog,102,nullptr,FALSE)==5,"relock");
            SendMessageW(dialog,WM_COMMAND,IDOK,0);
            break;
        }
        case 6: dims(L"8 × 5"); key(canvas,'Z',true); break;
        case 7:
            dims(L"5 × 3");
            key(canvas,'B',true);
            break;
        case 8: {
            HWND dialog=GetLastActivePopup(frame);
            demand(dialog!=frame && GetDlgItem(dialog,101),"tone dialog");
            wchar_t histogram[512]{};
            GetDlgItemTextW(dialog,110,histogram,512);
            if(std::wstring_view(histogram).find(L"計算中")!=std::wstring_view::npos) {--step; break;}
            GetDlgItemTextW(dialog,105,histogram,512);
            demand(wcscmp(histogram,L"対象: 画像全体")==0,"histogram target");
            demand(SendDlgItemMessageW(dialog,106,CB_GETCOUNT,0,0)==4,"histogram channels");
            SendDlgItemMessageW(dialog,106,CB_SETCURSEL,1,0);
            SendMessageW(dialog,WM_COMMAND,MAKEWPARAM(106,CBN_SELCHANGE),0);
            SendMessageW(GetDlgItem(dialog,107),WM_MOUSEMOVE,0,MAKELPARAM(0,0));
            GetDlgItemTextW(dialog,109,histogram,512);
            demand(std::wstring_view(histogram).starts_with(L"値: 0"),"histogram hover");
            SendMessageW(GetDlgItem(dialog,107),WM_MOUSELEAVE,0,0);
            GetDlgItemTextW(dialog,109,histogram,512);
            demand(std::wstring_view(histogram).starts_with(L"値: —"),"histogram leave");
            SendMessageW(dialog,WM_HSCROLL,SB_PAGERIGHT,reinterpret_cast<LPARAM>(GetDlgItem(dialog,101)));
            demand(GetDlgItemInt(dialog,103,nullptr,TRUE)==10,"brightness value");
            SendMessageW(dialog,WM_COMMAND,IDOK,0);
            break;
        }
        case 9:
            GetWindowTextW(frame,text,512);
            demand(text[0]==L'*',"tone applied");
            key(canvas,'Z',true);
            break;
        case 10:
            GetWindowTextW(frame,text,512);
            demand(text[0]!=L'*',"tone undone");
            SendMessageW(frame,WM_COMMAND,903,0);
            demand(GetMenuState(GetMenu(frame),903,MF_BYCOMMAND)&MF_CHECKED,"ellipse mode");
            {
                RECT r{}; GetClientRect(canvas,&r);
                int x=(r.right-5)/2,y=(r.bottom-3)/2;
                SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
                SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(x+5,y+3));
                SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+5,y+3));
            }
            PostMessageW(frame,WM_COMMAND,123,0);
            break;
        case 11: {
            auto dlg=GetLastActivePopup(frame);
            demand(dlg!=frame,"ellipse tone dialog");
            GetDlgItemTextW(dlg,105,text,512);
            demand(wcscmp(text,L"対象: 楕円選択")==0,"ellipse histogram target");
            SendMessageW(dlg,WM_HSCROLL,SB_PAGERIGHT,reinterpret_cast<LPARAM>(GetDlgItem(dlg,101)));
            SendMessageW(canvas,WM_PAINT,0,0); // Exercise masked preview rendering.
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
            break;
        }
        case 12:
            GetWindowTextW(frame,text,512);
            demand(text[0]!=L'*',"ellipse preview cancel modified image");
            {
                RECT r{}; GetClientRect(canvas,&r);
                int x=(r.right-5)/2+2,y=(r.bottom-3)/2+1;
                SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x,y));
                SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x,y));
                SendMessageW(canvas,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(x,y));
            }
            break;
        case 13:
            GetWindowTextW(frame,text,512);
            demand(text[0]==L'*',"full-image ellipse crop did not apply transparency");
            SendMessageW(frame,WM_COMMAND,116,0);
            GetWindowTextW(frame,text,512);
            demand(text[0]!=L'*',"ellipse crop undo");
            dims(L"5 × 3");
            SendMessageW(frame,WM_COMMAND,902,0);
            demand(GetMenuState(GetMenu(frame),902,MF_BYCOMMAND)&MF_CHECKED,"rectangle mode");
            SendMessageW(frame,WM_COMMAND,904,0);
            demand(GetMenuState(GetMenu(frame),904,MF_BYCOMMAND)&MF_CHECKED,"polygon mode");
            {
                RECT r{}; GetClientRect(canvas,&r);
                int x=(r.right-5)/2,y=(r.bottom-3)/2;
                auto click=[&](int px,int py){
                    SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x+px,y+py));
                    SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+px,y+py));
                };
                click(0,0); click(5,0);
                SendMessageW(frame,WM_COMMAND,122,0);
                demand(GetMenuState(GetMenu(frame),120,MF_BYCOMMAND)&MF_GRAYED,"polygon cancel retained selection");
                click(0,0); click(2,0); click(5,0);
                SendMessageW(frame,WM_COMMAND,120,0);
                demand(GetMenuState(GetMenu(frame),123,MF_BYCOMMAND)&MF_GRAYED,"collinear polygon was committed");
                GetWindowTextW(frame,text,512);
                demand(text[0]!=L'*',"invalid polygon changed pixels");
                SendMessageW(frame,WM_COMMAND,122,0);
                click(0,0); click(5,0); click(0,3);
                SendMessageW(canvas,WM_MOUSEMOVE,0,MAKELPARAM(x+1,y+1));
                SendMessageW(canvas,WM_PAINT,0,0);
                demand(GetMenuState(GetMenu(frame),123,MF_BYCOMMAND)&MF_GRAYED,"editing enabled during polygon draft");
                key(canvas,VK_RETURN); // First Enter completes, without cropping.
            }
            break;
        case 14:
            GetWindowTextW(frame,text,512);
            demand(text[0]!=L'*',"polygon completion edited the image");
            dims(L"5 × 3");
            PostMessageW(frame,WM_COMMAND,123,0);
            break;
        case 15: {
            auto dlg=GetLastActivePopup(frame);
            demand(dlg!=frame,"polygon tone dialog");
            GetDlgItemTextW(dlg,105,text,512);
            demand(wcscmp(text,L"対象: 多角形選択")==0,"polygon histogram target");
            SendMessageW(dlg,WM_HSCROLL,SB_PAGERIGHT,reinterpret_cast<LPARAM>(GetDlgItem(dlg,101)));
            SendMessageW(canvas,WM_PAINT,0,0);
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0);
            break;
        }
        case 16:
            GetWindowTextW(frame,text,512);
            demand(text[0]!=L'*',"polygon preview cancel modified image");
            PostMessageW(frame,WM_COMMAND,120,0); // A second Enter cuts the completed selection.
            break;
        case 17:
            GetWindowTextW(frame,text,512);
            demand(text[0]==L'*',"polygon crop did not apply transparency");
            SendMessageW(frame,WM_COMMAND,116,0);
            GetWindowTextW(frame,text,512);
            demand(text[0]!=L'*',"polygon crop undo");
            dims(L"5 × 3");
            SendMessageW(frame,WM_COMMAND,904,0);
            {
                RECT r{}; GetClientRect(canvas,&r);
                int x=(r.right-5)/2,y=(r.bottom-3)/2;
                for (auto point:{POINT{0,0},POINT{5,0},POINT{0,3}}) {
                    SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(x+point.x,y+point.y));
                    SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(x+point.x,y+point.y));
                }
                SendMessageW(canvas,WM_LBUTTONDBLCLK,MK_LBUTTON,MAKELPARAM(x,y+3));
            }
            GetWindowTextW(status,text,512);
            demand(std::wstring_view(text).find(L"多角形選択")!=std::wstring_view::npos,"polygon double-click completion");
            SendMessageW(frame,WM_COMMAND,122,0);
            success = true;
            KillTimer(nullptr,timer);
            PostMessageW(frame,WM_CLOSE,0,0);
            break;
        }
    } catch (const std::exception& ex) {
        std::fprintf(stderr,"window step %d: %s\n",step,ex.what());
        KillTimer(nullptr,timer);
        PostQuitMessage(1);
    }
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    path = argv[1];
    GetKeyboardState(originalKeys);
    if (!SetTimer(nullptr,0,75,drive)) return 2;
    int result{};
    {
        aldibas::MainFrame frame;
        result = frame.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr);
    }
    SetKeyboardState(originalKeys);
    CoUninitialize();
    return success ? result : 1;
}

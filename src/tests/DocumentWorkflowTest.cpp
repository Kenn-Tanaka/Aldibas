#include "ui/MainFrame.h"
#include <cstdio>
#include <stdexcept>

namespace {
int step{};
bool success{};
BYTE originalKeys[256]{};
void demand(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
BOOL CALLBACK findFrame(HWND hwnd,LPARAM result) {
    wchar_t name[64]{};
    GetClassNameW(hwnd,name,64);
    if (wcscmp(name,L"Aldibas.Frame")==0) { *reinterpret_cast<HWND*>(result)=hwnd; return FALSE; }
    return TRUE;
}
void key(HWND canvas,UINT vk) {
    BYTE keys[256]{}; keys[VK_CONTROL]=0x80;
    demand(SetKeyboardState(keys)!=FALSE,"keyboard state");
    PostMessageW(canvas,WM_KEYDOWN,vk,1);
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    HWND frame{}; EnumThreadWindows(GetCurrentThreadId(),findFrame,reinterpret_cast<LPARAM>(&frame));
    if (!frame) return;
    auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
    auto status=FindWindowExW(frame,nullptr,L"STATIC",nullptr);
    auto enabled=[&](UINT id){ return (GetMenuState(GetMenu(frame),id,MF_BYCOMMAND)&(MF_GRAYED|MF_DISABLED))==0; };
    auto dimensions=[&](const wchar_t* expected) {
        wchar_t text[256]{}; GetWindowTextW(status,text,256);
        demand(std::wstring_view(text).starts_with(expected),"dimensions/depth");
    };
    auto dirty=[&]{ wchar_t text[256]{}; GetWindowTextW(frame,text,256); return text[0]==L'*'; };
    try {
        switch(step++) {
        case 0:
            demand(enabled(102) && !enabled(199) && !enabled(138),"empty document menus");
            key(canvas,'N'); break;
        case 1: {
            auto dlg=GetLastActivePopup(frame);
            demand(dlg!=frame && GetDlgItemInt(dlg,101,nullptr,FALSE)==800,"new image dialog");
            SendMessageW(dlg,WM_COMMAND,IDCANCEL,0); break;
        }
        case 2:
            demand(!enabled(199),"cancel created a document"); PostMessageW(frame,WM_COMMAND,102,0); break;
        case 3: {
            auto dlg=GetLastActivePopup(frame);
            demand(dlg!=frame,"second new dialog");
            SetDlgItemInt(dlg,101,3,FALSE); SetDlgItemInt(dlg,102,2,FALSE);
            SendDlgItemMessageW(dlg,103,CB_SETCURSEL,1,0);
            CheckDlgButton(dlg,104,BST_CHECKED);
            SendMessageW(dlg,WM_COMMAND,IDOK,0); break;
        }
        case 4:
            dimensions(L"3 × 2   16 bit"); demand(!enabled(116),"new history");
            SendMessageW(frame,WM_COMMAND,134,0); PostMessageW(frame,WM_COMMAND,199,0); break;
        case 5:
            dimensions(L"2 × 3   16 bit"); demand(!enabled(116) && !enabled(117) && !dirty(),"duplicate history/state");
            SendMessageW(frame,WM_COMMAND,134,0); // 3x2
            SendMessageW(frame,WM_COMMAND,134,0); // 2x3
            SendMessageW(frame,WM_COMMAND,116,0); // 3x2 with both histories
            PostMessageW(frame,WM_COMMAND,900,0); break;
        case 6:
            dimensions(L"2 × 3   16 bit"); demand(enabled(116) && dirty(),"source lost history");
            SendMessageW(frame,WM_COMMAND,116,0); PostMessageW(frame,WM_COMMAND,900,0); break;
        case 7:
            dimensions(L"3 × 2   16 bit"); demand(enabled(116) && enabled(117) && dirty(),"duplicate lost history");
            PostMessageW(frame,WM_COMMAND,138,0); break;
        case 8: {
            auto dlg=GetLastActivePopup(frame); demand(dlg!=frame,"release confirmation");
            SendMessageW(dlg,WM_COMMAND,IDNO,0); break;
        }
        case 9:
            demand(enabled(116) && enabled(117),"cancel released history");
            PostMessageW(frame,WM_COMMAND,138,0); break;
        case 10: {
            auto dlg=GetLastActivePopup(frame); demand(dlg!=frame,"second release confirmation");
            SendMessageW(dlg,WM_COMMAND,IDYES,0); break;
        }
        case 11:
            demand(!enabled(116) && !enabled(117) && !enabled(138) && dirty(),"history release state");
            dimensions(L"3 × 2   16 bit"); PostMessageW(frame,WM_COMMAND,900,0); break;
        case 12:
            dimensions(L"3 × 2   16 bit"); demand(enabled(117),"source redo was released");
            SendMessageW(frame,WM_COMMAND,117,0); dimensions(L"2 × 3   16 bit");
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: throw std::runtime_error("workflow timeout");
        }
    } catch (const std::exception& ex) {
        std::fprintf(stderr,"document workflow step %d: %s\n",step,ex.what());
        KillTimer(nullptr,timer); PostQuitMessage(1);
    }
}
}
int main() {
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    GetKeyboardState(originalKeys);
    if (!SetTimer(nullptr,0,80,drive)) { CoUninitialize(); return 2; }
    int result{};
    { aldibas::MainFrame frame; result=frame.run(GetModuleHandleW(nullptr),SW_HIDE,nullptr); }
    SetKeyboardState(originalKeys); CoUninitialize();
    return success?result:1;
}

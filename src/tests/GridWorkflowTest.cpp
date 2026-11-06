#include "ui/MainFrame.h"
#include "ui/Clipboard.h"
#include <commctrl.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>

using namespace aldibas;
namespace {
int stage{},waits{}; bool success{},alpha{}; int depth{};
HWND frame{},dialog{};
std::filesystem::path path;
std::wstring viewStatus;
std::optional<PngImage> original;
void require(bool v,const char* message) {if(!v) throw std::runtime_error(message);}
void capture(HWND dlg) {
    wchar_t output[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_GRID_CAPTURE",output,32768)) return;
    RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    RECT r{}; GetWindowRect(dlg,&r); const int width=r.right-r.left,height=r.bottom-r.top;
    auto screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
    BITMAPINFO info{}; info.bmiHeader={sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    void* pixels{}; auto bitmap=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&pixels,nullptr,0); require(bitmap && dc,"capture bitmap");
    auto old=SelectObject(dc,bitmap); const bool printed=PrintWindow(dlg,dc,PW_RENDERFULLCONTENT)!=FALSE; GdiFlush();
    BITMAPFILEHEADER header{}; header.bfType=0x4d42; header.bfOffBits=sizeof(header)+sizeof(BITMAPINFOHEADER); header.bfSize=header.bfOffBits+width*height*4;
    bool written{};
    if(printed) {std::ofstream file(std::filesystem::path(output),std::ios::binary); written=bool(file.write(reinterpret_cast<char*>(&header),sizeof(header)).write(reinterpret_cast<char*>(&info.bmiHeader),sizeof(BITMAPINFOHEADER)).write(static_cast<char*>(pixels),std::streamsize(width)*height*4));}
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(nullptr,screen); require(printed && written,"settings capture");
}
BOOL CALLBACK find(HWND hwnd,LPARAM) {
    wchar_t name[80]{},title[80]{}; GetClassNameW(hwnd,name,80); GetWindowTextW(hwnd,title,80);
    if(wcscmp(name,L"Aldibas.Frame")==0) frame=hwnd;
    if(wcscmp(title,L"グリッドの設定")==0) dialog=hwnd;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    dialog=nullptr; EnumThreadWindows(GetCurrentThreadId(),find,0); if(!frame) return;
    auto command=[&](int id){SendMessageW(frame,WM_COMMAND,id,0);};
    auto checked=[&](){return (GetMenuState(GetMenu(frame),924,MF_BYCOMMAND)&MF_CHECKED)!=0;};
    auto verify=[&](){
        wchar_t title[256]{}; GetWindowTextW(frame,title,256); require(title[0]!=L'*',"grid changed dirty state");
        command(105); WicImageIO io; auto saved=io.load(path);
        require(saved.buffer.pixels==original->buffer.pixels && saved.hasAlpha==alpha && saved.icc==original->icc,"grid changed saved image/metadata");
        require((GetMenuState(GetMenu(frame),116,MF_BYCOMMAND)&MF_GRAYED)!=0 && (GetMenuState(GetMenu(frame),117,MF_BYCOMMAND)&MF_GRAYED)==0,"grid changed undo/redo");
        // Use the same PNG memory output consumed by clipboard exchange, without
        // requiring a private Window Station or replacing the user's clipboard.
        ComPtr<IStream> stream; check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"clipboard stream");
        io.encodePng(stream.Get(),saved);
        LARGE_INTEGER zero{}; check(stream->Seek(zero,STREAM_SEEK_SET,nullptr),"clipboard seek");
        auto decoded=io.decode(stream.Get());
        require(decoded.buffer.pixels==original->buffer.pixels,"grid mixed into clipboard PNG");
    };
    try {
        switch(stage++) {
        case 0:
            require(!checked(),"default grid on"); command(130); command(116); command(924); require(checked(),"toggle menu check");
            PostMessageW(frame,WM_COMMAND,925,0); break;
        case 1:
            require(dialog && !IsWindowEnabled(frame),"settings not modal");
            require(GetDlgItemInt(dialog,102,nullptr,FALSE)==64 && GetDlgItemInt(dialog,103,nullptr,FALSE)==64,"default spacing");
            for(const wchar_t* text:{L"",L"0",L"1000001",L"1.5",L"-1",L"1x"}) {SetDlgItemTextW(dialog,102,text); require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"invalid spacing accepted");}
            SetDlgItemInt(dialog,102,1,FALSE); SetDlgItemInt(dialog,103,1000000,FALSE);
            SetDlgItemInt(dialog,105,256,FALSE); require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"invalid RGB accepted");
            SetDlgItemInt(dialog,105,12,FALSE); SetDlgItemInt(dialog,106,34,FALSE); SetDlgItemInt(dialog,107,56,FALSE);
            SetDlgItemInt(dialog,104,101,FALSE); require(!IsWindowEnabled(GetDlgItem(dialog,IDOK)),"invalid opacity accepted");
            SendDlgItemMessageW(dialog,204,TBM_SETPOS,TRUE,73); SendMessageW(dialog,WM_HSCROLL,TB_THUMBPOSITION,reinterpret_cast<LPARAM>(GetDlgItem(dialog,204)));
            require(GetDlgItemInt(dialog,104,nullptr,FALSE)==73 && IsWindowEnabled(GetDlgItem(dialog,IDOK)),"opacity slider/input");
            SendMessageW(dialog,WM_COMMAND,IDOK,0); break;
        case 2: {
            verify(); auto canvas=FindWindowExW(frame,nullptr,L"Aldibas.Canvas",nullptr);
            RECT r{}; GetClientRect(canvas,&r); const int left=(r.right-129)/2,top=(r.bottom-97)/2;
            SendMessageW(canvas,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(left+10,top+8)); SendMessageW(canvas,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(left+60,top+48)); SendMessageW(canvas,WM_LBUTTONUP,0,MAKELPARAM(left+60,top+48));
            command(142); SendMessageW(canvas,WM_MBUTTONDOWN,MK_MBUTTON,MAKELPARAM(50,50)); SendMessageW(canvas,WM_MOUSEMOVE,MK_MBUTTON,MAKELPARAM(70,65)); SendMessageW(canvas,WM_MBUTTONUP,0,MAKELPARAM(70,65));
            RedrawWindow(canvas,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
            wchar_t text[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),text,512); viewStatus=text;
            PostMessageW(frame,WM_COMMAND,925,0); break;
        }
        case 3:
            require(dialog && GetDlgItemInt(dialog,102,nullptr,FALSE)==1 && GetDlgItemInt(dialog,103,nullptr,FALSE)==1000000 && GetDlgItemInt(dialog,104,nullptr,FALSE)==73 && GetDlgItemInt(dialog,107,nullptr,FALSE)==56,"settings not retained");
            capture(dialog);
            CheckDlgButton(dialog,101,BST_UNCHECKED); SendMessageW(dialog,WM_COMMAND,101,0); SetDlgItemInt(dialog,102,32,FALSE); SendMessageW(dialog,WM_COMMAND,IDCANCEL,0); break;
        case 4:
            require(checked(),"cancel lost enabled state"); verify();
            {wchar_t text[512]{}; GetWindowTextW(FindWindowExW(frame,nullptr,L"STATIC",nullptr),text,512); require(text==viewStatus && (GetMenuState(GetMenu(frame),120,MF_BYCOMMAND)&MF_GRAYED)==0,"grid changed selection/view");}
            PostMessageW(frame,WM_COMMAND,925,0); break;
        case 5:
            require(dialog && GetDlgItemInt(dialog,102,nullptr,FALSE)==1 && IsDlgButtonChecked(dialog,101)==BST_CHECKED,"cancel persisted draft");
            SendMessageW(dialog,WM_CLOSE,0,0); break;
        case 6:
            command(199); command(900); require(checked(),"document switch lost grid"); command(924); require(!checked(),"off menu check"); command(924);
            PostMessageW(frame,WM_COMMAND,123,0); break;
        case 7: {
            auto tone=GetLastActivePopup(frame);
            require(tone!=frame,"tone preview"); SetDlgItemInt(tone,103,12,TRUE);
            SendMessageW(tone,WM_COMMAND,IDCANCEL,0); break;
        }
        case 8:
            verify();
            command(104); PostMessageW(frame,WM_COMMAND,104,0); break;
        case 9:
            {auto confirm=GetLastActivePopup(frame); require(GetDlgItem(confirm,IDNO)!=nullptr,"unsaved duplicate confirmation"); SendMessageW(confirm,WM_COMMAND,IDNO,0);} break;
        case 10:
            require(checked(),"empty grid state"); PostMessageW(frame,WM_COMMAND,925,0); break;
        case 11:
            require(dialog,"settings unavailable without image"); SendMessageW(dialog,WM_COMMAND,IDCANCEL,0);
            break;
        case 12:
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame); break;
        default: if(++waits>20) throw std::runtime_error("grid workflow timeout");
        }
    } catch(const std::exception& ex) {std::fprintf(stderr,"grid stage %d: %s\n",stage,ex.what()); KillTimer(nullptr,timer); PostQuitMessage(1);}
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc!=3 || FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    depth=_wtoi(argv[1]); alpha=_wtoi(argv[2])!=0;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    path=std::filesystem::temp_directory_path()/std::format(L"aldibas-grid-{}.png",GetCurrentProcessId());
    struct Cleanup {~Cleanup(){DeleteFileW(path.c_str());}} cleanup;
    try {
        original.emplace(PngImage{ImageBuffer(129,97,depth),alpha,{}});
        wchar_t root[MAX_PATH]{}; GetWindowsDirectoryW(root,MAX_PATH);
        std::ifstream profile(std::filesystem::path(root)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
        original->icc.assign(std::istreambuf_iterator<char>(profile),{}); require(original->icc.size()>128,"ICC fixture");
        const unsigned maximum=depth==16?65535:255;
        for(int y=0;y<97;++y) for(int x=0;x<129;++x) for(int c=0;c<4;++c) {
            const unsigned v=c==3?(alpha?unsigned((x+y)%3)*maximum/2:maximum):unsigned(x*71+y*13+c*97)%(maximum+1);
            std::memcpy(original->buffer.row(y)+size_t(x)*original->buffer.pixelBytes()+c*depth/8,&v,depth/8);
        }
        WicImageIO io; io.save(path,*original); SetTimer(nullptr,0,100,drive);
        MainFrame app; const int result=app.run(GetModuleHandleW(nullptr),SW_HIDE,path.c_str()); CoUninitialize(); return success?result:1;
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); CoUninitialize(); return 1;}
}

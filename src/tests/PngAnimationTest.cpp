#include "ui/MainFrame.h"
#include <shellapi.h>
#include <shlobj.h>
#include <fstream>
#include <cstdio>
#include <stdexcept>
using namespace aldibas;
namespace {
void require(bool value,const char* text) {if(!value) throw std::runtime_error(text);}
void rejected(WicImageIO& io,const wchar_t* path) {
    auto checkError=[](auto operation) {
        try {operation();} catch(const std::runtime_error& ex) {
            require(std::string(ex.what()).find("アニメーションPNG")!=std::string::npos,"animation reason missing"); return;
        }
        throw std::runtime_error("APNG accepted");
    };
    checkError([&]{io.load(path);});
    ComPtr<IWICImagingFactory> factory;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)),"factory");
    ComPtr<IWICStream> stream; check(factory->CreateStream(&stream),"stream");
    check(stream->InitializeFromFilename(path,GENERIC_READ),"input");
    checkError([&]{io.decode(stream.Get());});
}
std::wstring animationPath,title;
int step{}; bool success{};
BOOL CALLBACK findFrame(HWND h,LPARAM out) {
    wchar_t cls[64]{}; GetClassNameW(h,cls,64);
    if(wcscmp(cls,L"Aldibas.Frame")==0) {*reinterpret_cast<HWND*>(out)=h; return FALSE;} return TRUE;
}
BOOL CALLBACK findReason(HWND h,LPARAM out) {
    wchar_t text[256]{}; GetWindowTextW(h,text,256);
    if(std::wstring_view(text).find(L"アニメーションPNG")!=std::wstring_view::npos) *reinterpret_cast<bool*>(out)=true;
    return TRUE;
}
void CALLBACK drive(HWND,UINT,UINT_PTR timer,DWORD) {
    HWND frame{}; EnumThreadWindows(GetCurrentThreadId(),findFrame,reinterpret_cast<LPARAM>(&frame)); if(!frame)return;
    try {
        if(step==0) {
            SendMessageW(frame,WM_COMMAND,134,0); // rotate then undo: preserve a live Redo record
            SendMessageW(frame,WM_COMMAND,116,0);
            wchar_t text[512]{}; GetWindowTextW(frame,text,512); title=text;
            const auto bytes=sizeof(DROPFILES)+(animationPath.size()+2)*sizeof(wchar_t);
            auto block=GlobalAlloc(GHND,bytes); require(block!=nullptr,"drop allocation");
            auto drop=static_cast<DROPFILES*>(GlobalLock(block)); require(drop!=nullptr,"drop lock");
            drop->pFiles=sizeof(DROPFILES); drop->fWide=TRUE;
            memcpy(reinterpret_cast<BYTE*>(drop)+sizeof(DROPFILES),animationPath.c_str(),(animationPath.size()+1)*sizeof(wchar_t)); GlobalUnlock(block);
            step=1; PostMessageW(frame,WM_DROPFILES,reinterpret_cast<WPARAM>(block),0);
        } else if(step==1) {
            auto dialog=GetLastActivePopup(frame);
            require(dialog!=frame && !IsWindowEnabled(frame),"missing rejection dialog");
            bool reason=false; EnumChildWindows(dialog,findReason,reinterpret_cast<LPARAM>(&reason)); require(reason,"wrong rejection reason");
            step=2; EndDialog(dialog,IDOK);
        } else {
            if(!IsWindowEnabled(frame)) return; // MessageBox restores its owner after unwinding.
            wchar_t text[512]{}; GetWindowTextW(frame,text,512); require(title==text,"document replaced or dirty state changed");
            require((GetMenuState(GetMenu(frame),117,MF_BYCOMMAND)&(MF_DISABLED|MF_GRAYED))==0,"Redo lost");
            SendMessageW(frame,WM_COMMAND,117,0); SendMessageW(frame,WM_COMMAND,116,0);
            SendMessageW(frame,WM_COMMAND,105,0); // production save must still target the original static image
            success=true; KillTimer(nullptr,timer); DestroyWindow(frame);
        }
    } catch(const std::exception& ex) {
        std::fprintf(stderr,"%s\n",ex.what()); KillTimer(nullptr,timer);
        auto dialog=GetLastActivePopup(frame); if(dialog!=frame) SendMessageW(dialog,WM_COMMAND,IDOK,0);
        DestroyWindow(frame);
    }
}
}
int wmain(int argc,wchar_t** argv) {
    try {
        require(argc==4,"arguments"); check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
        if(std::wstring_view(argv[1])==L"ui") {
            animationPath=argv[3]; require(SetTimer(nullptr,0,100,drive)!=0,"timer");
            MainFrame frame; frame.run(GetModuleHandleW(nullptr),SW_HIDE,argv[2]); require(success,"UI workflow failed");
        } else {
            WicImageIO io;
            if(std::wstring_view(argv[1])==L"reject") rejected(io,argv[2]);
            else {auto image=io.load(argv[2]); io.save(argv[3],image); auto read=io.load(argv[3]); require(image.buffer.pixels==read.buffer.pixels && image.icc==read.icc,"static roundtrip");}
        }
        CoUninitialize(); return 0;
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); return 1;}
}


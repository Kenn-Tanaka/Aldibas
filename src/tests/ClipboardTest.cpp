#include "ui/Clipboard.h"
#include <cstdio>
using namespace aldibas;
namespace {
HGLOBAL delayed{};
int renderCount{};
LRESULT CALLBACK clipboardOwner(HWND window,UINT message,WPARAM w,LPARAM l){
    if(message==WM_RENDERFORMAT && w==CF_DIBV5){
        if(SetClipboardData(CF_DIBV5,delayed)){delayed=nullptr;++renderCount;}
        return 0;
    }
    return DefWindowProcW(window,message,w,l);
}
}
int wmain() {
    auto station = CreateWindowStationW(nullptr,0,WINSTA_ALL_ACCESS,nullptr);
    if (!station || !SetProcessWindowStation(station)) {
        std::fprintf(stderr,"clipboard test window station unavailable (Windows error %lu)\n",GetLastError());
        return 2;
    }
    auto desktop = CreateDesktopW(L"ClipboardTest",nullptr,nullptr,0,GENERIC_ALL,nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::fprintf(stderr,"clipboard test desktop unavailable (Windows error %lu)\n",GetLastError());
        return 2;
    }
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    WNDCLASSW type{};type.lpfnWndProc=clipboardOwner;type.hInstance=GetModuleHandleW(nullptr);type.lpszClassName=L"Aldibas.ClipboardTest";
    if(!RegisterClassW(&type))return 2;
    HWND owner=CreateWindowW(type.lpszClassName,L"",0,0,0,1,1,HWND_MESSAGE,nullptr,type.hInstance,nullptr);
    if (!owner) return 2;
    try {
        WicImageIO io;
        PngImage image{ImageBuffer(4,3,16),true,{}};
        for (size_t i=0;i<image.buffer.pixels.size();++i) image.buffer.pixels[i]=static_cast<BYTE>(i);
        copyImage(owner,io,image,{1,1,4,3});
        auto next=pasteImage(owner,io);
        if (next.buffer.width!=3 || next.buffer.height!=2 || next.buffer.depth!=16) return 1;
        for (int y=0;y<2;++y)
            if (memcmp(next.buffer.row(y),image.buffer.row(y+1)+8,24)) return 1;
        for (UINT fmt : {UINT(CF_DIBV5),UINT(CF_DIB)}) {
            copyImage(owner,io,image,{1,1,4,3});
            if (!OpenClipboard(owner)) return 1;
            auto clone=OleDuplicateData(GetClipboardData(fmt),static_cast<CLIPFORMAT>(fmt),0);
            if (!clone || !EmptyClipboard() || !SetClipboardData(fmt,clone)) return 1;
            CloseClipboard();
            next=pasteImage(owner,io);
            if (next.buffer.width!=3 || next.buffer.height!=2 || next.buffer.depth!=8) return 1;
        }
        copyImage(owner,io,image,{1,1,4,3});
        if(!OpenClipboard(owner))return 1;
        delayed=static_cast<HGLOBAL>(OleDuplicateData(GetClipboardData(CF_DIBV5),CF_DIBV5,0));
        if(!delayed || !EmptyClipboard())return 1;
        SetClipboardData(CF_DIBV5,nullptr);
        if(!IsClipboardFormatAvailable(CF_DIBV5))return 1;
        CloseClipboard();
        next=pasteImage(owner,io);
        if(renderCount!=1 || next.buffer.width!=3 || next.buffer.height!=2 || !next.hasAlpha)return 1;
        if (!OpenClipboard(owner) || !EmptyClipboard()) return 1;
        CloseClipboard();
        try { pasteImage(owner,io); return 1; } catch (const std::runtime_error&) {}
    } catch (const std::exception& ex) { std::fprintf(stderr,"%s\n",ex.what()); return 1; }
    DestroyWindow(owner);
    CoUninitialize();
    return 0;
}

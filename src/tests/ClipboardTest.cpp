#include "ui/Clipboard.h"
#include <cstdio>
using namespace aldibas;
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
    HWND owner=CreateWindowW(L"STATIC",L"",0,0,0,1,1,HWND_MESSAGE,nullptr,nullptr,nullptr);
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
            auto clone=OleDuplicateData(GetClipboardData(fmt),fmt,0);
            if (!clone || !EmptyClipboard() || !SetClipboardData(fmt,clone)) return 1;
            CloseClipboard();
            next=pasteImage(owner,io);
            if (next.buffer.width!=3 || next.buffer.height!=2 || next.buffer.depth!=8) return 1;
        }
        if (!OpenClipboard(owner) || !EmptyClipboard()) return 1;
        CloseClipboard();
        try { pasteImage(owner,io); return 1; } catch (const std::runtime_error&) {}
    } catch (const std::exception& ex) { std::fprintf(stderr,"%s\n",ex.what()); return 1; }
    DestroyWindow(owner);
    CoUninitialize();
    return 0;
}

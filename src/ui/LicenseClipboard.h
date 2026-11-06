#pragma once
#include <windows.h>
#include <string_view>

namespace aldibas {
// Small API boundary permits failure/ownership tests without altering the
// user's actual clipboard. Production defaults are the native Win32 calls.
struct TextClipboardApi {
    decltype(&GlobalAlloc) allocate=::GlobalAlloc;
    decltype(&GlobalLock) lock=::GlobalLock;
    decltype(&GlobalUnlock) unlock=::GlobalUnlock;
    decltype(&GlobalFree) free=::GlobalFree;
    decltype(&OpenClipboard) open=::OpenClipboard;
    decltype(&EmptyClipboard) empty=::EmptyClipboard;
    decltype(&SetClipboardData) set=::SetClipboardData;
    decltype(&CloseClipboard) close=::CloseClipboard;
};
void copyLicenseText(HWND owner,std::wstring_view text,const TextClipboardApi& api={});
}

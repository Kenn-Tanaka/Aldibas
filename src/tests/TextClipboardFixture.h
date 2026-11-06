#pragma once
#include "ui/LicenseClipboard.h"
#include <string>
#include <vector>
#include <stdexcept>

namespace aldibas::test {
struct TextClipboardFixture {
    enum class Failure {None,Allocate,Lock,Unlock,Open,Empty,Set};
    inline static TextClipboardFixture* active{};
    Failure failure{};
    int opened{},emptied{},closed{},freed{};
    UINT format{};HWND owner{};HGLOBAL received{};
    std::wstring copied;
    TextClipboardFixture(){if(active)throw std::runtime_error("nested clipboard fixture");active=this;}
    ~TextClipboardFixture(){if(received)GlobalFree(received);active=nullptr;}
    static HGLOBAL WINAPI allocate(UINT flags,SIZE_T size){return active->failure==Failure::Allocate?nullptr:GlobalAlloc(flags,size);}
    static LPVOID WINAPI lock(HGLOBAL value){return active->failure==Failure::Lock?nullptr:GlobalLock(value);}
    static BOOL WINAPI unlock(HGLOBAL value){const auto r=GlobalUnlock(value);if(active->failure==Failure::Unlock){SetLastError(ERROR_INVALID_HANDLE);return FALSE;}return r;}
    static HGLOBAL WINAPI free(HGLOBAL value){++active->freed;return GlobalFree(value);}
    static BOOL WINAPI open(HWND owner){++active->opened;active->owner=owner;return active->failure!=Failure::Open;}
    static BOOL WINAPI empty(){++active->emptied;if(active->failure==Failure::Empty)return FALSE;if(active->received){GlobalFree(active->received);active->received=nullptr;}active->copied.clear();return TRUE;}
    static HANDLE WINAPI set(UINT format,HANDLE value){
        active->format=format;if(active->failure==Failure::Set)return nullptr;
        active->received=value;auto* data=static_cast<const wchar_t*>(GlobalLock(value));
        if(!data)return nullptr;active->copied=data;GlobalUnlock(value);return value;
    }
    static BOOL WINAPI close(){++active->closed;return TRUE;}
    TextClipboardApi api()const{return {allocate,lock,unlock,free,open,empty,set,close};}
};
}

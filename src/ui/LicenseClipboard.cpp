#include "LicenseClipboard.h"
#include <cstring>
#include <limits>
#include <stdexcept>

namespace aldibas {
void copyLicenseText(HWND owner,std::wstring_view text,const TextClipboardApi& api){
    if(text.empty() || text.find(L'\0')!=text.npos || text.size()>(std::numeric_limits<size_t>::max()/sizeof(wchar_t))-1)
        throw std::invalid_argument("コピーするライセンス文書が不正です。");
    struct Memory {const TextClipboardApi& api;HGLOBAL value;~Memory(){if(value)api.free(value);}} memory{api,api.allocate(GMEM_MOVEABLE,(text.size()+1)*sizeof(wchar_t))};
    if(!memory.value)throw std::bad_alloc();
    auto* target=static_cast<wchar_t*>(api.lock(memory.value));
    if(!target)throw std::runtime_error("コピー用のメモリを準備できません。");
    memcpy(target,text.data(),text.size()*sizeof(wchar_t));target[text.size()]=L'\0';
    SetLastError(ERROR_SUCCESS);
    const auto unlocked=api.unlock(memory.value);const auto unlockError=GetLastError();
    if(!unlocked && unlockError!=ERROR_SUCCESS)throw std::runtime_error("コピー用のメモリを解放できません。");
    if(!api.open(owner))throw std::runtime_error("クリップボードを使用中のためコピーできません。");
    struct Clipboard {const TextClipboardApi& api;~Clipboard(){api.close();}} clipboard{api};
    if(!api.empty())throw std::runtime_error("クリップボードを準備できません。");
    if(!api.set(CF_UNICODETEXT,memory.value))throw std::runtime_error("テキストをクリップボードへ設定できません。");
    memory.value=nullptr; // Ownership is transferred only after success.
}
}

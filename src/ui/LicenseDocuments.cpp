#include "LicenseDocuments.h"
#include "LicenseCatalog.h"
#include <stdexcept>
#include <limits>

namespace aldibas {
std::vector<LicenseDocument> loadLicenseDocuments(HMODULE module){
    std::vector<LicenseDocument> result;
    for(const auto& entry:LicenseEntries){
        auto resource=FindResourceW(module,MAKEINTRESOURCEW(entry.id),RT_RCDATA);
        const auto size=resource?SizeofResource(module,resource):0;
        auto handle=resource?LoadResource(module,resource):nullptr;
        const auto* original=handle?static_cast<const char*>(LockResource(handle)):nullptr;
        auto bytes=original;
        if(!bytes || !size || size>16*1024*1024)throw std::runtime_error("ライセンス文書がないか、サイズが不正です。");
        // RCDATA contains the exact source, which may include a UTF-8 BOM.
        if(size>=3 && BYTE(bytes[0])==0xef && BYTE(bytes[1])==0xbb && BYTE(bytes[2])==0xbf){bytes+=3;}
        const int length=int(size-(bytes-original));
        const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,length,nullptr,0);
        if(!count)throw std::runtime_error("ライセンス文書をUTF-8として読み取れません。");
        std::wstring source(count,L'\0');
        if(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes,length,source.data(),count)!=count || source.find(L'\0')!=source.npos)
            throw std::runtime_error("ライセンス文書の文字データが不正です。");
        std::wstring text;text.reserve(source.size()+source.size()/30);
        for(size_t i=0;i<source.size();++i){
            if(source[i]==L'\r'){if(i+1<source.size() && source[i+1]==L'\n')++i;text+=L"\r\n";}
            else if(source[i]==L'\n')text+=L"\r\n";
            else text+=source[i];
        }
        result.push_back({entry.id,entry.title,std::move(text)});
    }
    return result;
}
std::wstring licenseText(std::span<const LicenseDocument> documents){
    std::wstring result;
    for(const auto& document:documents){
        if(!result.empty())result+=L"\r\n\r\n";
        result+=L"===== "+document.title+L" =====\r\n\r\n";
        result+=document.text;
    }
    return result;
}
}

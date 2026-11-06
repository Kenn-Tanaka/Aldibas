#include "RecentFiles.h"
#include <windows.h>
#include <algorithm>
#include <stdexcept>

namespace aldibas {
namespace {
bool same(const std::filesystem::path& a,const std::filesystem::path& b) {
    const auto& x=a.native();const auto& y=b.native();
    return CompareStringOrdinal(x.data(),int(x.size()),y.data(),int(y.size()),TRUE)==CSTR_EQUAL;
}
[[noreturn]]void invalid(){throw std::runtime_error("ファイル履歴のパスまたは設定が不正です。");}
std::string utf8(const std::filesystem::path& path) {
    const auto& s=path.native();if(s.empty()||s.size()>MaxRecentPathBytes)invalid();
    for(auto c:s)if(c<32)invalid();
    auto n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    if(!n||size_t(n)>MaxRecentPathBytes)throw std::length_error("パスが長いためファイル履歴に記録できません。");
    std::string result(n,'\0');if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.data(),int(s.size()),result.data(),n,nullptr,nullptr))invalid();return result;
}
}
std::filesystem::path normalizedRecentPath(const std::filesystem::path& path) {
    if(path.empty())invalid();
    auto result=std::filesystem::absolute(path).lexically_normal();utf8(result);return result;
}
void resizeRecentFiles(RecentFiles& recent,unsigned limit) {
    if(limit>MaxRecentFiles)invalid();recent.limit=limit;if(recent.paths.size()>limit)recent.paths.resize(limit);
}
void rememberRecentFile(RecentFiles& recent,const std::filesystem::path& path) {
    if(recent.limit>MaxRecentFiles)invalid();
    if(!recent.limit){recent.paths.clear();return;}
    auto normalized=normalizedRecentPath(path);auto next=recent.paths;
    std::erase_if(next,[&](const auto& p){return same(p,normalized);});next.insert(next.begin(),std::move(normalized));
    if(next.size()>recent.limit)next.resize(recent.limit);recent.paths.swap(next);
}
std::string encodeRecentPath(const std::filesystem::path& path) {
    auto data=utf8(path);constexpr char digits[]="0123456789abcdef";std::string result;result.reserve(data.size()*2);
    for(unsigned char c:data){result+=digits[c>>4];result+=digits[c&15];}return result;
}
std::filesystem::path decodeRecentPath(const std::string& value) {
    if(value.empty()||value.size()%2||value.size()>MaxRecentPathBytes*2)invalid();
    auto digit=[](char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;invalid();};
    std::string data;data.reserve(value.size()/2);
    for(size_t i=0;i<value.size();i+=2)data+=char((digit(value[i])<<4)|digit(value[i+1]));
    const int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data.data(),int(data.size()),nullptr,0);if(!n)invalid();
    std::wstring path(n,L'\0');if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,data.data(),int(data.size()),path.data(),n))invalid();
    std::filesystem::path result(path);if(!result.is_absolute())invalid();return normalizedRecentPath(result);
}
std::wstring recentMenuLabel(size_t index,const std::filesystem::path& path) {
    auto label=path.wstring();
    if(label.size()>160){size_t left=60,right=label.size()-96;if(label[left-1]>=0xD800&&label[left-1]<=0xDBFF)--left;if(label[right]>=0xDC00&&label[right]<=0xDFFF)++right;label=label.substr(0,left)+L" … "+label.substr(right);}
    std::wstring result=std::to_wstring(index+1)+L" ";
    for(auto c:label){if(c==L'&')result+=L'&';result+=c<32?L' ':c;}return result;
}
}

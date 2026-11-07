#include "OwnedTemporaryFile.h"
#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include <cstddef>
#include <cstring>
#include <vector>

namespace aldibas {
#ifdef ALDIBAS_TEST_PUBLISH_BOUNDARY
void testPublishBoundary(int stage);
#endif
std::wstring nativeFilePath(const std::filesystem::path& path){
    if(!path.is_absolute() || path.native().find(L'\0')!=std::wstring::npos)
        throw std::invalid_argument("ファイルの絶対パスが不正です。");
    auto text=path.wstring();
    if(text.starts_with(L"\\\\?\\"))return text;
    if(text.starts_with(L"\\\\"))return L"\\\\?\\UNC\\"+text.substr(2);
    return L"\\\\?\\"+text;
}
OwnedTemporaryFile::OwnedTemporaryFile(std::filesystem::path path,bool readable):path_(std::move(path)){
    handle_=CreateFileW(nativeFilePath(path_).c_str(),GENERIC_WRITE|DELETE|(readable?GENERIC_READ:0),FILE_SHARE_READ,
        nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle_==INVALID_HANDLE_VALUE)
        check(HRESULT_FROM_WIN32(GetLastError()),"一時ファイルを作成できません。");
}
OwnedTemporaryFile::~OwnedTemporaryFile(){
    if(handle_==INVALID_HANDLE_VALUE)return;
    if(!published_){
        FILE_DISPOSITION_INFO disposition{TRUE};
        SetFileInformationByHandle(handle_,FileDispositionInfo,&disposition,sizeof(disposition));
    }
    CloseHandle(handle_);
}
void OwnedTemporaryFile::publish(const std::filesystem::path& destination,FilePublishPolicy policy,std::stop_token stop){
    if(published_)throw std::logic_error("ファイルはすでに確定しています。");
    if(destination.filename().empty())throw std::invalid_argument("確定先のファイル名が不正です。");
    const auto name=nativeFilePath(destination);
    const auto size=offsetof(FILE_RENAME_INFO,FileName)+(name.size()+1)*sizeof(wchar_t);
    std::vector<BYTE> buffer(size);
    auto* info=reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());
    info->ReplaceIfExists=policy==FilePublishPolicy::ReplaceExisting;
    info->RootDirectory=nullptr;
    info->FileNameLength=DWORD(name.size()*sizeof(wchar_t));
    std::memcpy(info->FileName,name.c_str(),(name.size()+1)*sizeof(wchar_t));
#ifdef ALDIBAS_TEST_PUBLISH_BOUNDARY
    testPublishBoundary(0);
#endif
    checkCancellation(stop);
#ifdef ALDIBAS_TEST_PUBLISH_BOUNDARY
    testPublishBoundary(1);
#endif
    if(!SetFileInformationByHandle(handle_,FileRenameInfo,info,DWORD(size)))
        check(HRESULT_FROM_WIN32(GetLastError()),"一時ファイルを確定できません。");
    published_=true;
#ifdef ALDIBAS_TEST_PUBLISH_BOUNDARY
    testPublishBoundary(2);
#endif
}
}

#include "BatchExport.h"
#include "WicImageIO.h"
#include "core/BackgroundJob.h"
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <format>
#include <set>
#include <stdexcept>
namespace aldibas {
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
int testBatchOutput(int stage,int result);
#endif
namespace {
std::filesystem::path normalized(const std::filesystem::path& p){
    if(p.empty()||p.native().find(L'\0')!=std::wstring::npos)throw std::invalid_argument("書き出し先のパスが不正です。");
    return std::filesystem::weakly_canonical(std::filesystem::absolute(p));
}
struct Less {bool operator()(const std::wstring& a,const std::wstring& b)const{return CompareStringOrdinal(a.c_str(),int(a.size()),b.c_str(),int(b.size()),TRUE)==CSTR_LESS_THAN;}};
bool same(const std::filesystem::path& a,const std::filesystem::path& b){Less less;return !less(a.native(),b.native())&&!less(b.native(),a.native());}
std::wstring nativePath(const std::filesystem::path& path){auto text=path.wstring();if(text.starts_with(L"\\\\?\\"))return text;if(text.starts_with(L"\\\\"))return L"\\\\?\\UNC\\"+text.substr(2);return L"\\\\?\\"+text;}
bool entryExists(const std::filesystem::path& path){
    if(GetFileAttributesW(nativePath(path).c_str())!=INVALID_FILE_ATTRIBUTES)return true;
    const auto error=GetLastError();if(error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND)return false;
    check(HRESULT_FROM_WIN32(error),"出力先の存在を確認できません。");return true;
}
void protect(const std::filesystem::path& output,std::span<const std::filesystem::path> inputs){const auto key=normalized(output);for(const auto& p:inputs)if(!p.empty()&&same(key,normalized(p)))throw std::invalid_argument("入力元への一括書き出しはできません。");}
std::wstring stem(const BatchExportSource& source){
    auto name=source.input.empty()?std::format(L"画像-{}",source.id):source.input.stem().wstring();
    for(auto& c:name)if(c<32||std::wstring_view(L"<>:\"/\\|?*").find(c)!=std::wstring_view::npos)c=L'_';
    if(name.size()>120){name.resize(120);if(name.back()>=0xd800&&name.back()<=0xdbff)name.pop_back();}
    while(!name.empty()&&(name.back()==L'.'||name.back()==L' '))name.pop_back();
    if(name.empty()||name==L"."||name==L"..")name=std::format(L"画像-{}",source.id);
    auto base=name.substr(0,name.find(L'.'));for(auto& c:base)if(c>=L'a'&&c<=L'z')c-=L'a'-L'A';
    if(base==L"CON"||base==L"PRN"||base==L"AUX"||base==L"NUL"||base==L"CONIN$"||base==L"CONOUT$"||
       (base.size()==4&&(base.starts_with(L"COM")||base.starts_with(L"LPT"))&&std::wstring_view(L"123456789¹²³").find(base[3])!=std::wstring_view::npos))name=L"_"+name;
    return name;
}
}
BatchExportPlan planBatchJpegExport(const std::filesystem::path& directory,std::span<const BatchExportSource> sources,std::stop_token stop){
    checkCancellation(stop);BatchExportPlan result;result.directory=normalized(directory);
    if(!std::filesystem::is_directory(result.directory))throw std::invalid_argument("存在する出力フォルダーを選択してください。");
    std::set<uint64_t> ids;std::set<std::wstring,Less> reserved;
    for(const auto& s:sources){if(!s.id||!ids.insert(s.id).second)throw std::invalid_argument("書き出し対象の文書IDが不正です。");if(!s.input.empty()){auto p=normalized(s.input);reserved.insert(p.native());result.protectedInputs.push_back(std::filesystem::absolute(s.input).lexically_normal());}}
    for(const auto& s:sources){if(!s.selected)continue;checkCancellation(stop);const auto base=stem(s);bool found{};
        for(unsigned suffix=1;suffix<=100000;++suffix){checkCancellation(stop);auto name=suffix==1?base+L".jpg":std::format(L"{} ({}).jpg",base,suffix);auto candidate=result.directory/name;
            if(!reserved.contains(candidate.native())&&!entryExists(candidate)){reserved.insert(candidate.native());result.items.push_back({s.id,std::move(candidate)});found=true;break;}}
        if(!found)throw std::length_error("利用できる連番の出力名がありません。");
    }
    if(result.items.empty())throw std::invalid_argument("書き出す画像を選択してください。");return result;
}
BatchExportFile::BatchExportFile(const BatchExportPlan& plan,size_t index):inputs_(plan.protectedInputs){
    const auto& item=plan.items.at(index);
    if(!item.id||!item.output.is_absolute()||item.output.filename().empty()||item.output.native().find(L'\0')!=std::wstring::npos)throw std::invalid_argument("書き出し計画が不正です。");
    output_=normalized(item.output);
    if(!same(output_.parent_path(),normalized(plan.directory))||!isJpegPath(output_)||output_.filename().native().find(L':')!=std::wstring::npos)throw std::invalid_argument("書き出し先が計画のフォルダーと一致しません。");
    protect(output_,inputs_);if(entryExists(output_))throw std::runtime_error("出力名が他のファイルと競合しました。計画を作り直してください。");
    GUID id{};check(CoCreateGuid(&id),"一括出力の一時名を作成できません。");wchar_t text[40]{};StringFromGUID2(id,text,40);temporary_=output_.parent_path()/(std::wstring(L".aldibas-export-")+text+L".tmp");
    file_=CreateFileW(nativePath(temporary_).c_str(),GENERIC_WRITE|DELETE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file_==INVALID_HANDLE_VALUE)check(HRESULT_FROM_WIN32(GetLastError()),"一括出力の一時ファイルを作成できません。");
}
BatchExportFile::~BatchExportFile(){if(file_!=INVALID_HANDLE_VALUE){if(!committed_){FILE_DISPOSITION_INFO info{TRUE};SetFileInformationByHandle(file_,FileDispositionInfo,&info,sizeof(info));}CloseHandle(file_);}}
void BatchExportFile::commit(std::stop_token stop){
    if(committed_)throw std::logic_error("書き出しはすでに確定しています。");checkCancellation(stop);protect(output_,inputs_);
    auto flushed=FlushFileBuffers(file_);
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
    flushed=testBatchOutput(4,flushed);
#endif
    if(!flushed)check(HRESULT_FROM_WIN32(GetLastError()),"一括出力をディスクへ反映できません。");
    const auto name=nativePath(output_);const auto size=offsetof(FILE_RENAME_INFO,FileName)+(name.size()+1)*sizeof(wchar_t);
    std::vector<BYTE> buffer(size);auto* info=reinterpret_cast<FILE_RENAME_INFO*>(buffer.data());info->ReplaceIfExists=FALSE;info->RootDirectory=nullptr;info->FileNameLength=DWORD(name.size()*sizeof(wchar_t));std::memcpy(info->FileName,name.c_str(),(name.size()+1)*sizeof(wchar_t));
    checkCancellation(stop);
    if(!SetFileInformationByHandle(file_,FileRenameInfo,info,DWORD(size)))check(HRESULT_FROM_WIN32(GetLastError()),"一括出力を確定できません。既存ファイルは上書きしません。");
    committed_=true;
}
}

#include "io/OwnedTemporaryFile.h"
#include "core/BackgroundJob.h"
#include <fstream>
#include <cstdio>

using namespace aldibas;
namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
void write(const std::filesystem::path& path,const std::string& data){
    std::ofstream stream(path,std::ios::binary);stream<<data;require(bool(stream),"fixture write");
}
std::string bytes(const std::filesystem::path& path){
    std::ifstream stream(path,std::ios::binary);return {std::istreambuf_iterator<char>(stream),{}};
}
void encode(OwnedTemporaryFile& file){
    HANDLE writer{};
    require(DuplicateHandle(GetCurrentProcess(),file.handle(),GetCurrentProcess(),&writer,0,FALSE,DUPLICATE_SAME_ACCESS)!=FALSE,"writer duplicate");
    DWORD written{};
    const auto success=WriteFile(writer,"prepared",8,&written,nullptr) && written==8 && FlushFileBuffers(writer);
    const auto closed=CloseHandle(writer);
    require(success && closed,"writer failure");
}
BY_HANDLE_FILE_INFORMATION identity(HANDLE handle){
    BY_HANDLE_FILE_INFORMATION info{};
    require(GetFileInformationByHandle(handle,&info)!=FALSE,"file identity");return info;
}
template<class F>void rejects(F operation,const char* message){
    bool failed{};try{operation();}catch(const std::exception&){failed=true;}require(failed,message);
}
void run(const std::filesystem::path& folder){
    const auto temporary=folder/L"候補.tmp",destination=folder/L"保存先.ini";
    write(temporary,"collision");
    rejects([&]{OwnedTemporaryFile file(temporary);},"collision accepted");
    require(bytes(temporary)=="collision","collision deleted");
    std::filesystem::remove(temporary);
    {OwnedTemporaryFile file(temporary);encode(file);}
    require(!std::filesystem::exists(temporary),"abandoned file leaked");
    write(destination,"original");
    {
        OwnedTemporaryFile file(temporary);encode(file);
        const auto before=identity(file.handle());
        require(!DeleteFileW(temporary.c_str()),"temporary deletion permitted");
        require(!MoveFileExW(temporary.c_str(),(folder/L"stolen.tmp").c_str(),0),"temporary rename permitted");
        auto writer=CreateFileW(temporary.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(writer!=INVALID_HANDLE_VALUE)CloseHandle(writer);
        require(writer==INVALID_HANDLE_VALUE,"unrelated writer permitted");
        file.publish(destination,FilePublishPolicy::ReplaceExisting);
        const auto after=identity(file.handle());
        require(before.dwVolumeSerialNumber==after.dwVolumeSerialNumber && before.nFileIndexHigh==after.nFileIndexHigh &&
            before.nFileIndexLow==after.nFileIndexLow,"publish changed file identity");
        require(file.published() && !std::filesystem::exists(temporary),"publish left temporary");
        rejects([&]{file.publish(folder/L"second.ini",FilePublishPolicy::ReplaceExisting);},"duplicate publication");
    }
    require(bytes(destination)=="prepared" && !std::filesystem::exists(folder/L"second.ini"),"wrong published bytes");
    {
        OwnedTemporaryFile file(temporary);encode(file);
        write(destination,"competitor");
        rejects([&]{file.publish(destination,FilePublishPolicy::PreserveExisting);},"competition overwritten");
        require(!file.published() && bytes(destination)=="competitor","failed preserve changed target");
    }
    require(!std::filesystem::exists(temporary),"collision cleanup leaked");
    {
        OwnedTemporaryFile file(temporary);encode(file);
        auto lock=CreateFileW(destination.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
        require(lock!=INVALID_HANDLE_VALUE,"destination lock");
        bool failed{};
        try{file.publish(destination,FilePublishPolicy::ReplaceExisting);}catch(const std::exception&){failed=true;}
        CloseHandle(lock);
        require(failed && !file.published() && bytes(destination)=="competitor","failed replacement damaged target");
        file.publish(destination,FilePublishPolicy::ReplaceExisting);
    }
    require(bytes(destination)=="prepared","retry failed");
    {
        OwnedTemporaryFile file(temporary);encode(file);
        std::stop_source stop;stop.request_stop();
        bool cancelled{};
        try{file.publish(folder/L"cancel.ini",FilePublishPolicy::PreserveExisting,stop.get_token());}
        catch(const OperationCancelled&){cancelled=true;}
        require(cancelled && !file.published() && !std::filesystem::exists(folder/L"cancel.ini"),"cancel published");
    }
    require(!std::filesystem::exists(temporary),"cancel leaked");
    {
        OwnedTemporaryFile file(temporary);encode(file);
        file.publish(folder/L"new.ini",FilePublishPolicy::PreserveExisting);
    }
    require(bytes(folder/L"new.ini")=="prepared","new publication failed");
    rejects([&]{OwnedTemporaryFile file(L"relative.tmp");},"relative path accepted");
}
}
int wmain(){
    try{
        const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-owned-temp-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code error;std::filesystem::remove_all(path,error);}}cleanup{folder};
        run(folder);return 0;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());return 1;}
}

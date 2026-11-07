#include "io/OwnedTemporaryFile.h"
#include "io/HandleStream.h"
#include <wrl/client.h>
#include <fstream>
#include <cstdio>
using namespace aldibas;
using Microsoft::WRL::ComPtr;
namespace {void require(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}}
int wmain(){
    try{
        const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-stream-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{folder};
        const auto temporary=folder/L"candidate.tmp",target=folder/L"output.bin";
        {
            OwnedTemporaryFile file(temporary,true);
            ComPtr<IStream> stream;require(SUCCEEDED(createHandleStream(file.handle(),&stream)),"create stream");
            ULONG count{};require(SUCCEEDED(stream->Write("abcdef",6,&count)) && count==6,"write");
            LARGE_INTEGER offset{};require(SUCCEEDED(stream->Seek(offset,STREAM_SEEK_SET,nullptr)),"seek");
            char data[7]{};require(SUCCEEDED(stream->Read(data,6,&count)) && count==6 && std::string(data)=="abcdef","read");
            ULARGE_INTEGER size{};size.QuadPart=4;require(SUCCEEDED(stream->SetSize(size)),"truncate");
            STATSTG stat{};require(SUCCEEDED(stream->Stat(&stat,STATFLAG_NONAME)) && stat.cbSize.QuadPart==4,"size");
            require(SUCCEEDED(finishHandleStream(stream.Get())),"finish");
            require(!DeleteFileW(temporary.c_str()),"owner lost after stream close");
            require(FlushFileBuffers(file.handle())!=FALSE,"owner flush");
            file.publish(target,FilePublishPolicy::ReplaceExisting);
        }
        std::ifstream f(target,std::ios::binary);std::string result{std::istreambuf_iterator<char>(f),{}};
        require(result=="abcd","published bytes");return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}

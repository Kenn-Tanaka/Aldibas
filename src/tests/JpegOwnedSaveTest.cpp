#include "io/WicImageIO.h"
#include "io/OwnedTemporaryFile.h"
#include "core/BackgroundJob.h"
#include <fstream>
#include <cstdio>
using namespace aldibas;
namespace {
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
int failure=-1,reached=-1;
std::stop_source* cancellation{};
#endif
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::string bytes(const std::filesystem::path& path){std::ifstream f(path,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
}
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
namespace aldibas {
int testBatchOutput(int stage,int result){
    if(stage==1 && cancellation)cancellation->request_stop();
    if(stage!=failure)return result;
    reached=stage;
    if(stage==0)throw std::bad_alloc();
    return stage==1?1:EOF;
}
}
#endif
int wmain(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    struct ComGuard{~ComGuard(){CoUninitialize();}} com;
    try{
        auto folder=std::filesystem::temp_directory_path()/(L"aldibas-jpeg-owned-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{std::filesystem::path path;~Cleanup(){std::error_code e;std::filesystem::remove_all(path,e);}} cleanup{folder};
        WicImageIO io;
        for(int depth:{8,16}){
            auto image=ImageDocument::create(9,7,depth,true).image();
            std::ifstream profile(L"C:/Windows/System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary);
            image.icc.assign(std::istreambuf_iterator<char>(profile),{});
            require(image.icc.size()>128,"ICC fixture");
            image.resolution=ImageResolution{300,150};
            for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*37);
            const auto pixels=image.buffer.pixels;
            auto target=folder/(std::to_wstring(depth)+L".jpg");
            auto reference=folder/(std::to_wstring(depth)+L"-reference.jpg");
            JpegOptions options;options.quality=73;options.background={23,75,131};
            encodeJpeg(reference,image,options);
            io.save(target,image,false,options);
            require(bytes(target)==bytes(reference),"normal JPEG differs");
            const auto original=bytes(target);
#ifdef ALDIBAS_BATCH_OUTPUT_TEST
            {
                auto temporary=folder/L"cancelled.tmp";std::stop_source stop;bool stopped{};
                {
                    OwnedTemporaryFile file(temporary);cancellation=&stop;
                    try{encodeJpegHandle(file.handle(),image,options,stop.get_token());}catch(const OperationCancelled&){stopped=true;}
                    cancellation=nullptr;
                }
                require(stopped && stop.stop_requested() && !std::filesystem::exists(temporary) && bytes(target)==original,"JPEG cancellation damaged output");
            }
            for(int stage=0;stage<4;++stage){
                failure=stage;reached=-1;bool injected{};
                try{io.save(target,image,false,options);}catch(const std::exception&){injected=true;}
                failure=-1;
                require(injected && reached==stage && bytes(target)==original,"encoder failure damaged target");
                for(const auto& entry:std::filesystem::directory_iterator(folder))
                    require(entry.path().extension()!=L".tmp","failure leaked temporary");
            }
#endif
            auto lock=CreateFileW(target.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
            require(lock!=INVALID_HANDLE_VALUE,"lock target");
            bool failed{};
            try{io.save(target,image,false,options);}catch(const std::exception&){failed=true;}
            CloseHandle(lock);
            require(failed && bytes(target)==original,"failed save damaged target");
            require(image.buffer.pixels==pixels && image.hasAlpha && image.resolution==ImageResolution{300,150},"source changed");
            for(const auto& entry:std::filesystem::directory_iterator(folder))
                require(entry.path().extension()!=L".tmp","temporary leaked");
            io.save(target,image,false,options);
            require(bytes(target)==original,"retry changed encoding");
        }
        return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}

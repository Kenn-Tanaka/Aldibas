#include "io/WicImageIO.h"
#include <fstream>
#include <cstdio>
using namespace aldibas;
namespace {
int failure=-1,reached=-1;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
std::string bytes(const std::filesystem::path& p){std::ifstream f(p,std::ios::binary);return {std::istreambuf_iterator<char>(f),{}};}
}
namespace aldibas {
HRESULT testHandleStream(int stage,HRESULT result){if(stage==failure){reached=stage;return E_FAIL;}return result;}
}
int wmain(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    struct ComGuard{~ComGuard(){CoUninitialize();}} com;
    try{
        const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-wic-owned-"+std::to_wstring(GetCurrentProcessId()));
        require(std::filesystem::create_directory(folder),"fixture exists");
        struct Cleanup{std::filesystem::path p;~Cleanup(){std::error_code e;std::filesystem::remove_all(p,e);}} cleanup{folder};
        WicImageIO io;
        for(int depth:{8,16})for(const wchar_t* extension:{L".png",L".tif",L".bmp",L".gif"}){
            auto image=ImageDocument::create(9,7,depth,true).image();
            for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*37);
            image.resolution=ImageResolution{300,150};
            const auto path=folder/(std::to_wstring(depth)+extension);
            ImageDocument doc(std::move(image),path);
            doc.adjust({0,0,9,7},10,0);doc.adjust({0,0,9,7},20,0);require(doc.undo(),"redo fixture");
            const auto originalPixels=doc.image().buffer.pixels;
            io.save(path,doc.image());const auto originalFile=bytes(path);
            for(int stage=0;stage<3;++stage){
                failure=stage;reached=-1;bool failed{};
                try{io.save(path,doc.image());}catch(const std::exception&){failed=true;}
                failure=-1;
                require(failed && reached==stage && bytes(path)==originalFile,"failure damaged output");
                require(doc.image().buffer.pixels==originalPixels && doc.canUndo() && doc.canRedo() && doc.dirty(),"failure damaged document");
                for(const auto& e:std::filesystem::directory_iterator(folder))require(e.path().extension()!=L".tmp","temporary leaked");
            }
            auto lock=CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
            require(lock!=INVALID_HANDLE_VALUE,"lock");
            bool failed{};try{io.save(path,doc.image());}catch(const std::exception&){failed=true;}
            CloseHandle(lock);require(failed && bytes(path)==originalFile,"locked target changed");
            io.save(path,doc.image());require(bytes(path)==originalFile,"retry differs");
        }
        return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}
}

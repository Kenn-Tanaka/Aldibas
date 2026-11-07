#include "core/InputLimits.h"
#include "io/WebPInput.h"
#include "ui/Clipboard.h"
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <new>
#include <sstream>
#include <cstdio>

namespace {
bool guardAllocation{},largeAllocation{};
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
}
// Prevent a regression in admission order from allocating a multi-GiB fixture.
void* operator new(size_t size){
    if(guardAllocation && size>1024*1024){largeAllocation=true;throw std::bad_alloc();}
    if(auto memory=std::malloc(size?size:1))return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept {std::free(memory);}
void operator delete(void* memory,size_t) noexcept {std::free(memory);}

using namespace aldibas;
namespace {
void rejected(const std::string& header,uint64_t length,size_t readLimit){
    std::istringstream stream(header);
    bool failed{};
    largeAllocation=false;
    guardAllocation=true;
    try{detail::readWebPInput(stream,length);}
    catch(const std::runtime_error&){failed=true;}
    catch(const std::length_error&){failed=true;}
    catch(...){guardAllocation=false;throw;}
    guardAllocation=false;
    require(failed && !largeAllocation,"input allocated before admission");
    require(stream.rdbuf()->in_avail()>=std::streamsize(header.size()-readLimit),"header read exceeded bound");
}
void webp(const std::filesystem::path& folder){
    std::string header(30,'\0');
    rejected(header,MaxEncodedInputBytes+1,0);
    rejected(header,11,0);
    rejected(header,MaxEncodedInputBytes,30);
    memcpy(header.data(),"RIFF",4);
    memcpy(header.data()+8,"WEBPVP8X",8);
    const uint32_t size=uint32_t(MaxEncodedInputBytes-8);
    memcpy(header.data()+4,&size,4);
    header[16]=10;
    std::fill(header.begin()+24,header.end(),'\xff');
    rejected(header,MaxEncodedInputBytes,30);
    rejected(header,31,30); // RIFF length mismatch.
    header[20]=2; // Animation rejected before whole-file allocation.
    std::fill(header.begin()+24,header.end(),char(0));
    rejected(header,MaxEncodedInputBytes,30);
    WicImageIO io;
    {
        auto image=ImageDocument::create(1,1,8,false).image();
        WebPOptions options;options.lossless=true;
        const auto path=folder/L"tiny.webp";
        io.save(path,image,false,{},1,options);
        require(io.load(path).buffer.pixels==image.buffer.pixels,"tiny lossless WebP rejected");
    }
    for(bool lossless:{false,true})for(bool alpha:{false,true}){
        auto image=ImageDocument::create(9,7,8,alpha).image();
        for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*31);
        if(!alpha)for(size_t i=3;i<image.buffer.pixels.size();i+=4)image.buffer.pixels[i]=255;
        const auto path=folder/(std::to_wstring(lossless)+std::to_wstring(alpha)+L".webp");
        WebPOptions options;options.lossless=lossless;
        io.save(path,image,false,{},1,options);
        const auto output=io.load(path);
        require(output.buffer.width==9 && output.buffer.height==7 && output.hasAlpha==alpha,"valid WebP rejected");
        if(lossless)require(output.buffer.pixels==image.buffer.pixels,"lossless WebP changed");
        std::ifstream file(path,std::ios::binary);
        std::string bytes{std::istreambuf_iterator<char>(file),{}};
        std::istringstream valid(bytes);
        require(detail::readWebPInput(valid,bytes.size()).size()==bytes.size(),"valid admission failed");
        bytes.pop_back();
        std::istringstream truncated(bytes);
        bool failed{};
        try{detail::readWebPInput(truncated,bytes.size()+1);}catch(const std::runtime_error&){failed=true;}
        require(failed,"truncated payload accepted");
    }
}
std::vector<BYTE> dib(){
    BITMAPV5HEADER header{};
    header.bV5Size=124;header.bV5Width=1;header.bV5Height=-1;header.bV5Planes=1;
    header.bV5BitCount=32;header.bV5Compression=BI_BITFIELDS;
    header.bV5RedMask=0xff0000;header.bV5GreenMask=0xff00;header.bV5BlueMask=255;header.bV5AlphaMask=0xff000000;
    std::vector<BYTE> bytes(128);
    memcpy(bytes.data(),&header,124);
    bytes[124]=7;bytes[125]=11;bytes[126]=13;bytes[127]=17;
    return bytes;
}
void clipboard(){
    WicImageIO io;
    auto image=ImageDocument::create(3,2,16,true).image();
    for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=BYTE(i*37);
    ComPtr<IStream> stream;
    check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"fixture");
    io.encodePng(stream.Get(),image);
    HGLOBAL global{};
    check(GetHGlobalFromStream(stream.Get(),&global),"fixture block");
    auto data=static_cast<const BYTE*>(GlobalLock(global));
    std::vector<BYTE> png(data,data+GlobalSize(global));
    GlobalUnlock(global);
    size_t calls{};
    auto pasted=detail::readClipboardImages(io,[&](size_t index,std::optional<DWORD>){
        ++calls;require(index==0,"unneeded lower-priority format requested");
        return detail::ClipboardInput{png,42};
    });
    require(calls==1 && pasted.buffer.pixels==image.buffer.pixels,"PNG priority/precision");
    calls=0;
    pasted=detail::readClipboardImages(io,[&](size_t index,std::optional<DWORD> sequence){
        ++calls;
        if(index)require(sequence==DWORD{42},"fallback lost sequence");
        return detail::ClipboardInput{index?dib():std::vector<BYTE>{1,2,3},42};
    });
    require(calls==2 && pasted.buffer.pixels==std::vector<BYTE>({7,11,13,17}),"DIB fallback failed");
    calls=0;
    bool failed{};
    try{
        detail::readClipboardImages(io,[&](size_t index,std::optional<DWORD>){
            ++calls;
            return detail::ClipboardInput{index?dib():std::vector<BYTE>{1,2,3},index?43ul:42ul};
        });
    }catch(const std::runtime_error&){failed=true;}
    require(failed && calls==2,"mixed clipboard generations accepted");
    calls=0;
    pasted=detail::readClipboardImages(io,[&](size_t index,std::optional<DWORD>){
        ++calls;
        return detail::ClipboardInput{index?dib():std::vector<BYTE>{},index?43ul:42ul,42};
    });
    require(calls==2 && pasted.hasAlpha,"delayed rendering sequence rejected");
    calls=0;
    pasted=detail::readClipboardImages(io,[&](size_t index,std::optional<DWORD>){
        ++calls;
        return detail::ClipboardInput{index==2?dib():std::vector<BYTE>{1,2,3},42};
    });
    require(calls==3 && pasted.hasAlpha,"third-format fallback failed");
    calls=0;failed=false;
    try{
        detail::readClipboardImages(io,[&](size_t,std::optional<DWORD>){
            ++calls;
            return detail::ClipboardInput{{1,2,3},42};
        });
    }catch(const std::runtime_error&){failed=true;}
    require(failed && calls==3,"all-invalid formats accepted");
    calls=0;failed=false;
    try{
        detail::readClipboardImages(io,[&](size_t,std::optional<DWORD>)->detail::ClipboardInput{
            ++calls;throw std::runtime_error("clipboard unavailable");
        });
    }catch(const std::runtime_error&){failed=true;}
    require(failed && calls==1,"capture error triggered another read");
    failed=false;
    try{
        detail::readClipboardImages(io,[](size_t,std::optional<DWORD>)->detail::ClipboardInput{throw std::bad_alloc();});
    }catch(const std::bad_alloc&){failed=true;}
    require(failed,"allocation failure swallowed");
}
}
int wmain(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    const auto folder=std::filesystem::temp_directory_path()/(L"aldibas-admission-"+std::to_wstring(GetCurrentProcessId()));
    try{
        require(std::filesystem::create_directory(folder),"fixture directory exists");
        webp(folder);
        clipboard();
        std::filesystem::remove_all(folder);
        CoUninitialize();
        return 0;
    }catch(const std::exception& error){fprintf(stderr,"%s\n",error.what());CoUninitialize();return 1;}
}

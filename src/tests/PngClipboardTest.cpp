#include "ui/Clipboard.h"
#include <fstream>
#include <cstdio>
#include <stdexcept>
using namespace aldibas;
using Inputs=std::array<std::vector<BYTE>,3>;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
std::vector<BYTE> dib(bool v5) {
    BITMAPV5HEADER h{};h.bV5Size=v5?124:40;h.bV5Width=1;h.bV5Height=-1;h.bV5Planes=1;h.bV5BitCount=v5?32:24;h.bV5Compression=v5?BI_BITFIELDS:BI_RGB;
    h.bV5RedMask=0xff0000;h.bV5GreenMask=0xff00;h.bV5BlueMask=255;h.bV5AlphaMask=0xff000000;
    std::vector<BYTE> data(h.bV5Size+4);memcpy(data.data(),&h,h.bV5Size);
    const BYTE pixel[]{7,11,13,17};memcpy(data.data()+h.bV5Size,pixel,4);return data;
}
void same(const PngImage& a,const PngImage& b){require(a.buffer.width==b.buffer.width && a.buffer.height==b.buffer.height && a.buffer.depth==b.buffer.depth && a.buffer.pixels==b.buffer.pixels && a.hasAlpha==b.hasAlpha && a.icc==b.icc && a.sourcePngIndexed==b.sourcePngIndexed,"file/memory PNG mismatch");}
int wmain(int argc,wchar_t** argv) {
    try {
        if(argc!=4)return 2;check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");WicImageIO io;
        std::ifstream file(argv[2],std::ios::binary);require(bool(file),"source file");
        Inputs inputs;inputs[0]={std::istreambuf_iterator<char>(file),{}};const auto png=inputs[0];
        auto stream=[&]{ComPtr<IStream> s;check(CreateStreamOnHGlobal(nullptr,TRUE,&s),"memory stream");ULONG written{};check(s->Write(png.data(),ULONG(png.size()),&written),"memory write");require(written==png.size(),"short write");check(s->Seek({},STREAM_SEEK_SET,nullptr),"seek");return s;};
        if(std::wstring_view(argv[1])==L"reject") {
            bool bad=false;try{io.load(argv[2]);}catch(const std::runtime_error&){bad=true;}require(bad,"invalid PNG file accepted");
            bad=false;try{io.decode(stream().Get());}catch(const std::runtime_error&){bad=true;}require(bad,"invalid PNG memory accepted");
        } else {
            auto original=io.load(argv[2]);auto memory=io.decode(stream().Get());same(original,memory);
            ImageDocument active(original,L"existing.png");active.transform(Transform::Right90);active.undo();
            const auto revision=active.revision();
            inputs[1]=dib(true);inputs[2]=dib(false);
            auto pasted=detail::decodeClipboardImages(io,inputs);same(original,pasted);
            Inputs onlyPng;onlyPng[0]=png;same(original,detail::decodeClipboardImages(io,onlyPng));
            ImageDocument next(std::move(pasted),{});require(next.path().empty() && !next.canUndo() && !next.canRedo() && next.indexedOptions.png8==original.sourcePngIndexed,"paste document state");
            io.save(argv[3],next.image());
            require(active.image().buffer.pixels==original.buffer.pixels && active.image().icc==original.icc && active.path()==L"existing.png" && active.revision()==revision && active.canRedo() && !active.canUndo() && !active.dirty(),"active document modified");
        }
        inputs[0]=std::wstring_view(argv[1])==L"reject"?png:std::vector<BYTE>{1,2,3};inputs[1]=dib(true);inputs[2]=dib(false);
        auto fallback=detail::decodeClipboardImages(io,inputs);require(fallback.hasAlpha && fallback.buffer.pixels==std::vector<BYTE>({7,11,13,17}),"DIBV5 fallback");
        inputs[1]={1,2,3};fallback=detail::decodeClipboardImages(io,inputs);require(!fallback.hasAlpha && fallback.buffer.pixels==std::vector<BYTE>({7,11,13,255}),"DIB fallback");
        inputs[2].clear();bool rejected=false;try{detail::decodeClipboardImages(io,inputs);}catch(const std::runtime_error&){rejected=true;}require(rejected,"all invalid accepted");
        CoUninitialize();return 0;
    }catch(const std::exception& ex){std::fprintf(stderr,"%s\n",ex.what());return 1;}
}

#include "io/WicImageIO.h"
#include "io/ResolutionMetadata.h"
#include "ui/Clipboard.h"
#include "ui/ImageInfoDialog.h"
#include "core/RotatedCrop.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <cstring>
#include <format>
using namespace aldibas;
namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
void density(const PngImage& image,double x,double y,double tolerance=.03) {
    if (!image.resolution || std::abs(image.resolution->x-x)>tolerance || std::abs(image.resolution->y-y)>tolerance) {
        fprintf(stderr,"density expected %.5f/%.5f actual %.5f/%.5f\n",x,y,image.resolution?image.resolution->x:0,image.resolution?image.resolution->y:0);
        throw std::runtime_error("resolution mismatch");
    }
}
}
int wmain(int argc,wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    try {
        WicImageIO io;
        if (argc==3) {io.save(argv[2],io.load(argv[1]));CoUninitialize();return 0;}
        if (argc==4) {auto image=io.load(argv[1]);if(_wtof(argv[2])==0)require(!image.resolution,"expected unknown");else density(image,_wtof(argv[2]),_wtof(argv[3]));CoUninitialize();return 0;}
        const auto folder=std::filesystem::temp_directory_path()/std::format(L"aldibas-resolution-{}",GetCurrentProcessId());
        std::filesystem::create_directories(folder);
        struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code error;std::filesystem::remove_all(path,error);}} cleanup{folder};
        for (int depth:{8,16}) for (bool alpha:{false,true}) {
            PngImage image{ImageBuffer(11,7,depth),alpha,{}};
            std::fill(image.buffer.pixels.begin(),image.buffer.pixels.end(),std::uint8_t{255});
            image.resolution=ImageResolution{300,150};
            ImageDocument doc(image,{});
            doc.transform(Transform::Right90);density(doc.image(),150,300);
            require(doc.undo(),"undo");density(doc.image(),300,150);
            require(doc.redo(),"redo");density(doc.image(),150,300);
            doc.transform(Transform::Left90);density(doc.image(),300,150);
            require(doc.resize(22,14),"resize");density(doc.image(),300,150);
            require(doc.crop({1,1,10,8}),"crop");density(doc.image(),300,150);
            density(doc.duplicate().image(),300,150);
            density(copySelection(doc.image(),{0,0,3,2}),300,150);
            RotatedCrop crop{{0,0},11,7,0,22,7};
            density(renderRotatedCrop(image,crop),300,150);
            ImageDocument rotated(image,{});require(rotated.rotatedCrop(crop),"rotated crop");density(rotated.image(),300,150);
            require(rotated.undo(),"rotated undo");density(rotated.image(),300,150);
            require(rotated.redo(),"rotated redo");density(rotated.image(),300,150);
            RotatedCrop quarter{{7,0},7,7,90,7,7};ImageDocument square(copySelection(image,{0,0,7,7}),{});
            require(square.rotatedCrop(quarter),"quarter crop");density(square.image(),150,300);
            require(square.undo(),"quarter undo");density(square.image(),300,150);
            ImageDocument patches(image,{});patches.transform(Transform::Right90);
            require(patches.adjust({0,0,3,3},-10,0),"patch");density(patches.image(),150,300);
            require(patches.undo(),"patch undo");density(patches.image(),150,300);
            require(patches.undo(),"turn undo after patch");density(patches.image(),300,150);
            require(patches.redo()&&patches.redo(),"patch redo");density(patches.image(),150,300);
            require(imageInformation(doc).find(L"横 300.00 / 縦 150.00")!=std::wstring::npos,"information density");
            for (const auto ext:{L".png",L".tif",L".jpg",L".bmp",L".webp"}) {
                fwprintf(stderr,L"Checking %s %d/%d\n",ext,depth,int(alpha));
                const auto path=folder/(std::wstring(L"known")+ext);
                io.save(path,image);auto result=io.load(path);density(result,300,150);
                if (std::wstring(ext)==L".png" || std::wstring(ext)==L".tif") require(result.buffer.pixels==image.buffer.pixels,"lossless pixels");
                auto unknown=image;unknown.resolution.reset();io.save(path,unknown);
                require(!io.load(path).resolution,"unknown resolution became known");
            }
            ComPtr<IStream> stream;check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"stream");
            io.encodePng(stream.Get(),image);density(io.decode(stream.Get()),300,150);
            IndexedOptions indexed;indexed.png8=true;
            const auto path=folder/L"indexed.png";io.save(path,image,false,{},1,{},indexed);density(io.load(path),300,150);
            image.resolution.reset();io.save(path,image,false,{},1,{},indexed);require(!io.load(path).resolution,"unknown indexed resolution");
        }
        require(!imageResolution(0,72) && !imageResolution(NAN,72) && !imageResolution(72,INFINITY),"invalid density");
        auto exif=resolutionExif({299.75,149.25});auto d=exifResolution(exif);require(d&&std::abs(d->x-299.75)<.00001&&std::abs(d->y-149.25)<.00001,"EXIF rational");
        for(size_t n=0;n<exif.size();++n) {auto truncated=exif;truncated.resize(n);exifResolution(truncated);}
        auto bad=exif;bad[6+54]=0;bad[6+55]=0;bad[6+56]=0;bad[6+57]=0;require(!exifResolution(bad),"zero denominator");
        auto noUnit=exif;noUnit[6+42]=1;require(!exifResolution(noUnit),"relative resolution");
        std::array<std::vector<BYTE>,3> inputs;
        BITMAPINFOHEADER h{};h.biSize=sizeof(h);h.biWidth=2;h.biHeight=2;h.biPlanes=1;h.biBitCount=24;h.biXPelsPerMeter=11811;h.biYPelsPerMeter=5906;
        inputs[2].resize(sizeof(h)+16);std::memcpy(inputs[2].data(),&h,sizeof(h));density(detail::decodeClipboardImages(io,inputs),300,150);
        h.biXPelsPerMeter=0;std::memcpy(inputs[2].data(),&h,sizeof(h));require(!detail::decodeClipboardImages(io,inputs).resolution,"DIB unknown");
        BITMAPV5HEADER v5{};v5.bV5Size=sizeof(v5);v5.bV5Width=2;v5.bV5Height=-2;v5.bV5Planes=1;v5.bV5BitCount=32;
        v5.bV5XPelsPerMeter=11811;v5.bV5YPelsPerMeter=5906;
        inputs[2].clear();inputs[1].resize(sizeof(v5)+16);std::memcpy(inputs[1].data(),&v5,sizeof(v5));density(detail::decodeClipboardImages(io,inputs),300,150);
        const auto protectedPath=folder/L"protected.png";auto valid=ImageDocument::create(3,2,8,false).image();io.save(protectedPath,valid);
        auto bytes=[&] {std::ifstream file(protectedPath,std::ios::binary);return std::vector<char>(std::istreambuf_iterator<char>(file),{});};
        const auto before=bytes();const auto count=std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{});
        valid.resolution=ImageResolution{1e30,150};bool rejected{};
        try {io.save(protectedPath,valid);} catch(const std::runtime_error&) {rejected=true;}
        require(rejected&&before==bytes(),"invalid resolution overwrote destination");
        require(count==std::distance(std::filesystem::directory_iterator(folder),std::filesystem::directory_iterator{}),"temporary file leaked");
        puts("Resolution IO, document history, crop, information and memory clipboard passed.");
        CoUninitialize();return 0;
    } catch(const std::exception& ex) {fprintf(stderr,"%s\n",ex.what());CoUninitialize();return 1;}
}

#include "io/WicImageIO.h"
#include "ui/AppSettings.h"
#include <cstdio>
#include <cmath>
#include <cstring>
#include <format>
#include <fstream>
using namespace aldibas;
namespace {
void require(bool v,const char* s){if(!v)throw std::runtime_error(s);}
std::vector<BYTE> pixels(IWICBitmapSource* source,int w,int h){std::vector<BYTE> p(size_t(w)*h*4);check(source->CopyPixels(nullptr,w*4,UINT(p.size()),p.data()),"test pixels");return p;}
}
int wmain(int argc,wchar_t** argv){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        WicImageIO io;DisplayCorrection correction{true,{200,50,100}};
        if(argc==3){auto image=io.load(argv[1]);PngImage out{ImageBuffer(image.buffer.width,image.buffer.height,8),image.hasAlpha,{}};auto tile=io.exportTileSrgb(image,{0,0,image.buffer.width,image.buffer.height},false,correction);out.buffer.pixels=pixels(tile.Get(),image.buffer.width,image.buffer.height);io.save(argv[2],out);CoUninitialize();return 0;}
        std::array<BYTE,12> row{16,128,64,128,16,128,64,0,99,99,99,99};auto original=row;
        correctDisplayBgra(row,12,2,1,correction);require(row[0]==16&&row[1]==64&&row[2]==128&&row[3]==128&&row[7]==0&&row[8]==99,"LUT order/alpha/padding");
        auto neutral=original;correctDisplayBgra(neutral,12,2,1,{true,{100,100,100}});require(neutral==original,"neutral identity");
        correctDisplayBgra(neutral,12,2,1,{false,{200,50,100}});require(neutral==original,"disabled identity");
        bool rejected{};try{correctDisplayBgra(row,2,2,1,correction);}catch(const std::exception&){rejected=true;}require(rejected,"invalid stride");
        rejected=false;try{validateDisplayCorrection({false,{0,100,100}});}catch(const std::exception&){rejected=true;}require(rejected,"invalid gamma");
        for(int depth:{8,16})for(bool alpha:{false,true}){
            PngImage image{ImageBuffer(1031,7,depth),alpha,{}};const int unit=depth/8;
            for(int y=0;y<7;++y)for(int x=0;x<1031;++x){unsigned values[]{16u,128u,64u,alpha?(x%3==0?128u:x%3==1?0u:255u):255u};for(int c=0;c<4;++c){auto v=values[c]*(unit==2?257:1);std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*unit,&v,unit);}}
            const auto originalPixels=image.buffer.pixels;
            const auto base=pixels(io.exportTileSrgb(image,{0,0,1031,7},false).Get(),1031,7);
            auto corrected=pixels(io.exportTileSrgb(image,{0,0,1031,7},false,correction).Get(),1031,7);
            for(size_t i=0;i<corrected.size();i+=4){require(std::abs(int(corrected[i])-16)<=1&&std::abs(int(corrected[i+1])-64)<=1&&std::abs(int(corrected[i+2])-128)<=1&&corrected[i+3]==base[i+3],"native depth/alpha conversion");}
            auto premult=pixels(io.exportTileSrgb(image,{0,0,1031,7},true,correction).Get(),1031,7);
            for(size_t i=0;i<premult.size();i+=4)for(int c=0;c<3;++c)require(std::abs(int(premult[i+c])-int(std::lround(corrected[i+c]*corrected[i+3]/255.)))<=1,"gamma must precede premultiplication");
            for(int left:{0,1024}){const int w=std::min(1024,1031-left);auto tile=pixels(io.exportTileSrgb(image,{left,0,left+w,7},false,correction).Get(),w,7);for(int y=0;y<7;++y)require(!std::memcmp(tile.data()+size_t(y)*w*4,corrected.data()+(size_t(y)*1031+left)*4,w*4),"tile continuity");}
            require(pixels(io.exportTileSrgb(image,{0,0,1031,7},false,{true,{100,100,100}}).Get(),1031,7)==base,"WIC neutral identity");
            require(image.buffer.pixels==originalPixels,"display mutated native source");
            ComPtr<IStream> stream;check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"test stream");io.encodePng(stream.Get(),image);auto decoded=io.decode(stream.Get());require(decoded.buffer.pixels==originalPixels,"display affected PNG export");
        }
        const auto path=std::filesystem::temp_directory_path()/std::format(L"display-settings-{}.ini",GetCurrentProcessId());
        struct Cleanup{std::filesystem::path p;~Cleanup(){DeleteFileW(p.c_str());}}cleanup{path};
        for(int version:{1,2}){std::ofstream(path)<<"version="<<version<<"\njpeg.quality=61\n";auto settings=loadAppSettings(path);require(!settings.display.enabled&&settings.display.gamma==std::array<int,3>{100,100,100}&&settings.save.jpeg.quality==61,"legacy settings migration");settings.display=correction;saveAppSettings(path,settings);auto restored=loadAppSettings(path);require(restored.display==correction&&restored.save.jpeg.quality==61,"gamma persistence");}
        std::ofstream(path)<<"version=3\ndisplay.red=401\n";rejected=false;try{loadAppSettings(path);}catch(const std::exception&){rejected=true;}require(rejected,"gamma config validation");
        puts("Display gamma order, alpha, identity, native pixels, tiles, PNG and v1/v2 migration passed.");CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

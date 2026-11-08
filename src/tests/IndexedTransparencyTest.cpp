#include "io/WicImageIO.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
using namespace aldibas;
int wmain(int argc,wchar_t** argv) {
    try {
        if(argc!=2 && argc!=3) return 2;
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
        WicImageIO io;
        if(argc==3){
            for(int depth:{8,16}){
                PngImage image{ImageBuffer(17,9,depth),true,{}};const int unit=depth/8;
                const uint16_t alpha8[]{0,1,127,128,255};const uint16_t alpha16[]{0,1,32767,32768,65535};
                for(int y=0;y<9;++y)for(int x=0;x<17;++x){const uint16_t r=uint16_t((x*31+y*47)%256),g=uint16_t((x*7+y*13+60)%256),b=uint16_t((x*3+y*19+120)%256);const uint16_t a=depth==8?alpha8[(x+y)%5]:alpha16[(x+y)%5];
                    uint16_t samples[]{uint16_t(depth==8?b:b*256+(x*13+y*7)%256),uint16_t(depth==8?g:g*256+(x*11+y*5)%256),uint16_t(depth==8?r:r*256+(x*3+y*17)%256),a};
                    for(int c=0;c<4;++c)memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*unit,&samples[c],unit);}
                ImageDocument doc(image,L"mono-source.png");doc.transform(Transform::FlipH);doc.undo();
                for(int method=0;method<3;++method)for(int threshold:{0,128,255})for(bool keep:{false,true})for(bool gif:{false,true}){
                    IndexedOptions options;options.png8=true;options.monochrome=true;options.dither=method;options.threshold=threshold;options.transparency=keep;
                    auto name=std::to_wstring(depth)+L"-"+std::to_wstring(method)+L"-"+std::to_wstring(threshold)+L"-"+std::to_wstring(keep)+(gif?L".gif":L".png");
                    io.save(std::filesystem::path(argv[1])/name,doc.image(),false,{},1,{},options);
                    if(doc.image().buffer.pixels!=image.buffer.pixels||doc.dirty()||!doc.canRedo()||doc.path()!=L"mono-source.png")throw std::runtime_error("mono export changed document/history");
                }
            }
            CoUninitialize();return 0;
        }
        for(int depth:{8,16}) for(int variant=0;variant<4;++variant) {
            PngImage image{ImageBuffer(257,9,depth),variant!=3,{}};
            const int unit=depth/8; const uint16_t maximum=depth==8?255:65535;
            const uint16_t alpha8[]{0,1,126,127,128,129,254,255};
            const uint16_t alpha16[]{0,1,32766,32767,32768,32769,65534,65535};
            for(int y=0;y<9;++y) for(int x=0;x<257;++x) {
                uint16_t values[]{uint16_t((x*19+y*37)%256),uint16_t((x*11+y*23)%256),uint16_t((x*5+y*7)%256),0};
                if(depth==16) for(int c=0;c<3;++c) values[c]*=257;
                values[3]=variant==1?0:variant==2?maximum:(depth==8?alpha8[(x+y)%8]:alpha16[(x+y)%8]);
                for(int c=0;c<4;++c) memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*unit,&values[c],unit);
            }
            ImageDocument doc(image,L"original.png");
            doc.transform(Transform::Right90); doc.undo(); // keep a live Redo across export
            const auto revision=doc.revision();
            for(int dither=0;dither<3;++dither) for(bool keep:{false,true}) for(bool gif:{false,true}) for(bool interlaced:{false,true}) {
                if(gif && interlaced) continue;
                IndexedOptions options; options.png8=true; options.dither=dither; options.transparency=keep; options.interlaced=interlaced;
                auto name=std::to_wstring(depth)+L"-"+std::to_wstring(variant)+L"-"+std::to_wstring(dither)+L"-"+std::to_wstring(keep)+L"-"+std::to_wstring(interlaced)+(gif?L".gif":L".png");
                try {io.save(std::filesystem::path(argv[1])/name,doc.image(),false,{},1,{},options);}
                catch(...) {std::fwprintf(stderr,L"export: %ls\n",name.c_str()); throw;}
                if(doc.image().buffer.pixels!=image.buffer.pixels || doc.image().hasAlpha!=image.hasAlpha || doc.revision()!=revision || doc.dirty() || doc.canUndo() || !doc.canRedo() || doc.path()!=L"original.png")
                    throw std::runtime_error("export changed document/history");
            }
            if(!doc.redo() || !doc.undo() || doc.image().buffer.pixels!=image.buffer.pixels) throw std::runtime_error("history damaged");
        }
        CoUninitialize(); return 0;
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what());return 1;}
}

#include "io/WicImageIO.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
using namespace aldibas;
int wmain(int argc,wchar_t** argv) {
    try {
        if(argc!=2) return 2;
        check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
        WicImageIO io;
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

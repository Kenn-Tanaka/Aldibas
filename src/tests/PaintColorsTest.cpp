#include "core/PaintColors.h"
#include <cstdio>

using namespace aldibas;
namespace {
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
}
int main() {
    try {
        for(int depth:{8,16}) for(bool alpha:{false,true}) {
            PngImage image{ImageBuffer(3,2,depth),alpha,{}};
            for(int y=0;y<2;++y) for(int x=0;x<3;++x) {
                const unsigned maximum=depth==8?255:65535;
                std::uint16_t values[]{std::uint16_t(maximum-x),std::uint16_t(17+y),std::uint16_t(23+x+y),std::uint16_t(alpha?0:maximum)};
                for(int c=0;c<4;++c) std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),values+c,depth/8);
            }
            const auto original=image.buffer.pixels;
            for(int y=0;y<2;++y) for(int x=0;x<3;++x) {
                auto color=sampleOriginalColor(image,x,y);
                demand(color && color->sample(0,depth)==unsigned(23+x+y) && color->sample(1,depth)==unsigned(17+y) && color->sample(2,depth)==unsigned((depth==8?255:65535)-x),"RGB order / original precision / hidden RGB");
            }
            demand(!sampleOriginalColor(image,-1,0) && !sampleOriginalColor(image,3,0) && !sampleOriginalColor(image,0,-1) && !sampleOriginalColor(image,0,2),"outside sample accepted");
            demand(image.buffer.pixels==original,"eyedropper modified source");
        }
        RgbColor color;
        for(unsigned value=0;value<=65535;++value) {
            color.setSample(0,value,16);
            demand(color.sample(0,16)==value && color.sample(0,8)==(value*255+32767)/65535,"16-bit storage / 8-bit rounding");
        }
        for(unsigned value=0;value<=255;++value) {
            color.setSample(1,value,8);
            demand(color.sample(1,8)==value && color.sample(1,16)==value*257,"8-bit expansion");
        }
        PaintColors colors; const auto defaults=colors;
        colors.foreground={{12345,23456,34567}};
        colors.background={{45678,56789,65534}};
        const auto before=colors; colors.swap(); colors.swap(); demand(colors==before,"swap lost precision");
        colors.reset(); demand(colors==defaults,"reset defaults");
        for(auto values:{std::array<int,3>{3,0,16},{0,256,8},{0,65536,16},{0,0,10}}) {
            try { color.setSample(values[0],values[1],values[2]); demand(false,"invalid colour accepted"); }
            catch(const std::invalid_argument&) {}
        }
        std::puts("paint colors: original RGB, transparent pixels, exact 8/16-bit conversion, swap/reset passed");
        return 0;
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); return 1; }
}

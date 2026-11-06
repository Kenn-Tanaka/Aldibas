#include "DisplayCorrection.h"
#include <cmath>
#include <algorithm>
#include <stdexcept>
#include <cstring>

namespace aldibas {
void validateDisplayCorrection(const DisplayCorrection& s){for(auto g:s.gamma)if(g<10||g>400)throw std::invalid_argument("表示ガンマは0.10～4.00で指定してください。");}
void correctDisplayBgra(std::span<std::uint8_t> data,size_t stride,int width,int height,const DisplayCorrection& s) {
    validateDisplayCorrection(s);
    if(width<0||height<0||size_t(width)>stride/4||(height&&stride>data.size()/size_t(height)))throw std::invalid_argument("表示補正の画素範囲が不正です。");
    if(!s.active())return;
    std::array<std::array<std::uint8_t,256>,3> curves{};
    for(int c=0;c<3;++c)for(int value=0;value<256;++value)curves[c][value]=std::uint8_t(std::clamp(std::lround(std::pow(value/255.,100./s.gamma[c])*255),0l,255l));
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){auto* p=data.data()+size_t(y)*stride+size_t(x)*4;for(int c=0;c<3;++c)p[2-c]=curves[c][p[2-c]];}
}
void DisplayGamma16::apply(std::span<std::uint8_t> data,size_t stride,int width,int height,const DisplayCorrection& s) {
    validateDisplayCorrection(s);
    if(width<0||height<0||size_t(width)>stride/8||(height&&stride>data.size()/size_t(height)))throw std::invalid_argument("高精度表示の画素範囲が不正です。");
    if(!s.active())return;
    if(settings_!=s || curves_[0].empty()) {
        std::array<std::vector<std::uint16_t>,3> next;
        for(int c=0;c<3;++c){next[c].resize(65536);for(int v=0;v<65536;++v)next[c][v]=std::uint16_t(std::clamp(std::lround(std::pow(v/65535.,100./s.gamma[c])*65535),0l,65535l));}
        curves_=std::move(next);settings_=s;
    }
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){auto* p=data.data()+size_t(y)*stride+size_t(x)*8;for(int c=0;c<3;++c){std::uint16_t v{};memcpy(&v,p+2*c,2);v=curves_[c][v];memcpy(p+2*c,&v,2);}}
}
}

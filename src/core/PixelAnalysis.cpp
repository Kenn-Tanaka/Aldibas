#include "PixelAnalysis.h"
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace aldibas {
double luminance(double r,double g,double b) {return .299*r+.587*g+.114*b;}
uint16_t quantizeComponent(double value,int depth) {
    if((depth!=8 && depth!=16) || !std::isfinite(value)) throw std::invalid_argument("成分値または深度が不正です。");
    return uint16_t(std::lround(std::clamp(value,0.0,1.0)*((1u<<depth)-1)));
}
PixelSample inspectPixel(const PngImage& image,int x,int y) {
    const auto& src=image.buffer;
    if(x<0 || y<0 || x>=src.width || y>=src.height) throw std::out_of_range("画像外の座標です。");
    PixelSample result;
    const int unit=src.depth/8; const auto* pixel=src.row(y)+size_t(x)*src.pixelBytes();
    for(int c=0;c<3;++c) std::memcpy(&result.rgba[c],pixel+(2-c)*unit,unit);
    std::memcpy(&result.rgba[3],pixel+3*unit,unit);
    const auto maximum=uint16_t((1u<<src.depth)-1);
    if(!image.hasAlpha) result.rgba[3]=maximum;
    const double inverse=1.0/maximum,r=result.rgba[0]*inverse,g=result.rgba[1]*inverse,b=result.rgba[2]*inverse;
    const auto high=std::max({r,g,b}),low=std::min({r,g,b}),delta=high-low,light=(high+low)/2;
    double hue=0,saturation=0;
    if(delta>0) {
        saturation=std::clamp(delta/(1-std::abs(2*light-1)),0.0,1.0);
        hue=high==r?(g-b)/delta:high==g?(b-r)/delta+2:(r-g)/delta+4;
        hue/=6; hue-=std::floor(hue);
    }
    const double yValue=luminance(r,g,b);
    result.components={r,g,b,hue,light,saturation,yValue,std::clamp(.5+(b-yValue)/1.772,0.0,1.0),std::clamp(.5+(r-yValue)/1.402,0.0,1.0)};
    return result;
}
PngImage channelTile(const PngImage& image,DisplayChannel channel,Rect region) {
    const auto& src=image.buffer;
    if(int(channel)<0 || int(channel)>9 || region.left<0 || region.top<0 || region.right>src.width || region.bottom>src.height || region.right<=region.left || region.bottom<=region.top)
        throw std::invalid_argument("チャンネルまたは表示範囲が不正です。");
    PngImage result{ImageBuffer(region.width(),region.height(),src.depth),image.hasAlpha,channel==DisplayChannel::Normal?image.icc:std::vector<uint8_t>{}};
    for(int y=region.top;y<region.bottom;++y) {
        auto* out=result.buffer.row(y-region.top);
        std::memcpy(out,src.row(y)+size_t(region.left)*src.pixelBytes(),result.buffer.stride());
        if(channel==DisplayChannel::Normal) continue;
        for(int x=region.left;x<region.right;++x,out+=src.pixelBytes()) {
            const auto pixel=inspectPixel(image,x,y);
            const auto value=quantizeComponent(pixel.components[size_t(channel)-1],src.depth);
            for(int c=0;c<3;++c) std::memcpy(out+c*src.depth/8,&value,src.depth/8);
        }
    }
    return result;
}
ImageHistogram::ImageHistogram(const ImageBuffer& image)
    :depth(image.depth),pixels(size_t(image.width)*image.height),width_(image.width),height_(image.height) {
    for(auto& bins:counts) bins.resize(size_t(1)<<depth);
}
void ImageHistogram::advance(const ImageBuffer& image,size_t budget) {
    if(image.width!=width_ || image.height!=height_ || image.depth!=depth) throw std::invalid_argument("集計中の画像が変わりました。");
    const auto end=processed+std::min(budget,pixels-processed);
    const int unit=depth/8; const double inverse=1.0/((1u<<depth)-1);
    for(;processed<end;++processed) {
        const auto* pixel=image.pixels.data()+processed*image.pixelBytes();
        uint16_t rgb[3]{};
        for(int c=0;c<3;++c) {std::memcpy(&rgb[c],pixel+(2-c)*unit,unit); ++counts[c][rgb[c]];}
        ++counts[3][quantizeComponent(luminance(rgb[0]*inverse,rgb[1]*inverse,rgb[2]*inverse),depth)];
    }
}
Counts ImageHistogram::channel(int selection) const {
    if(selection<0 || selection>4) throw std::invalid_argument("ヒストグラムの成分が不正です。");
    if(selection>0) return counts[selection-1];
    Counts total(counts[0].size());
    for(size_t i=0;i<total.size();++i) total[i]=counts[0][i]+counts[1][i]+counts[2][i];
    return total;
}
}

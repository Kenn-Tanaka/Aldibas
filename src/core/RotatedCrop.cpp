#include "RotatedCrop.h"
#include <cmath>
#include <climits>
#include <cstring>
#include <numbers>
#include <stdexcept>

namespace aldibas {
namespace {
std::pair<double,double> axes(double angle) {
    const auto radians=angle*std::numbers::pi/180;
    auto snap=[](double v) { if(std::abs(v)<1e-12) return 0.; if(std::abs(v-1)<1e-12) return 1.; if(std::abs(v+1)<1e-12) return -1.; return v; };
    return {snap(std::cos(radians)),snap(std::sin(radians))};
}
double cubic(double x) {
    x=std::abs(x);
    if(x<1) return 1.5*x*x*x-2.5*x*x+1;
    if(x<2) return -.5*x*x*x+2.5*x*x-4*x+2;
    return 0;
}
void sample(const PngImage& image,double x,double y,std::uint8_t* output) {
    const auto& source=image.buffer;
    const int unit=source.depth/8,maximum=(1<<source.depth)-1;
    const double rx=std::round(x),ry=std::round(y);
    if(std::abs(x-rx)<1e-10 && std::abs(y-ry)<1e-10) {
        const int px=std::clamp(int(rx),0,source.width-1),py=std::clamp(int(ry),0,source.height-1);
        std::memcpy(output,source.row(py)+size_t(px)*source.pixelBytes(),source.pixelBytes()); return;
    }
    const int left=int(std::floor(x)),top=int(std::floor(y));
    double alpha{},premultiplied[3]{},hidden[3]{};
    for(int j=-1;j<=2;++j) for(int i=-1;i<=2;++i) {
        const double weight=cubic(x-(left+i))*cubic(y-(top+j));
        if(weight==0) continue;
        const auto* pixel=source.row(std::clamp(top+j,0,source.height-1))+size_t(std::clamp(left+i,0,source.width-1))*source.pixelBytes();
        std::uint16_t values[4]{};
        for(int c=0;c<4;++c) std::memcpy(&values[c],pixel+c*unit,unit);
        const double a=image.hasAlpha?values[3]:maximum;
        alpha+=weight*a;
        for(int c=0;c<3;++c) { premultiplied[c]+=weight*values[c]*a; hidden[c]+=weight*values[c]; }
    }
    const auto outA=std::uint16_t(std::lround(std::clamp(alpha,0.,double(maximum))));
    for(int c=0;c<4;++c) {
        const auto value=c==3?outA:std::uint16_t(std::lround(std::clamp(outA && alpha>0?premultiplied[c]/alpha:hidden[c],0.,double(maximum))));
        std::memcpy(output+c*unit,&value,unit);
    }
}
}
std::array<CropPoint,4> RotatedCrop::corners() const {
    const auto [c,s]=axes(angle);
    return {origin,CropPoint{origin.x+c*width,origin.y+s*width},CropPoint{origin.x+c*width-s*height,origin.y+s*width+c*height},CropPoint{origin.x-s*height,origin.y+c*height}};
}
bool validRotatedCrop(const RotatedCrop& crop,int width,int height) {
    if(width<1 || height<1 || !std::isfinite(crop.width) || !std::isfinite(crop.height) || !std::isfinite(crop.angle) || crop.width<1 || crop.height<1 || crop.width>double(width)+height || crop.height>double(width)+height || crop.angle< -180 || crop.angle>180 || crop.outputWidth<1 || crop.outputHeight<1) return false;
    for(auto p:crop.corners()) if(!std::isfinite(p.x) || !std::isfinite(p.y) || p.x< -1e-8 || p.y< -1e-8 || p.x>width+1e-8 || p.y>height+1e-8) return false;
    return true;
}
std::optional<RotatedCrop> cropFromThreePoints(const std::array<CropPoint,3>& points,int width,int height) {
    for(auto p:points) if(!std::isfinite(p.x) || !std::isfinite(p.y) || p.x<0 || p.y<0 || p.x>width || p.y>height) return {};
    const double dx=points[1].x-points[0].x,dy=points[1].y-points[0].y,length=std::hypot(dx,dy);
    if(length<1-1e-9) return {};
    const double heightValue=(-dy*(points[2].x-points[1].x)+dx*(points[2].y-points[1].y))/length;
    if(heightValue<1-1e-9 || length>INT_MAX || heightValue>INT_MAX) return {};
    RotatedCrop crop{points[0],std::max(1.,length),std::max(1.,heightValue),std::atan2(dy,dx)*180/std::numbers::pi,int(std::lround(length)),int(std::lround(heightValue))};
    return validRotatedCrop(crop,width,height)?std::optional<RotatedCrop>{crop}:std::nullopt;
}
PngImage renderRotatedCrop(const PngImage& image,const RotatedCrop& crop,int previewWidth,int previewHeight) {
    if(!validRotatedCrop(crop,image.buffer.width,image.buffer.height)) throw std::invalid_argument("3点切り抜きの範囲が不正です。");
    int width=crop.outputWidth,height=crop.outputHeight;
    if(previewWidth>0 && previewHeight>0) {
        const double scale=std::min({1.,double(previewWidth)/width,double(previewHeight)/height});
        width=std::max(1,int(std::lround(width*scale))); height=std::max(1,int(std::lround(height*scale)));
    }
    PngImage result{ImageBuffer(width,height,image.buffer.depth),image.hasAlpha,image.icc};
    const auto [c,s]=axes(crop.angle);
    result.resolution=image.resolution;
    // Resampling keeps the document's density; only exact quarter turns exchange axes.
    if (result.resolution && std::abs(std::abs(std::remainder(crop.angle,180.))-90.)<1e-9)
        std::swap(result.resolution->x,result.resolution->y);
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        const double u=(x+.5)*crop.width/width,v=(y+.5)*crop.height/height;
        sample(image,crop.origin.x+c*u-s*v-.5,crop.origin.y+s*u+c*v-.5,result.buffer.row(y)+size_t(x)*result.buffer.pixelBytes());
    }
    return result;
}
}

#include "ImageGeometry.h"
#include "BackgroundJob.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <climits>
#include <map>
#include <numbers>
#include <stdexcept>
namespace aldibas {
namespace {
using Sample=std::array<double,7>; // A, B*A, G*A, R*A, hidden B,G,R. No intermediate rounding.
constexpr size_t coefficientLimit=16ull*1024*1024,rowLimit=8ull*1024*1024,cacheLimit=32ull*1024*1024;
void validate(Resampling method){if(method<Resampling::Nearest||method>Resampling::Lanczos3)throw std::invalid_argument("補間方式が不正です。");}
double kernel(double x,Resampling method){
    x=std::abs(x);
    if(method==Resampling::Bilinear)return std::max(0.,1-x);
    if(method==Resampling::Bicubic){if(x<1)return 1+x*x*(1.5*x-2.5);if(x<2)return 2+x*(-4+x*(2.5-.5*x));return 0;}
    if(x<1e-12)return 1;
    if(x>=3)return 0;
    const auto p=x*std::numbers::pi;return std::sin(p)/p*std::sin(p/3)/(p/3);
}
Sample decode(const std::uint8_t* p,int depth,bool alpha){
    uint16_t v[4]{};for(int c=0;c<4;++c)memcpy(v+c,p+c*(depth/8),depth/8);
    const double a=alpha?v[3]:((1<<depth)-1);return {a,v[0]*a,v[1]*a,v[2]*a,double(v[0]),double(v[1]),double(v[2])};
}
void encode(const Sample& value,std::uint8_t* p,int depth){
    const double maximum=(1<<depth)-1;
    const auto a=uint16_t(std::lround(std::clamp(value[0],0.,maximum)));
    for(int c=0;c<4;++c){const auto v=c==3?a:uint16_t(std::lround(std::clamp(a&&value[0]>0?value[c+1]/value[0]:value[c+4],0.,maximum)));memcpy(p+c*(depth/8),&v,depth/8);}
}
void accumulate(Sample& out,const Sample& in,double weight){for(int c=0;c<7;++c)out[c]+=weight*in[c];}
PngImage output(const PngImage& source,int width,int height){PngImage r{ImageBuffer(width,height,source.buffer.depth),source.hasAlpha,source.icc};r.resolution=source.resolution;return r;}
struct Tap {int index;double weight;};
using Axis=std::vector<std::vector<Tap>>;
Axis coefficients(int input,int count,Resampling method,size_t& bytes,std::stop_token stop){
    const double step=double(input)/count,scale=std::max(1.,step),radius=scale*(method==Resampling::Bilinear?1:method==Resampling::Bicubic?2:3);
    if(size_t(count)>coefficientLimit/sizeof(std::vector<Tap>)||2*radius+3>coefficientLimit/sizeof(Tap))throw std::length_error("補間係数が作業メモリ上限を超えます。");
    if(bytes+size_t(count)*sizeof(std::vector<Tap>)>coefficientLimit)throw std::length_error("補間係数が作業メモリ上限を超えます。");
    bytes+=size_t(count)*sizeof(std::vector<Tap>);Axis result(count);
    for(int x=0;x<count;++x){
        checkCancellation(stop);const double center=(x+.5)*step-.5;
        const int64_t first=int64_t(std::ceil(center-radius)),last=int64_t(std::floor(center+radius));
        auto& taps=result[x];double total{};
        // Reserve a conservative bound so capacity and retained coefficients share a limit.
        const auto capacity=size_t(last-first+1);
        if(capacity>(coefficientLimit-bytes)/sizeof(Tap))throw std::length_error("補間係数が作業メモリ上限を超えます。");
        taps.reserve(capacity);bytes+=capacity*sizeof(Tap);
        for(auto i=first;i<=last;++i){if((i-first)%1024==0)checkCancellation(stop);auto w=kernel((double(i)-center)/scale,method);if(w==0)continue;const int index=int(std::clamp<int64_t>(i,0,input-1));if(!taps.empty()&&taps.back().index==index)taps.back().weight+=w;else taps.push_back({index,w});total+=w;}
        if(std::abs(total)<1e-12)throw std::runtime_error("補間係数を正規化できません。");
        for(auto& tap:taps)tap.weight/=total;
    }
    return result;
}
// Existing area-coverage resize, retained byte-for-byte apart from stop checks.
struct Footprint {double left,right;};
Footprint footprint(int index,int input,int count){double step=double(input)/count,center=(index+.5)*step,radius=std::max(1.,step)/2;return {std::max(0.,center-radius),std::min(double(input),center+radius)};}
template<class T>void smoothResize(const ImageBuffer& src,ImageBuffer& dst,std::stop_token stop){
    for(int y=0;y<dst.height;++y){checkCancellation(stop);auto fy=footprint(y,src.height,dst.height);
        for(int x=0;x<dst.width;++x){if(x%256==0)checkCancellation(stop);auto fx=footprint(x,src.width,dst.width);double alpha{},weight{},rgb[3]{},hidden[3]{};
            for(int iy=int(fy.left);iy<fy.right;++iy){checkCancellation(stop);double wy=std::min(fy.right,iy+1.)-std::max(fy.left,double(iy));
                for(int ix=int(fx.left);ix<fx.right;++ix){if(ix%1024==0)checkCancellation(stop);double w=wy*(std::min(fx.right,ix+1.)-std::max(fx.left,double(ix)));T pixel[4];memcpy(pixel,src.row(iy)+size_t(ix)*sizeof(pixel),sizeof(pixel));weight+=w;alpha+=w*pixel[3];for(int c=0;c<3;++c){rgb[c]+=w*pixel[3]*pixel[c];hidden[c]+=w*pixel[c];}}
            }
            T value[4];for(int c=0;c<3;++c)value[c]=T(std::lround(alpha>0?rgb[c]/alpha:hidden[c]/weight));value[3]=T(std::lround(alpha/weight));memcpy(dst.row(y)+size_t(x)*sizeof(value),value,sizeof(value));
        }
    }
}
std::pair<double,double> axes(double angle){const double t=angle*std::numbers::pi/180;auto snap=[](double v){if(std::abs(v)<1e-12)return 0.;if(std::abs(v-1)<1e-12)return 1.;if(std::abs(v+1)<1e-12)return -1.;return v;};return {snap(std::cos(t)),snap(std::sin(t))};}
}
double normalizedRotation(double angle){if(!std::isfinite(angle)||angle< -360||angle>360)throw std::invalid_argument("角度は−360～360度で指定してください。");double value=std::remainder(angle,360.);const auto cardinal=std::round(value/90)*90;if(std::abs(value-cardinal)<1e-10)value=cardinal;return value;}
GeometrySize rotationSize(int width,int height,double angle){
    if(width<1||height<1)throw std::invalid_argument("画像の寸法が不正です。");const auto [c,s]=axes(normalizedRotation(angle));const auto w=std::ceil(width*std::abs(c)+height*std::abs(s)),h=std::ceil(width*std::abs(s)+height*std::abs(c));
    if(w>INT_MAX||h>INT_MAX)throw std::length_error("回転後の寸法が上限を超えます。");return {int(w),int(h)};
}
PngImage renderResize(const PngImage& source,int width,int height,Resampling method,std::stop_token stop){
    validate(method);checkCancellation(stop);if(width<1||height<1)throw std::invalid_argument("幅と高さには正の整数を指定してください。");const auto& b=source.buffer;
    if(method==Resampling::Nearest||method==Resampling::Smooth||(width==b.width&&height==b.height)){
        auto result=output(source,width,height);
        if(method==Resampling::Smooth&&(width!=b.width||height!=b.height)){if(b.depth==8)smoothResize<uint8_t>(b,result.buffer,stop);else smoothResize<uint16_t>(b,result.buffer,stop);}
        else for(int y=0;y<height;++y){checkCancellation(stop);const int sy=int((2LL*y+1)*b.height/(2LL*height));for(int x=0;x<width;++x){if(x%1024==0)checkCancellation(stop);const int sx=int((2LL*x+1)*b.width/(2LL*width));memcpy(result.buffer.row(y)+size_t(x)*b.pixelBytes(),b.row(sy)+size_t(sx)*b.pixelBytes(),b.pixelBytes());}}
        checkCancellation(stop);return result;
    }
    const size_t rowBytes=size_t(width)*sizeof(Sample);if(rowBytes>rowLimit)throw std::length_error("補間行が作業メモリ上限を超えます。");
    size_t bytes{};auto horizontal=coefficients(b.width,width,method,bytes,stop),vertical=coefficients(b.height,height,method,bytes,stop);
    auto result=output(source,width,height);std::vector<Sample> accumulator(width);std::map<int,std::vector<Sample>> rows;
    const auto capacity=std::max<size_t>(1,std::min<size_t>(64,cacheLimit/rowBytes));
    for(int y=0;y<height;++y){checkCancellation(stop);std::fill(accumulator.begin(),accumulator.end(),Sample{});
        for(const auto& vy:vertical[y]){
            checkCancellation(stop);auto found=rows.find(vy.index);
            if(found==rows.end()){
                std::vector<Sample> row;if(rows.size()>=capacity){auto oldest=rows.begin();row=std::move(oldest->second);rows.erase(oldest);}else row.resize(width);
                for(int x=0;x<width;++x){if(x%128==0)checkCancellation(stop);Sample value{};for(const auto& hx:horizontal[x])accumulate(value,decode(b.row(vy.index)+size_t(hx.index)*b.pixelBytes(),b.depth,source.hasAlpha),hx.weight);row[x]=value;}
                found=rows.emplace(vy.index,std::move(row)).first;
            }
            for(int x=0;x<width;++x){if(x%1024==0)checkCancellation(stop);accumulate(accumulator[x],found->second[x],vy.weight);}
        }
        for(int x=0;x<width;++x){if(x%1024==0)checkCancellation(stop);encode(accumulator[x],result.buffer.row(y)+size_t(x)*b.pixelBytes(),b.depth);}
    }
    checkCancellation(stop);return result;
}
PngImage renderRotation(const PngImage& source,const RotationOptions& options,std::stop_token stop){
    checkCancellation(stop);if(options.method!=Resampling::Nearest&&options.method!=Resampling::Bilinear&&options.method!=Resampling::Bicubic)throw std::invalid_argument("回転の補間方式が不正です。");
    const auto angle=normalizedRotation(options.angle);const auto& b=source.buffer;const auto size=rotationSize(b.width,b.height,angle);auto result=output(source,size.width,size.height);
    if(std::abs(std::remainder(angle,90.))<1e-10){
        if(std::abs(angle)==90&&result.resolution)std::swap(result.resolution->x,result.resolution->y);
        for(int y=0;y<size.height;++y){checkCancellation(stop);for(int x=0;x<size.width;++x){if(x%1024==0)checkCancellation(stop);int sx=x,sy=y;if(angle==90){sx=y;sy=b.height-1-x;}else if(angle== -90){sx=b.width-1-y;sy=x;}else if(std::abs(angle)==180){sx=b.width-1-x;sy=b.height-1-y;}memcpy(result.buffer.row(y)+size_t(x)*b.pixelBytes(),b.row(sy)+size_t(sx)*b.pixelBytes(),b.pixelBytes());}}
        checkCancellation(stop);return result;
    }
    result.hasAlpha=source.hasAlpha||options.transparent;std::uint8_t background[8]{};const int unit=b.depth/8,maximum=(1<<b.depth)-1;
    for(int c=0;c<4;++c){uint16_t value=uint16_t(c==3?(options.transparent?0:maximum):(b.depth==16?options.background[2-c]:(options.background[2-c]+128)/257));memcpy(background+c*unit,&value,unit);}
    const auto bg=decode(background,b.depth,true);const auto [cosine,sine]=axes(angle);
    auto pixel=[&](int x,int y){return x<0||y<0||x>=b.width||y>=b.height?bg:decode(b.row(y)+size_t(x)*b.pixelBytes(),b.depth,source.hasAlpha);};
    for(int y=0;y<size.height;++y){checkCancellation(stop);for(int x=0;x<size.width;++x){if(x%128==0)checkCancellation(stop);const double dx=x+.5-size.width/2.,dy=y+.5-size.height/2.;const double sx=cosine*dx+sine*dy+b.width/2.-.5,sy=-sine*dx+cosine*dy+b.height/2.-.5;auto* dst=result.buffer.row(y)+size_t(x)*b.pixelBytes();
        if(options.method==Resampling::Nearest){int ix=int(std::floor(sx+.5)),iy=int(std::floor(sy+.5));if(ix<0||iy<0||ix>=b.width||iy>=b.height)memcpy(dst,background,b.pixelBytes());else memcpy(dst,b.row(iy)+size_t(ix)*b.pixelBytes(),b.pixelBytes());continue;}
        const int left=int(std::floor(sx)),top=int(std::floor(sy));const int first=options.method==Resampling::Bilinear?0:-1,last=options.method==Resampling::Bilinear?1:2;Sample value{};
        for(int j=first;j<=last;++j)for(int i=first;i<=last;++i)accumulate(value,pixel(left+i,top+j),kernel(sx-left-i,options.method)*kernel(sy-top-j,options.method));
        encode(value,dst,b.depth);
    }}
    checkCancellation(stop);return result;
}
}

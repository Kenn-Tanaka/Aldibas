#include "ResolutionMetadata.h"
#include <cmath>
#include <algorithm>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace aldibas {
std::optional<ImageResolution> imageResolution(double x,double y) {
    if (!std::isfinite(x) || !std::isfinite(y) || x<=0 || y<=0) return {};
    return ImageResolution{x,y};
}
std::uint32_t resolutionInteger(double value,double scale,std::uint32_t maximum) {
    const double scaled=std::round(value*scale);
    if (!std::isfinite(scaled) || scaled<1 || scaled>maximum)
        throw std::runtime_error("この保存形式では印刷解像度を表現できません。");
    return static_cast<std::uint32_t>(scaled);
}
std::optional<ImageResolution> exifResolution(std::span<const std::uint8_t> data) {
    if (data.size()>=6 && std::memcmp(data.data(),"Exif\0\0",6)==0) data=data.subspan(6);
    if (data.size()<8) return {};
    const bool little=data[0]=='I' && data[1]=='I';
    if (!little && !(data[0]=='M' && data[1]=='M')) return {};
    auto read=[&](size_t p,int n)->std::uint32_t {
        if (p>data.size() || size_t(n)>data.size()-p) return 0;
        std::uint32_t value{};
        for (int i=0;i<n;++i) value|=std::uint32_t(data[p+i])<<(8*(little?i:n-1-i));
        return value;
    };
    if (read(2,2)!=42) return {};
    const size_t offset=read(4,4);
    if (offset<8 || offset>data.size() || data.size()-offset<2) return {};
    const auto count=read(offset,2);
    if (count>(data.size()-offset-2)/12) return {};
    double x{},y{};unsigned unit{};
    for (unsigned i=0;i<count;++i) {
        const auto p=offset+2+size_t(i)*12;
        const auto tag=read(p,2),type=read(p+2,2);
        if (read(p+4,4)!=1) continue;
        if (tag==296 && type==3) unit=read(p+8,2);
        if ((tag==282 || tag==283) && type==5) {
            const size_t r=read(p+8,4);
            if (r<8 || r>data.size() || data.size()-r<8) continue;
            const auto denominator=read(r+4,4);
            const double value=denominator?double(read(r,4))/denominator:0;
            (tag==282?x:y)=value;
        }
    }
    if (unit!=2 && unit!=3) return {};
    return imageResolution(x*(unit==3?2.54:1),y*(unit==3?2.54:1));
}
std::vector<std::uint8_t> resolutionExif(ImageResolution value) {
    if (!imageResolution(value.x,value.y)) throw std::runtime_error("印刷解像度が不正です。");
    // Small canonical IFD: density only, no stale Orientation or thumbnail.
    std::vector<std::uint8_t> data(6+8+2+3*12+4+16);
    std::memcpy(data.data(),"Exif\0\0II",8);
    auto put=[&](size_t p,std::uint32_t v,int n) {for (int i=0;i<n;++i) data[6+p+i]=std::uint8_t(v>>(8*i));};
    put(2,42,2);put(4,8,4);put(8,3,2);
    for (int i=0;i<3;++i) {
        const size_t p=10+12*i;
        put(p,i==2?296:282+i,2);put(p+2,i==2?3:5,2);put(p+4,1,4);
        put(p+8,i==2?2:50+8*i,i==2?2:4);
    }
    for (int i=0;i<2;++i) {
        const double v=i?value.y:value.x;
        double denominator=1000000;
        while (v*denominator>UINT32_MAX && denominator>1) denominator/=10;
        put(50+8*i,resolutionInteger(v,denominator,UINT32_MAX),4);
        put(54+8*i,std::uint32_t(denominator),4);
    }
    return data;
}
}

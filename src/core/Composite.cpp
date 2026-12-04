#include "Composite.h"
#include <cmath>
#include <cstring>
#include <limits>
#include <climits>
#include <stdexcept>

namespace aldibas {
Rect compositeBounds(const PngImage& d,const PngImage& s,const CompositeOptions& o) {
    if(d.buffer.depth!=s.buffer.depth || d.icc!=s.icc)
        throw std::invalid_argument("合成設定または合成元の色空間・深度が一致しません。");
    return compositeBounds(d,GeometrySize{s.buffer.width,s.buffer.height},o);
}
Rect compositeBounds(const PngImage& d,GeometrySize sourceSize,const CompositeOptions& o) {
    if(o.opacity<0 || o.opacity>100 || int(o.mode)<0 || int(o.mode)>6 ||
       sourceSize.width<1 || sourceSize.height<1)
        throw std::invalid_argument("合成設定または合成元の寸法が不正です。");
    if(!o.expand || !o.opacity || o.mask.active() || o.mask.raster) return {0,0,d.buffer.width,d.buffer.height};
    const auto l=std::min<int64_t>(0,o.x),t=std::min<int64_t>(0,o.y);
    const auto r=std::max<int64_t>(d.buffer.width,int64_t(o.x)+sourceSize.width);
    const auto b=std::max<int64_t>(d.buffer.height,int64_t(o.y)+sourceSize.height);
    constexpr int64_t cap=2ll*1024*1024*1024;
    if(r>INT_MAX || b>INT_MAX || r-l>INT_MAX || b-t>INT_MAX ||
       (r-l)*d.buffer.pixelBytes()>cap/(b-t))
        throw std::length_error("合成後の画像が展開上限（2 GiB）を超えます。");
    return {int(l),int(t),int(r),int(b)};
}

namespace {
int nearestIndex(int index,int sourceLength,int resizedLength) {
    return int((2LL*index+1)*sourceLength/(2LL*resizedLength));
}
template<bool Preview>
PngImage blendTile(const PngImage& d,const PngImage& s,const CompositeOptions& o,Rect bounds,Rect r,
                   GeometrySize sourceSize,GeometrySize raster) {
    if(r.left<bounds.left || r.top<bounds.top || r.right>bounds.right || r.bottom>bounds.bottom || r.right<=r.left || r.bottom<=r.top)
        throw std::invalid_argument("合成プレビューの範囲が不正です。");
    if constexpr(!Preview) raster={r.width(),r.height()};
    const bool expanded=bounds.left!=0 || bounds.top!=0 || bounds.right!=d.buffer.width || bounds.bottom!=d.buffer.height;
    PngImage result{ImageBuffer(raster.width,raster.height,d.buffer.depth),d.hasAlpha || expanded,d.icc};
    const int unit=d.buffer.depth/8,pixelBytes=d.buffer.pixelBytes();
    // Fully opaque normal composition is a row copy. Preserve the same
    // straight-alpha semantics even when an opaque input's alpha bytes are unset.
    if constexpr(!Preview) {
        if(o.mode==BlendMode::Normal && o.opacity==100 && !s.hasAlpha && !o.mask.active() && !o.mask.raster){
            auto setOpaque=[&](uint8_t* start,int count){
                for(int i=0;i<count;++i)std::memset(start+size_t(i)*pixelBytes+3*unit,0xff,unit);
            };
            const int dl=std::max(r.left,0),dr=std::min(r.right,d.buffer.width);
            const auto sl=std::max<int64_t>(r.left,o.x),sr=std::min<int64_t>(r.right,int64_t(o.x)+s.buffer.width);
            for(int y=r.top;y<r.bottom;++y){
                auto* row=result.buffer.row(y-r.top);
                if(y>=0 && y<d.buffer.height && dr>dl){
                    auto* out=row+size_t(dl-r.left)*pixelBytes;
                    std::memcpy(out,d.buffer.row(y)+size_t(dl)*pixelBytes,size_t(dr-dl)*pixelBytes);
                    if(!d.hasAlpha)setOpaque(out,dr-dl);
                }
                const auto sy=int64_t(y)-o.y;
                if(sy>=0 && sy<s.buffer.height && sr>sl){
                    auto* out=row+size_t(sl-r.left)*pixelBytes;
                    std::memcpy(out,s.buffer.row(int(sy))+size_t(sl-o.x)*pixelBytes,size_t(sr-sl)*pixelBytes);
                    setOpaque(out,int(sr-sl));
                }
            }
            return result;
        }
    }
    const double max=d.buffer.depth==16?65535:255;
    auto read=[&](const uint8_t* p,int c){ uint16_t v{}; std::memcpy(&v,p+c*unit,unit); return double(v)/max; };
    auto write=[&](uint8_t* p,int c,double v){ auto n=uint16_t(std::clamp(std::lround(v*max),0l,long(max))); std::memcpy(p+c*unit,&n,unit); };
    for(int py=0;py<raster.height;++py) {
        const int y=r.top+(Preview?nearestIndex(py,r.height(),raster.height):py);
        auto* row=result.buffer.row(py);
        for(int px=0;px<raster.width;++px) {
            const int x=r.left+(Preview?nearestIndex(px,r.width(),raster.width):px);
            auto* out=row+size_t(px)*pixelBytes;
            const bool inside=x>=0 && y>=0 && x<d.buffer.width && y<d.buffer.height;
            if(inside) {
                std::memcpy(out,d.buffer.row(y)+size_t(x)*pixelBytes,pixelBytes);
                if(!d.hasAlpha) write(out,3,1);
            }
            const int64_t sx=int64_t(x)-o.x,sy=int64_t(y)-o.y;
            if(!o.opacity || !o.mask.contains(x,y) || sx<0 || sy<0 || sx>=sourceSize.width || sy>=sourceSize.height) continue;
            const int sampleX=Preview?nearestIndex(int(sx),s.buffer.width,sourceSize.width):int(sx);
            const int sampleY=Preview?nearestIndex(int(sy),s.buffer.height,sourceSize.height):int(sy);
            const auto* from=s.buffer.row(sampleY)+size_t(sampleX)*pixelBytes;
            const double as=(s.hasAlpha?read(from,3):1)*o.opacity/100.0;
            if(as==0) continue; // Preserve hidden RGB and exact destination bytes for a transparent source.
            const double ab=read(out,3),a=as+ab*(1-as);
            for(int c=0;c<3;++c) {
                const double cb=read(out,c),cs=read(from,c);
                double blend=cs;
                switch(o.mode) {
                case BlendMode::Add: blend=std::min(1.0,cb+cs); break;
                case BlendMode::Subtract: blend=std::max(0.0,cb-cs); break;
                case BlendMode::Multiply: blend=cb*cs; break;
                case BlendMode::Difference: blend=std::abs(cb-cs); break;
                case BlendMode::Lighten: blend=std::max(cb,cs); break;
                case BlendMode::Darken: blend=std::min(cb,cs); break;
                default: break;
                }
                write(out,c,((1-as)*ab*cb+(1-ab)*as*cs+ab*as*blend)/a);
            }
            write(out,3,a);
        }
    }
    return result;
}
}
PngImage compositeTile(const PngImage& d,const PngImage& s,const CompositeOptions& o,Rect r) {
    return blendTile<false>(d,s,o,compositeBounds(d,s,o),r,{s.buffer.width,s.buffer.height},{});
}
PngImage compositeResizePreview(const PngImage& d,const PngImage& s,GeometrySize sourceSize,
                               const CompositeOptions& o,Rect r,GeometrySize rasterSize) {
    if(d.buffer.depth!=s.buffer.depth || d.icc!=s.icc)
        throw std::invalid_argument("合成元の色空間・深度が一致しません。");
    return blendTile<true>(d,s,o,compositeBounds(d,sourceSize,o),r,sourceSize,rasterSize);
}

bool ImageDocument::composite(const PngImage& source,const CompositeOptions& options) {
    const auto bounds=compositeBounds(image_,source,options);
    if(!options.opacity) return false;
    const auto& current=image_.buffer;
    const bool expanded=bounds.left!=0 || bounds.top!=0 || bounds.right!=current.width || bounds.bottom!=current.height;
    Rect region=expanded?bounds:Rect{std::max(0,options.x),std::max(0,options.y),
        int(std::min<int64_t>(current.width,int64_t(options.x)+source.buffer.width)),
        int(std::min<int64_t>(current.height,int64_t(options.y)+source.buffer.height))};
    if(options.mask.active() || options.mask.raster) {
        const auto mask=options.mask.raster?options.mask.raster->bounds:options.mask.region;
        region={std::max(region.left,mask.left),std::max(region.top,mask.top),std::min(region.right,mask.right),std::min(region.bottom,mask.bottom)};
    }
    if(region.right<=region.left || region.bottom<=region.top) return false;
    const auto cost=size_t(region.width())*current.pixelBytes()*region.height();
    if(cost>historyLimit_ || (expanded && current.pixels.size()>historyLimit_))
        throw std::length_error("合成に必要なUndo履歴がメモリ上限を超えます。");
    auto result=compositeTile(image_,source,options,region);
    if(!expanded) {
        bool changed=false;
        for(int y=0;y<region.height() && !changed;++y)
            changed=std::memcmp(result.buffer.row(y),current.row(y+region.top)+size_t(region.left)*current.pixelBytes(),result.buffer.stride())!=0;
        if(!changed) return false;
    }
    return commit(std::move(result.buffer),expanded?std::optional<Rect>{}:region,result.hasAlpha);
}
}

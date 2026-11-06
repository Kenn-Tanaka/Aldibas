#pragma once
#include "ImageDocument.h"

namespace aldibas {
inline std::optional<Rect> polygonBounds(std::span<const SelectionPoint> points,int imageWidth,int imageHeight) {
    if (points.size()<3 || points.size()>256 || imageWidth<1 || imageHeight<1) return {};
    for (size_t i=0;i<points.size();++i) {
        const auto p=points[i];
        if (p.x<0 || p.y<0 || p.x>imageWidth || p.y>imageHeight) return {};
        for (size_t j=0;j<i;++j) if (p==points[j]) return {};
    }
    Rect bounds{points[0].x,points[0].y,points[0].x,points[0].y};
    const auto origin=points[0],axis=points[1];
    bool nonCollinear=false;
    for (size_t i=0;i<points.size();++i) {
        const auto p=points[i];
        nonCollinear|=(std::int64_t(axis.x-origin.x)*(p.y-origin.y)-std::int64_t(axis.y-origin.y)*(p.x-origin.x)!=0);
        bounds.left=std::min(bounds.left,p.x); bounds.right=std::max(bounds.right,p.x);
        bounds.top=std::min(bounds.top,p.y); bounds.bottom=std::max(bounds.bottom,p.y);
    }
    if (!nonCollinear || bounds.width()<1 || bounds.height()<1) return {};
    return bounds;
}

inline std::optional<SelectionMask> movePolygonVertex(const SelectionMask& original,size_t index,std::int64_t x,std::int64_t y,int imageWidth,int imageHeight) {
    if (original.raster || original.polygon.size()<3 || original.polygon.size()>256 || index>=original.polygon.size() || x<0 || y<0 || x>imageWidth || y>imageHeight) return {};
    auto points=original.polygon;
    points[index]={int(x),int(y)};
    auto bounds=polygonBounds(points,imageWidth,imageHeight);
    if (!bounds) return {};
    return SelectionMask{*bounds,false,std::move(points)};
}

// Integer image coordinates; the doubled centre avoids accumulating half-pixel rounding.
struct SelectionGeometry {
    int ratioWidth{1},ratioHeight{1};
    std::int64_t centerX2{},centerY2{};
    bool keepRatio{},square{},fixedCenter{};
    void centerFrom(Rect r) { centerX2=std::int64_t(r.left)+r.right; centerY2=std::int64_t(r.top)+r.bottom; }
    void basisFrom(Rect r) { ratioWidth=r.width(); ratioHeight=r.height(); centerFrom(r); }
    std::optional<Rect> resolve(std::array<std::int64_t,4> fields,int changed,int imageWidth,int imageHeight) const {
        auto [x,y,w,h]=fields;
        constexpr auto limit=std::int64_t(INT32_MAX);
        if (x<0 || y<0 || w<1 || h<1 || x>limit || y>limit || w>limit || h>limit) return {};
        if (changed==2 || changed==3) {
            if (square) { if(changed==2) h=w; else w=h; }
            else if (keepRatio) {
                if (ratioWidth<1 || ratioHeight<1) return {};
                if (changed==2) h=std::max<std::int64_t>(1,(w*ratioHeight+ratioWidth/2)/ratioWidth);
                else w=std::max<std::int64_t>(1,(h*ratioWidth+ratioHeight/2)/ratioHeight);
            }
            if (fixedCenter) {
                auto floorHalf=[](std::int64_t n){ return n>=0?n/2:-((-n+1)/2); };
                x=floorHalf(centerX2-w); y=floorHalf(centerY2-h);
            }
        }
        if (x<0 || y<0 || w>imageWidth || h>imageHeight || x+w>imageWidth || y+h>imageHeight) return {};
        return Rect{int(x),int(y),int(x+w),int(y+h)};
    }
};
}

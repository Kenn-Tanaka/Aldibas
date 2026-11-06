#include "DisplayOverlay.h"
#include <cmath>

namespace aldibas {
bool sameSelection(const SelectionMask& a,const SelectionMask& b) {
    return a.region.left==b.region.left && a.region.top==b.region.top && a.region.right==b.region.right && a.region.bottom==b.region.bottom &&
        a.ellipse==b.ellipse && a.polygon==b.polygon && a.raster==b.raster;
}
namespace {
void sampleRow(const SelectionMask& mask,int y,std::span<const int> xs,std::vector<uint8_t>& row) {
    if(mask.raster || mask.polygon.empty() || !mask.active()) {
        for(size_t i=0;i<xs.size();++i) row[i]=uint8_t(mask.contains(xs[i],y));
        return;
    }
    std::fill(row.begin(),row.end(),uint8_t(0));
    if(y<mask.region.top || y>=mask.region.bottom || mask.polygon.size()<3) return;
    const double py=y+.5;
    std::vector<double> crossings; crossings.reserve(mask.polygon.size());
    for(size_t i=0,j=mask.polygon.size()-1;i<mask.polygon.size();j=i++) {
        const auto a=mask.polygon[j],b=mask.polygon[i];
        if((a.y>py)!=(b.y>py)) crossings.push_back(a.x+(py-a.y)*(double(b.x)-a.x)/(double(b.y)-a.y));
    }
    std::sort(crossings.begin(),crossings.end());
    size_t index=0;
    for(size_t i=0;i+1<crossings.size();i+=2) {
        const int low=mask.region.left,high=mask.region.right;
        int first=int(std::clamp(std::ceil(crossings[i]-.5),double(low),double(high)));
        int last=int(std::clamp(std::floor(crossings[i+1]-.5)+1,double(low),double(high)));
        // Match contains() at exact pixel-centre edges, including intersections.
        if(first>low && mask.contains(first-1,y)) --first;
        if(first<high && !mask.contains(first,y)) ++first;
        if(last<high && mask.contains(last,y)) ++last;
        if(last>first && !mask.contains(last-1,y)) --last;
        while(index<xs.size() && xs[index]<first) ++index;
        size_t p=index;
        while(p<xs.size() && xs[p]<last) row[p++]=1;
        // Keep the previous end available when adjacent edge intervals overlap.
    }
}
}
MaskDisplayBitmap maskDisplayBitmap(const SelectionMask& mask,MaskView mode,Rect image,float x,float y,float scale,UINT width,UINT height,UINT maximumBitmapSize) {
    MaskDisplayBitmap result;
    if(mode==MaskView::None || !maximumBitmapSize || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(scale) || scale<=0 || image.width()<=0 || image.height()<=0) return result;
    auto edge=[&](double origin,int p,UINT limit){return int(std::clamp(std::round(origin+double(p)*scale),0.0,double(limit)));};
    const int left=edge(x,image.left,width),top=edge(y,image.top,height),right=edge(x,image.right,width),bottom=edge(y,image.bottom,height);
    if(left>=right || top>=bottom) return result;
    int step=1;
    auto pixels=[&](int length){return (length+int64_t(step)-1)/step;};
    while(pixels(right-left)*pixels(bottom-top)>4*1024*1024 || pixels(right-left)>maximumBitmapSize || pixels(bottom-top)>maximumBitmapSize) step*=2;
    result.width=int(pixels(right-left)); result.height=int(pixels(bottom-top)); result.step=step;
    result.clip={float(left),float(top),float(right),float(bottom)};
    result.bounds={float(left),float(top),float(left+int64_t(result.width)*step),float(top+int64_t(result.height)*step)};
    result.pixels.resize(size_t(result.width)*result.height);
    std::vector<int> xs(result.width);
    for(int col=0;col<result.width;++col) xs[col]=int(std::clamp(std::floor((left+(col+.5)*step-x)/scale),double(image.left),double(image.right-1)));
    std::vector<uint8_t> selected(result.width);
    int previousY=INT32_MIN;
    for(int row=0;row<result.height;++row) {
        const int py=int(std::clamp(std::floor((top+(row+.5)*step-y)/scale),double(image.top),double(image.bottom-1)));
        if(py!=previousY) {sampleRow(mask,py,xs,selected); previousY=py;}
        auto dst=result.pixels.data()+size_t(row)*result.width;
        for(int col=0;col<result.width;++col) dst[col]=mode==MaskView::Image?(selected[col]?0xffffffff:0xff000000):(selected[col]?0:0x80800000);
    }
    return result;
}
GridLayout pixelGridLayout(bool enabled,Rect image,float x,float y,float scale,UINT width,UINT height) {
    if(!enabled || scale<8) return {};
    GridSettings settings; settings.enabled=true; settings.spacingX=settings.spacingY=1;
    return gridLayout(settings,image,x,y,scale,width,height);
}
}

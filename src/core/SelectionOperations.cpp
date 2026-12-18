#include "SelectionOperations.h"
#include <cstring>
#include <cstdlib>
#include <stdexcept>

namespace aldibas {
namespace {
struct Builder {
    std::shared_ptr<RasterSelection> data=std::make_shared<RasterSelection>();
    size_t count{};
    Builder(int width,int height) {
        if (width<1 || height<1 || size_t(width)> (512ull*1024*1024)/size_t(height))
            throw std::length_error("選択マスクの展開後の上限を超えます。");
        data->width=width; data->height=height;
        data->bits.resize((size_t(width)*height+63)/64);
        data->bounds={width,height,0,0};
    }
    void set(int x,int y) {
        const auto index=size_t(y)*data->width+x;
        auto& word=data->bits[index/64]; const auto bit=std::uint64_t(1)<<(index%64);
        if (word&bit) return;
        word|=bit; ++count;
        auto& r=data->bounds;
        r.left=std::min(r.left,x); r.top=std::min(r.top,y);
        r.right=std::max(r.right,x+1); r.bottom=std::max(r.bottom,y+1);
    }
    SelectionMask finish() {
        if (!count) data->bounds={};
        else if (count==size_t(data->bounds.width())*data->bounds.height()) return {data->bounds};
        return {data->bounds,false,{},std::move(data)};
    }
};
bool selected(const SelectionMask& mask,int x,int y) { return (mask.active() || mask.raster) && mask.contains(x,y); }
}

SelectionMask similarColorSelection(const PngImage& image,int x,int y,int percent,bool contiguous,const SelectionMask& constraint) {
    const auto& b=image.buffer;
    if (x<0 || y<0 || x>=b.width || y>=b.height || percent<0 || percent>100)
        throw std::invalid_argument("近似色選択の座標または許容差が不正です。");
    if(!constraint.contains(x,y)) return {{},false,{},std::make_shared<const RasterSelection>()};
    if (percent==100 && !constraint.active() && !constraint.raster) return {{0,0,b.width,b.height}};
    const int unit=b.depth/8,maximum=(1<<b.depth)-1;
    const int threshold=(maximum*percent+50)/100;
    auto samples=[&](int px,int py) {
        std::array<std::uint16_t,4> values{};
        const auto* pixel=b.row(py)+size_t(px)*b.pixelBytes();
        for (int c=0;c<4;++c) std::memcpy(&values[c],pixel+c*unit,unit);
        if (!image.hasAlpha) values[3]=std::uint16_t(maximum);
        return values;
    };
    const auto reference=samples(x,y);
    auto matches=[&](int px,int py) {
        if(!constraint.contains(px,py)) return false;
        if(percent==100) return true;
        const auto value=samples(px,py);
        if (std::abs(int(value[3])-int(reference[3]))>threshold) return false;
        if (value[3]==0 || reference[3]==0) return true; // Hidden RGB of transparent pixels never participates in color distance.
        for (int c=0;c<3;++c) if (std::abs(int(value[c])-int(reference[c]))>threshold) return false;
        return true;
    };
    Builder result(b.width,b.height);
    if (!contiguous) {
        for (int py=0;py<b.height;++py) for (int px=0;px<b.width;++px) if (matches(px,py)) result.set(px,py);
    } else {
        std::vector<SelectionPoint> stack{{x,y}};
        auto push=[&](int px,int py) {
            if (stack.size()>=8ull*1024*1024) throw std::length_error("近似色選択の作業メモリ上限を超えます。");
            stack.push_back({px,py});
        };
        while (!stack.empty()) {
            const auto point=stack.back(); stack.pop_back();
            if (result.data->contains(point.x,point.y) || !matches(point.x,point.y)) continue;
            int left=point.x,right=point.x;
            while (left>0 && !result.data->contains(left-1,point.y) && matches(left-1,point.y)) --left;
            while (right+1<b.width && !result.data->contains(right+1,point.y) && matches(right+1,point.y)) ++right;
            for (int px=left;px<=right;++px) result.set(px,point.y);
            for (int py:{point.y-1,point.y+1}) {
                if (py<0 || py>=b.height) continue;
                bool run=false;
                for (int px=left;px<=right;++px) {
                    const bool eligible=!result.data->contains(px,py) && matches(px,py);
                    if (eligible && !run) push(px,py);
                    run=eligible;
                }
            }
        }
    }
    return result.finish();
}

SelectionMask combineSelections(const SelectionMask& base,const SelectionMask& extra,SelectionOperation op,int width,int height) {
    if (op==SelectionOperation::Replace) return extra;
    if (!base.active() && !base.raster && op==SelectionOperation::Add) return extra;
    Builder result(width,height);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        const bool a=selected(base,x,y),b=selected(extra,x,y);
        if ((op==SelectionOperation::Add && (a||b)) || (op==SelectionOperation::Subtract && a&&!b) ||
            (op==SelectionOperation::Intersect && a&&b)) result.set(x,y);
    }
    return result.finish();
}

SelectionMask invertSelection(const SelectionMask& mask,int width,int height) {
    if (!mask.active() && !mask.raster) return {{0,0,width,height}};
    Builder result(width,height);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) if (!selected(mask,x,y)) result.set(x,y);
    return result.finish();
}
}

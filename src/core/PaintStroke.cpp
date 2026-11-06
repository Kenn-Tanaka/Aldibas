#include "PaintStroke.h"
#include <bit>
#include <cstdlib>

namespace aldibas {
namespace {
bool blendAmount(std::uint8_t* pixel,int depth,bool alpha,const RgbColor& color,std::uint32_t amount) {
    if(!amount) return false;
    const int unit=depth/8;
    const std::uint64_t maximum=(1u<<depth)-1;
    std::uint16_t old[4]{};
    for(int c=0;c<4;++c) std::memcpy(&old[c],pixel+c*unit,unit);
    const std::uint64_t a=alpha?old[3]:maximum;
    const std::uint64_t denominator=maximum*amount+a*(PaintAmountScale-amount);
    std::uint16_t result[4]{};
    for(int c=0;c<3;++c)
        result[c]=std::uint16_t((std::uint64_t(color.sample(2-c,depth))*maximum*amount+std::uint64_t(old[c])*a*(PaintAmountScale-amount)+denominator/2)/denominator);
    result[3]=std::uint16_t((denominator+PaintAmountScale/2)/PaintAmountScale);
    bool changed{};
    for(int c=0;c<4;++c) { changed|=old[c]!=result[c]; std::memcpy(pixel+c*unit,&result[c],unit); }
    return changed;
}
}
bool blendPaintPixel(std::uint8_t* pixel,int depth,bool alpha,const RgbColor& color,int opacity) {
    if((depth!=8 && depth!=16) || opacity<0 || opacity>100) throw std::invalid_argument("描画の深度または不透明度が不正です。");
    return blendAmount(pixel,depth,alpha,color,std::uint32_t(opacity)*65535);
}
PaintStroke::PaintStroke(int width,int height,RgbColor color,BrushSettings settings,SelectionMask mask,size_t maxPixels,std::shared_ptr<const UndoPaintSource> restore)
    : width_(width),height_(height),color_(color),settings_(settings),mask_(std::move(mask)),restore_(std::move(restore)),maxPixels_(maxPixels) {
    if(width<1 || height<1 || size_t(width)>(512ull*1024*1024)/size_t(height) || settings.width<1 || settings.width>256 || settings.opacity<0 || settings.opacity>100 || settings.density<1 || settings.density>100)
        throw std::invalid_argument("ペンの設定が不正です。");
    if(restore_) {
        const auto r=restore_->region;
        if(r.left<0 || r.top<0 || r.right>width || r.bottom>height || r.width()!=restore_->buffer.width || r.height()!=restore_->buffer.height)
            throw std::invalid_argument("アンドゥペンの復元元の範囲が不正です。");
    }
}
bool PaintStroke::contains(int x,int y) const {
    if(x<0 || y<0 || x>=width_ || y>=height_) return false;
    auto found=tiles_.find({x/64,y/64});
    return found!=tiles_.end() && ((found->second.rows[y%64]>>(x%64))&1)!=0;
}
std::uint32_t PaintStroke::amount(int x,int y) const {
    if(!contains(x,y)) return 0;
    const auto& tile=tiles_.at({x/64,y/64});
    return tile.amounts?(*tile.amounts)[(y%64)*64+x%64]:std::uint32_t(settings_.opacity)*65535;
}
void PaintStroke::set(int x,int y,bool accumulate) {
    if(!mask_.contains(x,y)) return;
    if(restore_ && (x<restore_->region.left || y<restore_->region.top || x>=restore_->region.right || y>=restore_->region.bottom)) return;
    const bool covered=contains(x,y),weighted=accumulate && settings_.opacity<100;
    if(covered && !weighted) return;
    auto r=count_?bounds_:Rect{x,y,x+1,y+1};
    r={std::min(r.left,x),std::min(r.top,y),std::max(r.right,x+1),std::max(r.bottom,y+1)};
    if(size_t(r.width())>maxPixels_/size_t(r.height())) throw std::length_error("描画に必要なUndo履歴がメモリ上限を超えます。");
    const auto key=std::pair{x/64,y/64};
    constexpr size_t limit=64ull*1024*1024;
    if(!tiles_.contains(key)) {
        if(memoryBytes_+sizeof(Tile)+64>limit) throw std::length_error("ペンの作業メモリ上限を超えます。");
        tiles_.try_emplace(key); memoryBytes_+=sizeof(Tile)+64;
    }
    auto& tile=tiles_.at(key);
    if(weighted && !tile.amounts) {
        constexpr auto bytes=sizeof(std::array<std::uint32_t,4096>);
        if(memoryBytes_+bytes>limit) throw std::length_error("重ね塗りの作業メモリ上限を超えます。");
        auto amounts=std::make_unique<std::array<std::uint32_t,4096>>();
        for(int row=0;row<64;++row) {
            auto bits=tile.rows[row];
            while(bits) { const int column=std::countr_zero(bits); bits&=bits-1; (*amounts)[row*64+column]=std::uint32_t(settings_.opacity)*65535; }
        }
        tile.amounts=std::move(amounts); memoryBytes_+=bytes;
    }
    if(tile.amounts) {
        auto& value=(*tile.amounts)[(y%64)*64+x%64];
        value=weighted?PaintAmountScale-std::uint32_t((std::uint64_t(PaintAmountScale-value)*(100-settings_.opacity)+50)/100):std::uint32_t(settings_.opacity)*65535;
    }
    tile.rows[y%64]|=std::uint64_t(1)<<(x%64); bounds_=r; if(!covered) ++count_;
}
void PaintStroke::stamp(SelectionPoint p) {
    const int size=settings_.width,left=p.x-size/2,top=p.y-size/2;
    for(int y=std::max(0,top);y<std::min(height_,top+size);++y)
        for(int x=std::max(0,left);x<std::min(width_,left+size);++x) {
            const int dx=2*(x-left)+1-size,dy=2*(y-top)+1-size;
            if(settings_.square || dx*dx+dy*dy<=size*size) set(x,y,settings_.accumulate);
        }
}
void PaintStroke::segment(SelectionPoint from,SelectionPoint to) {
    if(from.x<0 || from.y<0 || from.x>=width_ || from.y>=height_ || to.x<0 || to.y<0 || to.x>=width_ || to.y>=height_)
        throw std::invalid_argument("描画の座標が画像外です。");
    if(!settings_.opacity) return;
    const std::int64_t dx=std::abs(std::int64_t(to.x)-from.x),dy=-std::abs(std::int64_t(to.y)-from.y);
    const int sx=from.x<to.x?1:-1,sy=from.y<to.y?1:-1;
    auto error=dx+dy;
    for(;;) {
        if(!lastStamp_ || from!=*lastStamp_) stamp(from);
        lastStamp_=from;
        if(from==to) break;
        const auto twice=2*error;
        if(twice>=dy) { error+=dy; from.x+=sx; }
        if(twice<=dx) { error+=dx; from.y+=sy; }
    }
}
std::uint32_t PaintStroke::random() {
    random_^=random_<<13; random_^=random_>>17; random_^=random_<<5; return random_;
}
void PaintStroke::spray(SelectionPoint center) {
    if(center.x<0 || center.y<0 || center.x>=width_ || center.y>=height_) throw std::invalid_argument("スプレーの座標が画像外です。");
    if(!settings_.opacity) return;
    const int size=settings_.width,left=center.x-size/2,top=center.y-size/2;
    const int drops=std::max(1,(size*size*settings_.density+50)/100);
    for(int i=0;i<drops;++i) {
        const int x=int(random()%size),y=int(random()%size),dx=2*x+1-size,dy=2*y+1-size;
        const int px=left+x,py=top+y;
        if((settings_.square || dx*dx+dy*dy<=size*size) && px>=0 && py>=0 && px<width_ && py<height_) set(px,py,true);
    }
}
bool PaintStroke::apply(ImageBuffer& patch,int offsetX,int offsetY,bool alpha) const {
    if(restore_ && restore_->buffer.depth!=patch.depth) throw std::invalid_argument("アンドゥペンの復元元の深度が一致しません。");
    bool changed{};
    for(const auto& [key,tile]:tiles_) {
        const int left=key.first*64,top=key.second*64;
        if(left>=offsetX+patch.width || left+64<=offsetX || top>=offsetY+patch.height || top+64<=offsetY) continue;
        for(int row=std::max(0,offsetY-top);row<std::min(64,offsetY+patch.height-top);++row) {
            auto bits=tile.rows[row];
            while(bits) {
                const int x=left+std::countr_zero(bits); bits&=bits-1;
                if(x<offsetX || x>=offsetX+patch.width) continue;
                const auto value=tile.amounts?(*tile.amounts)[row*64+x-left]:std::uint32_t(settings_.opacity)*65535;
                auto* pixel=patch.row(top+row-offsetY)+size_t(x-offsetX)*patch.pixelBytes();
                if(!restore_) changed|=blendAmount(pixel,patch.depth,alpha,color_,value);
                else {
                    const int unit=patch.depth/8;
                    auto* source=restore_->buffer.row(top+row-restore_->region.top)+size_t(x-restore_->region.left)*patch.pixelBytes();
                    std::uint16_t old[4]{},target[4]{};
                    for(int c=0;c<4;++c) {
                        std::memcpy(&old[c],pixel+c*unit,unit); std::memcpy(&target[c],source+c*unit,unit);
                    }
                    const std::uint64_t oldA=alpha?old[3]:(1u<<patch.depth)-1,targetA=restore_->hasAlpha?target[3]:(1u<<patch.depth)-1;
                    const auto a=oldA*(PaintAmountScale-value)+targetA*value;
                    for(int c=0;c<4;++c) {
                        std::uint64_t result{};
                        if(c==3) result=(a+PaintAmountScale/2)/PaintAmountScale;
                        else if(a) result=(std::uint64_t(old[c])*oldA*(PaintAmountScale-value)+std::uint64_t(target[c])*targetA*value+a/2)/a;
                        else result=(std::uint64_t(old[c])*(PaintAmountScale-value)+std::uint64_t(target[c])*value+PaintAmountScale/2)/PaintAmountScale;
                        const auto sample=std::uint16_t(result);
                        changed|=old[c]!=sample; std::memcpy(pixel+c*unit,&sample,unit);
                    }
                }
            }
        }
    }
    return changed;
}
}

#pragma once
#include "PaintColors.h"
#include <map>

namespace aldibas {
struct BrushSettings {
    int width{1},opacity{100};
    bool square{};
    bool accumulate{};
    int density{15};
};
inline constexpr std::uint32_t PaintAmountScale=65535u*100;
struct UndoPaintSource {
    Rect region;
    ImageBuffer buffer;
    bool hasAlpha;
};
bool blendPaintPixel(std::uint8_t* pixel,int depth,bool hasAlpha,const RgbColor& color,int opacity);
class PaintStroke {
public:
    PaintStroke(int width,int height,RgbColor color,BrushSettings settings,SelectionMask mask={},size_t maxPixels=128ull*1024*1024,std::shared_ptr<const UndoPaintSource> restore={});
    void segment(SelectionPoint from,SelectionPoint to);
    void spray(SelectionPoint center);
    void setRandomSeed(std::uint32_t seed) { random_=seed?seed:1; }
    bool apply(ImageBuffer& patch,int offsetX,int offsetY,bool hasAlpha) const;
    bool contains(int x,int y) const;
    std::uint32_t amount(int x,int y) const;
    bool restoresAlpha() const { return restore_ && restore_->hasAlpha; }
    Rect bounds() const { return bounds_; }
    bool empty() const { return !count_; }
    int imageWidth() const { return width_; }
    int imageHeight() const { return height_; }
private:
    void stamp(SelectionPoint point);
    void set(int x,int y,bool accumulate);
    std::uint32_t random();
    int width_,height_;
    RgbColor color_;
    BrushSettings settings_;
    SelectionMask mask_;
    std::shared_ptr<const UndoPaintSource> restore_;
    std::optional<SelectionPoint> lastStamp_;
    std::uint32_t random_{1};
    size_t maxPixels_,count_{};
    size_t memoryBytes_{};
    Rect bounds_{};
    struct Tile {
        std::array<std::uint64_t,64> rows{};
        std::unique_ptr<std::array<std::uint32_t,4096>> amounts;
    };
    std::map<std::pair<int,int>,Tile> tiles_;
};
}

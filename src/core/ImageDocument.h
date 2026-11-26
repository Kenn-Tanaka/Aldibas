#pragma once
#include "GeometryOptions.h"
#include <algorithm>
#include <array>
#include <span>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <stop_token>
#include <vector>

namespace aldibas {
struct Rect {
    int left{}, top{}, right{}, bottom{};
    int width() const { return right - left; }
    int height() const { return bottom - top; }
};

struct SelectionPoint { int x{},y{}; bool operator==(const SelectionPoint&) const = default; };
struct RasterSelection {
    int width{},height{};
    std::vector<std::uint64_t> bits;
    Rect bounds{};
    bool contains(int x,int y) const {
        if (x<0 || y<0 || x>=width || y>=height) return false;
        const auto index=size_t(y)*width+x;
        return index/64<bits.size() && ((bits[index/64]>>(index%64))&1)!=0;
    }
};
struct SelectionMask {
    Rect region{};
    bool ellipse{};
    std::vector<SelectionPoint> polygon;
    std::shared_ptr<const RasterSelection> raster;
    bool active() const { return region.width()>0 && region.height()>0; }
    bool nonRectangular() const { return ellipse || !polygon.empty() || bool(raster); }
    bool contains(int x,int y) const {
        if (raster) return raster->contains(x,y);
        if (!active()) return true;
        if (x<region.left || x>=region.right || y<region.top || y>=region.bottom) return false;
        if (!polygon.empty()) {
            if (polygon.size()<3) return false;
            const double px=x+0.5,py=y+0.5;
            bool inside=false;
            for (size_t i=0,j=polygon.size()-1;i<polygon.size();j=i++) {
                const auto a=polygon[j],b=polygon[i];
                const double cross=(px-a.x)*(double(b.y)-a.y)-(py-a.y)*(double(b.x)-a.x);
                if (cross==0 && px>=std::min(a.x,b.x) && px<=std::max(a.x,b.x) &&
                    py>=std::min(a.y,b.y) && py<=std::max(a.y,b.y)) return true;
                if ((a.y>py)!=(b.y>py) && px<(double(b.x)-a.x)*(py-a.y)/(double(b.y)-a.y)+a.x)
                    inside=!inside;
            }
            return inside;
        }
        if (!ellipse) return true;
        const double dx=2.0*(x+0.5-region.left)/region.width()-1;
        const double dy=2.0*(y+0.5-region.top)/region.height()-1;
        return dx*dx+dy*dy<=1.0;
    }
};

struct ImageBuffer {
    ImageBuffer(int width, int height, int depth);
    int width, height, depth;
    std::vector<std::uint8_t> pixels; // Straight BGRA, 16-bit samples are little endian.
    int pixelBytes() const { return depth / 2; }
    std::size_t stride() const { return std::size_t(width) * pixelBytes(); }
    std::uint8_t* row(int y) { return pixels.data() + y * stride(); }
    const std::uint8_t* row(int y) const { return pixels.data() + y * stride(); }
};

void adjustHsl(std::uint16_t rgb[3], int depth, int hueDegrees, int saturationPercent);

struct JpegOptions {
    int quality{90}, sampling{2}; // 4:4:4, 4:2:2, 4:2:0
    bool progressive{};
    std::array<std::uint8_t,3> background{255,255,255};
};

struct WebPOptions {
    int quality{90};
    int method{4};
    bool lossless{};
};

struct IndexedOptions {
    bool png8{};
    bool interlaced{};
    bool transparency{true};
    int dither{2}; // 0 none, 1 ordered, 2 error diffusion
    bool perceptual{}; // Oklab palette and linear-light error diffusion
    int paletteColors{256}, ditherPercent{100};
    bool serpentine{true};
    bool monochrome{};
    int threshold{128}; // 0..255, only used for monochrome without dithering
};

struct ImageResolution {
    double x{}, y{}; // Pixels per inch, in the current image axes. No inferred default.
    bool operator==(const ImageResolution&) const = default;
};

struct PngImage {
    ImageBuffer buffer;
    bool hasAlpha;
    std::vector<std::uint8_t> icc;
    bool multiplePages{};
    bool sourcePngIndexed{}; // Import hint; output is controlled by document save settings.
    std::optional<ImageResolution> resolution;
};
ImageBuffer render16BitPromotion(const ImageBuffer& source, std::stop_token stop = {});
PngImage copySelection(const PngImage& image,Rect region,const SelectionMask& mask = {});

enum class Transform { FlipH, FlipV, Right90, Left90, HalfTurn };
class PaintStroke;
struct RgbColor;
struct UndoPaintSource;
struct RotatedCrop;
struct CompositeOptions;
struct FilterOptions;

class ImageDocument {
public:
    ImageDocument(PngImage image, std::filesystem::path path,
                  std::size_t historyLimit = 512ull * 1024 * 1024);
    static ImageDocument create(int width, int height, int depth, bool transparent,
                                std::size_t historyLimit = 512ull * 1024 * 1024);
    ImageDocument duplicate() const;
    void clearHistory();
    const PngImage& image() const { return image_; }
    const std::filesystem::path& path() const { return path_; }
    bool dirty() const { return revision_ != savedRevision_; }
    uint64_t revision() const { return revision_; }
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void markSaved(std::filesystem::path path);
    bool crop(Rect rect, const SelectionMask& mask = {});
    bool rotatedCrop(const RotatedCrop& crop);
    bool composite(const PngImage& source,const CompositeOptions& options);
    bool filter(const FilterOptions& options);
    // A prepared native-depth patch, computed while this document is fixed.
    bool commitFilter(const FilterOptions& options,ImageBuffer result);
    bool commitAdjustment(Rect region,ImageBuffer result);
    bool resize(int width, int height, bool smooth = false);
    bool resize(int width,int height,Resampling method);
    bool rotate(const RotationOptions& options);
    void checkGeometrySize(int width,int height) const;
    bool commitGeometry(PngImage result);
    // Converts the whole document while preserving metadata; one full-image Undo record.
    bool promoteTo16Bit(std::stop_token stop = {});
    void check16BitPromotion() const;
    bool commit16BitPromotion(ImageBuffer result);
    void transform(Transform operation);
    bool adjust(Rect region, int brightness, int contrast, int gammaPercent = 100, int hue = 0, int saturation = 0, const SelectionMask& mask = {});
    bool applyCurves(Rect region, const std::array<std::span<const std::uint16_t>,3>& curves, int hue = 0, int saturation = 0, const SelectionMask& mask = {});
    bool adjustColor(Rect region, int hueDegrees, int saturationPercent, const SelectionMask& mask = {});
    bool paint(const PaintStroke& stroke);
    bool canUndoPaint() const;
    std::shared_ptr<const UndoPaintSource> captureUndoPaintSource() const;
    bool fill(int x,int y,const RgbColor& color,int opacity,int tolerance,const SelectionMask& mask = {});
    size_t historyLimit() const { return historyLimit_; }
    void setHistoryLimit(std::size_t bytes);
    JpegOptions jpegOptions;
    WebPOptions webpOptions;
    IndexedOptions indexedOptions;
    int tiffCompression{1};
    // Last successfully selected full-color output depth, scoped by format.
    // Zero means to follow the current edit depth until a choice is made.
    int pngOutputDepth{};
    int tiffOutputDepth{};
    bool undo();
    bool redo();
private:
    ImageBuffer prepare(int width, int height) const;
    bool commit(ImageBuffer result, std::optional<Rect> region = {}, std::optional<bool> hasAlpha = {},
                std::optional<ImageResolution> resolution = {});
    struct Record { ImageBuffer buffer; std::uint64_t revision; std::size_t cost; std::optional<Rect> region; bool hasAlpha; std::optional<ImageResolution> resolution; };
    void swapPixels(Record& record);
    using History = std::list<Record>;
    bool exchange(History& from, History& to);
    PngImage image_;
    std::filesystem::path path_;
    std::size_t historyLimit_, undoBytes_{};
    std::uint64_t revision_{}, savedRevision_{}, nextRevision_{1};
    History undo_, redo_;
};
}

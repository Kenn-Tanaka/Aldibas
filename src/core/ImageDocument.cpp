#include "ImageDocument.h"
#include "PaintStroke.h"
#include "RotatedCrop.h"
#include "SelectionOperations.h"
#include "Histogram.h"
#include "ImageGeometry.h"
#include "InputLimits.h"
#include "MemoryAdmission.h"
#include "BackgroundJob.h"
#include <cstring>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace aldibas {
ImageBuffer::ImageBuffer(int w, int h, int bits) : width(w), height(h), depth(bits) {
    if (w <= 0 || h <= 0 || (bits != 8 && bits != 16))
        throw std::invalid_argument("画像の寸法またはビット深度が不正です。");
    if (stride() > MaxImageBytes / std::size_t(h))
        throw std::length_error("この画像は展開後の上限（2 GiB）を超えます。");
    checkInputAllocation(stride()*h);
    pixels.resize(stride() * h);
}

ImageDocument::ImageDocument(PngImage image, std::filesystem::path path, std::size_t limit)
    : image_(std::move(image)), path_(std::move(path)), historyLimit_(limit) {
    indexedOptions.png8=image_.sourcePngIndexed;
}

ImageDocument ImageDocument::create(int width,int height,int depth,bool transparent,std::size_t limit) {
    PngImage image{ImageBuffer(width,height,depth),transparent,{}};
    if (!transparent) std::fill(image.buffer.pixels.begin(),image.buffer.pixels.end(),std::uint8_t{255});
    return ImageDocument(std::move(image),{},limit);
}

ImageDocument ImageDocument::duplicate() const {
    checkInputAllocation(image_.buffer.pixels.size()+image_.icc.size());
    auto image=image_;
    image.multiplePages=false;
    ImageDocument copy(std::move(image),{},historyLimit_);
    copy.jpegOptions=jpegOptions;
    copy.webpOptions=webpOptions;
    copy.indexedOptions=indexedOptions;
    copy.tiffCompression=tiffCompression;
    copy.pngOutputDepth=pngOutputDepth;
    copy.tiffOutputDepth=tiffOutputDepth;
    return copy;
}

void ImageDocument::clearHistory() {
    undo_.clear();
    redo_.clear();
    undoBytes_=0;
}

void ImageDocument::markSaved(std::filesystem::path path) {
    path_.swap(path);
    savedRevision_ = revision_;
    image_.multiplePages = false;
}

PngImage copySelection(const PngImage& image,Rect r,const SelectionMask& mask) {
    const auto& src=image.buffer;
    if (r.width()<=0 || r.height()<=0) r={0,0,src.width,src.height};
    if (r.left<0 || r.top<0 || r.right>src.width || r.bottom>src.height)
        throw std::invalid_argument("コピー範囲が不正です。");
    const bool masked=(mask.active() || mask.raster) && mask.nonRectangular();
    PngImage result{ImageBuffer(r.width(),r.height(),src.depth),image.hasAlpha || masked,image.icc};
    result.resolution=image.resolution;
    const int unit=src.depth/8;
    for (int y=0;y<r.height();++y) {
        std::memcpy(result.buffer.row(y),src.row(y+r.top)+size_t(r.left)*src.pixelBytes(),result.buffer.stride());
        if (masked) for (int x=0;x<r.width();++x) {
            auto* alpha=result.buffer.row(y)+size_t(x)*src.pixelBytes()+3*unit;
            if (!mask.contains(x+r.left,y+r.top)) std::memset(alpha,0,unit);
            else if (!image.hasAlpha) std::memset(alpha,255,unit);
        }
    }
    return result;
}

bool ImageDocument::crop(Rect r,const SelectionMask& mask) {
    auto& current = image_.buffer;
    if (r.left < 0 || r.top < 0 || r.right > current.width || r.bottom > current.height ||
        r.left >= r.right || r.top >= r.bottom)
        throw std::invalid_argument("切り抜く範囲を指定してください。");
    if (r.width() == current.width && r.height() == current.height && !((mask.active() || mask.raster) && mask.nonRectangular())) return false;
    if (current.pixels.size()>historyLimit_ || size_t(r.width())*current.pixelBytes()>historyLimit_/size_t(r.height()))
        throw std::length_error("切り抜きに必要なUndo履歴がメモリ上限を超えます。");
    auto result=copySelection(image_,r,mask);
    return commit(std::move(result.buffer),{},result.hasAlpha);
}

ImageBuffer ImageDocument::prepare(int w, int h) const {
    checkGeometrySize(w,h);
    return ImageBuffer(w,h,image_.buffer.depth);
}
void ImageDocument::checkGeometrySize(int w,int h) const {
    const auto& src = image_.buffer;
    if (w <= 0 || h <= 0) throw std::invalid_argument("幅と高さには正の整数を指定してください。");
    if (src.pixels.size() > historyLimit_ || size_t(w) * src.pixelBytes() > historyLimit_ / size_t(h))
        throw std::length_error("変形に必要なUndo履歴がメモリ上限を超えます。");
    if(size_t(w)*src.pixelBytes()>(2ull*1024*1024*1024)/size_t(h))throw std::length_error("この画像は展開後の上限（2 GiB）を超えます。");
}

bool ImageDocument::resize(int w,int h,bool smooth) {
    return resize(w,h,smooth?Resampling::Smooth:Resampling::Nearest);
}
bool ImageDocument::resize(int w,int h,Resampling method) {
    if(method<Resampling::Nearest||method>Resampling::Lanczos3)throw std::invalid_argument("補間方式が不正です。");
    if(w==image_.buffer.width&&h==image_.buffer.height)return false;
    checkGeometrySize(w,h);
    return commitGeometry(renderResize(image_,w,h,method));
}
bool ImageDocument::rotate(const RotationOptions& options) {
    if(options.method!=Resampling::Nearest&&options.method!=Resampling::Bilinear&&options.method!=Resampling::Bicubic)throw std::invalid_argument("回転の補間方式が不正です。");
    if(normalizedRotation(options.angle)==0)return false;
    const auto size=rotationSize(image_.buffer.width,image_.buffer.height,options.angle);
    checkGeometrySize(size.width,size.height);
    return commitGeometry(renderRotation(image_,options));
}
bool ImageDocument::commitGeometry(PngImage result) {
    if(result.buffer.depth!=image_.buffer.depth||result.icc!=image_.icc)throw std::invalid_argument("変形結果の深度または色空間が一致しません。");
    checkGeometrySize(result.buffer.width,result.buffer.height);
    return commit(std::move(result.buffer),{},result.hasAlpha,result.resolution);
}

void ImageDocument::check16BitPromotion() const {
    const auto& source=image_.buffer;
    if(source.depth!=8) throw std::invalid_argument("8bit画像を指定してください。");
    const auto bytes=source.pixels.size();
    if(bytes>historyLimit_/2)
        throw std::length_error("16bit変換に必要なUndo履歴がメモリ上限を超えます。");
    if(bytes>MaxImageBytes/2)
        throw std::length_error("この画像は展開後の上限（2 GiB）を超えます。");
}
ImageBuffer render16BitPromotion(const ImageBuffer& source,std::stop_token stop) {
    checkCancellation(stop);
    if(source.depth!=8) throw std::invalid_argument("8bit画像を指定してください。");
    ImageBuffer result(source.width,source.height,16);
    for(int y=0;y<source.height;++y) {
        checkCancellation(stop);
        const auto* in=source.row(y);
        auto* out=result.row(y);
        for(size_t i=0;i<source.stride();++i) {
            if((i&4095)==0) checkCancellation(stop);
            const uint16_t value=uint16_t(in[i])*257;
            std::memcpy(out+i*sizeof(value),&value,sizeof(value));
        }
    }
    checkCancellation(stop);
    return result;
}
bool ImageDocument::commit16BitPromotion(ImageBuffer result) {
    check16BitPromotion();
    if(result.depth!=16||result.width!=image_.buffer.width||result.height!=image_.buffer.height)
        throw std::invalid_argument("16bit変換結果の寸法または深度が一致しません。");
    return commit(std::move(result));
}
bool ImageDocument::promoteTo16Bit(std::stop_token stop) {
    checkCancellation(stop);
    if(image_.buffer.depth==16) return false;
    check16BitPromotion();
    return commit16BitPromotion(render16BitPromotion(image_.buffer,stop));
}

void ImageDocument::transform(Transform op) {
    const auto& src = image_.buffer;
    const bool turn = op == Transform::Right90 || op == Transform::Left90;
    auto out = prepare(turn ? src.height : src.width, turn ? src.width : src.height);
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            int sx=x, sy=y;
            switch (op) {
            case Transform::FlipH: sx=src.width-1-x; break;
            case Transform::FlipV: sy=src.height-1-y; break;
            case Transform::HalfTurn: sx=src.width-1-x; sy=src.height-1-y; break;
            case Transform::Right90: sx=y; sy=src.height-1-x; break;
            case Transform::Left90: sx=src.width-1-y; sy=x; break;
            }
            std::memcpy(out.row(y)+size_t(x)*src.pixelBytes(), src.row(sy)+size_t(sx)*src.pixelBytes(), src.pixelBytes());
        }
    }
    auto resolution=image_.resolution;
    if (turn && resolution) std::swap(resolution->x,resolution->y);
    commit(std::move(out),{},{},resolution);
}

bool ImageDocument::adjust(Rect r, int brightness, int contrast, int gammaPercent, int hue, int saturation,const SelectionMask& mask) {
    if (hue < -180 || hue > 180 || saturation < -100 || saturation > 100)
        throw std::invalid_argument("色調整の値が範囲外です。");
    if (brightness < -100 || brightness > 100 || contrast < -100 || contrast > 100)
        throw std::invalid_argument("補正値は−100〜100で指定してください。");
    if (!brightness && !contrast && gammaPercent == 100 && !hue && !saturation) return false;
    auto curve = toneCurve(image_.buffer.depth, brightness, contrast, gammaPercent);
    return applyCurves(r,{curve,curve,curve},hue,saturation,mask);
}

bool ImageDocument::applyCurves(Rect r, const std::array<std::span<const std::uint16_t>,3>& curves, int hue, int saturation,const SelectionMask& mask) {
    for (auto curve : curves)
        if (curve.size() != (size_t{1} << image_.buffer.depth)) throw std::invalid_argument("カーブの深度が一致しません。");
    const auto& src = image_.buffer;
    if (r.left < 0 || r.top < 0 || r.right > src.width || r.bottom > src.height ||
        r.right <= r.left || r.bottom <= r.top) throw std::invalid_argument("選択範囲が不正です。");
    if (size_t(r.width()) * src.pixelBytes() > historyLimit_ / size_t(r.height()))
        throw std::length_error("補正に必要なUndo履歴がメモリ上限を超えます。");
    ImageBuffer patch(r.width(), r.height(), src.depth);
    const int unit = src.depth/8;
    bool changed = false;
    for (int y=0; y<patch.height; ++y) {
        auto dst = patch.row(y);
        auto original = src.row(y+r.top)+size_t(r.left)*src.pixelBytes();
        std::memcpy(dst,original,patch.stride());
        for (int x=0; x<patch.width; ++x, dst+=src.pixelBytes()) {
            if (!mask.contains(x+r.left,y+r.top)) continue;
            if (image_.hasAlpha) {
                std::uint16_t alpha{};
                std::memcpy(&alpha, dst+3*unit, unit);
                if (alpha==0) continue;
            }
            std::uint16_t rgb[3]{}, originalRgb[3]{};
            for (int c=0;c<3;++c) {
                std::memcpy(&originalRgb[c], dst+(2-c)*unit, unit);
                rgb[c]=curves[c][originalRgb[c]];
            }
            if (hue || saturation) adjustHsl(rgb,src.depth,hue,saturation);
            for (int c=0;c<3;++c) {
                changed |= rgb[c] != originalRgb[c];
                std::memcpy(dst+(2-c)*unit,&rgb[c],unit);
            }
        }
    }
    return changed && commit(std::move(patch), r);
}

void adjustHsl(std::uint16_t rgb[3], int depth, int hueDegrees, int saturationPercent) {
    const double maximum = (1u << depth) - 1;
    const double red=rgb[0], green=rgb[1], blue=rgb[2];
    const double high=std::max({red,green,blue}), low=std::min({red,green,blue});
    const double chroma=high-low;
    if (chroma == 0) return;
    double hue;
    if (high == red) hue=(green-blue)/chroma;
    else if (high == green) hue=2+(blue-red)/chroma;
    else hue=4+(red-green)/chroma;
    hue=std::fmod(hue + hueDegrees/60.0 + 12, 6.0);
    const double light=(high+low)/2;
    const double adjusted=std::min(2*std::min(light,maximum-light), chroma*(1+saturationPercent/100.0));
    // HSL to RGB, with lightness and chroma in native sample units.
    constexpr int offsets[]{0,8,4};
    for (int i=0; i<3; ++i) {
        const double k=std::fmod(offsets[i]+2*hue,12.0);
        const double wave=std::clamp(std::min(k-3,9-k),-1.0,1.0);
        auto value=static_cast<std::uint16_t>(std::lround(light-adjusted*wave/2));
        rgb[i]=value;
    }
}

bool ImageDocument::rotatedCrop(const RotatedCrop& crop) {
    const auto& src=image_.buffer;
    if(!validRotatedCrop(crop,src.width,src.height)) throw std::invalid_argument("3点切り抜きの範囲が不正です。");
    if(crop.origin==CropPoint{0,0} && crop.angle==0 && crop.width==src.width && crop.height==src.height && crop.outputWidth==src.width && crop.outputHeight==src.height) return false;
    if(src.pixels.size()>historyLimit_ || size_t(crop.outputWidth)*src.pixelBytes()>historyLimit_/size_t(crop.outputHeight))
        throw std::length_error("3点切り抜きに必要なUndo履歴がメモリ上限を超えます。");
    auto result=renderRotatedCrop(image_,crop);
    if(result.buffer.width==src.width && result.buffer.height==src.height && result.buffer.pixels==src.pixels && result.resolution==image_.resolution) return false;
    return commit(std::move(result.buffer),{},{},result.resolution);
}
bool ImageDocument::canUndoPaint() const {
    if(undo_.empty()) return false;
    const auto& record=undo_.back(); const auto& image=image_.buffer;
    if(record.buffer.depth!=image.depth) return false;
    if(!record.region) return record.buffer.width==image.width && record.buffer.height==image.height;
    const auto r=*record.region;
    return r.left>=0 && r.top>=0 && r.right<=image.width && r.bottom<=image.height && record.buffer.width==r.width() && record.buffer.height==r.height();
}
std::shared_ptr<const UndoPaintSource> ImageDocument::captureUndoPaintSource() const {
    if(!canUndoPaint()) return {};
    const auto& record=undo_.back();
    return std::make_shared<const UndoPaintSource>(UndoPaintSource{record.region.value_or(Rect{0,0,image_.buffer.width,image_.buffer.height}),record.buffer,record.hasAlpha});
}
bool ImageDocument::paint(const PaintStroke& stroke) {
    const auto& src=image_.buffer;
    if(stroke.imageWidth()!=src.width || stroke.imageHeight()!=src.height) throw std::invalid_argument("描画対象の寸法が変わりました。");
    if(stroke.empty()) return false;
    const auto r=stroke.bounds();
    if(size_t(r.width())*src.pixelBytes()>historyLimit_/size_t(r.height()))
        throw std::length_error("描画に必要なUndo履歴がメモリ上限を超えます。");
    ImageBuffer patch(r.width(),r.height(),src.depth);
    for(int y=0;y<r.height();++y) std::memcpy(patch.row(y),src.row(r.top+y)+size_t(r.left)*src.pixelBytes(),patch.stride());
    return stroke.apply(patch,r.left,r.top,image_.hasAlpha) && commit(std::move(patch),r,image_.hasAlpha || stroke.restoresAlpha());
}
bool ImageDocument::fill(int x,int y,const RgbColor& color,int opacity,int tolerance,const SelectionMask& mask) {
    const auto& src=image_.buffer;
    if(opacity<0 || opacity>100 || tolerance<0 || tolerance>100) throw std::invalid_argument("塗りつぶしの設定が不正です。");
    if(x<0 || y<0 || x>=src.width || y>=src.height || !mask.contains(x,y) || !opacity) return false;
    auto area=similarColorSelection(image_,x,y,tolerance,true,mask);
    if(!area.active()) return false;
    const auto r=area.region;
    if(size_t(r.width())*src.pixelBytes()>historyLimit_/size_t(r.height()))
        throw std::length_error("塗りつぶしに必要なUndo履歴がメモリ上限を超えます。");
    ImageBuffer patch(r.width(),r.height(),src.depth);
    bool changed{};
    for(int py=0;py<r.height();++py) {
        std::memcpy(patch.row(py),src.row(r.top+py)+size_t(r.left)*src.pixelBytes(),patch.stride());
        for(int px=0;px<r.width();++px) if(area.contains(r.left+px,r.top+py))
            changed|=blendPaintPixel(patch.row(py)+size_t(px)*patch.pixelBytes(),src.depth,image_.hasAlpha,color,opacity);
    }
    return changed && commit(std::move(patch),r);
}
bool ImageDocument::adjustColor(Rect r, int hue, int saturation,const SelectionMask& mask) {
    return adjust(r,0,0,100,hue,saturation,mask);
}

void ImageDocument::swapPixels(Record& record) {
    std::swap(image_.hasAlpha,record.hasAlpha);
    std::swap(image_.resolution,record.resolution);
    if (!record.region) {
        std::swap(image_.buffer,record.buffer);
        return;
    }
    const auto r = *record.region;
    for (int y=0; y<record.buffer.height; ++y) {
        auto saved = record.buffer.row(y);
        auto current = image_.buffer.row(y+r.top)+size_t(r.left)*image_.buffer.pixelBytes();
        std::swap_ranges(saved,saved+record.buffer.stride(),current);
    }
}

bool ImageDocument::commit(ImageBuffer result, std::optional<Rect> region,std::optional<bool> hasAlpha,std::optional<ImageResolution> resolution) {
    auto& current = image_.buffer;
    const auto cost = region ? result.pixels.size() : std::max(current.pixels.size(), result.pixels.size());
    // Reserve the list node before moving the original out of the document.
    undo_.emplace_back(std::move(result), revision_, cost, region,image_.hasAlpha,image_.resolution);
    swapPixels(undo_.back());
    if (hasAlpha) image_.hasAlpha=*hasAlpha;
    if (resolution) image_.resolution=resolution;
    redo_.clear();
    undoBytes_ += cost;
    while (undoBytes_ > historyLimit_) {
        undoBytes_ -= undo_.front().cost;
        undo_.pop_front();
    }
    revision_ = nextRevision_++;
    return true;
}

bool ImageDocument::exchange(History& from, History& to) {
    if (from.empty()) return false;
    auto it = std::prev(from.end());
    swapPixels(*it);
    std::swap(revision_, it->revision);
    to.splice(to.end(), from, it);
    return true;
}

void ImageDocument::setHistoryLimit(std::size_t bytes) {
    historyLimit_ = bytes;
    std::size_t total = undoBytes_;
    for (const auto& record : redo_) total += record.cost;
    while (total > bytes && !undo_.empty()) {
        const auto cost = undo_.front().cost;
        total -= cost;
        undoBytes_ -= cost;
        undo_.pop_front();
    }
    // Retain a contiguous redo sequence starting at the current image.
    while (total > bytes) {
        total -= redo_.front().cost;
        redo_.pop_front();
    }
}

bool ImageDocument::undo() {
    if (!canUndo()) return false;
    undoBytes_ -= undo_.back().cost;
    return exchange(undo_, redo_);
}
bool ImageDocument::redo() {
    if (!canRedo()) return false;
    undoBytes_ += redo_.back().cost;
    return exchange(redo_, undo_);
}
}

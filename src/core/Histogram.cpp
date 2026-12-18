#include "Histogram.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace aldibas {
PngImage toneTile(const PngImage& image,Rect r,const std::vector<std::uint16_t>& curve,int hue,int saturation,const SelectionMask& mask,std::stop_token stop) {
    const auto& src=image.buffer;
    if(r.left<0 || r.top<0 || r.right>src.width || r.bottom>src.height || r.width()<=0 || r.height()<=0 || curve.size()!=(size_t(1)<<src.depth))
        throw std::invalid_argument("補正範囲・カーブの深度が不正です。");
    checkCancellation(stop);
    PngImage result{ImageBuffer(r.width(),r.height(),src.depth),image.hasAlpha,image.icc};
    const int unit=src.depth/8;
    for(int y=r.top;y<r.bottom;++y) {
        checkCancellation(stop);
        auto dst=result.buffer.row(y-r.top);
        std::memcpy(dst,src.row(y)+size_t(r.left)*src.pixelBytes(),result.buffer.stride());
        for(int x=r.left;x<r.right;++x,dst+=src.pixelBytes()) {
            if(!mask.contains(x,y)) continue;
            if(image.hasAlpha) {
                std::uint16_t alpha{};
                std::memcpy(&alpha,dst+3*unit,unit);
                if(alpha==0) continue;
            }
            std::uint16_t rgb[3]{};
            for(int c=0;c<3;++c) {std::memcpy(&rgb[c],dst+(2-c)*unit,unit); rgb[c]=curve[rgb[c]];}
            if(hue || saturation) adjustHsl(rgb,src.depth,hue,saturation);
            for(int c=0;c<3;++c) std::memcpy(dst+(2-c)*unit,&rgb[c],unit);
        }
    }
    return result;
}
std::vector<std::uint16_t> toneCurve(int depth, int brightness, int contrast, int gammaPercent) {
    if ((depth != 8 && depth != 16) || brightness < -100 || brightness > 100 ||
        contrast < -100 || contrast > 100 || gammaPercent < 10 || gammaPercent > 400)
        throw std::invalid_argument("補正値が不正です。");
    const int maximum = (1 << depth) - 1;
    std::vector<std::uint16_t> curve(maximum + 1);
    for (int i = 0; i <= maximum; ++i) {
        double value = std::pow(i / double(maximum), 1.0 / (gammaPercent / 100.0));
        value = (value - 0.5) * (1.0 + contrast / 100.0) + 0.5 + brightness / 100.0;
        curve[i] = static_cast<std::uint16_t>(std::lround(std::clamp(value, 0.0, 1.0) * maximum));
    }
    return curve;
}

Histogram::Histogram(const ImageBuffer& image, Rect region,const SelectionMask& mask,std::stop_token stop,bool hasAlpha) : depth(image.depth) {
    checkCancellation(stop);
    if (region.left < 0 || region.top < 0 || region.right > image.width || region.bottom > image.height ||
        region.width() <= 0 || region.height() <= 0)
        throw std::invalid_argument("ヒストグラムの範囲が不正です。");
    const size_t levels = size_t(1) << depth;
    for (auto& channel : original) channel.resize(levels);
    for (auto& channel : adjusted) channel.resize(levels);
    const int unit = depth / 8;
    for (int y = region.top; y < region.bottom; ++y) {
        checkCancellation(stop);
        const auto* pixel = image.row(y) + size_t(region.left) * image.pixelBytes();
        for (int x = region.left; x < region.right; ++x, pixel += image.pixelBytes()) {
            if (!mask.contains(x,y)) continue;
            if (hasAlpha) {
                std::uint16_t alpha{};
                std::memcpy(&alpha, pixel + 3 * unit, unit);
                if (alpha == 0) continue;
            }
            for (int c = 0; c < 3; ++c) {
                std::uint16_t sample{};
                std::memcpy(&sample, pixel + c * unit, unit);
                ++original[2-c][sample];
            }
        }
    }
    update(0, 0);
}

Histogram::Histogram(const PngImage& image, Rect region, const SelectionMask& mask, std::stop_token stop)
    : Histogram(image.buffer, region, mask, stop, image.hasAlpha) {}

void Histogram::update(int brightness, int contrast, int gammaPercent) {
    auto curve = toneCurve(depth, brightness, contrast, gammaPercent);
    for (int c = 0; c < 3; ++c) {
        std::fill(adjusted[c].begin(), adjusted[c].end(), 0);
        for (size_t i = 0; i < curve.size(); ++i)
            adjusted[c][curve[i]] += original[c][i];
    }
}

void Histogram::updateColor(const ImageBuffer& image, Rect region, const std::vector<std::uint16_t>& curve, int hue, int saturation,const SelectionMask& mask,std::stop_token stop,bool hasAlpha) {
    for (auto& counts : adjusted) std::fill(counts.begin(), counts.end(), 0);
    const int unit=depth/8;
    for (int y=region.top;y<region.bottom;++y) {
        checkCancellation(stop);
        auto pixel=image.row(y)+size_t(region.left)*image.pixelBytes();
        for (int x=region.left;x<region.right;++x,pixel+=image.pixelBytes()) {
            if (!mask.contains(x,y)) continue;
            if (hasAlpha) {
                std::uint16_t alpha{};
                std::memcpy(&alpha,pixel+3*unit,unit);
                if (alpha==0) continue;
            }
            std::uint16_t rgb[3]{};
            for (int c=0;c<3;++c) {
                std::memcpy(&rgb[c],pixel+(2-c)*unit,unit);
                rgb[c]=curve[rgb[c]];
            }
            adjustHsl(rgb,depth,hue,saturation);
            for (int c=0;c<3;++c) ++adjusted[c][rgb[c]];
        }
    }
}

void Histogram::updateColor(const PngImage& image, Rect region, const std::vector<std::uint16_t>& curve, int hue, int saturation, const SelectionMask& mask, std::stop_token stop) {
    updateColor(image.buffer, region, curve, hue, saturation, mask, stop, image.hasAlpha);
}

Counts Histogram::channel(int selection) const {
    if (selection >= 1 && selection <= 3) return adjusted[selection-1];
    Counts total(adjusted[0].size());
    for (size_t i = 0; i < total.size(); ++i)
        total[i] = adjusted[0][i] + adjusted[1][i] + adjusted[2][i];
    return total;
}

HistogramStats statistics(const Counts& counts) {
    HistogramStats result;
    long double sum = 0;
    std::uint64_t highest = 0;
    for (size_t i = 0; i < counts.size(); ++i) {
        result.total += counts[i];
        sum += static_cast<long double>(i) * counts[i];
        if (counts[i] > highest) { highest = counts[i]; result.mode = i; }
    }
    if (!result.total) return result;
    result.mean = static_cast<double>(sum / result.total);
    // A second pass avoids cancellation for nearly uniform 16-bit images.
    long double variance=0;
    const long double mean=sum/result.total;
    for(size_t i=0;i<counts.size();++i) {
        const long double delta=static_cast<long double>(i)-mean;
        variance+=delta*delta*counts[i];
    }
    result.deviation=std::sqrt(static_cast<double>(variance/result.total));
    std::uint64_t cumulative = 0;
    for (size_t i = 0; i < counts.size(); ++i) {
        cumulative += counts[i];
        if (cumulative > (result.total - 1) / 2) { result.median = i; break; }
    }
    return result;
}
}

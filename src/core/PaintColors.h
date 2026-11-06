#pragma once
#include "ImageDocument.h"
#include <cstring>
#include <stdexcept>

namespace aldibas {
struct RgbColor {
    std::array<std::uint16_t,3> rgb{}; // RGB in the active image's colour space, normalized to 16 bits.
    bool operator==(const RgbColor&) const = default;
    unsigned sample(int channel,int depth) const {
        if(channel<0 || channel>2 || (depth!=8 && depth!=16)) throw std::invalid_argument("色のチャンネルまたは深度が不正です。");
        return depth==16?rgb[channel]:(unsigned(rgb[channel])+128)/257;
    }
    void setSample(int channel,unsigned value,int depth) {
        if(channel<0 || channel>2 || (depth!=8 && depth!=16) || value>(depth==16?65535u:255u))
            throw std::invalid_argument("色の値が範囲外です。");
        rgb[channel]=std::uint16_t(depth==16?value:value*257);
    }
};
struct PaintColors {
    RgbColor foreground{},background{{65535,65535,65535}};
    bool operator==(const PaintColors&) const = default;
    void swap() { std::swap(foreground,background); }
    void reset() { *this=PaintColors{}; }
};
inline std::optional<RgbColor> sampleOriginalColor(const PngImage& image,int x,int y) {
    const auto& buffer=image.buffer;
    if(x<0 || y<0 || x>=buffer.width || y>=buffer.height) return {};
    RgbColor color;
    const auto* pixel=buffer.row(y)+size_t(x)*buffer.pixelBytes();
    const int unit=buffer.depth/8;
    for(int c=0;c<3;++c) {
        std::uint16_t value{};
        std::memcpy(&value,pixel+(2-c)*unit,unit);
        color.setSample(c,value,buffer.depth);
    }
    return color;
}
}

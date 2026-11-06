#pragma once
#include <cstdint>

namespace aldibas {
// Same destination-pixel convention as ScreenResolve.hlsl. RGB share a rank.
inline unsigned screenDitherRank(unsigned x,unsigned y) {
    unsigned rank{};
    for(unsigned bit=0;bit<3;++bit)rank+=((2*(((x>>bit)^(y>>bit))&1))+((y>>bit)&1))<<(2*(2-bit));
    return rank;
}
inline std::uint8_t quantizeScreen16(std::uint16_t value,unsigned x,unsigned y) {
    return std::uint8_t((std::uint32_t(value)*32640+(2*screenDitherRank(x,y)+1)*65535)/8388480);
}
}

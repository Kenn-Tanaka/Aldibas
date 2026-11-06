#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <cstddef>
#include <vector>

namespace aldibas {
struct DisplayCorrection {
    bool enabled{};
    std::array<int,3> gamma{100,100,100}; // RGB gamma * 100; 100 is neutral.
    bool operator==(const DisplayCorrection&) const = default;
    bool active()const{return enabled&&gamma!=std::array<int,3>{100,100,100};}
};
void validateDisplayCorrection(const DisplayCorrection& settings);
void correctDisplayBgra(std::span<std::uint8_t> pixels,size_t stride,int width,int height,const DisplayCorrection& settings);
class DisplayGamma16 {
public:
    void apply(std::span<std::uint8_t> rgba,size_t stride,int width,int height,const DisplayCorrection& settings);
private:
    DisplayCorrection settings_;
    std::array<std::vector<std::uint16_t>,3> curves_;
};
}

#pragma once
#include "Neighborhood.h"
#include <cstdint>

namespace aldibas {
enum class HampelColor { Independent, LumaRgb };
struct HampelOptions { HampelColor color{HampelColor::LumaRgb};double k{3},minimum{1}; };
void validateHampel(const HampelOptions& options);
struct HampelDecision { std::array<double,3> bgr;std::array<bool,3> replace{};bool detected{}; };
// Call with validated options and a nonempty neighborhood of visible pixels.
HampelDecision hampelDecision(const Neighborhood& neighborhood,std::array<double,3> center,int x,int y,
    double maximum,const HampelOptions& options,std::array<bool,3> rgbChannels);
struct FilterDiagnostics { uint64_t eligible{},detected{},changed{}; };
}

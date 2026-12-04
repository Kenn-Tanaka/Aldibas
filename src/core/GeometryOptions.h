#pragma once
#include <array>
#include <cstdint>
namespace aldibas {
enum class Resampling {Nearest,Smooth,Bilinear,Bicubic,Lanczos3};
struct RotationOptions {
    double angle{}; // Clockwise degrees in image coordinates, -360..360.
    Resampling method{Resampling::Bicubic};
    bool transparent{true};
    std::array<std::uint16_t,3> background{65535,65535,65535}; // Normalized RGB16.
};
struct GeometrySize {
    int width{},height{};
    bool operator==(const GeometrySize&) const = default;
};
}

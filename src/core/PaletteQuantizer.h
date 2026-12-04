#pragma once
#include <cstdint>
#include <span>
#include <stop_token>
#include <vector>
namespace aldibas {
struct Rgba8 { std::uint8_t r{},g{},b{},a{}; bool operator==(const Rgba8&) const = default; };
enum class PaletteFormat { Gif, Png8 };
struct PaletteResult { std::vector<Rgba8> palette; std::vector<std::uint8_t> indices; };
std::vector<Rgba8> buildPalette(std::span<const Rgba8> pixels,int colors,PaletteFormat format,std::stop_token stop={});
std::vector<std::uint8_t> mapPalette(std::span<const Rgba8> pixels,int width,int height,
    std::span<const Rgba8> palette,PaletteFormat format,float strength,bool serpentine,std::stop_token stop={});
PaletteResult quantizePalette(std::span<const Rgba8> pixels,int width,int height,int colors,PaletteFormat format,float strength=1.f,bool serpentine=true,std::stop_token stop={});
}

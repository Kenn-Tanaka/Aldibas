#pragma once
#include "ImageDocument.h"
#include "BackgroundJob.h"
#include <array>

namespace aldibas {
using Counts = std::vector<std::uint64_t>;
struct HistogramStats {
    std::uint64_t total{}, mode{}, median{};
    double mean{}, deviation{};
};
std::vector<std::uint16_t> toneCurve(int depth, int brightness, int contrast, int gammaPercent = 100);
PngImage toneTile(const PngImage& image,Rect region,const std::vector<std::uint16_t>& curve,int hue,int saturation,const SelectionMask& mask={},std::stop_token stop={});
struct Histogram {
    explicit Histogram(const ImageBuffer& image, Rect region, const SelectionMask& mask = {}, std::stop_token stop = {}, bool hasAlpha = false);
    explicit Histogram(const PngImage& image, Rect region, const SelectionMask& mask = {}, std::stop_token stop = {});
    void update(int brightness, int contrast, int gammaPercent = 100);
    void updateColor(const ImageBuffer& image, Rect region, const std::vector<std::uint16_t>& curve, int hue, int saturation, const SelectionMask& mask = {}, std::stop_token stop = {}, bool hasAlpha = false);
    void updateColor(const PngImage& image, Rect region, const std::vector<std::uint16_t>& curve, int hue, int saturation, const SelectionMask& mask = {}, std::stop_token stop = {});
    Counts channel(int selection) const;
    int depth;
    std::array<Counts, 3> original, adjusted;
};
HistogramStats statistics(const Counts& counts);
}

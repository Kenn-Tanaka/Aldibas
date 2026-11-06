#pragma once
#include "ImageDocument.h"

namespace aldibas {
struct CropPoint { double x{},y{}; bool operator==(const CropPoint&) const = default; };
struct RotatedCrop {
    CropPoint origin;
    double width{},height{},angle{};
    int outputWidth{},outputHeight{};
    bool operator==(const RotatedCrop&) const = default;
    std::array<CropPoint,4> corners() const;
};
bool validRotatedCrop(const RotatedCrop& crop,int width,int height);
std::optional<RotatedCrop> cropFromThreePoints(const std::array<CropPoint,3>& points,int width,int height);
PngImage renderRotatedCrop(const PngImage& image,const RotatedCrop& crop,int previewWidth=0,int previewHeight=0);
}

#pragma once
#include "core/ImageDocument.h"
#include <span>

namespace aldibas {
std::optional<ImageResolution> imageResolution(double x,double y);
// TIFF IFD0, optionally preceded by Exif\0\0. Invalid/missing density is unknown.
std::optional<ImageResolution> exifResolution(std::span<const std::uint8_t> data);
std::vector<std::uint8_t> resolutionExif(ImageResolution value);
std::uint32_t resolutionInteger(double value,double scale,std::uint32_t maximum);
}

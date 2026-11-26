#pragma once
#include "core/ImageDocument.h"

namespace aldibas {

enum class SaveFormat { Png, Tiff, Gif, Jpeg, Bmp, WebP, Unsupported };
enum class SavePixelModel { FullColor, Indexed };
enum class SaveAlphaModel { None, Straight, Palette, BinaryTransparency, Composited };

struct SaveOutputInfo {
    SaveFormat format{SaveFormat::Unsupported};
    SavePixelModel pixels{SavePixelModel::FullColor};
    SaveAlphaModel alpha{SaveAlphaModel::None};
    int bitsPerChannel{}; // Zero for indexed output.
    int channelCount{}; // RGB/RGBA component count; zero for indexed output.
    int maximumPaletteEntries{}; // Zero for full-color output.
    bool reducesChannelDepth{};
    bool lossyColorEncoding{};
};

SaveFormat saveFormatForPath(const std::filesystem::path& path) noexcept;
// requestedDepth 0 uses edit depth; 8/16 are valid for full-color PNG/TIFF only.
SaveOutputInfo describeSaveOutput(const std::filesystem::path& path, const PngImage& image,
                                 const IndexedOptions& indexed, const WebPOptions& webp,
                                 int requestedDepth = 0);

} // namespace aldibas

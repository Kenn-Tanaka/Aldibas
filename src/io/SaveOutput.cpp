#include "SaveOutput.h"
#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace aldibas {
namespace {
bool extensionEquals(const std::wstring& extension, const wchar_t* expected) {
    if (extension.size() != std::wstring_view(expected).size()) return false;
    for (size_t i = 0; i < extension.size(); ++i) {
        auto a = extension[i], b = expected[i];
        if (a > 0x7f || b > 0x7f) return false;
        if (a >= L'A' && a <= L'Z') a += L'a' - L'A';
        if (b >= L'A' && b <= L'Z') b += L'a' - L'A';
        if (a != b) return false;
    }
    return true;
}

int paletteCapacity(const IndexedOptions& options, bool hasAlpha) {
    if (options.monochrome) return options.transparency && hasAlpha ? 3 : 2;
    if (options.perceptual) return std::clamp(options.paletteColors, 2, 256);
    return 256;
}
}

SaveFormat saveFormatForPath(const std::filesystem::path& path) noexcept {
    try {
        const auto extension = path.extension().wstring();
        if (extensionEquals(extension, L".png")) return SaveFormat::Png;
        if (extensionEquals(extension, L".tif") || extensionEquals(extension, L".tiff")) return SaveFormat::Tiff;
        if (extensionEquals(extension, L".gif")) return SaveFormat::Gif;
        if (extensionEquals(extension, L".jpg") || extensionEquals(extension, L".jpeg")) return SaveFormat::Jpeg;
        if (extensionEquals(extension, L".bmp")) return SaveFormat::Bmp;
        if (extensionEquals(extension, L".webp")) return SaveFormat::WebP;
    } catch (...) {
        return SaveFormat::Unsupported;
    }
    return SaveFormat::Unsupported;
}

SaveOutputInfo describeSaveOutput(const std::filesystem::path& path, const PngImage& image,
                                 const IndexedOptions& indexed, const WebPOptions& webp,
                                 int requestedDepth) {
    const int depth = image.buffer.depth;
    if (depth != 8 && depth != 16) throw std::invalid_argument("画像の編集深度が不正です。");
    if (requestedDepth != 0 && requestedDepth != 8 && requestedDepth != 16)
        throw std::invalid_argument("保存時のビット深度は8bitまたは16bitを指定してください。");

    SaveOutputInfo result;
    result.format = saveFormatForPath(path);
    const bool inputAlpha = image.hasAlpha;
    if (requestedDepth && result.format != SaveFormat::Png && result.format != SaveFormat::Tiff)
        throw std::invalid_argument("保存時のビット深度を選択できる形式はPNGとTIFFです。");
    if (requestedDepth && result.format == SaveFormat::Png && indexed.png8)
        throw std::invalid_argument("PNG-8ではチャンネル深度を選択できません。");
    const int outputDepth = requestedDepth ? requestedDepth : depth;
    switch (result.format) {
    case SaveFormat::Png:
        if (indexed.png8) {
            result.pixels = SavePixelModel::Indexed;
            result.maximumPaletteEntries = paletteCapacity(indexed, inputAlpha);
            result.alpha = indexed.transparency && inputAlpha ? SaveAlphaModel::Palette : SaveAlphaModel::None;
            result.reducesChannelDepth = depth == 16;
        } else {
            result.bitsPerChannel = outputDepth;
            result.channelCount = inputAlpha ? 4 : 3;
            result.alpha = inputAlpha ? SaveAlphaModel::Straight : SaveAlphaModel::None;
            result.reducesChannelDepth = outputDepth < depth;
        }
        break;
    case SaveFormat::Tiff:
        result.bitsPerChannel = outputDepth;
        result.channelCount = inputAlpha ? 4 : 3;
        result.alpha = inputAlpha ? SaveAlphaModel::Straight : SaveAlphaModel::None;
        result.reducesChannelDepth = outputDepth < depth;
        break;
    case SaveFormat::Gif:
        result.pixels = SavePixelModel::Indexed;
        result.maximumPaletteEntries = paletteCapacity(indexed, inputAlpha);
        result.alpha = indexed.transparency && inputAlpha ? SaveAlphaModel::BinaryTransparency : SaveAlphaModel::None;
        result.reducesChannelDepth = depth == 16;
        break;
    case SaveFormat::Jpeg:
        result.bitsPerChannel = 8;
        result.channelCount = 3;
        result.alpha = inputAlpha ? SaveAlphaModel::Composited : SaveAlphaModel::None;
        result.reducesChannelDepth = depth == 16;
        result.lossyColorEncoding = true;
        break;
    case SaveFormat::Bmp:
        result.bitsPerChannel = 8;
        result.channelCount = inputAlpha ? 4 : 3;
        result.alpha = inputAlpha ? SaveAlphaModel::Straight : SaveAlphaModel::None;
        result.reducesChannelDepth = depth == 16;
        break;
    case SaveFormat::WebP:
        result.bitsPerChannel = 8;
        result.channelCount = inputAlpha ? 4 : 3;
        result.alpha = inputAlpha ? SaveAlphaModel::Straight : SaveAlphaModel::None;
        result.reducesChannelDepth = depth == 16;
        result.lossyColorEncoding = !webp.lossless;
        break;
    case SaveFormat::Unsupported:
        break;
    }
    return result;
}

} // namespace aldibas

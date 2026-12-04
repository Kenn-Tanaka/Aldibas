#pragma once
#include "core/ImageDocument.h"
#include <stop_token>
#include <string>
#include <vector>

namespace aldibas {
inline constexpr int MaxTextLength=4096;
inline constexpr int MinTextSpacing=-64, MaxTextSpacing=256;
inline constexpr int MinTextWidthPercent=25, MaxTextWidthPercent=400;
inline constexpr int MinLineSpacingPercent=50, MaxLineSpacingPercent=300;
inline constexpr int MinTextPadding=-1000000, MaxTextPadding=1000000;
enum class TextAlignment { Left, Center, Right };
using TextBackgroundRgb=std::array<uint16_t,3>;
struct TextOptions {
    std::wstring text, font;
    int size{48}, width{400}, height{200};
    int spacing{}, widthPercent{100};
    int lineSpacingPercent{100};
    TextAlignment alignment{TextAlignment::Left};
    int x{}, y{};
    int paddingLeft{}, paddingTop{}, paddingRight{}, paddingBottom{};
    std::array<uint8_t,3> rgb{};
    bool shadow{};
    std::array<uint8_t,3> shadowRgb{};
    int shadowX{4}, shadowY{4}, blur{4}, shadowOpacity{65};
    bool background{};
    TextBackgroundRgb backgroundRgb{65535,65535,65535};
    int backgroundOpacity{50};
    bool hasText() const { return text.find_first_not_of(L" \t\r\n\u3000")!=std::wstring::npos; }
};
struct TextOverlay {
    PngImage image;
    int x{}, y{};
};
std::vector<std::wstring> textFontFamilies();
std::optional<TextOverlay> renderTextOverlay(const TextOptions&,const PngImage& target,std::stop_token stop={});
std::optional<TextBackgroundRgb> sampleTextBackground(const PngImage&,Rect,std::stop_token stop={});
}

#pragma once
#include "io/WicImageIO.h"
#include <array>
namespace aldibas {
void copyImage(HWND owner, WicImageIO& io, const PngImage& image, Rect selection, const SelectionMask& mask = {});
PngImage pasteImage(HWND owner, WicImageIO& io);
namespace detail {
// Owned payloads, in PNG / CF_DIBV5 / CF_DIB order, after closing the clipboard.
PngImage decodeClipboardImages(WicImageIO& io,const std::array<std::vector<BYTE>,3>& inputs);
}
}

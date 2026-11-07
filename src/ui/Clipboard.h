#pragma once
#include "io/WicImageIO.h"
#include <array>
#include <functional>
#include <optional>
namespace aldibas {
void copyImage(HWND owner, WicImageIO& io, const PngImage& image, Rect selection, const SelectionMask& mask = {});
struct ClipboardReadMetrics {
    double lockedMilliseconds{},maximumLockMilliseconds{};
    size_t acquisitions{};
};
PngImage pasteImage(HWND owner, WicImageIO& io,ClipboardReadMetrics* metrics=nullptr);
namespace detail {
struct ClipboardInput {
    std::vector<BYTE> bytes;
    DWORD sequence{};
    DWORD sequenceBeforeRead{};
};
// The reader owns the clipboard during capture and records both sequence
// numbers so delayed rendering within that acquisition can be accepted.
using ClipboardReader=std::function<ClipboardInput(size_t,std::optional<DWORD>)>;
PngImage readClipboardImages(WicImageIO& io,const ClipboardReader& reader);
// Owned payloads, in PNG / CF_DIBV5 / CF_DIB order, after closing the clipboard.
PngImage decodeClipboardImages(WicImageIO& io,const std::array<std::vector<BYTE>,3>& inputs);
}
}

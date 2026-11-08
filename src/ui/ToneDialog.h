#pragma once
#include "core/Histogram.h"
#include <windows.h>

namespace aldibas {
inline constexpr UINT TonePreviewMessage = WM_APP + 1;
struct ToneResult {Histogram histogram; std::optional<PngImage> patch;};
struct ToneSettings {
    int brightness{}, contrast{}, gamma{100};
    const ImageBuffer& source;
    const PngImage& sourceImage;
    SelectionMask mask;
    int hue{}, saturation{}, focus{101};
    std::shared_ptr<const Histogram> histogram;
    Counts current;
    bool histogramReady{};
    int hovered{-1};
    bool selected;
    Rect region;
    HWND owner{};
    bool accepting{},valid{true};
    size_t budget;
    std::optional<PngImage> patch;
    BackgroundJob<ToneResult> job;
    ToneSettings(const PngImage& image, Rect targetRegion, bool hasSelection,size_t limit,const SelectionMask& selection = {})
        : source(image.buffer),sourceImage(image), mask(selection), current(size_t(1)<<image.buffer.depth), selected(hasSelection), region(targetRegion),budget(limit) {}
};

INT_PTR CALLBACK toneDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l);
}

#pragma once
#include "core/Filter.h"
#include <windows.h>
#include <functional>

namespace aldibas {
std::optional<PngImage> editFilter(HWND owner,const PngImage& source,size_t budget,FilterOptions& options,
    const std::function<void(const PngImage*,Rect)>& preview);
}

#pragma once
#include "core/ImageGeometry.h"
#include <windows.h>
#include <optional>
namespace aldibas {
// The caller locks the document until this modal and its worker have ended.
std::optional<PngImage> editGeometry(HWND owner,const ImageDocument&,bool rotation,std::array<uint16_t,3> background={65535,65535,65535});
std::optional<ImageBuffer> prepare16BitPromotion(HWND owner,const ImageDocument& document);
std::optional<ImageBuffer> prepare16BitPromotionForOpen(HWND owner,const ImageBuffer& source);
}

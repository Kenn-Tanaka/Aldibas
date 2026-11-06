#pragma once
#include "core/PaintColors.h"
#include "io/WicImageIO.h"

namespace aldibas {
bool editPaintColors(HWND owner,WicImageIO& io,PaintColors& colors,int depth,const std::vector<std::uint8_t>& icc,const DisplayCorrection& correction = {});
}

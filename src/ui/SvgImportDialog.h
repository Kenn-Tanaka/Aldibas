#pragma once
#include "io/SvgImport.h"
#include <windows.h>

namespace aldibas {
std::optional<PngImage> importSvg(HWND owner,const std::filesystem::path& path);
}

#pragma once
#include "core/ImageDocument.h"
#include <windows.h>

namespace aldibas {
// Selects the per-channel depth for full-color PNG/TIFF output.
// Returns IDOK, IDCANCEL, or -1 if the dialog could not be created.
int showSaveOutputDialog(HWND owner, const PngImage& image, bool tiff, int& outputDepth);
}

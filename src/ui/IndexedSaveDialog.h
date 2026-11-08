#pragma once
#include "io/WicImageIO.h"
#include <windows.h>

namespace aldibas {
// Returns IDOK, IDCANCEL, or -1 if the dialog could not be created.
int showIndexedSaveDialog(HWND owner,IndexedOptions& options,bool gif=false,
    const PngImage* image=nullptr,WicImageIO* io=nullptr,const DisplayCorrection& correction={},std::optional<PngImage>* edited=nullptr);
}

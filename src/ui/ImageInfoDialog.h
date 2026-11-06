#pragma once
#include "core/ImageDocument.h"
#include <windows.h>
namespace aldibas {
std::wstring imageInformation(const ImageDocument& document);
void showImageInformation(HWND owner,const ImageDocument& document);
}

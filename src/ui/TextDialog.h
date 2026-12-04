#pragma once
#include "TextOverlay.h"
#include <functional>
#include <windows.h>

namespace aldibas {
struct View;
using TextBoxPreview=std::function<void(const PngImage*,Rect box,int x,int y,std::optional<Rect> sample)>;
std::optional<TextOverlay> editTextOverlay(HWND owner,HWND canvas,const PngImage& target,const View& view,Rect visible,
    std::vector<std::wstring>& favorites,const TextBoxPreview& preview);
}

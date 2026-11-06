#pragma once
#include "io/WicImageIO.h"

namespace aldibas {
// Premultiplied RGBA16, composited onto white and quantized after resizing.
void drawScreenPixels(HDC dc,RECT destination,RECT clip,std::span<const BYTE> pixels,int width,int height);
void drawScreenImage(WicImageIO& io,const PngImage& image,HWND window,HDC dc,RECT destination,RECT clip,const DisplayCorrection& correction);
}

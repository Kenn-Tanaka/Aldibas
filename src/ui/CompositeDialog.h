#pragma once
#include "gfx/Canvas.h"
#include <functional>

namespace aldibas {
using CompositePreview=std::function<void(const PngImage*,const CompositeOptions&,const View&,bool,std::optional<GeometrySize>)>;
bool editComposite(HWND owner,HWND canvas,WicImageIO& io,const PngImage& target,std::span<const ImageDocument* const> sources,
                   const View& view,std::optional<PngImage>& prepared,CompositeOptions& options,const CompositePreview& preview,const DisplayCorrection& correction = {},std::span<const std::wstring> labels = {});
}

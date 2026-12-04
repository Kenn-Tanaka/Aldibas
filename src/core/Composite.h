#pragma once
#include "ImageDocument.h"

namespace aldibas {
enum class BlendMode { Normal, Add, Subtract, Multiply, Difference, Lighten, Darken };
struct CompositeOptions {
    int x{},y{},opacity{100};
    BlendMode mode{BlendMode::Normal};
    bool expand{};
    SelectionMask mask;
};
// Coordinates remain relative to the original destination, including negative origins.
Rect compositeBounds(const PngImage& destination,const PngImage& source,const CompositeOptions& options);
Rect compositeBounds(const PngImage& destination,GeometrySize sourceSize,const CompositeOptions& options);
PngImage compositeTile(const PngImage& destination,const PngImage& source,const CompositeOptions& options,Rect region);
PngImage compositeResizePreview(const PngImage& destination,const PngImage& source,GeometrySize sourceSize,
                               const CompositeOptions& options,Rect region,GeometrySize rasterSize);
}

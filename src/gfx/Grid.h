#pragma once
#include "core/ImageDocument.h"
#include <d2d1_1.h>

namespace aldibas {
struct GridSettings {
    bool enabled{};
    int spacingX{64},spacingY{64};
    std::array<uint8_t,3> color{255,255,255}; // Display RGB, independent of image ICC/depth.
    int opacity{40};
    bool operator==(const GridSettings&) const = default;
};
struct GridLayout {
    D2D1_RECT_F clip{};
    std::vector<float> vertical,horizontal;
};
GridLayout gridLayout(const GridSettings&,Rect image,float x,float y,float scale,UINT width,UINT height);
void drawGrid(ID2D1DeviceContext&,ID2D1SolidColorBrush&,const GridSettings&,const GridLayout&);
}

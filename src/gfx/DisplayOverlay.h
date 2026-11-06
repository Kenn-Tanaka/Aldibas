#pragma once
#include "Grid.h"

namespace aldibas {
enum class MaskView { None,Overlay,Image };
struct OverlaySettings {
    bool selectionBoundary{true},pixelGrid{};
    MaskView mask{MaskView::None};
};
struct MaskDisplayBitmap {
    int width{},height{},step{1};
    D2D1_RECT_F bounds{},clip{};
    std::vector<uint32_t> pixels; // Premultiplied BGRA8; display data only.
};
bool sameSelection(const SelectionMask&,const SelectionMask&);
MaskDisplayBitmap maskDisplayBitmap(const SelectionMask&,MaskView,Rect image,float x,float y,float scale,UINT width,UINT height,UINT maximumBitmapSize=16384);
GridLayout pixelGridLayout(bool enabled,Rect image,float x,float y,float scale,UINT width,UINT height);
}

#pragma once
#include "ImageDocument.h"

namespace aldibas {
enum class SelectionOperation { Replace, Add, Subtract, Intersect };
SelectionMask similarColorSelection(const PngImage& image,int x,int y,int tolerancePercent,bool contiguous,const SelectionMask& constraint = {});
SelectionMask combineSelections(const SelectionMask& base,const SelectionMask& extra,SelectionOperation operation,int width,int height);
SelectionMask invertSelection(const SelectionMask& mask,int width,int height);
}

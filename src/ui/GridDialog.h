#pragma once
#include "gfx/Grid.h"
#include <functional>

namespace aldibas {
bool editGrid(HWND owner,GridSettings& settings,const std::function<void(const GridSettings&)>& preview);
}

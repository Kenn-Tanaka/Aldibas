#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <windows.h>

namespace aldibas {
using PickerRgb=std::array<std::uint8_t,3>;
std::optional<PickerRgb> chooseRgbColor(HWND owner,PickerRgb initial);
}

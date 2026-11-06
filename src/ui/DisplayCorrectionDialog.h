#pragma once
#include "io/DisplayCorrection.h"
#include <windows.h>
#include <functional>
namespace aldibas {bool editDisplayCorrection(HWND owner,DisplayCorrection& settings,const std::function<void(const DisplayCorrection&)>& preview);}

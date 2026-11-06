#pragma once
#include "io/WicImageIO.h"

namespace aldibas {
enum class CaptureMode { Rectangle, Window, Client };
RECT captureBounds(HWND target,CaptureMode mode);
PngImage captureScreen(RECT bounds);
// Returns screen pixels as a new unsaved image; cancellation has no result.
std::optional<PngImage> showScreenCapture(HWND owner);
}

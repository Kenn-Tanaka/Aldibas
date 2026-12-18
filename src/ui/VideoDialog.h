#pragma once
#include "core/ImageDocument.h"
#include <filesystem>
#include <functional>
#include <windows.h>

namespace aldibas {
std::filesystem::path chooseVideoFile(HWND owner);
std::optional<PngImage> editVideo(HWND owner,HWND canvas,const std::filesystem::path& path,
    const std::function<void(const PngImage*)>& preview,
    const std::function<void(const std::filesystem::path&)>& exported={});
}

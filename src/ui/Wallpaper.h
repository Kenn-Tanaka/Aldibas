#pragma once
#include "io/WicImageIO.h"
#include <functional>

namespace aldibas {
struct WallpaperTarget {
    std::function<std::filesystem::path()> current;
    std::function<void(const std::filesystem::path&)> apply;
};
PngImage wallpaperImage(WicImageIO& io,const PngImage& image);
std::filesystem::path setImageWallpaper(WicImageIO& io,const PngImage& image,
    const std::filesystem::path& cache,const WallpaperTarget& target);
void showWallpaper(HWND owner,WicImageIO& io,const PngImage& image);
}

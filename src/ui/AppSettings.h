#pragma once
#include "UiFont.h"
#include "core/PaintStroke.h"
#include "gfx/DisplayOverlay.h"
#include "RecentFiles.h"
#include "io/DisplayCorrection.h"

namespace aldibas {
struct SaveDefaults {
    JpegOptions jpeg;
    WebPOptions webp;
    IndexedOptions indexed; // png8 stays document-local; never a common default.
    int tiffCompression{1};
};
struct AppSettings {
    UiFontSettings font;
    RecentFiles recent;
    DisplayCorrection display;
    SaveDefaults save;
    GridSettings grid;
    OverlaySettings overlays;
    PaintColors colors;
    BrushSettings brush;
    unsigned historyMiB{512};
    int fillTolerance{};
    bool toolbar{true},status{true};
};
std::filesystem::path appSettingsPath();
AppSettings loadAppSettings(const std::filesystem::path& path);
void saveAppSettings(const std::filesystem::path& path,const AppSettings& settings);
void applySaveDefaults(ImageDocument& document,const SaveDefaults& settings);
}

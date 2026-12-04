#pragma once
#include "UiFont.h"
#include "core/PaintStroke.h"
#include "gfx/DisplayOverlay.h"
#include "RecentFiles.h"
#include "io/DisplayCorrection.h"
#include <span>
#include <string>
#include <vector>

namespace aldibas {
inline constexpr size_t MaxFavoriteTextFonts=10;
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
    std::vector<std::wstring> textFonts;
    unsigned historyMiB{512};
    int fillTolerance{};
    bool toolbar{true},status{true};
};
std::filesystem::path appSettingsPath();
AppSettings loadAppSettings(const std::filesystem::path& path);
void saveAppSettings(const std::filesystem::path& path,const AppSettings& settings);
enum class RecentChangeKind { None, Remember, Configure };
struct RecentChange {
    RecentChangeKind kind{RecentChangeKind::None};
    std::filesystem::path path;
    bool changeLimit{};
    bool clear{};
};
struct SettingsTransactionResult {AppSettings settings;bool written{};};
// Applies only explicitly changed scalar fields and the supplied history intent.
// No-op transactions leave the file untouched. Cooperating writers must all use
// this transaction entry point for the same destination.
SettingsTransactionResult updateAppSettings(const std::filesystem::path& path,const AppSettings& baseline,
                                             const AppSettings& desired,const RecentChange& recent={},
                                             std::span<const std::string> explicitFields={});
void applySaveDefaults(ImageDocument& document,const SaveDefaults& settings);
}

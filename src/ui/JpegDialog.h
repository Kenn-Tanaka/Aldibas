#pragma once
#include "io/WicImageIO.h"
#include "io/OwnedTemporaryFile.h"
#include <memory>
#include <optional>

namespace aldibas {
struct JpegDialogResult {
    JpegOptions options;
    std::uintmax_t bytes{};
    std::unique_ptr<OwnedTemporaryFile> output;
};
// Borrows the image and display I/O until the modal dialog and its worker finish.
// outputLocation supplies the destination directory; only the caller publishes.
std::optional<JpegDialogResult> showJpegDialog(HWND owner,const PngImage& image,WicImageIO& io,
    const JpegOptions& options,const DisplayCorrection& correction,
    const std::filesystem::path& outputLocation,bool previewOnly=false,uint64_t sourceId=0);
}

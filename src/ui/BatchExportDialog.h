#pragma once
#include "io/BatchExport.h"
#include "io/WicImageIO.h"
#include <functional>
#include <optional>
namespace aldibas {
struct BatchDialogSource {BatchExportSource source;std::wstring name;const PngImage* image{};};
struct BatchPreviewSummary {JpegOptions options;std::uintmax_t bytes{};};
using BatchPreview=std::function<std::optional<BatchPreviewSummary>(HWND,uint64_t,const PngImage&,const JpegOptions&)>;
// Sources remain immutable until this modal dialog and every preview worker have ended.
void showBatchJpegExport(HWND owner,std::span<const BatchDialogSource> sources,const JpegOptions& initial,const BatchPreview& preview,
    const std::function<void(const std::filesystem::path&)>& exported={});
}

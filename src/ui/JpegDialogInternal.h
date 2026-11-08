#pragma once
// Internal state shared by the dialog implementation and focused UI tests.
// Production callers use JpegDialog.h and do not manage jobs or generations.
#include "JpegDialog.h"
#include <future>
#include <stop_token>

namespace aldibas {
struct JpegPreviewResult {
    PngImage image;
    std::uintmax_t bytes;
    unsigned generation;
    std::unique_ptr<OwnedTemporaryFile> output;
};
struct JpegDialogState {
    const PngImage& image;
    WicImageIO& io;
    JpegOptions options;
    DisplayCorrection correction;
    COLORREF customColors[16]{};
    std::filesystem::path temporary;
    std::unique_ptr<OwnedTemporaryFile> output;
    std::future<JpegPreviewResult> job;
    std::stop_source stop;
    std::optional<PngImage> decoded;
    unsigned generation{}, ready{};
    bool pending{}, zoom{}, initializing{true}, closing{};
    POINT pan{}, drag{};
    bool previewOnly{};
    uint64_t sourceId{};
    std::uintmax_t bytes{};
    ~JpegDialogState();
};

INT_PTR CALLBACK jpegDialog(HWND,UINT,WPARAM,LPARAM);
}

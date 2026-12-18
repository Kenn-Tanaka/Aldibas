#pragma once
#include "core/ImageDocument.h"
#include "DisplayCorrection.h"
#include "MonitorProfile.h"
#include "MonitorProfileChanges.h"
#include <map>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <utility>
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

namespace aldibas {
using Microsoft::WRL::ComPtr;
class HResultError : public std::runtime_error {
    HRESULT hr_;
public:
    HResultError(HRESULT hr, std::string message) : std::runtime_error(std::move(message)), hr_(hr) {}
    HRESULT code() const noexcept { return hr_; }
};
void check(HRESULT hr, const char* operation);
bool isTiffPath(const std::filesystem::path& path);
bool isJpegPath(const std::filesystem::path& path);
bool isWebPPath(const std::filesystem::path& path);
bool isAvifPath(const std::filesystem::path& path);
void convertGrayToRgb(PngImage& image);
PngImage prepareCompositeSource(const PngImage& source,const PngImage& destination,std::stop_token stop={});
std::array<BYTE,3> jpegPixel(const BYTE* pixel, int depth, const JpegOptions& options);
void encodeJpeg(const std::filesystem::path& path,const PngImage& image,const JpegOptions& options);
// Borrows an empty writable handle; closes only its duplicate, after checked flush/close.
void encodeJpegHandle(HANDLE output,const PngImage& image,const JpegOptions& options,std::stop_token stop={});
PngImage decodeWebP(const std::filesystem::path& path);
PngImage decodeAvif(const std::filesystem::path& path);
void encodeWebP(const std::filesystem::path& path,const PngImage& image,const WebPOptions& options);
void encodeWebPHandle(HANDLE output,const PngImage& image,const WebPOptions& options,std::stop_token stop={});
class WicImageIO {
public:
    explicit WicImageIO(MonitorProfileLoader loader = loadMonitorProfile,std::shared_ptr<MonitorProfileChanges> changes={}):monitorLoader_(std::move(loader)),monitorChanges_(std::move(changes)){}
    PngImage decode(IStream* stream);
    void encodePng(IStream* stream, const PngImage& image, bool interlaced = false);
    PngImage load(const std::filesystem::path& path);
    PngImage loadJpegHandle(HANDLE handle);
    // outputDepth: 0 preserves edit depth; 8/16 override only full-color PNG/TIFF output.
    void save(const std::filesystem::path& path, const PngImage& image, bool interlaced = false, const JpegOptions& jpeg = {}, int tiffCompression = 1, const WebPOptions& webp = {}, const IndexedOptions& indexed = {},std::stop_token stop={},int outputDepth=0);
    // Convert an editing image for file/clipboard/desktop output using sRGB.
    ComPtr<IWICBitmapSource> exportTileSrgb(const PngImage& image, Rect rect, bool premultiply = true,const DisplayCorrection& correction = {});
    // Screen-only conversion; never use the monitor profile for exported pixels.
    ComPtr<IWICBitmapSource> screenTile(const PngImage& image,Rect rect,HWND window,bool premultiply=true,const DisplayCorrection& correction={});
    ComPtr<IWICBitmapSource> screenTile16(const PngImage& image,Rect rect,HWND window,bool premultiply=true,const DisplayCorrection& correction={});
    std::shared_ptr<const MonitorProfile> screenProfile(HWND window);
    void invalidateScreenProfiles(){monitorProfiles_.clear();}
    bool pollScreenProfileChanges();
private:
    PngImage loadRasterStream(IStream* stream,const std::filesystem::path& path);
    ComPtr<IWICBitmapSource> convertTileToOutputProfile(const PngImage&,Rect,bool,const DisplayCorrection&,std::span<const std::uint8_t> outputIcc,bool highPrecision=false);
    DisplayGamma16 gamma16_;
    MonitorProfileLoader monitorLoader_;
    std::shared_ptr<MonitorProfileChanges> monitorChanges_;
    std::uint64_t monitorGeneration_{};
    std::map<HMONITOR,std::shared_ptr<const MonitorProfile>> monitorProfiles_;
    void encodeRaster(IStream*, const PngImage&, bool interlaced, bool tiff, int compression,int outputDepth=0);
    void encodeBmp(IStream* stream, const PngImage& image);
    void encodeIndexed(IStream* stream, const PngImage& image, bool gif, const IndexedOptions& options,std::stop_token stop={});
    IWICImagingFactory* factory();
    ComPtr<IWICImagingFactory> factory_;
};
}

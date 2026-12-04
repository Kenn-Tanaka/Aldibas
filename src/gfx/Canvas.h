#pragma once
#include "io/WicImageIO.h"
#include "core/RotatedCrop.h"
#include "core/Composite.h"
#include "core/Filter.h"
#include "core/PixelAnalysis.h"
#include "Grid.h"
#include "DisplayOverlay.h"
#include "ScreenResolve.h"
#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <map>
#include <vector>

namespace aldibas {
inline constexpr int TextBoxHandleRadiusDip=4;
struct View {
    float x{}, y{}, scale{1};
    void fit(const ImageBuffer& image, int width, int height);
    POINT imagePoint(POINT client, const ImageBuffer& image) const;
    D2D1_RECT_F tileBounds(Rect rect) const;
    Rect visibleRect(const ImageBuffer& image,int width,int height) const;
};

class Canvas {
public:
    void setGrid(const GridSettings& settings) { grid_=settings; }
    void setOverlays(const OverlaySettings& settings) { overlays_=settings; }
    void setTextBox(std::optional<Rect> box,std::optional<Rect> sample={}) { textBox_=box; textSample_=sample; }
    void setDisplayCorrection(const DisplayCorrection& settings){validateDisplayCorrection(settings);if(correction_!=settings){correction_=settings;clearImage();}}
    void clearImage() { tiles_.clear(); resizeCompositeBitmap_.Reset(); filterTiles_.clear(); selectionOverlay_.Reset(); overlayMask_.reset(); maskDisplay_.Reset(); maskDisplayValid_=false; maskDisplaySelection_={}; }
    // Call whenever the preview pixels or their image-space region change.
    void invalidateFilterPreview() { filterTiles_.clear(); }
    void resize();
    bool drawMessage(HWND hwnd,const wchar_t* text);
    void drawComposite(HWND hwnd,WicImageIO& io,const PngImage& destination,const PngImage& source,const CompositeOptions& options,const View& view,DisplayChannel channel=DisplayChannel::Normal,bool frameOnly=false,std::optional<GeometrySize> resizePreview={},bool outline=true);
    void draw(HWND hwnd, WicImageIO& io, const PngImage& image, const View& view, Rect selection,
              Rect previewRegion = {}, const std::array<std::span<const std::uint16_t>,3>& previewCurves = {}, int hue = 0, int saturation = 0, const SelectionMask& mask = {}, std::span<const SelectionPoint> draft = {}, SelectionPoint hover = {}, bool corners = false, int highlightedVertex = -1,const PaintStroke* stroke = nullptr,std::span<const CropPoint> cropOutline={},std::span<const CropPoint> cropHandles={},int cropHighlight=-1,const PngImage* filter=nullptr,DisplayChannel channel=DisplayChannel::Normal,Rect filterRegion={});
private:
    void drawTextBox(const View& view,UINT dpi);
    std::optional<Rect> textBox_,textSample_;
    ComPtr<ID2D1Bitmap1> resizeCompositeBitmap_;
    friend struct DisplayCorrectionTestAccess;
    friend struct TabTestAccess;
    friend struct MonitorProfileTestAccess;
    friend struct HighPrecisionDisplayTestAccess;
    GridSettings grid_;
    OverlaySettings overlays_;
    DisplayCorrection correction_;
    void updateScreenProfile(WicImageIO& io,HWND window);
    ComPtr<ID2D1Bitmap1> uploadScreenTile(WicImageIO&,const PngImage&,Rect,HWND);
    HRESULT endFrame();
    std::shared_ptr<const MonitorProfile> screenProfile_;
    void updateMaskDisplay(const SelectionMask&,Rect,const View&,D2D1_SIZE_U);
    void drawMaskDisplay();
    ComPtr<ID2D1Bitmap1> maskDisplay_;
    bool maskDisplayValid_{};
    SelectionMask maskDisplaySelection_;
    Rect maskDisplayImage_{};
    View maskDisplayView_;
    D2D1_SIZE_U maskDisplaySize_{};
    MaskView maskDisplayMode_{};
    D2D1_RECT_F maskDisplayBounds_{},maskDisplayClip_{};
    void initialize(HWND hwnd);
    void reset();
    void updateSelectionOverlay(const SelectionMask& mask,const View& view,D2D1_SIZE_U size);
    ComPtr<ID2D1DeviceContext> context_;
    ComPtr<IDXGISwapChain1> swap_;
    ComPtr<ID2D1Bitmap1> target_;
    ComPtr<ID2D1Bitmap1> highTarget_;
    ScreenResolve resolve_;
    ComPtr<ID2D1SolidColorBrush> brush_;
    ComPtr<IDWriteTextFormat> cornerFormat_;
    UINT cornerDpi_{};
    ComPtr<IDWriteTextFormat> messageFormat_;
    UINT messageDpi_{};
    bool graphicsStarted_{};
    bool softwareOnly_{}; // Test seam for the production WARP fallback.
    ComPtr<ID2D1Bitmap1> selectionOverlay_;
    std::shared_ptr<const RasterSelection> overlayMask_;
    View overlayView_;
    D2D1_SIZE_U overlaySize_{};
    D2D1_RECT_F overlayBounds_{};
    std::map<std::pair<int,int>, ComPtr<ID2D1Bitmap1>> tiles_;
    std::map<std::pair<int,int>, ComPtr<ID2D1Bitmap1>> filterTiles_;
};
}

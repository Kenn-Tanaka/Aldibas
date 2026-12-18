#pragma once
#include "gfx/Canvas.h"
#include "core/SelectionGeometry.h"
#include "core/SelectionOperations.h"
#include "core/PaintColors.h"
#include "core/PaintStroke.h"
#include "core/RotatedCrop.h"
#include "AppSettings.h"
#include "DocumentTabStore.h"
#include <optional>
#include <vector>

namespace aldibas {
class MainFrame {
public:
    explicit MainFrame(std::filesystem::path settingsPath = {}):settingsPath_(std::move(settingsPath)){}
    MainFrame(const MainFrame&)=delete;
    MainFrame& operator=(const MainFrame&)=delete;
    MainFrame(MainFrame&&)=delete;
    MainFrame& operator=(MainFrame&&)=delete;
    int run(HINSTANCE instance, int show, const wchar_t* initialPath);
private:
    friend struct BatchDialogTestAccess;
    friend struct TabTestAccess;
    friend struct FontTestAccess;
    friend struct ZoomTestAccess;
    friend struct WindowDisplayTestAccess;
    friend struct DesktopWorkflowTestAccess;
    friend struct BulkDocumentsTestAccess;
    friend struct SettingsWorkflowTestAccess;
    friend struct RecentFilesTestAccess;
    friend struct DisplayCorrectionTestAccess;
    friend struct CommandCompatibilityTestAccess;
    friend struct GeometryTestAccess;
    friend struct MonitorProfileTestAccess;
    friend struct AvifWorkflowTestAccess;
    friend struct LicenseWorkflowAccess;
    friend struct SaveDepthWorkflowTestAccess;
    static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK canvasProc(HWND, UINT, WPARAM, LPARAM);
    static INT_PTR CALLBACK selectionPanelProc(HWND,UINT,WPARAM,LPARAM);
    static INT_PTR CALLBACK pixelInfoProc(HWND,UINT,WPARAM,LPARAM);
    static INT_PTR CALLBACK imageHistogramProc(HWND,UINT,WPARAM,LPARAM);
    static LRESULT CALLBACK histogramGraphProc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
    void showPixelInfo();
    void showImageHistogram();
    void syncAnalysisPanels();
    void syncPixelInfo();
    void advanceImageHistogram();
    void publishImageHistogram();
    void histogramHover();
    void drawImageHistogram(const DRAWITEMSTRUCT&);
    LRESULT handle(HWND, UINT, WPARAM, LPARAM);
    LRESULT handleCanvas(HWND, UINT, WPARAM, LPARAM);
    void open(const std::filesystem::path&,bool promote16 = false);
    void openVideo(const std::filesystem::path&);
    void addDocument(ImageDocument next,bool inheritSaveSettings = false);
    AppSettings sessionSettings() const;
    void writeSettings(const AppSettings& settings,const RecentChange& recent = {},std::span<const std::string> explicitFields = {});
    void setDisplayCorrection(const DisplayCorrection& settings);
    DisplayCorrection displayCorrection_;
    void rememberFile(const std::filesystem::path& path);
    void syncRecentMenu();
    HMENU recentMenu_{};
    AppSettings settings_;
    AppSettings persistedSettings_;
    std::filesystem::path settingsPath_;
    bool settingsWritable_{true};
    void finishPolygon();
    void showSelectionPanel();
    void syncSelectionPanel(bool reset = false);
    void editSelectionPanel(int control);
    void editPolygonVertex(int control);
    void setCropPanelMode(bool enabled);
    void syncRotatedCropPanel(bool reset);
    void editRotatedCrop(int control);
    void drawRotatedCropPreview(const DRAWITEMSTRUCT& item);
    bool setCropPoints(std::vector<CropPoint> points);
    bool setCropGeometry(RotatedCrop crop);
    void cancelCropDrag();
    void finishRotatedCrop(bool newImage);
    void setSelection(SelectionMask mask);
    void applySelection(SelectionMask mask,const SelectionMask& base,SelectionOperation operation);
    void cancelSelectionGesture();
    void cancelPaint();
    void updatePaint(POINT point);
    SelectionOperation selectionOperation(WPARAM keys) const;
    bool save(bool as, bool detailed = false);
    bool mayReplace();
    bool closeCurrent();
    bool closeAll();
    void command(int id);
    void refresh(bool imageChanged = false);
    void layout();
    void updateWindowIcons(unsigned dpi);
    void toggleFullScreen();
    bool fullScreen_{},toolbarVisible_{true},statusVisible_{true};
    LONG_PTR windowedStyle_{};
    WINDOWPLACEMENT windowedPlacement_{sizeof(WINDOWPLACEMENT)};
    void fit();
    std::vector<uint64_t> savingPeers(const std::filesystem::path& path) const;
    static bool sameSaveTarget(const std::filesystem::path& left,const std::filesystem::path& right);
    void notifySaved(const std::vector<uint64_t>& peers);
    void notifyExternalOutput(const std::filesystem::path& path);
    DocumentTabStore tabStore_;
    HWND tabsWindow_{},tabClose_{},tabList_{};
    bool tabsVisible_{};
    std::wstring tabTooltip_;
    const ImageDocument& tabDocument(size_t index) const;
    std::wstring tabName(size_t index, HDC tabDc = nullptr, int maxWidth = 0) const;
    void syncTabs();
    void switchTab(size_t index);
    void rememberTab();
    void restoreTab();
    void stopTabGesture();
    void showTabList();
    std::filesystem::path chooseFile(bool saving);
    HFONT uiFont_{};
    HICON largeIcon_{},smallIcon_{};
    int activeFontPoints_{};
    HWND window_{}, canvasWindow_{}, status_{};
    HWND selectionPanel_{};
    HWND pixelInfoPanel_{},imageHistogramPanel_{};
    DisplayChannel displayChannel_{};
    int inspectorFormat_{},histogramChannel_{},histogramHovered_{-1};
    std::optional<POINT> inspectedClient_;
    bool trackingInspector_{};
    uint64_t analysisDocumentSerial_{},histogramSerial_{UINT64_MAX},histogramRevision_{UINT64_MAX};
    std::optional<ImageHistogram> imageHistogram_;
    Counts imageHistogramCounts_,imageHistogramPrefix_;
    SelectionGeometry selectionGeometry_;
    Rect panelObserved_{},panelRange_{};
    int panelImageWidth_{},panelImageHeight_{},panelEditControl_{};
    int panelVertexIndex_{};
    std::vector<SelectionPoint> panelObservedPolygon_;
    std::shared_ptr<const RasterSelection> panelObservedRaster_;
    bool panelPolygon_{};
    bool panelCrop_{},rotatedCropMode_{},cropSizeManual_{},cropPreviewEnabled_{true};
    std::vector<CropPoint> cropPoints_,cropDragPoints_;
    std::optional<RotatedCrop> rotatedCrop_,cropDragBase_,cropPreviewGeometry_;
    std::shared_ptr<const MonitorProfile> cropPreviewProfile_;
    std::uint64_t cropRevision_{},cropPanelRevision_{UINT64_MAX};
    int cropPointIndex_{},cropDragPoint_{-1};
    bool cropDragging_{},cropRotating_{};
    double cropDragAngle_{};
    CropPoint cropHover_{};
    std::vector<BYTE> cropPreviewPixels_;
    int cropPreviewWidth_{},cropPreviewHeight_{};
    bool panelUpdating_{},panelValid_{},panelSupported_{},selectionCorners_{};
    WicImageIO io_;
    Canvas canvas_;
    bool zoomTool_{},zoomDragging_{},zoomMoved_{},zoomFitOriginal_{};
    void cancelZoom();
    POINT zoomStart_{};
    View zoomOriginal_;
    GridSettings grid_;
    OverlaySettings overlays_;
    bool modalPreviewActive_{};
    const PngImage* compositeSource_{};
    const PngImage* videoPreview_{};
    bool videoActive_{};
    bool compositeFrameOnly_{};
    bool compositeOutline_{true};
    std::optional<GeometrySize> compositeResizePreview_;
    CompositeOptions compositeOptions_;
    const PngImage* filterPreview_{};
    Rect filterPreviewRegion_{};
    ImageDocument* document_{}; // Borrowed from the active stable tab record.
    unsigned historyMiB_{512};
    PaintColors paintColors_;
    bool eyedropper_{},noTool_{};
    enum class PaintTool { None,Freehand,Line,Fill,Spray,Restore };
    PaintTool paintTool_{};
    BrushSettings brush_;
    int fillTolerance_{};
    std::optional<PaintStroke> paintStroke_;
    std::shared_ptr<const UndoPaintSource> undoPaintSource_;
    std::optional<SelectionPoint> lastPaintPoint_;
    SelectionPoint paintAnchor_{};
    bool paintRight_{};
    View view_;
    Rect selection_{};
    bool ellipseSelection_{};
    bool currentEllipse_{},similarSelection_{},similarContiguous_{true};
    int similarTolerance_{10};
    SelectionOperation selectionOperation_{SelectionOperation::Replace},gestureOperation_{};
    SelectionMask selectionBase_;
    bool selectionGesture_{};
    std::shared_ptr<const RasterSelection> selectionRaster_;
    bool polygonMode_{};
    std::vector<SelectionPoint> selectionPolygon_,polygonDraft_;
    SelectionPoint polygonHover_{};
    SelectionMask selectionMask() const { return {selection_,selection_.width()>0?currentEllipse_:ellipseSelection_,selectionPolygon_,selectionRaster_}; }
    int previewHue_{}, previewSaturation_{};
    std::array<std::vector<std::uint16_t>,3> customPreview_;
    Rect previewRegion_{};
    std::vector<std::uint16_t> previewCurve_;
    POINT anchor_{}, panPoint_{};
    bool pendingSelection_{};
    POINT selectionPress_{};
    bool selecting_{}, panning_{}, fitView_{true};
};
}

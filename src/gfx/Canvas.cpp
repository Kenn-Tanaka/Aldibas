#include "Canvas.h"
#include "core/PaintStroke.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <stdexcept>

namespace aldibas {
namespace {
bool isDeviceLoss(HRESULT hr) noexcept {
    return hr==D2DERR_RECREATE_TARGET || hr==DXGI_ERROR_DEVICE_REMOVED ||
           hr==DXGI_ERROR_DEVICE_RESET || hr==DXGI_ERROR_DEVICE_HUNG;
}
}
ComPtr<ID2D1Bitmap1> Canvas::uploadScreenTile(WicImageIO& io,const PngImage& image,Rect rect,HWND window) {
    auto source=io.screenTile16(image,rect,window,true,correction_);
    const UINT stride=UINT(rect.width())*8;
    std::vector<BYTE> pixels(size_t(stride)*rect.height());
    check(source->CopyPixels(nullptr,stride,UINT(pixels.size()),pixels.data()),"16bit表示タイルを取得できません。");
    const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,D2D1::PixelFormat(DXGI_FORMAT_R16G16B16A16_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
    ComPtr<ID2D1Bitmap1> bitmap;
    check(context_->CreateBitmap(D2D1::SizeU(rect.width(),rect.height()),pixels.data(),stride,&props,&bitmap),"16bit表示タイルを転送できません。");
    return bitmap;
}
HRESULT Canvas::endFrame() {
    auto hr=context_->EndDraw();
    if(SUCCEEDED(hr)){resolve_.execute();hr=swap_->Present(1,0);}
    return hr;
}
void Canvas::updateScreenProfile(WicImageIO& io,HWND window) {
    auto profile=io.screenProfile(window);
    if(screenProfile_!=profile && (!screenProfile_ || screenProfile_->icc!=profile->icc)) clearImage();
    screenProfile_=std::move(profile);
}
bool Canvas::drawMessage(HWND hwnd,const wchar_t* text) {
    // Keep startup lazy. Once a flip-model surface has been presented, GDI
    // painting to this HWND cannot replace its content, even after a reset.
    if(!graphicsStarted_) return false;
    try {
        initialize(hwnd);
        clearImage();
        const auto dpi=GetDpiForWindow(hwnd);
        if(!messageFormat_ || messageDpi_!=dpi) {
            ComPtr<IDWriteFactory> factory;
            check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(factory.GetAddressOf())),"案内文を初期化できません。");
            ComPtr<IDWriteTextFormat> format;
            check(factory->CreateTextFormat(L"Yu Gothic UI",nullptr,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,12.f*dpi/96.f,L"ja-jp",&format),"案内文のフォントを作成できません。");
            check(format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER),"案内文を配置できません。");
            check(format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER),"案内文を配置できません。");
            check(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP),"案内文を配置できません。");
            ComPtr<IDWriteInlineObject> ellipsis;
            check(factory->CreateEllipsisTrimmingSign(format.Get(),&ellipsis),"案内文の省略表示を作成できません。");
            DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
            check(format->SetTrimming(&trimming,ellipsis.Get()),"案内文の省略表示を設定できません。");
            messageFormat_=std::move(format);messageDpi_=dpi;
        }
        const auto size=target_->GetPixelSize();
        context_->BeginDraw();
        context_->Clear(D2D1::ColorF(0x30343a));
        brush_->SetColor(D2D1::ColorF(0xeceff1));
        context_->DrawTextW(text,lstrlenW(text),messageFormat_.Get(),D2D1::RectF(0,0,float(size.width),float(size.height)),brush_.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
        auto hr=endFrame();
        if(isDeviceLoss(hr)) {reset();InvalidateRect(hwnd,nullptr,FALSE);return true;}
        check(hr,"案内文を表示できません。");
        return true;
    } catch(const HResultError& e) {
        const bool hadDevice=swap_!=nullptr;
        reset();
        if(hadDevice && isDeviceLoss(e.code())) {InvalidateRect(hwnd,nullptr,FALSE);return true;}
        throw;
    } catch(...) {reset();throw;}
}

void Canvas::drawComposite(HWND hwnd,WicImageIO& io,const PngImage& destination,const PngImage& source,const CompositeOptions& options,const View& view,DisplayChannel channel,bool frameOnly,std::optional<GeometrySize> resizePreview,bool outline) {
    try {
        updateScreenProfile(io,hwnd);
        initialize(hwnd);
        const bool resizePixels=resizePreview.has_value() && !frameOnly;
        const auto sourceSize=resizePreview.value_or(GeometrySize{source.buffer.width,source.buffer.height});
        const auto r=frameOnly?Rect{0,0,destination.buffer.width,destination.buffer.height}:
            resizePreview?compositeBounds(destination,sourceSize,options):compositeBounds(destination,source,options);
        const auto size=target_->GetPixelSize();
        const int side=int(std::min(1024u,context_->GetMaximumBitmapSize()));
        if(side==0) throw std::runtime_error("表示タイルを確保できません。");
        auto index=[&](double p,int origin,int count){return int(std::clamp(std::floor(p-origin),0.0,double(count-1)))/side;};
        const int x0=index(-view.x/view.scale,r.left,r.width()),y0=index(-view.y/view.scale,r.top,r.height());
        const int x1=index((size.width-view.x)/view.scale,r.left,r.width()),y1=index((size.height-view.y)/view.scale,r.top,r.height());
        auto tile=[&](int x,int y){return Rect{r.left+x*side,r.top+y*side,int(std::min<int64_t>(r.right,int64_t(r.left)+(int64_t(x)+1)*side)),int(std::min<int64_t>(r.bottom,int64_t(r.top)+(int64_t(y)+1)*side))};};
        D2D1_RECT_F previewBounds{};
        if(resizePixels) {
            auto visible=[](double edge,int low,int high) { return int(std::clamp(edge,double(low),double(high))); };
            const Rect visibleRegion{
                visible(std::floor(-double(view.x)/view.scale),r.left,r.right),
                visible(std::floor(-double(view.y)/view.scale),r.top,r.bottom),
                visible(std::ceil((size.width-double(view.x))/view.scale),r.left,r.right),
                visible(std::ceil((size.height-double(view.y))/view.scale),r.top,r.bottom)};
            previewBounds=view.tileBounds(visibleRegion);
            if(!resizeCompositeBitmap_ && overlays_.mask!=MaskView::Image &&
               previewBounds.right>previewBounds.left && previewBounds.bottom>previewBounds.top &&
               visibleRegion.width()>0 && visibleRegion.height()>0) {
                const auto width=previewBounds.right-previewBounds.left;
                const auto height=previewBounds.bottom-previewBounds.top;
                const auto scale=std::min(1.f,std::min(640.f,float(side))/std::max(width,height));
                const GeometrySize rasterSize{
                    std::min(visibleRegion.width(),std::max(1,int(std::lround(width*scale)))),
                    std::min(visibleRegion.height(),std::max(1,int(std::lround(height*scale))))};
                auto patch=compositeResizePreview(destination,source,sourceSize,options,visibleRegion,rasterSize);
                const Rect patchBounds{0,0,rasterSize.width,rasterSize.height};
                if(channel!=DisplayChannel::Normal) patch=channelTile(patch,channel,patchBounds);
                resizeCompositeBitmap_=uploadScreenTile(io,patch,patchBounds,hwnd);
            }
        } else {
            for(auto it=tiles_.begin();it!=tiles_.end();) {
                if(it->first.first<x0 || it->first.first>x1 || it->first.second<y0 || it->first.second>y1) it=tiles_.erase(it); else ++it;
            }
            for(int y=y0;overlays_.mask!=MaskView::Image && y<=y1;++y) for(int x=x0;x<=x1;++x) {
                const auto key=std::pair{x,y}; if(tiles_.contains(key)) continue;
                if(frameOnly && channel==DisplayChannel::Normal) { tiles_.emplace(key,uploadScreenTile(io,destination,tile(x,y),hwnd)); continue; }
                auto patch=frameOnly?channelTile(destination,channel,tile(x,y)):compositeTile(destination,source,options,tile(x,y));
                if(!frameOnly && channel!=DisplayChannel::Normal) patch=channelTile(patch,channel,{0,0,patch.buffer.width,patch.buffer.height});
                auto bitmap=uploadScreenTile(io,patch,{0,0,patch.buffer.width,patch.buffer.height},hwnd);
                tiles_.emplace(key,std::move(bitmap));
            }
        }
        const auto grid=gridLayout(grid_,r,view.x,view.y,view.scale,size.width,size.height);
        const auto pixels=pixelGridLayout(overlays_.pixelGrid,r,view.x,view.y,view.scale,size.width,size.height);
        updateMaskDisplay(options.mask,r,view,size);
        context_->BeginDraw();
        context_->Clear(D2D1::ColorF(0x30343a));
        brush_->SetColor(D2D1::ColorF(0xffffff)); context_->FillRectangle(view.tileBounds(r),brush_.Get());
        if(overlays_.mask!=MaskView::Image) {
            if(resizePixels) {
                if(resizeCompositeBitmap_) context_->DrawBitmap(resizeCompositeBitmap_.Get(),previewBounds,1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            } else for(const auto& [key,bitmap]:tiles_) context_->DrawBitmap(bitmap.Get(),view.tileBounds(tile(key.first,key.second)),1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        }
        drawMaskDisplay();
        GridSettings pixelLines; pixelLines.color={0,0,0};
        drawGrid(*context_.Get(),*brush_.Get(),pixelLines,pixels);
        drawGrid(*context_.Get(),*brush_.Get(),grid_,grid);
        if(outline) {
            const auto left=view.x+options.x*view.scale,top=view.y+options.y*view.scale;
            auto cell=D2D1::RectF(left,top,left+sourceSize.width*view.scale,top+sourceSize.height*view.scale);
            brush_->SetColor(D2D1::ColorF(0x162c42)); context_->DrawRectangle(cell,brush_.Get(),3.f);
            brush_->SetColor(D2D1::ColorF(0x75d7ff)); context_->DrawRectangle(cell,brush_.Get(),1.f);
        }
        drawTextBox(view,GetDpiForWindow(hwnd));
        auto hr=endFrame();
        if(isDeviceLoss(hr)) { reset(); InvalidateRect(hwnd,nullptr,FALSE); return; }
        check(hr,"合成プレビューを表示できません。");
    } catch(const HResultError& e) {
        const bool hadDevice=swap_!=nullptr;
        reset();
        if(hadDevice && isDeviceLoss(e.code())) { InvalidateRect(hwnd,nullptr,FALSE); return; }
        throw;
    } catch(...) { reset(); throw; }
}
void Canvas::drawTextBox(const View& view,UINT dpi) {
    if(textSample_) {
        const auto bounds=view.tileBounds(*textSample_);
        brush_->SetColor(D2D1::ColorF(0x162c42));
        context_->DrawRectangle(bounds,brush_.Get(),3.f);
        brush_->SetColor(D2D1::ColorF(0xffdb70));
        context_->DrawRectangle(bounds,brush_.Get(),1.f);
    }
    if(!textBox_) return;
    const auto bounds=view.tileBounds(*textBox_);
    const float radius=float(std::max(2,MulDiv(TextBoxHandleRadiusDip,dpi,96)));
    const auto size=target_->GetPixelSize();
    if(bounds.right< -radius || bounds.bottom< -radius || bounds.left>size.width+radius ||
       bounds.top>size.height+radius) return;
    brush_->SetColor(D2D1::ColorF(0x162c42));
    context_->DrawRectangle(bounds,brush_.Get(),3.f);
    brush_->SetColor(D2D1::ColorF(0x75d7ff));
    context_->DrawRectangle(bounds,brush_.Get(),1.f);
    for(float y:{bounds.top,bounds.bottom}) for(float x:{bounds.left,bounds.right}) {
        const auto handle=D2D1::RectF(x-radius,y-radius,x+radius,y+radius);
        brush_->SetColor(D2D1::ColorF(0x75d7ff));
        context_->FillRectangle(handle,brush_.Get());
        brush_->SetColor(D2D1::ColorF(0x162c42));
        context_->DrawRectangle(handle,brush_.Get(),1.f);
    }
}

void Canvas::updateMaskDisplay(const SelectionMask& mask,Rect image,const View& view,D2D1_SIZE_U size) {
    if(overlays_.mask==MaskView::None) {maskDisplay_.Reset(); maskDisplayValid_=false; maskDisplaySelection_={}; return;}
    const auto& r=maskDisplayImage_;
    if(maskDisplayValid_ && maskDisplayMode_==overlays_.mask && sameSelection(maskDisplaySelection_,mask) &&
       r.left==image.left && r.top==image.top && r.right==image.right && r.bottom==image.bottom &&
       maskDisplayView_.x==view.x && maskDisplayView_.y==view.y && maskDisplayView_.scale==view.scale && maskDisplaySize_.width==size.width && maskDisplaySize_.height==size.height) return;
    auto bitmap=maskDisplayBitmap(mask,overlays_.mask,image,view.x,view.y,view.scale,size.width,size.height,context_->GetMaximumBitmapSize());
    maskDisplay_.Reset(); maskDisplayValid_=false;
    if(!bitmap.pixels.empty()) {
        auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
        check(context_->CreateBitmap(D2D1::SizeU(bitmap.width,bitmap.height),bitmap.pixels.data(),bitmap.width*4,&props,&maskDisplay_),"選択マスクを表示できません。");
    }
    maskDisplaySelection_=mask; maskDisplayImage_=image; maskDisplayView_=view; maskDisplaySize_=size; maskDisplayMode_=overlays_.mask;
    maskDisplayBounds_=bitmap.bounds; maskDisplayClip_=bitmap.clip; maskDisplayValid_=true;
}
void Canvas::drawMaskDisplay() {
    if(!maskDisplay_) return;
    context_->PushAxisAlignedClip(maskDisplayClip_,D2D1_ANTIALIAS_MODE_ALIASED);
    context_->DrawBitmap(maskDisplay_.Get(),maskDisplayBounds_,1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    context_->PopAxisAlignedClip();
}

void View::fit(const ImageBuffer& image, int width, int height) {
    scale = std::min({1.f, std::max(1.f, width - 24.f) / image.width,
                          std::max(1.f, height - 24.f) / image.height});
    x = std::floor((width - image.width * scale) / 2);
    y = std::floor((height - image.height * scale) / 2);
}

Rect View::visibleRect(const ImageBuffer& image,int width,int height) const {
    if(width<=0||height<=0||!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(scale)||scale<=0)return {};
    const auto left=std::clamp(-double(x)/scale,0.,double(image.width));
    const auto top=std::clamp(-double(y)/scale,0.,double(image.height));
    const auto right=std::clamp((double(width)-x)/scale,0.,double(image.width));
    const auto bottom=std::clamp((double(height)-y)/scale,0.,double(image.height));
    if(left>=right||top>=bottom)return {};
    return {int(std::floor(left)),int(std::floor(top)),int(std::ceil(right)),int(std::ceil(bottom))};
}

POINT View::imagePoint(POINT p, const ImageBuffer& image) const {
    auto edge = [](float n, int limit) { return static_cast<LONG>(std::clamp(std::round(n), 0.f, float(limit))); };
    return {edge((p.x - x) / scale, image.width), edge((p.y - y) / scale, image.height)};
}

D2D1_RECT_F View::tileBounds(Rect rect) const {
    // Independently rasterized bitmap edges must share integer device pixels.
    // Fractional edges can expose the background (or blend alpha twice).
    return D2D1::RectF(std::round(x + rect.left * scale), std::round(y + rect.top * scale),
                      std::round(x + rect.right * scale), std::round(y + rect.bottom * scale));
}

void Canvas::reset() {
    clearImage();
    brush_.Reset();
    cornerFormat_.Reset();
    cornerDpi_=0;
    messageFormat_.Reset();
    messageDpi_=0;
    target_.Reset();
    highTarget_.Reset();
    context_.Reset();
    resolve_.reset();
    swap_.Reset();
}
void Canvas::resize() {
    resizeCompositeBitmap_.Reset();
    if (!swap_) return;
    context_->SetTarget(nullptr);
    target_.Reset();
    highTarget_.Reset();resolve_.releaseSize();
    if (FAILED(swap_->ResizeBuffers(0, 0, 0, DXGI_FORMAT_UNKNOWN, 0))) reset();
}
void Canvas::initialize(HWND hwnd) {
    if (!swap_) {
        ComPtr<ID3D11Device> d3d;
        auto makeDevice = [&](D3D_DRIVER_TYPE driver) {
            const D3D_FEATURE_LEVEL levels[]{D3D_FEATURE_LEVEL_11_0,D3D_FEATURE_LEVEL_10_1,D3D_FEATURE_LEVEL_10_0};
            auto hr=D3D11CreateDevice(nullptr, driver, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                levels,UINT(std::size(levels)),D3D11_SDK_VERSION,&d3d,nullptr,nullptr);
            UINT support{};
            constexpr UINT needed=D3D11_FORMAT_SUPPORT_TEXTURE2D|D3D11_FORMAT_SUPPORT_SHADER_LOAD|D3D11_FORMAT_SUPPORT_RENDER_TARGET|D3D11_FORMAT_SUPPORT_BLENDABLE;
            if(SUCCEEDED(hr))hr=d3d->CheckFormatSupport(DXGI_FORMAT_R16G16B16A16_UNORM,&support);
            if(SUCCEEDED(hr) && (support&needed)!=needed)hr=DXGI_ERROR_UNSUPPORTED;
            if(FAILED(hr))d3d.Reset();return hr;
        };
        if (softwareOnly_ || FAILED(makeDevice(D3D_DRIVER_TYPE_HARDWARE)))
            check(makeDevice(D3D_DRIVER_TYPE_WARP), "描画デバイスを作成できません。");
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        check(d3d.As(&dxgi), "DXGIを初期化できません。");
        check(dxgi->GetAdapter(&adapter), "GPUを取得できません。");
        check(adapter->GetParent(IID_PPV_ARGS(&factory)), "DXGIファクトリを取得できません。");
        ComPtr<ID2D1Device> device;
        check(D2D1CreateDevice(dxgi.Get(), nullptr, &device), "Direct2Dを初期化できません。");
        check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context_), "描画コンテキストを作成できません。");
        if(!context_->IsDxgiFormatSupported(DXGI_FORMAT_R16G16B16A16_UNORM))throw std::runtime_error("16bit表示形式を利用できません。");
        resolve_.initialize(d3d.Get());
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        check(factory->CreateSwapChainForHwnd(d3d.Get(), hwnd, &desc, nullptr, nullptr, &swap_), "描画面を作成できません。");
        graphicsStarted_=true;
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
        context_->SetDpi(96.f, 96.f);
        check(context_->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White), &brush_), "描画ブラシを作成できません。");
    }
    if (!target_) {
        ComPtr<IDXGISurface> surface;
        check(swap_->GetBuffer(0, IID_PPV_ARGS(&surface)), "バックバッファを取得できません。");
        auto props = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96, 96);
        check(context_->CreateBitmapFromDxgiSurface(surface.Get(), &props, &target_), "描画先を設定できません。");
        resolve_.resize(swap_.Get());
        auto highProps=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET|D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_R16G16B16A16_UNORM,D2D1_ALPHA_MODE_IGNORE),96,96);
        check(context_->CreateBitmapFromDxgiSurface(resolve_.surface(),&highProps,&highTarget_),"16bit合成面を設定できません。");
        context_->SetTarget(highTarget_.Get());
    }
}

void Canvas::updateSelectionOverlay(const SelectionMask& mask,const View& view,D2D1_SIZE_U size) {
    if (!mask.raster) { selectionOverlay_.Reset(); overlayMask_.reset(); return; }
    if (overlayMask_==mask.raster && overlayView_.x==view.x && overlayView_.y==view.y && overlayView_.scale==view.scale &&
        overlaySize_.width==size.width && overlaySize_.height==size.height) return;
    selectionOverlay_.Reset(); overlayMask_.reset();
    const auto r=mask.region;
    const int left=int(std::clamp(std::floor(view.x+r.left*view.scale)-1,0.f,float(size.width)));
    const int top=int(std::clamp(std::floor(view.y+r.top*view.scale)-1,0.f,float(size.height)));
    const int right=int(std::clamp(std::ceil(view.x+r.right*view.scale)+1,0.f,float(size.width)));
    const int bottom=int(std::clamp(std::ceil(view.y+r.bottom*view.scale)+1,0.f,float(size.height)));
    if (right>left && bottom>top) {
        int step=1;
        const auto limit=context_->GetMaximumBitmapSize();
        while (size_t((right-left+step-1)/step)*((bottom-top+step-1)/step)>4*1024*1024 ||
            UINT((right-left+step-1)/step)>limit || UINT((bottom-top+step-1)/step)>limit) ++step;
        const int width=(right-left+step-1)/step,height=(bottom-top+step-1)/step,pitch=width+2;
        std::vector<BYTE> selected(size_t(pitch)*(height+2));
        for (int y=-1;y<=height;++y) for (int x=-1;x<=width;++x) {
            const int px=int(std::floor((left+(x+.5f)*step-view.x)/view.scale));
            const int py=int(std::floor((top+(y+.5f)*step-view.y)/view.scale));
            selected[size_t(y+1)*pitch+x+1]=BYTE(mask.contains(px,py));
        }
        std::vector<std::uint32_t> pixels(size_t(width)*height);
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const auto i=size_t(y+1)*pitch+x+1;
            if (selected[i] && (!selected[i-1] || !selected[i+1] || !selected[i-pitch] || !selected[i+pitch]))
                pixels[size_t(y)*width+x]=((x+y)/4)%2?0xff162c42:0xff75d7ff;
        }
        auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_NONE,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
        check(context_->CreateBitmap(D2D1::SizeU(width,height),pixels.data(),width*4,&props,&selectionOverlay_),"選択範囲の輪郭を作成できません。");
        overlayBounds_=D2D1::RectF(float(left),float(top),float(left+width*step),float(top+height*step));
    }
    overlayMask_=mask.raster; overlayView_=view; overlaySize_=size;
}

void Canvas::draw(HWND hwnd, WicImageIO& io, const PngImage& image, const View& view, Rect selection,
                  Rect previewRegion, const std::array<std::span<const std::uint16_t>,3>& previewCurves, int hue, int saturation,const SelectionMask& mask,std::span<const SelectionPoint> draft,SelectionPoint hover,bool corners,int highlightedVertex,const PaintStroke* stroke,std::span<const CropPoint> cropOutline,std::span<const CropPoint> cropHandles,int cropHighlight,const PngImage* filter,DisplayChannel channel,Rect filterRegion) {
    try {
        updateScreenProfile(io,hwnd);
        initialize(hwnd);
        const auto& src = image.buffer;
        const auto size = target_->GetPixelSize();
        const int side = std::min(1024u, context_->GetMaximumBitmapSize());
        if (side == 0) throw std::runtime_error("表示タイルを確保できません。");
        const auto visible = view.visibleRect(src, static_cast<int>(size.width), static_cast<int>(size.height));
        const bool hasVisible = visible.width() > 0 && visible.height() > 0;
        const int x0 = hasVisible ? visible.left / side : 1;
        const int y0 = hasVisible ? visible.top / side : 1;
        const int x1 = hasVisible ? (visible.right - 1) / side : 0;
        const int y1 = hasVisible ? (visible.bottom - 1) / side : 0;
        auto bounds = [&](Rect r) {
            return D2D1::RectF(view.x + r.left * view.scale, view.y + r.top * view.scale,
                               view.x + r.right * view.scale, view.y + r.bottom * view.scale);
        };
        std::map<std::pair<int,int>, ComPtr<ID2D1Bitmap1>> previewTiles;
        // Upload before BeginDraw so a decoding failure never leaves an open draw batch.
        for (int y = y0; overlays_.mask!=MaskView::Image && y <= y1 && y * side < src.height; ++y) {
            for (int x = x0; x <= x1 && x * side < src.width; ++x) {
                const auto key = std::pair{x,y};
                Rect r{x * side, y * side, std::min((x+1)*side, src.width), std::min((y+1)*side, src.height)};
                const bool preview = !previewCurves[0].empty() && r.left < previewRegion.right && r.right > previewRegion.left &&
                    r.top < previewRegion.bottom && r.bottom > previewRegion.top;
                const auto painted=stroke?stroke->bounds():Rect{};
                const bool paint=stroke && r.left<painted.right && r.right>painted.left && r.top<painted.bottom && r.bottom>painted.top;
                const bool filtered=filter && r.left<filterRegion.right && r.right>filterRegion.left && r.top<filterRegion.bottom && r.bottom>filterRegion.top;
                // An affected tile has a preview replacement; retaining both GPU
                // copies would double the cache for a full-image preview.
                if(filtered)tiles_.erase(key);
                if (!preview && !paint && (filtered ? filterTiles_.contains(key) : tiles_.contains(key))) continue;
                std::optional<PngImage> previewImage;
                const PngImage* source=&image;
                Rect displayRect=r;
                if(filtered) {
                    ImageBuffer patch(r.width(),r.height(),src.depth);
                    for(int row=0;row<r.height();++row) {
                        const int py=r.top+row;
                        std::memcpy(patch.row(row),src.row(py)+size_t(r.left)*src.pixelBytes(),patch.stride());
                        const int left=std::max(r.left,filterRegion.left),right=std::min(r.right,filterRegion.right);
                        if(py>=filterRegion.top && py<filterRegion.bottom && left<right)
                            std::memcpy(patch.row(row)+size_t(left-r.left)*src.pixelBytes(),filter->buffer.row(py-filterRegion.top)+size_t(left-filterRegion.left)*src.pixelBytes(),size_t(right-left)*src.pixelBytes());
                    }
                    previewImage.emplace(PngImage{std::move(patch),image.hasAlpha,image.icc});
                    source=&*previewImage;
                    displayRect={0,0,r.width(),r.height()};
                } else if (preview || paint) {
                    ImageBuffer patch(r.width(),r.height(),src.depth);
                    for (int row=0;row<r.height();++row)
                        std::memcpy(patch.row(row),src.row(r.top+row)+size_t(r.left)*src.pixelBytes(),patch.stride());
                    if(paint) stroke->apply(patch,r.left,r.top,image.hasAlpha);
                    if(preview) {
                        Rect clipped{std::max(r.left,previewRegion.left),std::max(r.top,previewRegion.top),
                                     std::min(r.right,previewRegion.right),std::min(r.bottom,previewRegion.bottom)};
                        const int unit=src.depth/8;
                        for (int py=clipped.top;py<clipped.bottom;++py) {
                            auto pixel=patch.row(py-r.top)+size_t(clipped.left-r.left)*src.pixelBytes();
                            for (int px=clipped.left;px<clipped.right;++px,pixel+=src.pixelBytes()) {
                                if (!mask.contains(px,py)) continue;
                                if (image.hasAlpha) {
                                    std::uint16_t alpha{};
                                    std::memcpy(&alpha,pixel+3*unit,unit);
                                    if (alpha==0) continue;
                                }
                                std::uint16_t rgb[3]{};
                                for (int c=0;c<3;++c) {
                                    std::uint16_t value{};
                                    std::memcpy(&value,pixel+c*unit,unit);
                                    rgb[2-c]=previewCurves[2-c][value];
                                }
                                if (hue || saturation) adjustHsl(rgb,src.depth,hue,saturation);
                                for (int c=0;c<3;++c) std::memcpy(pixel+c*unit,&rgb[2-c],unit);
                            }
                        }
                    }
                    previewImage.emplace(PngImage{std::move(patch),image.hasAlpha || (paint && stroke->restoresAlpha()),image.icc});
                    source=&*previewImage;
                    displayRect={0,0,r.width(),r.height()};
                }
                std::optional<PngImage> component;
                if(channel!=DisplayChannel::Normal) {
                    component.emplace(channelTile(*source,channel,displayRect)); source=&*component;
                    displayRect={0,0,component->buffer.width,component->buffer.height};
                }
                auto bmp=uploadScreenTile(io,*source,displayRect,hwnd);
                if (preview || paint) previewTiles.emplace(key,std::move(bmp));
                else if(filtered) filterTiles_.emplace(key,std::move(bmp));
                else tiles_.emplace(key, std::move(bmp));
            }
        }
        auto position=[&](SelectionPoint p){ return D2D1::Point2F(view.x+p.x*view.scale,view.y+p.y*view.scale); };
        auto path=[&](std::span<const SelectionPoint> points,bool closed) {
            ComPtr<ID2D1PathGeometry> geometry;
            if (points.empty()) return geometry;
            ComPtr<ID2D1Factory> factory;
            context_->GetFactory(&factory);
            check(factory->CreatePathGeometry(&geometry),"多角形の表示パスを作成できません。");
            ComPtr<ID2D1GeometrySink> sink;
            check(geometry->Open(&sink),"多角形の表示パスを開けません。");
            sink->BeginFigure(position(points.front()),D2D1_FIGURE_BEGIN_HOLLOW);
            for (size_t i=1;i<points.size();++i) sink->AddLine(position(points[i]));
            if (!closed) sink->AddLine(position(hover));
            sink->EndFigure(closed?D2D1_FIGURE_END_CLOSED:D2D1_FIGURE_END_OPEN);
            check(sink->Close(),"多角形の表示パスを確定できません。");
            return geometry;
        };
        auto polygonPath=path(mask.polygon,true);
        auto draftPath=path(draft,false);
        ComPtr<ID2D1PathGeometry> cropPath;
        if(!cropOutline.empty()) {
            ComPtr<ID2D1Factory> factory; context_->GetFactory(&factory);
            check(factory->CreatePathGeometry(&cropPath),"切り抜き枠を作成できません。");
            ComPtr<ID2D1GeometrySink> sink; check(cropPath->Open(&sink),"切り抜き枠を開けません。");
            auto p=[&](CropPoint point){return D2D1::Point2F(view.x+float(point.x)*view.scale,view.y+float(point.y)*view.scale);};
            sink->BeginFigure(p(cropOutline.front()),D2D1_FIGURE_BEGIN_HOLLOW);
            for(size_t i=1;i<cropOutline.size();++i) sink->AddLine(p(cropOutline[i]));
            sink->EndFigure(cropOutline.size()==4?D2D1_FIGURE_END_CLOSED:D2D1_FIGURE_END_OPEN);
            check(sink->Close(),"切り抜き枠を確定できません。");
        }
        if(overlays_.selectionBoundary) updateSelectionOverlay(mask,view,size);
        else {selectionOverlay_.Reset(); overlayMask_.reset();}
        updateMaskDisplay(mask,{0,0,src.width,src.height},view,size);
        const auto dpi=GetDpiForWindow(hwnd);
        const float cornerScale=(dpi?dpi:96)/96.f;
        if ((corners || !cropHandles.empty()) && (!cornerFormat_ || cornerDpi_!=dpi)) {
            ComPtr<IDWriteFactory> factory;
            check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),reinterpret_cast<IUnknown**>(factory.GetAddressOf())),"座標表示を初期化できません。");
            check(factory->CreateTextFormat(L"Yu Gothic UI",nullptr,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL,12*cornerScale,L"ja-jp",cornerFormat_.ReleaseAndGetAddressOf()),"座標のフォントを作成できません。");
            cornerDpi_=dpi;
        }
        const auto grid=gridLayout(grid_,{0,0,src.width,src.height},view.x,view.y,view.scale,size.width,size.height);
        const auto pixels=pixelGridLayout(overlays_.pixelGrid,{0,0,src.width,src.height},view.x,view.y,view.scale,size.width,size.height);
        context_->BeginDraw();
        context_->Clear(D2D1::ColorF(0x30343a));
        brush_->SetColor(D2D1::ColorF(0xffffff));
        context_->FillRectangle(view.tileBounds({0,0,src.width,src.height}), brush_.Get());
        for (auto it = tiles_.begin(); it != tiles_.end();) {
            auto [x,y] = it->first;
            if (x < x0 || y < y0 || x > x1 || y > y1) {
                it = tiles_.erase(it);
                continue;
            }
            Rect r{x*side, y*side, std::min((x+1)*side,src.width), std::min((y+1)*side,src.height)};
            if (overlays_.mask!=MaskView::Image && !previewTiles.contains(it->first) && !(filter && filterTiles_.contains(it->first))) context_->DrawBitmap(it->second.Get(),view.tileBounds(r),1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            ++it;
        }
        for(auto it=filterTiles_.begin();it!=filterTiles_.end();){
            const auto [x,y]=it->first;
            if(x<x0 || y<y0 || x>x1 || y>y1){it=filterTiles_.erase(it);continue;}
            Rect r{x*side,y*side,std::min((x+1)*side,src.width),std::min((y+1)*side,src.height)};
            if(filter && overlays_.mask!=MaskView::Image && !previewTiles.contains(it->first) && r.left<filterRegion.right && r.right>filterRegion.left && r.top<filterRegion.bottom && r.bottom>filterRegion.top)
                context_->DrawBitmap(it->second.Get(),view.tileBounds(r),1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            ++it;
        }
        for (const auto& [key,bmp] : previewTiles) {
            const auto [x,y]=key;
            Rect r{x*side,y*side,std::min((x+1)*side,src.width),std::min((y+1)*side,src.height)};
            context_->DrawBitmap(bmp.Get(),view.tileBounds(r),1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        }
        drawMaskDisplay();
        GridSettings pixelLines; pixelLines.color={0,0,0};
        drawGrid(*context_.Get(),*brush_.Get(),pixelLines,pixels);
        drawGrid(*context_.Get(),*brush_.Get(),grid_,grid);
        if (selectionOverlay_) context_->DrawBitmap(selectionOverlay_.Get(),overlayBounds_,1.f,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        if (overlays_.selectionBoundary && !mask.raster && selection.width() > 0 && selection.height() > 0) {
            const auto rect=bounds(selection);
            const auto ellipse=D2D1::Ellipse(D2D1::Point2F((rect.left+rect.right)/2,(rect.top+rect.bottom)/2),
                                            (rect.right-rect.left)/2,(rect.bottom-rect.top)/2);
            brush_->SetColor(D2D1::ColorF(0x162c42));
            if (polygonPath) context_->DrawGeometry(polygonPath.Get(),brush_.Get(),3.f);
            else if (mask.ellipse) context_->DrawEllipse(ellipse,brush_.Get(),3.f);
            else context_->DrawRectangle(rect, brush_.Get(), 3.f);
            brush_->SetColor(D2D1::ColorF(0x75d7ff));
            if (polygonPath) context_->DrawGeometry(polygonPath.Get(),brush_.Get(),1.f);
            else if (mask.ellipse) context_->DrawEllipse(ellipse,brush_.Get(),1.f);
            else context_->DrawRectangle(rect, brush_.Get(), 1.f);
        }
        if (draftPath) {
            brush_->SetColor(D2D1::ColorF(0x162c42));
            context_->DrawGeometry(draftPath.Get(),brush_.Get(),3.f);
            brush_->SetColor(D2D1::ColorF(0x75d7ff));
            context_->DrawGeometry(draftPath.Get(),brush_.Get(),1.f);
            for (const auto point:draft) context_->DrawEllipse(D2D1::Ellipse(position(point),2.f,2.f),brush_.Get(),1.f);
        }
        if (highlightedVertex>=0 && size_t(highlightedVertex)<mask.polygon.size()) {
            const auto center=position(mask.polygon[highlightedVertex]);
            brush_->SetColor(D2D1::ColorF(0x162c42));
            context_->FillEllipse(D2D1::Ellipse(center,5*cornerScale,5*cornerScale),brush_.Get());
            brush_->SetColor(D2D1::ColorF(0xffcc66));
            context_->DrawEllipse(D2D1::Ellipse(center,4*cornerScale,4*cornerScale),brush_.Get(),2*cornerScale);
        }
        if(cropPath) {
            brush_->SetColor(D2D1::ColorF(0x162c42)); context_->DrawGeometry(cropPath.Get(),brush_.Get(),3.f);
            brush_->SetColor(D2D1::ColorF(0x75d7ff)); context_->DrawGeometry(cropPath.Get(),brush_.Get(),1.f);
            for(size_t i=0;i<cropHandles.size();++i) {
                const auto p=cropHandles[i]; const auto center=D2D1::Point2F(view.x+float(p.x)*view.scale,view.y+float(p.y)*view.scale);
                brush_->SetColor(D2D1::ColorF(int(i)==cropHighlight?0xffcc66:0x75d7ff));
                context_->FillEllipse(D2D1::Ellipse(center,3*cornerScale,3*cornerScale),brush_.Get());
                auto label=std::format(L"P{}",i+1);
                context_->DrawText(label.c_str(),UINT(label.size()),cornerFormat_.Get(),D2D1::RectF(center.x+5*cornerScale,center.y-18*cornerScale,center.x+40*cornerScale,center.y+5*cornerScale),brush_.Get());
            }
        }
        if (corners) {
            const Rect region=selection.width()>0 && selection.height()>0?selection:Rect{0,0,src.width,src.height};
            const auto rect=bounds(region);
            const float width=std::min(216.f*cornerScale,float(size.width)),height=std::min(80.f*cornerScale,float(size.height));
            const float x=std::clamp(rect.right+222.f*cornerScale<=size.width?rect.right+6.f*cornerScale:rect.left-width-6.f*cornerScale,0.f,float(size.width)-width);
            const float y=std::clamp(rect.top,0.f,float(size.height)-height);
            brush_->SetColor(D2D1::ColorF(0x162c42,0.9f));
            context_->FillRectangle(D2D1::RectF(x,y,x+width,y+height),brush_.Get());
            brush_->SetColor(D2D1::ColorF(0xffffff));
            auto label=std::format(L"左上 ({}, {})\n右上 ({}, {})\n左下 ({}, {})\n右下 ({}, {})",region.left,region.top,
                region.right-1,region.top,region.left,region.bottom-1,region.right-1,region.bottom-1);
            context_->DrawText(label.c_str(),UINT(label.size()),cornerFormat_.Get(),D2D1::RectF(x+4*cornerScale,y+2*cornerScale,x+width-4*cornerScale,y+height-2*cornerScale),brush_.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
        drawTextBox(view,GetDpiForWindow(hwnd));
        HRESULT hr = endFrame();
        if (isDeviceLoss(hr)) {
            reset();
            InvalidateRect(hwnd, nullptr, FALSE);
            return;
        }
        check(hr, "画像を表示できません。");
    } catch (const HResultError& e) {
        const bool hadDevice = swap_ != nullptr;
        reset();
        if (hadDevice && isDeviceLoss(e.code())) {
            InvalidateRect(hwnd, nullptr, FALSE);
            return;
        }
        throw;
    } catch (...) { reset(); throw; }
}
}

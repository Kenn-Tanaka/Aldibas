#include "TextOverlay.h"
#include "core/BackgroundJob.h"
#include "io/ProcessMemory.h"
#include "io/WicImageIO.h"
#include <d2d1.h>
#include <dwrite_3.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace aldibas {
namespace {
ComPtr<IDWriteFactory> textFactory() {
    ComPtr<IDWriteFactory> factory;
    check(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(factory.GetAddressOf())),"文字描画を初期化できません。");
    return factory;
}
Rect intersect(Rect a,Rect b) {
    return {std::max(a.left,b.left),std::max(a.top,b.top),std::min(a.right,b.right),std::min(a.bottom,b.bottom)};
}
Rect unite(Rect a,Rect b) {
    return {std::min(a.left,b.left),std::min(a.top,b.top),std::max(a.right,b.right),std::max(a.bottom,b.bottom)};
}
Rect shifted(Rect a,int x,int y,int pad) {
    return {a.left+x-pad,a.top+y-pad,a.right+x+pad,a.bottom+y+pad};
}

ComPtr<IDWriteTextLayout> createTextLayout(const TextOptions& o,float layoutWidth,float layoutHeight,float scaleX) {
    auto factory=textFactory();
    ComPtr<IDWriteTextFormat> format;
    check(factory->CreateTextFormat(o.font.c_str(),nullptr,DWRITE_FONT_WEIGHT_NORMAL,DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,float(o.size),L"ja-jp",&format),"フォントを選べません。");
    ComPtr<IDWriteTextLayout> layout;
    check(factory->CreateTextLayout(o.text.c_str(),UINT32(o.text.size()),format.Get(),layoutWidth,layoutHeight,&layout),
        "テキストを配置できません。");
    if(o.alignment!=TextAlignment::Left) {
        const auto alignment=o.alignment==TextAlignment::Center?DWRITE_TEXT_ALIGNMENT_CENTER:DWRITE_TEXT_ALIGNMENT_TRAILING;
        check(layout->SetTextAlignment(alignment),"行揃えを設定できません。");
    }
    if(o.lineSpacingPercent!=100) {
        ComPtr<IDWriteTextLayout3> spacedLayout;
        check(layout.As(&spacedLayout),"行間隔を調整できません。");
        const DWRITE_LINE_SPACING spacing{DWRITE_LINE_SPACING_METHOD_PROPORTIONAL,
            o.lineSpacingPercent/100.f,1.f,0.f,DWRITE_FONT_LINE_GAP_USAGE_DEFAULT};
        check(spacedLayout->SetLineSpacing(&spacing),"行間隔を調整できません。");
    }
    if(o.spacing!=0) {
        ComPtr<IDWriteTextLayout1> spacedLayout;
        check(layout.As(&spacedLayout),"文字間隔を調整できません。");
        const float minimumAdvance=o.spacing<0?1.f/scaleX:0.f;
        check(spacedLayout->SetCharacterSpacing(0.f,o.spacing/scaleX,minimumAdvance,{0,UINT32(o.text.size())}),
            "文字間隔を調整できません。");
    }
    return layout;
}

std::vector<uint8_t> textCoverage(IDWriteTextLayout& layout,Rect work,Rect box,float scaleX,std::stop_token stop) {
    const int width=work.width(),height=work.height();
    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)),
        "文字の画像処理を初期化できません。");
    ComPtr<IWICBitmap> bitmap;
    check(wic->CreateBitmap(width,height,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&bitmap),
        "文字の描画領域を確保できません。");
    ComPtr<ID2D1Factory> factory;
    check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,factory.GetAddressOf()),"文字描画を初期化できません。");
    ComPtr<ID2D1RenderTarget> target;
    const auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
    check(factory->CreateWicBitmapRenderTarget(bitmap.Get(),props,&target),"文字の描画領域を準備できません。");
    ComPtr<ID2D1SolidColorBrush> brush;
    check(target->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),&brush),"文字の描画色を作成できません。");
    target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    target->BeginDraw();
    target->Clear(D2D1::ColorF(0,0.f));
    const auto origin=D2D1::Point2F(float(box.left-work.left),float(box.top-work.top));
    if(scaleX==1.f) {
        target->DrawTextLayout(origin,&layout,brush.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
    } else {
        // Clip in image pixels so rounding in the scaled layout cannot move the box edges.
        target->PushAxisAlignedClip(D2D1::RectF(origin.x,origin.y,float(box.right-work.left),
            float(box.bottom-work.top)),D2D1_ANTIALIAS_MODE_ALIASED);
        target->SetTransform(D2D1::Matrix3x2F(scaleX,0.f,0.f,1.f,origin.x,origin.y));
        target->DrawTextLayout(D2D1::Point2F(),&layout,brush.Get());
        target->PopAxisAlignedClip();
    }
    check(target->EndDraw(),"文字を描画できません。");
    target.Reset();
    brush.Reset();
    checkCancellation(stop);
    ComPtr<IWICBitmapLock> locked;
    WICRect area{0,0,width,height};
    check(bitmap->Lock(&area,WICBitmapLockRead,&locked),"文字の画素を取得できません。");
    UINT stride{},bytes{};
    BYTE* bgra{};
    check(locked->GetStride(&stride),"文字の画素行を取得できません。");
    check(locked->GetDataPointer(&bytes,&bgra),"文字の画素を取得できません。");
    std::vector<uint8_t> alpha(size_t(width)*height);
    for(int row=0;row<height;++row) {
        checkCancellation(stop);
        for(int col=0;col<width;++col) alpha[size_t(row)*width+col]=bgra[size_t(row)*stride+4*col+3];
    }
    return alpha;
}

std::vector<uint8_t> blurCoverage(const std::vector<uint8_t>& mask,int width,int height,int radius,std::stop_token stop) {
    const int span=2*radius+1;
    std::vector<uint8_t> rows(mask.size()),result(mask.size());
    for(int y=0;y<height;++y) {
        checkCancellation(stop);
        const auto offset=size_t(y)*width;
        int sum{};
        for(int x=0;x<std::min(width,radius);++x) sum+=mask[offset+x];
        for(int x=0;x<width;++x) {
            if(x+radius<width) sum+=mask[offset+x+radius];
            rows[offset+x]=uint8_t((sum+span/2)/span);
            if(x>=radius) sum-=mask[offset+x-radius];
        }
    }
    std::vector<int> sums(width);
    for(int y=0;y<std::min(height,radius);++y)
        for(int x=0;x<width;++x) sums[x]+=rows[size_t(y)*width+x];
    for(int y=0;y<height;++y) {
        checkCancellation(stop);
        for(int x=0;x<width;++x) {
            if(y+radius<height) sums[x]+=rows[size_t(y+radius)*width+x];
            result[size_t(y)*width+x]=uint8_t((sums[x]+span/2)/span);
            if(y>=radius) sums[x]-=rows[size_t(y-radius)*width+x];
        }
    }
    return result;
}
}

std::vector<std::wstring> textFontFamilies() {
    auto factory=textFactory();
    ComPtr<IDWriteFontCollection> collection;
    check(factory->GetSystemFontCollection(&collection,TRUE),"登録済みフォントを取得できません。");
    std::vector<std::wstring> result;
    for(UINT32 i=0;i<collection->GetFontFamilyCount();++i) {
        ComPtr<IDWriteFontFamily> family;
        ComPtr<IDWriteLocalizedStrings> names;
        check(collection->GetFontFamily(i,&family),"フォントを取得できません。");
        check(family->GetFamilyNames(&names),"フォント名を取得できません。");
        UINT32 index{},length{};
        BOOL found{};
        check(names->FindLocaleName(L"ja-jp",&index,&found),"フォント名を取得できません。");
        if(!found) check(names->FindLocaleName(L"en-us",&index,&found),"フォント名を取得できません。");
        if(!found) index=0;
        check(names->GetStringLength(index,&length),"フォント名を取得できません。");
        std::wstring name(length+1,L'\0');
        check(names->GetString(index,name.data(),length+1),"フォント名を取得できません。");
        name.resize(length);
        if(!name.empty()) result.push_back(std::move(name));
    }
    std::sort(result.begin(),result.end());
    result.erase(std::unique(result.begin(),result.end()),result.end());
    return result;
}

std::optional<TextOverlay> renderTextOverlay(const TextOptions& o,const PngImage& destination,std::stop_token stop) {
    const bool hasText=o.hasText();
    const bool hasBackground=o.background && o.backgroundOpacity>0;
    if(o.background && (o.backgroundOpacity<0 || o.backgroundOpacity>100))
        throw std::invalid_argument("背景の不透明度が範囲外です。");
    if(!hasText && !hasBackground) return {};
    if(o.text.size()>MaxTextLength || (hasText && o.font.empty()) || o.size<1 || o.size>1024 || o.width<1 || o.width>1000000 ||
       o.height<1 || o.height>1000000 ||
       o.x< -1000000000 || o.x>1000000000 || o.y< -1000000000 || o.y>1000000000 ||
       o.blur<0 || o.blur>64 || std::abs(int64_t(o.shadowX))>256 || std::abs(int64_t(o.shadowY))>256 ||
       o.shadowOpacity<0 || o.shadowOpacity>100) throw std::invalid_argument("文字または影の設定が範囲外です。");
    if(o.spacing<MinTextSpacing || o.spacing>MaxTextSpacing ||
       o.widthPercent<MinTextWidthPercent || o.widthPercent>MaxTextWidthPercent)
        throw std::invalid_argument("文字間隔または文字幅が範囲外です。");
    if(o.lineSpacingPercent<MinLineSpacingPercent || o.lineSpacingPercent>MaxLineSpacingPercent ||
       o.alignment<TextAlignment::Left || o.alignment>TextAlignment::Right)
        throw std::invalid_argument("行間隔または行揃えが範囲外です。");
    for(const auto padding:{o.paddingLeft,o.paddingTop,o.paddingRight,o.paddingBottom})
        if(padding<MinTextPadding || padding>MaxTextPadding) throw std::invalid_argument("余白が範囲外です。");
    checkCancellation(stop);
    const HRESULT comResult=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    if(FAILED(comResult) && comResult!=RPC_E_CHANGED_MODE) check(comResult,"文字描画の作業スレッドを初期化できません。");
    struct Apartment { bool initialized; ~Apartment(){ if(initialized) CoUninitialize(); } } apartment{SUCCEEDED(comResult)};
    ComPtr<IDWriteTextLayout> layout;
    const float scaleX=o.widthPercent/100.f;
    const Rect box{o.x,o.y,o.x+o.width,o.y+o.height};
    const Rect content{box.left+o.paddingLeft,box.top+o.paddingTop,box.right-o.paddingRight,box.bottom-o.paddingBottom};
    Rect bounds=box;
    bool hasShadow{};
    if(hasText && content.width()>0 && content.height()>0) {
        const float layoutWidth=content.width()/scaleX;
        layout=createTextLayout(o,layoutWidth,float(content.height()),scaleX);
        DWRITE_OVERHANG_METRICS overhang{};
        check(layout->GetOverhangMetrics(&overhang),"テキストの範囲を取得できません。");
        const auto glyph=intersect({content.left+int(std::floor(-overhang.left*scaleX))-2,
            content.top+int(std::floor(-overhang.top))-2,
            content.left+int(std::ceil((layoutWidth+overhang.right)*scaleX))+2,
            content.top+int(std::ceil(content.height()+overhang.bottom))+2},content);
        if(glyph.width()>0 && glyph.height()>0) {
            hasShadow=o.shadow && o.shadowOpacity>0;
            const auto textBounds=hasShadow?unite(glyph,shifted(glyph,o.shadowX,o.shadowY,o.blur)):glyph;
            bounds=hasBackground?unite(box,textBounds):textBounds;
        } else {
            if(!hasBackground) return {};
            layout.Reset();
        }
    }
    if(!layout && !hasBackground) return {};
    const auto output=intersect(bounds,{0,0,destination.buffer.width,destination.buffer.height});
    if(output.right<=output.left || output.bottom<=output.top) return {};
    const auto work=hasShadow?unite(output,shifted(output,-o.shadowX,-o.shadowY,o.blur)):output;
    const auto area=size_t(work.width())*work.height();
    if(area>4*1024*1024 || work.width()>16384 || work.height()>16384)
        throw std::length_error("文字入れの描画範囲が大きすぎます。枠や文字を小さくしてください。");
    InputMemoryScope memory(checkProcessInputMemory);
    checkInputAllocation(area*24);
    auto mask=layout?textCoverage(*layout.Get(),work,content,scaleX,stop):std::vector<uint8_t>{};
    auto blurred=hasShadow && o.blur?blurCoverage(mask,work.width(),work.height(),o.blur,stop):std::vector<uint8_t>{};
    const auto& shadowMask=blurred.empty()?mask:blurred;
    auto offset=[&](int x,int y) { return size_t(y-work.top)*work.width()+(x-work.left); };
    PngImage pixels{ImageBuffer(output.width(),output.height(),16),true,{}};
    const unsigned backgroundAlpha=hasBackground?(65535u*o.backgroundOpacity+50)/100:0;
    bool visible{};
    for(int y=output.top;y<output.bottom;++y) {
        checkCancellation(stop);
        auto* row=pixels.buffer.row(y-output.top);
        const bool backgroundRow=backgroundAlpha && y>=box.top && y<box.bottom;
        for(int x=output.left;x<output.right;++x) {
            const unsigned textAlpha=mask.empty()?0:mask[offset(x,y)]*257u;
            const unsigned shadowAlpha=hasShadow?(shadowMask[offset(x-o.shadowX,y-o.shadowY)]*257u*o.shadowOpacity+50)/100:0;
            const auto behind=unsigned((uint64_t(shadowAlpha)*(65535-textAlpha)+32767)/65535);
            const auto foregroundAlpha=textAlpha+behind;
            const auto fillAlpha=backgroundRow && x>=box.left && x<box.right
                ?unsigned((uint64_t(backgroundAlpha)*(65535-foregroundAlpha)+32767)/65535):0;
            const auto alpha=foregroundAlpha+fillAlpha;
            if(alpha==0) continue;
            visible=true;
            uint16_t bgra[4]{};
            for(int c=0;c<3;++c)
                bgra[c]=uint16_t((257ull*(uint64_t(o.rgb[2-c])*textAlpha+uint64_t(o.shadowRgb[2-c])*behind)+
                    uint64_t(o.backgroundRgb[2-c])*fillAlpha+alpha/2)/alpha);
            bgra[3]=uint16_t(alpha);
            std::memcpy(row+size_t(x-output.left)*sizeof(bgra),bgra,sizeof(bgra));
        }
    }
    if(!visible) return {};
    return TextOverlay{prepareCompositeSource(pixels,destination,stop),output.left,output.top};
}

std::optional<TextBackgroundRgb> sampleTextBackground(const PngImage& image,Rect region,std::stop_token stop) {
    const auto& buffer=image.buffer;
    region=intersect(region,{0,0,buffer.width,buffer.height});
    if(region.width()<=0 || region.height()<=0 || (region.width()==1 && region.height()==1)) return {};
    const auto pixelBytes=buffer.pixelBytes();
    uint64_t weight{};
    std::array<uint64_t,3> sums{};
    for(int y=region.top;y<region.bottom;++y) {
        checkCancellation(stop);
        const auto* pixel=buffer.row(y)+size_t(region.left)*pixelBytes;
        for(int x=region.left;x<region.right;++x,pixel+=pixelBytes) {
            if((x&4095)==0) checkCancellation(stop);
            uint16_t bgra[4];
            if(buffer.depth==16) std::memcpy(bgra,pixel,sizeof(bgra));
            else for(int c=0;c<4;++c) bgra[c]=uint16_t(pixel[c]*257u);
            const uint64_t alpha=image.hasAlpha?bgra[3]:65535u;
            weight+=alpha;
            for(int c=0;c<3;++c) sums[c]+=bgra[c]*alpha;
        }
    }
    if(weight==0) return {};
    TextBackgroundRgb color{};
    for(int c=0;c<3;++c) color[2-c]=uint16_t((sums[c]+weight/2)/weight);
    if(image.icc.empty()) return color;
    PngImage source{ImageBuffer(1,1,16),false,image.icc};
    const uint16_t bgra[]{color[2],color[1],color[0],65535};
    std::memcpy(source.buffer.pixels.data(),bgra,sizeof(bgra));
    const PngImage srgb{ImageBuffer(1,1,16),false,{}};
    const auto converted=prepareCompositeSource(source,srgb,stop);
    for(int c=0;c<3;++c) std::memcpy(&color[c],converted.buffer.pixels.data()+2*(2-c),2);
    return color;
}
}

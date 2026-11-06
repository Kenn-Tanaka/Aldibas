#include "ScreenImage.h"
#include "gfx/ScreenQuantization.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace aldibas {
namespace {
RECT visible(RECT destination,RECT clip) {
    RECT result{};IntersectRect(&result,&destination,&clip);
    if(size_t(std::max(0l,result.right-result.left))*std::max(0l,result.bottom-result.top)>(1ull<<26))throw std::runtime_error("表示領域が大きすぎます。");
    return result;
}
int sample(int position,int origin,int extent,int source){return int(std::clamp<int64_t>(int64_t(position-origin)*source/extent,0,source-1));}
}
void drawScreenPixels(HDC dc,RECT destination,RECT clip,std::span<const BYTE> pixels,int width,int height) {
    const int dw=destination.right-destination.left,dh=destination.bottom-destination.top;
    if(dw<=0||dh<=0)return;
    if(width<=0||height<=0||size_t(width)*height>pixels.size()/8)throw std::invalid_argument("表示用16bit画素が不正です。");
    const auto area=visible(destination,clip);const int w=area.right-area.left,h=area.bottom-area.top;if(w<=0||h<=0)return;
    std::vector<BYTE> output(size_t(w)*h*4);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        const int sx=sample(x+area.left,destination.left,dw,width),sy=sample(y+area.top,destination.top,dh,height);
        WORD rgba[4]{};memcpy(rgba,pixels.data()+(size_t(sy)*width+sx)*8,8);
        auto* p=output.data()+(size_t(y)*w+x)*4;
        for(int c=0;c<3;++c)p[2-c]=quantizeScreen16(WORD(std::min(65535u,unsigned(rgba[c])+65535-rgba[3])),unsigned(x+area.left),unsigned(y+area.top));
        p[3]=255;
    }
    BITMAPINFO info{};info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
    if(StretchDIBits(dc,area.left,area.top,w,h,0,0,w,h,output.data(),&info,DIB_RGB_COLORS,SRCCOPY)==GDI_ERROR)throw std::runtime_error("画像プレビューを描画できません。");
}
void drawScreenImage(WicImageIO& io,const PngImage& image,HWND window,HDC dc,RECT destination,RECT clip,const DisplayCorrection& correction) {
    const int dw=destination.right-destination.left,dh=destination.bottom-destination.top;if(dw<=0||dh<=0)return;
    const auto area=visible(destination,clip);const int w=area.right-area.left,h=area.bottom-area.top;if(w<=0||h<=0)return;
    const auto& src=image.buffer;
    PngImage sampled{ImageBuffer(w,h,src.depth),image.hasAlpha,image.icc};
    // Nearest sampling commutes with ICC conversion. Bound conversion/memory to
    // visible destination pixels even for a very large JPEG compression preview.
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        const int sx=sample(x+area.left,destination.left,dw,src.width),sy=sample(y+area.top,destination.top,dh,src.height);
        memcpy(sampled.buffer.row(y)+size_t(x)*src.pixelBytes(),src.row(sy)+size_t(sx)*src.pixelBytes(),src.pixelBytes());
    }
    auto source=io.screenTile16(sampled,{0,0,w,h},window,true,correction);
    std::vector<BYTE> rgba(size_t(w)*h*8);check(source->CopyPixels(nullptr,w*8,UINT(rgba.size()),rgba.data()),"高精度プレビューを取得できません。");
    drawScreenPixels(dc,area,area,rgba,w,h);
}
}

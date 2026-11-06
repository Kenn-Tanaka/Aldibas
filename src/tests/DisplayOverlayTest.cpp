#include "gfx/DisplayOverlay.h"
#include "core/SelectionOperations.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstdio>
#include <random>

using namespace aldibas;
namespace {
void require(bool v,const char* message) {if(!v) throw std::runtime_error(message);}
void compare(const SelectionMask& mask) {
    for(float scale:{.19f,.3333f,.65f,1.f,1.25f,8.f,16.f}) for(float offset:{3.3f,-17.7f}) {
        for(auto mode:{MaskView::Overlay,MaskView::Image}) {
            const auto result=maskDisplayBitmap(mask,mode,{0,0,67,53},offset,4.7f,scale,120,90);
            for(int row=0;row<result.height;++row) for(int col=0;col<result.width;++col) {
                const int x=std::clamp(int(std::floor((result.bounds.left+(col+.5)*result.step-offset)/scale)),0,66);
                const int y=std::clamp(int(std::floor((result.bounds.top+(row+.5)*result.step-4.7f)/scale)),0,52);
                const bool selected=mask.contains(x,y);
                const uint32_t expected=mode==MaskView::Image?(selected?0xffffffff:0xff000000):(selected?0:0x80800000);
                if(result.pixels[size_t(row)*result.width+col]!=expected) {
                    std::fprintf(stderr,"mask sample differs: x=%d y=%d scale=%g polygon=%zu\n",x,y,scale,mask.polygon.size());
                    throw std::runtime_error("mask display differs from editing selection");
                }
            }
        }
    }
}
void preview() {
    wchar_t output[32768]{}; if(!GetEnvironmentVariableW(L"ALDIBAS_OVERLAY_CAPTURE",output,32768)) return;
    check(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED),"COM");
    struct ComGuard {~ComGuard(){CoUninitialize();}} guard;
    SelectionMask triangle{{5,5,35,35},false,{{5,5},{35,5},{20,35}}};
    auto overlay=maskDisplayBitmap(triangle,MaskView::Overlay,{0,0,40,40},0,0,4,160,160);
    auto mask=maskDisplayBitmap(triangle,MaskView::Image,{0,0,40,40},0,0,4,160,160);
    PngImage image{ImageBuffer(480,160,8),false,{}};
    for(int y=0;y<160;++y) for(int x=0;x<480;++x) {
        const int px=x%160; const uint32_t color=x<160?0:x<320?overlay.pixels[size_t(y)*160+px]:mask.pixels[size_t(y)*160+px];
        const unsigned a=color>>24;
        auto dst=image.buffer.row(y)+x*4;
        for(int c=0;c<3;++c) {const unsigned base=unsigned(70+px/4+y/4+c*30); dst[c]=uint8_t(((color>>(8*c))&255)+(base*(255-a)+127)/255);}
        dst[3]=255;
    }
    WicImageIO io; io.save(output,image);
}
}
int main() {
    try {
        OverlaySettings defaults;
        require(defaults.selectionBoundary && !defaults.pixelGrid && defaults.mask==MaskView::None,"overlay defaults");
        compare({}); compare({{2,3,63,49},false}); compare({{2,3,63,49},true});
        SelectionMask triangle{{2,3,63,49},false,{{2,3},{63,3},{63,49}}}; compare(triangle);
        SelectionMask concave{{2,3,63,49},false,{{2,3},{63,3},{18,20},{63,49},{2,49}}}; compare(concave);
        SelectionMask crossed{{2,3,63,49},false,{{2,3},{63,49},{2,49},{63,3}}}; compare(crossed);
        compare(combineSelections({{2,3,63,49},true},{{20,0,40,53},false},SelectionOperation::Subtract,67,53));
        auto empty=std::make_shared<RasterSelection>(); empty->width=67; empty->height=53; empty->bits.resize((67*53+63)/64);
        SelectionMask emptyMask; emptyMask.raster=empty; compare(emptyMask);
        std::mt19937 random(0x168169);
        for(int trial=0;trial<20;++trial) {
            SelectionMask polygon; polygon.region={0,0,67,53};
            for(int i=0;i<10;++i) polygon.polygon.push_back({int(random()%67),int(random()%53)});
            compare(polygon);
        }
        require(!sameSelection(triangle,concave) && sameSelection(triangle,triangle),"same bounds hid changed polygon");
        require(maskDisplayBitmap(triangle,MaskView::None,{0,0,67,53},0,0,1,100,100).pixels.empty(),"off mode allocated");
        auto huge=maskDisplayBitmap({},MaskView::Image,{0,0,100000000,100000000},0,0,1,8192,8192);
        require(huge.pixels.size()<=4*1024*1024 && huge.step==4,"screen mask memory not bounded");
        auto limited=maskDisplayBitmap({},MaskView::Image,{0,0,100000000,100000000},0,0,1,8192,8192,256);
        require(limited.width<=256 && limited.height<=256,"GPU dimension limit");
        require(pixelGridLayout(false,{0,0,20,20},0,0,16,200,200).vertical.empty(),"pixel grid default");
        require(pixelGridLayout(true,{0,0,20,20},0,0,7.99f,200,200).vertical.empty(),"pixel grid appeared before 8x");
        auto pixel=pixelGridLayout(true,{0,0,20,20},0,0,8,200,200);
        require(pixel.vertical.front()==8.5f && pixel.vertical[1]==16.5f,"pixel boundaries");
        preview();
        std::puts("display overlays: editing-mask equivalence and bounded display passed"); return 0;
    } catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); return 1;}
}

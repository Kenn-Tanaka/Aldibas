#include "io/WicImageIO.h"
#include "core/Histogram.h"
#include "core/SelectionGeometry.h"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>

using namespace aldibas;
namespace {
void demand(bool value,const char* message) { if (!value) throw std::runtime_error(message); }
unsigned sample(const BYTE* pixel,int channel,int depth) {
    std::uint16_t result{}; std::memcpy(&result,pixel+channel*(depth/8),depth/8); return result;
}
void exercise(int depth,bool alpha,bool polygon) {
    PngImage source{ImageBuffer(9,9,depth),alpha,{}};
    wchar_t windows[MAX_PATH]{};
    demand(GetWindowsDirectoryW(windows,MAX_PATH)>0,"Windows directory");
    std::ifstream profile(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary|std::ios::ate);
    demand(bool(profile),"sRGB profile fixture");
    source.icc.resize(size_t(profile.tellg())); profile.seekg(0);
    demand(bool(profile.read(reinterpret_cast<char*>(source.icc.data()),std::streamsize(source.icc.size()))),"read sRGB fixture");
    const unsigned max=(1u<<depth)-1;
    for (int y=0;y<9;++y) for (int x=0;x<9;++x) {
        auto* pixel=source.buffer.row(y)+x*source.buffer.pixelBytes();
        for (int c=0;c<4;++c) {
            const auto value=std::uint16_t(c==3 ? (alpha ? ((x+y)%3)*max/2 : max) : ((x*37+y*17+c*61+31)*123)%max);
            std::memcpy(pixel+c*(depth/8),&value,depth/8);
        }
    }
    const Rect bounds{1,1,8,8};
    const SelectionMask mask{bounds,!polygon,polygon ? std::vector<SelectionPoint>{{1,1},{8,1},{1,8}} : std::vector<SelectionPoint>{}};
    if (polygon) {
        auto moved=movePolygonVertex(mask,2,2,8,9,9);
        demand(moved && moved->region.left==1 && moved->region.right==8,"vertex edit with same bounding box");
        demand(mask.polygon[2]==SelectionPoint{1,8},"vertex edit mutated original selection");
        auto cut=copySelection(source,moved->region,*moved);
        unsigned count{};
        for (int y=1;y<8;++y) for (int x=1;x<8;++x) {
            const bool inside=14*x-2*y>=6 && 14*x+12*y<=111;
            demand(moved->contains(x,y)==inside,"edited triangle coverage");
            count+=inside;
            const auto* original=source.buffer.row(y)+x*source.buffer.pixelBytes();
            const auto* copied=cut.buffer.row(y-1)+(x-1)*cut.buffer.pixelBytes();
            demand(sample(copied,3,depth)==(inside?sample(original,3,depth):0),"edited vertex copy alpha");
        }
        demand(count==25,"edited triangle pixel count");
        Histogram predicted(source,moved->region,*moved);
        predicted.updateColor(source,moved->region,toneCurve(depth,20,-10),19,31,*moved);
        ImageDocument adjusted(source,L"source.png");
        demand(adjusted.adjust(moved->region,20,-10,100,19,31,*moved),"edited vertex adjustment");
        Histogram observed(adjusted.image(),moved->region,*moved);
        for (int c=0;c<4;++c) demand(predicted.channel(c)==observed.channel(c),"edited vertex histogram mismatch");
        auto resized=movePolygonVertex(*moved,0,2,1,9,9);
        demand(resized && resized->region.left==2 && resized->region.width()==6,"vertex edit did not update bounding box");
        ImageDocument cropped(source,L"source.png");
        demand(cropped.crop(resized->region,*resized),"edited vertex crop");
        const auto expected=copySelection(source,resized->region,*resized);
        demand(cropped.image().buffer.pixels==expected.buffer.pixels && cropped.image().icc==source.icc,"edited vertex cutout");
        demand(cropped.undo() && cropped.image().buffer.pixels==source.buffer.pixels && cropped.image().hasAlpha==alpha && cropped.redo(),"edited vertex crop history");
        demand(!movePolygonVertex(mask,2,2,1,9,9),"collinear edit accepted");
        demand(!movePolygonVertex(mask,2,1,1,9,9),"duplicate neighbour accepted");
        demand(!movePolygonVertex(mask,2,10,8,9,9) && !movePolygonVertex(mask,2,-1,8,9,9),"outside vertex accepted");
        demand(!movePolygonVertex(mask,2,INT64_MAX,8,9,9) && !movePolygonVertex(mask,3,2,8,9,9),"overflow/index edit accepted");
        demand(movePolygonVertex(mask,1,9,0,9,9).has_value(),"image edge vertex rejected");
    }
    demand(mask.contains(4,4) && !mask.contains(7,7),"selection coverage probes");
    const auto copied=copySelection(source,bounds,mask);
    demand(copied.buffer.width==7 && copied.buffer.height==7 && copied.buffer.depth==depth && copied.hasAlpha,"copy dimensions/depth/alpha");
    demand(copied.icc==source.icc,"copy changed ICC");
    unsigned selected{},visibleSelected{};
    for (int y=1;y<8;++y) for (int x=1;x<8;++x) {
        // Independent integer circle/triangle equations for the pixel centres.
        const bool inside=polygon ? x+y<=8 : 4*((x-4)*(x-4)+(y-4)*(y-4))<=49;
        demand(mask.contains(x,y)==inside,"selection coverage");
        selected+=inside;
        const auto* original=source.buffer.row(y)+x*source.buffer.pixelBytes();
        if (inside && (!alpha || sample(original,3,depth)!=0)) ++visibleSelected;
        const auto* pixel=copied.buffer.row(y-1)+(x-1)*copied.buffer.pixelBytes();
        demand(std::memcmp(original,pixel,3*(depth/8))==0,"copy changed hidden RGB");
        demand(sample(pixel,3,depth)==(inside ? sample(original,3,depth) : 0),"copy alpha coverage");
    }
    demand(selected==(polygon?28u:37u),"selected pixel count");
    auto full=copySelection(source,{});
    demand(full.buffer.pixels==source.buffer.pixels && full.hasAlpha==alpha,"full copy changed source");
    ImageDocument corrected(source,L"source.png");
    Histogram prediction(source,bounds,mask);
    prediction.updateColor(source,bounds,toneCurve(depth,23,-12,135),38,27,mask);
    demand(statistics(prediction.channel(0)).total==visibleSelected*3,"histogram includes outside or alpha==0 pixels");
    demand(corrected.adjust(bounds,23,-12,135,38,27,mask),"masked adjustment");
    Histogram actual(corrected.image(),bounds,mask);
    for (int c=0;c<4;++c) demand(actual.channel(c)==prediction.channel(c),"histogram preview differs from commit");
    for (int y=0;y<9;++y) for (int x=0;x<9;++x) {
        const auto* before=source.buffer.row(y)+x*source.buffer.pixelBytes();
        const auto* after=corrected.image().buffer.row(y)+x*source.buffer.pixelBytes();
        if (!mask.contains(x,y) || (alpha && sample(before,3,depth)==0))
            demand(std::memcmp(before,after,source.buffer.pixelBytes())==0,"adjustment changed outside or alpha==0 pixels");
        demand(sample(before,3,depth)==sample(after,3,depth),"adjustment changed alpha");
    }
    demand(corrected.undo() && corrected.image().buffer.pixels==source.buffer.pixels && corrected.redo(),"masked adjustment history");
    ImageDocument cropped(source,L"source.png");
    demand(cropped.crop(bounds,mask),"ellipse crop");
    demand(cropped.image().hasAlpha && cropped.image().buffer.pixels==copied.buffer.pixels,"crop differs from copy");
    auto path=std::filesystem::current_path()/((polygon?L"polygon-":L"ellipse-")+std::to_wstring(depth)+(alpha?L"-rgba.png":L"-rgb.png"));
    struct Cleanup { std::filesystem::path path; ~Cleanup(){ DeleteFileW(path.c_str()); } } cleanup{path};
    WicImageIO io;
    io.save(path,cropped.image());
    auto loaded=io.load(path);
    demand(loaded.hasAlpha && loaded.buffer.depth==depth && loaded.buffer.pixels==copied.buffer.pixels && loaded.icc==source.icc,"masked PNG/ICC roundtrip");
    cropped.adjust({0,0,7,7},10,0);
    demand(cropped.undo() && cropped.image().hasAlpha,"undo adjustment lost promoted alpha");
    demand(cropped.undo() && cropped.image().hasAlpha==alpha && cropped.image().buffer.pixels==source.buffer.pixels,"undo crop did not restore alpha flag/pixels");
    demand(cropped.redo() && cropped.image().hasAlpha && cropped.image().buffer.pixels==copied.buffer.pixels && cropped.redo(),"redo crop/adjustment alpha");
    ImageDocument entire(source,L"source.png");
    demand(entire.crop({0,0,9,9},{{0,0,9,9},true}) && entire.image().hasAlpha,"full-size ellipse was treated as no-op");
    ImageDocument limited(source,L"source.png",1);
    try { limited.crop(bounds,mask); demand(false,"crop ignored history budget"); } catch (const std::length_error&) {}
    demand(limited.image().hasAlpha==alpha && limited.image().buffer.pixels==source.buffer.pixels && !limited.canUndo(),"failed crop changed document");
}
}
int main() {
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    int result{};
    try {
        SelectionGeometry geometry;
        geometry.basisFrom({10,20,111,61}); geometry.fixedCenter=true;
        for (int i=0;i<1000;++i) {
            auto smaller=geometry.resolve({10,20,100,41},2,300,200);
            demand(smaller && smaller->left==10 && smaller->top==20 && smaller->width()==100,"odd/even centre rounding");
            auto original=geometry.resolve({10,20,101,41},2,300,200);
            demand(original && original->left==10 && original->right==111 && original->top==20,"centre drift");
        }
        geometry.fixedCenter=false; geometry.keepRatio=true; geometry.basisFrom({0,0,5,3});
        auto ratio=geometry.resolve({2,1,6,3},2,20,20);
        demand(ratio && ratio->width()==6 && ratio->height()==4,"ratio rounding");
        auto restored=geometry.resolve({2,1,5,4},2,20,20);
        demand(restored && restored->height()==3,"ratio drift");
        auto fromHeight=geometry.resolve({2,1,5,6},3,20,20);
        demand(fromHeight && fromHeight->width()==10 && fromHeight->height()==6,"ratio from height");
        geometry.square=true;
        auto square=geometry.resolve({1,2,4,2},2,9,9);
        demand(square && square->width()==4 && square->height()==4,"square");
        demand(!geometry.resolve({8,8,2,2},2,9,9) && !geometry.resolve({0,0,0,2},2,9,9),"bounds / zero size");
        demand(!geometry.resolve({0,0,INT64_MAX,1},2,9,9),"integer overflow input");
        geometry.square=false; geometry.keepRatio=false; geometry.fixedCenter=true; geometry.basisFrom({0,0,1,1});
        demand(geometry.resolve({0,0,1,1},2,1,1).has_value(),"1px selection");
        demand(!geometry.resolve({0,0,2,1},2,9,9),"fixed centre crossed image edge");
        for (int depth:{8,16}) for (bool alpha:{false,true}) for (bool polygon:{false,true}) exercise(depth,alpha,polygon);
        demand(SelectionMask{{2,3,3,4},true}.contains(2,3),"one-pixel ellipse is empty");
        SelectionMask concave{{1,1,8,8},false,{{1,1},{8,1},{8,4},{4,4},{4,8},{1,8}}};
        auto reversed=concave;
        std::reverse(reversed.polygon.begin(),reversed.polygon.end());
        unsigned count{};
        for (int y=0;y<9;++y) for (int x=0;x<9;++x) {
            const bool expected=x>=1 && y>=1 && x<8 && y<8 && (x<4 || y<4);
            demand(concave.contains(x,y)==expected && reversed.contains(x,y)==expected,"concave coverage / winding order");
            count+=concave.contains(x,y);
        }
        demand(count==33,"concave pixel count");
        SelectionMask crossed{{1,1,8,8},false,{{1,1},{8,8},{1,8},{8,1}}};
        demand(crossed.contains(4,4) && crossed.contains(4,1) && !crossed.contains(1,4),"self-intersection / boundary rule");
        demand(polygonBounds(crossed.polygon,9,9).has_value(),"valid crossing polygon rejected");
        demand(!polygonBounds(std::vector<SelectionPoint>{{0,0},{INT32_MIN,1},{2,2}},9,9),"malformed vertex input accepted");
        SelectionMask rectangle{{1,1,8,8},false,{{1,1},{8,1},{8,8},{1,8}}};
        demand(!movePolygonVertex(rectangle,0,8,8,9,9),"non-adjacent duplicate vertex accepted");
        std::puts("selection: coverage, copy, histogram, adjustment, crop, PNG and metadata history passed");
    } catch (const std::exception& ex) { std::fprintf(stderr,"%s\n",ex.what()); result=1; }
    CoUninitialize(); return result;
}

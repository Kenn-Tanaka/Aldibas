#include "core/RotatedCrop.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>

using namespace aldibas;
namespace {
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
unsigned sample(const PngImage& image,int x,int y,int c) {
    std::uint16_t value{}; std::memcpy(&value,image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(image.buffer.depth/8),image.buffer.depth/8); return value;
}
void exercise(int depth,bool alpha) {
    PngImage image{ImageBuffer(13,11,depth),alpha,{}};
    wchar_t windows[MAX_PATH]{}; demand(GetWindowsDirectoryW(windows,MAX_PATH)>0,"Windows directory");
    std::ifstream profile(std::filesystem::path(windows)/L"System32/spool/drivers/color/sRGB Color Space Profile.icm",std::ios::binary|std::ios::ate);
    demand(bool(profile),"ICC fixture"); image.icc.resize(size_t(profile.tellg())); profile.seekg(0);
    demand(bool(profile.read(reinterpret_cast<char*>(image.icc.data()),std::streamsize(image.icc.size()))),"ICC read");
    const unsigned maximum=(1u<<depth)-1;
    for(int y=0;y<11;++y) for(int x=0;x<13;++x) for(int c=0;c<4;++c) {
        const auto value=std::uint16_t(c==3?(alpha?unsigned((x+y)%3)*maximum/2:maximum):unsigned(x*131+y*179+c*2011+31)%maximum);
        std::memcpy(image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(depth/8),&value,depth/8);
    }
    const auto original=image.buffer.pixels;
    const std::array cases{
        std::array{CropPoint{1,2},CropPoint{7,2},CropPoint{9,8}},
        std::array{CropPoint{8,1},CropPoint{8,7},CropPoint{2,7}},
        std::array{CropPoint{8,8},CropPoint{2,8},CropPoint{2,2}},
        std::array{CropPoint{1,8},CropPoint{1,2},CropPoint{7,2}}};
    for(int direction=0;direction<4;++direction) {
        auto crop=cropFromThreePoints(cases[direction],13,11);
        demand(crop && crop->outputWidth==6 && crop->outputHeight==6,"axis geometry / P3 projection");
        auto result=renderRotatedCrop(image,*crop);
        for(int y=0;y<6;++y) for(int x=0;x<6;++x) {
            int sx{},sy{};
            if(direction==0) { sx=1+x; sy=2+y; }
            if(direction==1) { sx=7-y; sy=1+x; }
            if(direction==2) { sx=7-x; sy=7-y; }
            if(direction==3) { sx=1+y; sy=7-x; }
            for(int c=0;c<4;++c) demand(sample(result,x,y,c)==sample(image,sx,sy,c),"quarter-turn / integer cut changed samples");
        }
        demand(result.icc==image.icc && result.hasAlpha==alpha && result.buffer.depth==depth,"crop metadata");
    }
    RotatedCrop half{{2,2},6,6,0,3,3};
    auto interpolated=renderRotatedCrop(image,half);
    constexpr int coefficients[]{-1,9,9,-1};
    for(int y=0;y<3;++y) for(int x=0;x<3;++x) {
        long double a{},rgb[3]{},hidden[3]{};
        for(int j=0;j<4;++j) for(int i=0;i<4;++i) {
            const int sx=1+2*x+i,sy=1+2*y+j;
            const long double weight=coefficients[i]*coefficients[j]/256.L,sourceA=alpha?sample(image,sx,sy,3):maximum;
            a+=weight*sourceA;
            for(int c=0;c<3;++c) { rgb[c]+=weight*sample(image,sx,sy,c)*sourceA; hidden[c]+=weight*sample(image,sx,sy,c); }
        }
        const auto outA=unsigned(std::llround(std::clamp(a,0.L,static_cast<long double>(maximum))));
        for(int c=0;c<4;++c) {
            const auto expected=c==3?outA:unsigned(std::llround(std::clamp(outA && a>0?rgb[c]/a:hidden[c],0.L,static_cast<long double>(maximum))));
            demand(std::abs(int(sample(interpolated,x,y,c))-int(expected))<=1,"bicubic alpha-aware reference");
        }
    }
    auto angled=cropFromThreePoints({CropPoint{4,1},CropPoint{8,4},CropPoint{6.8,5.6}},13,11);
    demand(angled && std::abs(angled->width-5)<1e-9 && std::abs(angled->height-2)<1e-9,"oblique projection");
    angled->outputWidth=9; angled->outputHeight=9;
    auto full=renderRotatedCrop(image,*angled),preview=renderRotatedCrop(image,*angled,3,3);
    for(int y=0;y<3;++y) for(int x=0;x<3;++x) for(int c=0;c<4;++c)
        demand(std::abs(int(sample(preview,x,y,c))-int(sample(full,1+3*x,1+3*y,c)))<=1,"preview normalized coordinate mismatch");
    demand(image.buffer.pixels==original,"preview mutated source");
    ImageDocument doc(image,L"source.png");
    demand(doc.rotatedCrop(*angled) && doc.image().buffer.pixels==full.buffer.pixels && doc.image().icc==image.icc,"crop commit");
    demand(doc.undo() && !doc.canUndo() && doc.image().buffer.pixels==original && doc.image().hasAlpha==alpha && doc.redo() && doc.image().buffer.pixels==full.buffer.pixels,"one-crop Undo/Redo");
    WicImageIO io; ComPtr<IStream> stream; check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"PNG stream");
    io.encodePng(stream.Get(),doc.image()); check(stream->Seek({},STREAM_SEEK_SET,nullptr),"PNG rewind"); auto loaded=io.decode(stream.Get());
    demand(loaded.buffer.pixels==full.buffer.pixels && loaded.icc==image.icc && loaded.hasAlpha==alpha && loaded.buffer.depth==depth,"rotated PNG/ICC roundtrip");
    ImageDocument limited(image,L"source.png",size_t(image.buffer.pixelBytes())*4);
    demand(limited.adjust({0,0,1,1},10,0) && limited.undo() && limited.canRedo(),"failure fixture Redo");
    try { limited.rotatedCrop(*angled); demand(false,"crop ignored history budget"); } catch(const std::length_error&) {}
    demand(limited.image().buffer.pixels==original && limited.canRedo() && !limited.canUndo(),"failed crop lost original/history");
    ImageDocument noOp(image,L"source.png",1);
    demand(!noOp.rotatedCrop({{0,0},13,11,0,13,11}) && !noOp.canUndo() && !noOp.dirty(),"identity crop allocated history");
    PngImage fringe{ImageBuffer(13,11,depth),true,{}};
    for(int y=0;y<11;++y) for(int x=0;x<13;++x) {
        std::uint16_t values[]{std::uint16_t(x<6?0:maximum),0,std::uint16_t(x<6?maximum:0),std::uint16_t(x<6?maximum:0)};
        for(int c=0;c<4;++c) std::memcpy(fringe.buffer.row(y)+size_t(x)*fringe.buffer.pixelBytes()+c*(depth/8),values+c,depth/8);
    }
    auto edge=renderRotatedCrop(fringe,*angled); unsigned visible{};
    for(int y=0;y<edge.buffer.height;++y) for(int x=0;x<edge.buffer.width;++x) if(sample(edge,x,y,3)) {
        ++visible; demand(sample(edge,x,y,0)==0 && sample(edge,x,y,2)==maximum,"transparent RGB leaked into visible edge");
    }
    demand(visible>0,"fringe fixture empty");
    auto entire=renderRotatedCrop(image,{{0,0},13,11,0,1,1}); demand(entire.buffer.width==1 && entire.buffer.height==1,"one-pixel output");
}
}
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    int result{};
    try {
        for(int depth:{8,16}) for(bool alpha:{false,true}) exercise(depth,alpha);
        demand(!cropFromThreePoints({CropPoint{1,1},CropPoint{1,1},CropPoint{2,2}},9,9),"duplicate points accepted");
        demand(!cropFromThreePoints({CropPoint{1,1},CropPoint{7,1},CropPoint{6,1}},9,9),"collinear points accepted");
        demand(!cropFromThreePoints({CropPoint{1,1},CropPoint{7,1},CropPoint{7,0}},9,9),"negative height accepted");
        demand(!cropFromThreePoints({CropPoint{0,0},CropPoint{4,4},CropPoint{0,8}},9,9),"fourth corner outside accepted");
        demand(!validRotatedCrop({{0,0},2,2,std::numeric_limits<double>::quiet_NaN(),2,2},9,9),"NaN accepted");
        demand(!validRotatedCrop({{0,0},2,2,0,0,2},9,9),"zero output accepted");
        demand(!cropFromThreePoints({CropPoint{0,0},CropPoint{double(INT_MAX),double(INT_MAX)},CropPoint{0,double(INT_MAX)}},INT_MAX,INT_MAX),"geometry integer overflow");
        std::puts("rotated crop: exact axes, bicubic/alpha, preview, geometry, PNG/ICC and history protection passed");
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); result=1; }
    CoUninitialize(); return result;
}

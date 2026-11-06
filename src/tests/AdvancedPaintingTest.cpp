#include "core/PaintStroke.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstdio>

using namespace aldibas;
namespace {
void demand(bool ok,const char* text) { if(!ok) throw std::runtime_error(text); }
unsigned sample(const PngImage& image,int x,int y,int c) {
    std::uint16_t value{}; std::memcpy(&value,image.buffer.row(y)+size_t(x)*image.buffer.pixelBytes()+c*(image.buffer.depth/8),image.buffer.depth/8); return value;
}
void exercise(int depth,bool alpha) {
    const unsigned maximum=(1u<<depth)-1;
    PngImage source{ImageBuffer(13,11,depth),alpha,{}};
    for(int y=0;y<11;++y) for(int x=0;x<13;++x) for(int c=0;c<4;++c) {
        const auto value=std::uint16_t(c==3?(alpha?unsigned((x+y)%3)*maximum/2:maximum):unsigned(x*131+y*179+c*2011+31)%maximum);
        std::memcpy(source.buffer.row(y)+size_t(x)*source.buffer.pixelBytes()+c*(depth/8),&value,depth/8);
    }
    BrushSettings brush{1,50,false,true,15};
    const RgbColor color{{54321,23456,12345}};
    PaintStroke direct(13,11,color,brush),split(13,11,color,brush);
    direct.segment({1,1},{3,1}); direct.segment({3,1},{1,1});
    split.segment({1,1},{1,1}); split.segment({1,1},{2,1}); split.segment({2,1},{3,1}); split.segment({3,1},{2,1}); split.segment({2,1},{1,1}); split.segment({1,1},{1,1});
    for(int x=1;x<=3;++x) demand(direct.amount(x,1)==split.amount(x,1),"event subdivision changed buildup");
    demand(direct.amount(1,1)==PaintAmountScale*3/4 && direct.amount(2,1)==PaintAmountScale*3/4 && direct.amount(3,1)==PaintAmountScale/2,"retrace / endpoint buildup amount");
    PngImage preview=source; demand(direct.apply(preview.buffer,0,0,alpha),"buildup preview no-op");
    for(int x=1;x<=3;++x) {
        const long double p=x==3?.5L:.75L,a=sample(source,x,1,3)/static_cast<long double>(maximum),out=p+a*(1-p);
        for(int c=0;c<4;++c) {
            const auto expected=c==3?std::llround(out*maximum):std::llround((color.sample(2-c,depth)*p+sample(source,x,1,c)*a*(1-p))/out);
            demand(std::abs(int(sample(preview,x,1,c))-int(expected))<=1,"weighted source-over reference");
        }
    }
    ImageDocument painted(source,L"source.png"); demand(painted.paint(direct) && painted.image().buffer.pixels==preview.buffer.pixels,"buildup preview/commit mismatch");
    demand(painted.undo() && !painted.canUndo() && painted.image().buffer.pixels==source.buffer.pixels && painted.redo(),"buildup one-stroke history");
    PaintStroke single(13,11,color,brush); single.spray({4,4}); single.spray({4,4});
    demand(single.amount(4,4)==PaintAmountScale*3/4,"stationary spray did not accumulate");
    const SelectionMask mask{{1,1,12,10},true};
    BrushSettings sprayBrush{9,17,false,false,30};
    PaintStroke spray(13,11,color,sprayBrush,mask),repeat(13,11,color,sprayBrush,mask);
    spray.setRandomSeed(1234567); repeat.setRandomSeed(1234567);
    for(int i=0;i<20;++i) { spray.spray({6,5}); repeat.spray({6,5}); }
    unsigned count{};
    for(int y=0;y<11;++y) for(int x=0;x<13;++x) {
        demand(spray.amount(x,y)==repeat.amount(x,y),"seeded spray not reproducible");
        const double dx=x+.5-6.5,dy=y+.5-5.5;
        if(spray.contains(x,y)) { ++count; demand(mask.contains(x,y) && dx*dx+dy*dy<=20.25,"spray outside brush/selection"); }
    }
    demand(count>5,"spray emitted too few pixels");
    PngImage sprayed=source; spray.apply(sprayed.buffer,0,0,alpha);
    ImageDocument sprayDoc(source,L"source.png"); demand(sprayDoc.paint(spray) && sprayDoc.image().buffer.pixels==sprayed.buffer.pixels,"spray preview/commit mismatch");
    demand(sprayDoc.undo() && !sprayDoc.canUndo() && sprayDoc.redo(),"spray history unit");
    PaintStroke sparse(31,31,color,{21,50,false,false,1}),dense(31,31,color,{21,50,false,false,100});
    sparse.setRandomSeed(42); dense.setRandomSeed(42); sparse.spray({15,15}); dense.spray({15,15});
    unsigned low{},high{};
    for(int y=0;y<31;++y) for(int x=0;x<31;++x) { low+=sparse.contains(x,y); high+=dense.contains(x,y); demand(!sparse.contains(x,y) || dense.contains(x,y),"density did not preserve random prefix"); }
    demand(high>low,"density did not increase spray coverage");
    ImageDocument doc(source,L"source.png"); demand(!doc.canUndoPaint() && !doc.captureUndoPaintSource(),"empty history offered restore source");
    PaintStroke edit(13,11,color,{3,100,true}); edit.segment({2,4},{8,4}); demand(doc.paint(edit),"initial edit");
    const auto edited=doc.image().buffer.pixels;
    auto restore=doc.captureUndoPaintSource(); demand(restore && restore->buffer.width==9 && restore->buffer.height==3,"snapshot copied full image instead of patch");
    PaintStroke restricted(13,11,RgbColor{},{1,100,false},{{2,4,3,5}},1000,restore);
    restricted.segment({6,4},{6,4}); demand(restricted.empty() && !doc.paint(restricted),"restore ignored selection");
    PaintStroke half(13,11,RgbColor{},{1,50,false},{},1000,restore); half.segment({2,4},{2,4});
    PngImage halfPreview=doc.image(); half.apply(halfPreview.buffer,0,0,alpha);
    const long double a0=sample(doc.image(),2,4,3),a1=sample(source,2,4,3);
    for(int c=0;c<4;++c) {
        const auto expected=c==3?std::llround((a0+a1)/2):(a0+a1)?std::llround((sample(doc.image(),2,4,c)*a0+sample(source,2,4,c)*a1)/(a0+a1)):std::llround((sample(doc.image(),2,4,c)+sample(source,2,4,c))/2.L);
        demand(std::abs(int(sample(halfPreview,2,4,c))-int(expected))<=1,"partial undo pen did not interpolate alpha-aware RGBA");
    }
    PaintStroke first(13,11,RgbColor{},{1,100,false},{},1000,restore); first.segment({2,4},{2,4}); demand(doc.paint(first),"restore first stroke");
    for(int c=0;c<4;++c) demand(sample(doc.image(),2,4,c)==sample(source,2,4,c),"exact RGBA / hidden RGB restoration");
    PaintStroke second(13,11,RgbColor{},{1,100,false},{},1000,restore); second.segment({8,4},{8,4}); demand(doc.paint(second),"frozen source did not restore second stroke");
    for(int c=0;c<4;++c) demand(sample(doc.image(),8,4,c)==sample(source,8,4,c),"restore source changed after first stroke");
    const auto restored=doc.image().buffer.pixels;
    demand(doc.undo() && doc.undo() && doc.image().buffer.pixels==edited && doc.undo() && doc.image().buffer.pixels==source.buffer.pixels,"restore strokes not separate Undo records");
    demand(doc.redo() && doc.redo() && doc.redo() && doc.image().buffer.pixels==restored,"restore stroke Redo");
    PaintStroke outside(13,11,RgbColor{},{1,100,false},{},1000,restore); outside.segment({0,0},{0,0}); demand(outside.empty() && !doc.paint(outside),"restore painted outside last changed rectangle");
    doc.clearHistory(); demand(!doc.canUndoPaint() && !doc.captureUndoPaintSource(),"cleared history retained restore availability");
    ImageDocument resized(source,L"source.png"); resized.resize(14,11); demand(!resized.canUndoPaint(),"dimension-changing history accepted");
    ImageDocument transformed(source,L"source.png"); transformed.transform(Transform::FlipH); demand(transformed.canUndoPaint() && transformed.captureUndoPaintSource()->buffer.width==13,"same-size image history unavailable");
    ImageDocument opaque=ImageDocument::create(13,11,depth,false);
    auto transparent=std::make_shared<const UndoPaintSource>(UndoPaintSource{{0,0,13,11},ImageBuffer(13,11,depth),true});
    PaintStroke erase(13,11,RgbColor{},{1,100,false},{},1000,transparent); erase.segment({5,5},{5,5});
    demand(opaque.paint(erase) && opaque.image().hasAlpha && sample(opaque.image(),5,5,3)==0,"restore did not promote alpha");
    demand(opaque.undo() && !opaque.image().hasAlpha && opaque.redo() && opaque.image().hasAlpha,"restored alpha metadata history");
    WicImageIO io; ComPtr<IStream> stream; check(CreateStreamOnHGlobal(nullptr,TRUE,&stream),"PNG stream");
    io.encodePng(stream.Get(),sprayDoc.image()); check(stream->Seek({},STREAM_SEEK_SET,nullptr),"PNG rewind");
    demand(io.decode(stream.Get()).buffer.pixels==sprayDoc.image().buffer.pixels,"spray PNG roundtrip");
    auto tiled=ImageDocument::create(140,140,depth,false);
    PaintStroke crossing(140,140,color,{7,25,false,true,20}); crossing.segment({62,62},{66,66}); crossing.spray({127,127});
    auto full=tiled.image(); crossing.apply(full.buffer,0,0,false);
    ImageBuffer part(15,15,depth); std::fill(part.pixels.begin(),part.pixels.end(),std::uint8_t{255});
    crossing.apply(part,60,60,false);
    for(int y=0;y<15;++y) demand(std::memcmp(part.row(y),full.buffer.row(y+60)+size_t(60)*part.pixelBytes(),part.stride())==0,"weighted preview tile offsets");
    demand(tiled.paint(crossing) && tiled.image().buffer.pixels==full.buffer.pixels,"multi-tile commit differs from preview");
    auto tileSource=tiled.captureUndoPaintSource();
    PaintStroke restoreTiles(140,140,RgbColor{},{140,100,true},{},20000,tileSource); restoreTiles.segment({70,70},{70,70});
    demand(tiled.paint(restoreTiles),"multi-tile restoration no-op");
    for(auto value:tiled.image().buffer.pixels) demand(value==255,"multi-tile restoration offsets");
    ImageBuffer wrongDepth(1,1,depth==8?16:8); const auto wrongPixels=wrongDepth.pixels;
    try { restoreTiles.apply(wrongDepth,65,65,false); demand(false,"restore accepted different depth"); } catch(const std::invalid_argument&) {}
    demand(wrongDepth.pixels==wrongPixels,"failed restoration changed patch");
    BrushSettings zero=brush; zero.opacity=0; PaintStroke noOp(13,11,color,zero); noOp.spray({1,1}); demand(noOp.empty(),"zero opacity spray changed coverage");
}
}
int main() {
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) return 2;
    int result{};
    try {
        for(int depth:{8,16}) for(bool alpha:{false,true}) exercise(depth,alpha);
        std::puts("advanced painting: buildup, spray, frozen restoration, alpha, preview, history and PNG passed");
    } catch(const std::exception& error) { std::fprintf(stderr,"%s\n",error.what()); result=1; }
    CoUninitialize(); return result;
}

#include "core/PixelAnalysis.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstring>
#include <iostream>

using namespace aldibas;
namespace {
void require(bool v,const char* what) {if(!v) throw std::runtime_error(what);}
void requireNear(double a,double b) {require(std::abs(a-b)<1e-12,"component reference mismatch");}
void set(PngImage& im,int x,int y,int c,unsigned v) {std::memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,&v,im.buffer.depth/8);}
unsigned get(const PngImage& im,int x,int y,int c) {unsigned v{}; std::memcpy(&v,im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,im.buffer.depth/8); return v;}
PngImage fixture(int depth,bool alpha,int width=11,int height=7) {
    PngImage im{ImageBuffer(width,height,depth),alpha,{1,2,3,4}}; const unsigned max=depth==16?65535:255;
    for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        for(int c=0;c<4;++c) set(im,x,y,c,c==3?(!alpha?max:unsigned((x+y)%3)*max/2):unsigned(x*997+y*1297+c*7919+123)%(max+1));
        const auto numerator=299*get(im,x,y,2)+587*get(im,x,y,1)+114*get(im,x,y,0);
        if(numerator%1000==500) {const auto b=get(im,x,y,0); set(im,x,y,0,b==max?b-1:b+1);}
    }
    return im;
}
void primaries(int depth) {
    const unsigned max=depth==16?65535:255;
    PngImage im{ImageBuffer(1,1,depth),true,{}};
    const unsigned colors[8][3]{{max,0,0},{max,max,0},{0,max,0},{0,max,max},{0,0,max},{max,0,max},{max,max,max},{0,0,0}};
    for(int i=0;i<8;++i) {
        for(int c=0;c<3;++c) set(im,0,0,2-c,colors[i][c]); set(im,0,0,3,0);
        const auto p=inspectPixel(im,0,0);
        requireNear(p.components[3],i<6?i/6.0:0); requireNear(p.components[4],i<6?.5:i==6?1:0); requireNear(p.components[5],i<6?1:0);
        for(int c=0;c<3;++c) require(p.rgba[c]==colors[i][c],"hidden RGB inspection");
        require(p.rgba[3]==0,"alpha inspection");
    }
    set(im,0,0,2,max); set(im,0,0,1,0); set(im,0,0,0,0);
    auto red=inspectPixel(im,0,0); requireNear(red.components[6],.299); requireNear(red.components[7],.33126410835214446); requireNear(red.components[8],1);
    im.hasAlpha=false; require(inspectPixel(im,0,0).rgba[3]==max,"RGB image alpha must be opaque");
    if(depth==16) {
        set(im,0,0,2,12000); set(im,0,0,1,30000); set(im,0,0,0,50000);
        auto p=inspectPixel(im,0,0); requireNear(p.components[3],211.57894736842105/360); requireNear(p.components[4],31000./65535); requireNear(p.components[5],38000./62000);
    }
}
void matrix(int depth,bool alpha) {
    const auto im=fixture(depth,alpha); const auto original=im.buffer.pixels;
    const unsigned max=depth==16?65535:255;
    ImageHistogram histogram(im.buffer),chunked(im.buffer);
    histogram.advance(im.buffer,1000000); require(histogram.complete(),"full histogram incomplete");
    chunked.advance(im.buffer,0); require(chunked.processed==0,"zero budget");
    while(!chunked.complete()) chunked.advance(im.buffer,3);
    require(histogram.counts==chunked.counts,"partitioned histogram differs");
    std::array<Counts,4> expected; for(auto& bins:expected) bins.resize(max+1);
    for(int y=0;y<7;++y) for(int x=0;x<11;++x) {
        const auto r=get(im,x,y,2),g=get(im,x,y,1),b=get(im,x,y,0);
        ++expected[0][r]; ++expected[1][g]; ++expected[2][b]; ++expected[3][(299*r+587*g+114*b+500)/1000];
    }
    require(expected==histogram.counts,"independent native-depth histogram mismatch");
    require(statistics(histogram.channel(0)).total==231 && statistics(histogram.channel(4)).total==77,"RGB/Y histogram sample counts include transparent pixels");
    for(int channel=0;channel<10;++channel) {
        auto image=channelTile(im,DisplayChannel(channel),{0,0,11,7});
        require(image.hasAlpha==alpha && image.buffer.depth==depth,"channel metadata");
        require(channel==0?image.icc==im.icc:image.icc.empty(),"component grayscale ICC");
        for(int y=0;y<7;++y) for(int x=0;x<11;++x) {
            const auto p=inspectPixel(im,x,y);
            require(get(image,x,y,3)==get(im,x,y,3),"channel preview alpha");
            if(channel==0) {for(int c=0;c<3;++c) require(get(image,x,y,c)==get(im,x,y,c),"normal preview changes source");}
            else for(int c=0;c<3;++c) require(get(image,x,y,c)==quantizeComponent(p.components[channel-1],depth),"F2/channel preview mismatch before display quantization");
        }
        for(int y=0;y<7;y+=2) for(int x=0;x<11;x+=3) {
            auto tile=channelTile(im,DisplayChannel(channel),{x,y,std::min(x+3,11),std::min(y+2,7)});
            for(int row=0;row<tile.buffer.height;++row) require(std::memcmp(tile.buffer.row(row),image.buffer.row(y+row)+size_t(x)*im.buffer.pixelBytes(),tile.buffer.stride())==0,"channel tile offset");
        }
    }
    require(im.buffer.pixels==original,"analysis modifies source");
    bool rejected=false; try {inspectPixel(im,11,0);} catch(const std::out_of_range&) {rejected=true;} require(rejected,"out-of-bounds inspection");
    auto different=fixture(depth,alpha,3,3); rejected=false; try {chunked.advance(different.buffer,1);} catch(const std::invalid_argument&) {rejected=true;} require(rejected,"histogram accepts changed dimensions");
    WicImageIO io; auto gray=channelTile(im,DisplayChannel::H,{0,0,11,7}); auto display=io.exportTileSrgb(gray,{0,0,11,7},false);
    std::vector<BYTE> pixels(11*7*4); check(display->CopyPixels(nullptr,44,UINT(pixels.size()),pixels.data()),"channel display");
    for(size_t i=0;i<pixels.size();i+=4) require(pixels[i]==pixels[i+1] && pixels[i+1]==pixels[i+2],"component display is not neutral gray");
}
void stats() {
    Counts counts(65536); counts[0]=1; counts[10]=3; auto s=statistics(counts);
    require(s.total==4 && s.median==10 && s.mode==10,"known histogram statistics"); requireNear(s.mean,7.5); requireNear(s.deviation,std::sqrt(18.75));
    counts.assign(65536,0); counts[12345]=2; counts[54321]=2; s=statistics(counts);
    require(s.median==12345 && s.mode==12345,"median and mode tie policy"); requireNear(s.mean,33333);
    counts.clear(); s=statistics(counts); require(s.total==0 && s.mean==0 && s.deviation==0,"empty statistics");
    counts.assign(65536,0); counts[65535]=6000000; s=statistics(counts); require(s.mean==65535 && s.deviation==0,"large constant statistics");
    counts[65535]=1; counts[65534]=99999999; s=statistics(counts); require(std::abs(s.deviation-std::sqrt(.00000001*.99999999))<1e-10,"near-constant variance cancellation");
    for(unsigned value=0;value<256;++value) require(quantizeComponent(value/255.,16)==value*257,"8 to 16 inspector scaling");
    for(unsigned value=0;value<65536;++value) require(quantizeComponent(value/65535.,8)==(value+128)/257,"16 to 8 inspector scaling");
    auto wide=fixture(16,true,2051,3); auto full=channelTile(wide,DisplayChannel::Cr,{0,0,2051,3}); auto right=channelTile(wide,DisplayChannel::Cr,{1024,0,2051,3});
    for(int y=0;y<3;++y) require(std::memcmp(full.buffer.row(y)+1024*8,right.buffer.row(y),right.buffer.stride())==0,"1024-pixel channel boundary");
}
}
int wmain() {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    try {for(int depth:{8,16}) {primaries(depth); for(bool alpha:{false,true}) matrix(depth,alpha);} stats(); std::cout<<"pixel analysis: HLS/YCbCr, native values, channel tiles, histograms and statistics passed\n";}
    catch(const std::exception& error) {std::cerr<<error.what()<<'\n'; return 1;}
    CoUninitialize(); return 0;
}

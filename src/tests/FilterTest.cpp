#include "core/Filter.h"
#include "io/WicImageIO.h"
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>

using namespace aldibas;
namespace {
void require(bool v,const char* what) {if(!v) throw std::runtime_error(what);}
unsigned get(const PngImage& im,int x,int y,int c) {
    x=std::clamp(x,0,im.buffer.width-1); y=std::clamp(y,0,im.buffer.height-1); unsigned v{};
    std::memcpy(&v,im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,im.buffer.depth/8); return v;
}
void set(PngImage& im,int x,int y,int c,unsigned v) {std::memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,&v,im.buffer.depth/8);}
PngImage fixture(int depth,bool alpha) {
    PngImage im{ImageBuffer(11,9,depth),alpha,{1,3,5,7}}; const unsigned max=depth==16?65535:255;
    for(int y=0;y<9;++y) for(int x=0;x<11;++x) for(int c=0;c<4;++c)
        set(im,x,y,c,c==3?(!alpha?max:unsigned((x+y)%3)*max/2):unsigned(x*7919+y*1601+c*4297+123)%(max+1));
    return im;
}
unsigned reference(const PngImage& im,const FilterOptions& o,int x,int y,int c) {
    const long double max=im.buffer.depth==16?65535:255,original=get(im,x,y,c);
    auto a=[&](int px,int py)->long double{return im.hasAlpha?get(im,px,py,3)/max:1;};
    if(c==3 || !o.channels[2-c] || !o.mask.contains(x,y) || a(x,y)==0 || !o.amount) return unsigned(original);
    long double value=original;
    if(o.kind==FilterKind::Invert) value=max-original;
    else if(o.kind==FilterKind::Median) {
        std::vector<unsigned> v;
        for(int yy=y-o.size/2;yy<=y+o.size/2;++yy) for(int xx=x-o.size/2;xx<=x+o.size/2;++xx) if(a(xx,yy)>0) v.push_back(get(im,xx,yy,c));
        std::sort(v.begin(),v.end()); value=v.empty()?original:v[v.size()/2];
    } else if(o.kind==FilterKind::Mosaic) {
        long double total=0,weights=0;
        for(int yy=y/o.parameter*o.parameter;yy<std::min((y/o.parameter+1)*o.parameter,im.buffer.height);++yy)
            for(int xx=x/o.parameter*o.parameter;xx<std::min((x/o.parameter+1)*o.parameter,im.buffer.width);++xx) {total+=get(im,xx,yy,c)*a(xx,yy); weights+=a(xx,yy);}
        if(weights) value=total/weights;
    } else if(o.kind==FilterKind::Sobel) {
        auto color=[&](int xx,int yy){return original+(get(im,xx,yy,c)-original)*a(xx,yy);};
        long double horizontal=0,vertical=0;
        for(int i=-1;i<=1;++i) {horizontal+=(color(x+1,y+i)-color(x-1,y+i))*(i==0?2:1); vertical+=(color(x+i,y+1)-color(x+i,y-1))*(i==0?2:1);}
        value=std::sqrt(horizontal*horizontal+vertical*vertical);
    } else {
        const int size=o.kind==FilterKind::Sharpen?3:o.size;
        std::vector<long double> weights(size*size,1),line(size,1);
        long double divide=1,bias=0;
        if(o.kind==FilterKind::Gaussian) {
            std::vector<long double> coefficients{1};
            for(int pass=0;pass<size-1;++pass) {std::vector<long double> next(coefficients.size()+1); for(size_t i=0;i<coefficients.size();++i) {next[i]+=coefficients[i]; next[i+1]+=coefficients[i];} coefficients=next;}
            line=coefficients;
        }
        if(o.kind==FilterKind::Blur) for(int i=0;i<size;++i) line[i]=std::min(i+1,size-i);
        for(int ky=0;ky<size;++ky) for(int kx=0;kx<size;++kx) {
            auto& w=weights[ky*size+kx];
            if(o.kind==FilterKind::Gaussian || o.kind==FilterKind::Blur) w=line[ky]*line[kx];
            if(o.kind==FilterKind::Custom) w=o.coefficients[ky*7+kx];
            if(o.kind==FilterKind::Sharpen) w=kx==1 && ky==1?5:((kx==1 || ky==1)?-1:0);
            if(o.kind==FilterKind::Motion) w=o.angle==0?ky==size/2:o.angle==1?kx==ky:o.angle==2?kx==size/2:kx+ky==size-1;
        }
        long double sum=0; bool negative=false;
        for(auto w:weights) {sum+=w; negative|=w<0;}
        divide=o.kind==FilterKind::Custom?o.divisor:o.kind==FilterKind::Sharpen?1:sum;
        if(o.kind==FilterKind::Custom) bias=o.bias*max/255;
        long double total=0,coverage=0;
        for(int ky=0;ky<size;++ky) for(int kx=0;kx<size;++kx) {
            const int xx=x+kx-size/2,yy=y+ky-size/2; const auto w=weights[ky*size+kx];
            if(negative) total+=w*(a(xx,yy)*get(im,xx,yy,c)+(1-a(xx,yy))*original);
            else {total+=w*a(xx,yy)*get(im,xx,yy,c); coverage+=w*a(xx,yy);}
        }
        value=(negative?total/divide:coverage?total/coverage*sum/divide:original*sum/divide)+bias;
    }
    return unsigned(std::clamp(std::round(original+(value-original)*o.amount/100),0.L,max));
}
void matrix(int depth,bool alpha) {
    const auto im=fixture(depth,alpha); const auto original=im.buffer.pixels;
    for(int kind=0;kind<=10;++kind) for(int size:{3,5,7}) for(int amount:{0,37,100}) {
        FilterOptions o; o.kind=FilterKind(kind); o.size=size; o.amount=amount; o.parameter=4; o.angle=(size-3)/2; resetFilterKernel(o);
        if(amount==37) {o.channels={true,false,true}; o.mask={{1,1,10,8},true};}
        if(o.kind==FilterKind::Custom) {
            for(int y=0;y<size;++y) for(int x=0;x<size;++x) o.coefficients[y*7+x]=((x+y)%3-1)*.25;
            o.divisor=-2.5; o.bias=13.25;
        }
        auto preview=filterTile(im,o,{0,0,11,9});
        for(int y=0;y<9;++y) for(int x=0;x<11;++x) for(int c=0;c<4;++c) {
            if(o.kind!=FilterKind::Noise) require(std::abs(long(get(preview,x,y,c))-long(reference(im,o,x,y,c)))<=1,"independent filter reference mismatch");
            else if(c==3 || !o.channels[2-c] || !o.mask.contains(x,y) || (im.hasAlpha && get(im,x,y,3)==0)) require(get(preview,x,y,c)==get(im,x,y,c),"noise modifies protected channel/pixel");
        }
        ImageDocument doc(im,{}); const bool changed=doc.filter(o);
        require(doc.image().buffer.pixels==preview.buffer.pixels,"preview/commit mismatch");
        require(changed==(original!=preview.buffer.pixels),"no-op history");
        if(changed) {
            require(doc.image().icc==im.icc && doc.image().hasAlpha==alpha,"metadata changed");
            require(doc.undo() && !doc.canUndo() && doc.image().buffer.pixels==original && !doc.dirty(),"undo/revision");
            require(doc.redo() && !doc.canRedo() && doc.image().buffer.pixels==preview.buffer.pixels,"redo");
        }
        for(int y=0;y<9;y+=2) for(int x=0;x<11;x+=3) {
            auto tile=filterTile(im,o,{x,y,std::min(x+3,11),std::min(y+2,9)});
            for(int row=0;row<tile.buffer.height;++row) require(std::memcmp(tile.buffer.row(row),preview.buffer.row(y+row)+size_t(x)*im.buffer.pixelBytes(),tile.buffer.stride())==0,"tile boundary/neighbor halo/noise/mosaic anchoring");
        }
    }
    require(im.buffer.pixels==original,"source changed");
}
void safety() {
    auto im=fixture(16,true);
    FilterOptions o; o.kind=FilterKind::Invert; o.mask={{1,1,2,2}};
    ImageDocument doc(im,{},8); require(doc.filter(o) && doc.undo(),"small patch setup");
    o.mask={}; bool rejected=false; try {doc.filter(o);} catch(const std::length_error&) {rejected=true;}
    require(rejected && doc.canRedo() && !doc.canUndo() && doc.image().buffer.pixels==im.buffer.pixels && !doc.dirty(),"budget failure loses original/Redo");
    o.amount=0; require(!doc.filter(o) && doc.canRedo(),"zero amount changes history");
    o.amount=100; o.channels={false,false,false}; require(!doc.filter(o) && doc.canRedo(),"no channels changes history");
    o.channels={true,true,true}; o.kind=FilterKind::Custom;
    for(double invalid:{0.,1e-9,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}) {
        o.divisor=invalid; rejected=false; try {doc.filter(o);} catch(const std::invalid_argument&) {rejected=true;}
        require(rejected && doc.canRedo() && doc.image().buffer.pixels==im.buffer.pixels,"invalid configuration modifies document");
    }
    o.divisor=1; resetFilterKernel(o); ImageDocument identity(im,{}); require(!identity.filter(o) && !identity.dirty(),"identity creates history");
    o.coefficients[48]=500; require(!identity.filter(o),"inactive kernel storage affects a 3x3 filter"); o.coefficients[48]=0;
    o.size=4; rejected=false; try {resetFilterKernel(o);} catch(const std::invalid_argument&) {rejected=true;}
    require(rejected,"invalid kernel reset size"); o.size=3;
    o.mask.raster=std::make_shared<RasterSelection>(); require(!identity.filter(o),"explicit empty raster selection");
    o.mask={}; o.kind=FilterKind::Noise; o.parameter=25;
    auto first=filterTile(im,o,{0,0,11,9}),repeat=filterTile(im,o,{0,0,11,9});
    ++o.seed; auto different=filterTile(im,o,{0,0,11,9});
    require(first.buffer.pixels==repeat.buffer.pixels && first.buffer.pixels!=different.buffer.pixels,"noise seed reproducibility");
    for(int y=0;y<9;++y) for(int x=0;x<11;++x) for(int c=0;c<3;++c)
        require(std::abs(long(get(first,x,y,c))-long(get(im,x,y,c)))<=16384,"noise amplitude");
    o.parameter=0; require(!identity.filter(o),"zero noise creates history");
    o.kind=FilterKind::Mosaic; o.parameter=1; require(!identity.filter(o),"1px mosaic creates history");
    o.kind=FilterKind::Motion; o.size=7;
    for(int angle=0;angle<4;++angle) {
        o.angle=angle; auto motion=filterTile(im,o,{0,0,11,9});
        for(int y=0;y<9;++y) for(int x=0;x<11;++x) for(int c=0;c<4;++c)
            require(std::abs(long(get(motion,x,y,c))-long(reference(im,o,x,y,c)))<=1,"motion direction reference");
    }
    auto raster=std::make_shared<RasterSelection>(); raster->width=11; raster->height=9; raster->bits.resize(2); raster->bounds={2,2,9,7};
    for(auto point:{SelectionPoint{2,2},SelectionPoint{8,6}}) {const auto bit=size_t(point.y)*11+point.x; raster->bits[bit/64]|=uint64_t{1}<<(bit%64);}
    o={}; o.kind=FilterKind::Invert; o.mask.raster=raster; ImageDocument masked(im,{}); require(masked.filter(o),"raster filter no effect");
    for(int y=0;y<9;++y) for(int x=0;x<11;++x) for(int c=0;c<4;++c) {
        const unsigned expected=c<3 && raster->contains(x,y)?65535-get(im,x,y,c):get(im,x,y,c);
        require(get(masked.image(),x,y,c)==expected,"raster filter outside/alpha");
    }
    // Transparent red neighbors must not tint a constant visible blue object.
    PngImage edge{ImageBuffer(3,3,16),true,{}};
    for(int y=0;y<3;++y) for(int x=0;x<3;++x) {set(edge,x,y,0,x==1?23456:0); set(edge,x,y,2,x==1?0:65535); set(edge,x,y,3,x==1?65535:0);}
    o={}; o.kind=FilterKind::Gaussian; o.size=7;
    auto blur=filterTile(edge,o,{0,0,3,3});
    require(get(blur,1,1,0)==23456 && get(blur,1,1,2)==0 && get(blur,1,1,3)==65535 && get(blur,0,1,2)==65535,"transparent edge/hidden RGB");
    // Positive custom weights honor explicit divisor and depth-scaled bias.
    o.kind=FilterKind::Custom; o.size=3; o.coefficients.fill(0); o.coefficients[8]=2; o.divisor=4; o.bias=10;
    auto custom=filterTile(edge,o,{0,0,3,3}); require(get(custom,1,1,0)==14298,"custom divisor/bias precision");
}
}
int wmain() {
    CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    try {for(int depth:{8,16}) for(bool alpha:{false,true}) matrix(depth,alpha); safety(); std::cout<<"filters: precision, alpha, kernels, tile halos, history and safety passed\n";}
    catch(const std::exception& ex) {std::cerr<<ex.what()<<'\n'; return 1;}
    CoUninitialize(); return 0;
}

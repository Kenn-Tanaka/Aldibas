#include "core/Filter.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <limits>

using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
unsigned get(const PngImage& im,int x,int y,int c){x=std::clamp(x,0,im.buffer.width-1);y=std::clamp(y,0,im.buffer.height-1);unsigned v{};std::memcpy(&v,im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,im.buffer.depth/8);return v;}
void put(PngImage& im,int x,int y,int c,unsigned v){std::memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,&v,im.buffer.depth/8);}
long double reference(const PngImage& image,const FilterOptions& o,int x,int y,int c){
    const long double maximum=image.buffer.depth==8?255:65535,original=get(image,x,y,c);
    if(c==3 || !o.channels[2-c] || !o.mask.contains(x,y) || (image.hasAlpha && !get(image,x,y,3)))return original;
    auto correlate=[&](int dx,int dy){const auto weights=sgKernel(o.sgDegree,dx,dy,o.sgHx,o.sgHy);long double total=0;
        for(int yy=-3;yy<=3;++yy)for(int xx=-3;xx<=3;++xx){const auto a=image.hasAlpha?get(image,x+xx,y+yy,3)/maximum:1.L;total+=static_cast<long double>(weights[(yy+3)*7+xx+3])*a*(static_cast<long double>(get(image,x+xx,y+yy,c))-original);}return total;};
    long double value=0;
    switch(o.sgOperation){
    case SgOperation::X:value=correlate(1,0);break;case SgOperation::Y:value=correlate(0,1);break;
    case SgOperation::XX:value=correlate(2,0);break;case SgOperation::YY:value=correlate(0,2);break;case SgOperation::XY:value=correlate(1,1);break;
    case SgOperation::Gradient:value=std::hypot(correlate(1,0),correlate(0,1));break;
    case SgOperation::Laplacian:value=correlate(2,0)+correlate(0,2);break;
    case SgOperation::Sharpen:value=original-o.sgStrength*(correlate(2,0)+correlate(0,2));break;
    }
    if(o.sgOperation!=SgOperation::Sharpen)value=o.sgGain*value+(o.sgOperation==SgOperation::Gradient?0:maximum/2);
    return std::clamp(std::round(original+(value-original)*o.amount/100),0.L,maximum);
}
void mathematics(){
    for(auto degree:{SgDegree::Quadratic,SgDegree::Quartic}){
        // Known derivatives at (0,0) of a translated total-degree polynomial.
        const double hx=.5,hy=2;
        std::array<double,49> deltas{};
        for(int y=-3;y<=3;++y)for(int x=-3;x<=3;++x){const double u=x*hx,v=y*hy;deltas[(y+3)*7+x+3]=-3*u-4*v+2*u*u-1.5*v*v+5*u*v+(degree==SgDegree::Quartic?.1*u*u*u*u-.2*u*v*v*v:0);}
        const double expected[]{-3,-4,4,-3,5,5,1,99.5};
        for(int mode=0;mode<8;++mode){const auto op=sgOperator(degree,SgOperation(mode),hx,hy);const auto signedValues=op.response(deltas);const auto raw=op.combine(signedValues,100);require(std::abs(raw-expected[mode])<1e-10,"SG signed polynomial/gradient/laplacian/sharpen");
            if(mode==5)require(signedValues[0]<0&&signedValues[1]<0,"negative gradient lost before hypot");
            const auto amplified=sgOperator(degree,SgOperation(mode),hx,hy,1000,2);require(op.response(deltas)==amplified.response(deltas),"display gain/strength leaked into derivatives");
        }
        // Verify the one-pass combined Laplacian and original - lambda*L
        // against two independent signed derivative correlations, including alpha.
        const auto xx=sgKernel(degree,2,0),yy=sgKernel(degree,0,2);
        for(size_t i=0;i<49;++i)deltas[i]=(double(i)-21.3)*(i%3)/2.;
        double separate=0;for(size_t i=0;i<49;++i)separate+=xx[i]*deltas[i]+yy[i]*deltas[i];
        auto lap=sgOperator(degree,SgOperation::Laplacian);require(std::abs(lap.combine(lap.response(deltas),77)-separate)<1e-12,"combined Laplacian equivalence");
        auto sharp=sgOperator(degree,SgOperation::Sharpen,1,1,1,1.25);require(std::abs(sharp.combine(sharp.response(deltas),77)-(77-1.25*separate))<1e-12,"single-pass sharpen equivalence");
        for(int mode=0;mode<8;++mode){auto op=sgOperator(degree,SgOperation(mode));deltas.fill(0);const auto raw=op.combine(op.response(deltas),100);require(raw==(mode==7?100:0),"constant signed response");}
        for(int mode=0;mode<8;++mode)for(size_t i=0;i<49;++i){
            const auto op=sgOperator(degree,SgOperation(mode));deltas.fill(0);deltas[i]=1;
            const double impulseExpected=mode==5?std::hypot(op.first[i],op.second[i]):mode==7?100-.5*op.first[i]:op.first[i];
            require(std::abs(op.combine(op.response(deltas),100)-impulseExpected)<1e-14,"signed impulse response");
        }
    }
}
void images(){
    for(int depth:{8,16})for(bool alpha:{false,true})for(auto degree:{SgDegree::Quadratic,SgDegree::Quartic})for(int mode=0;mode<8;++mode){
        const unsigned maximum=depth==8?255:65535;PngImage image{ImageBuffer(11,9,depth),alpha,{1,3,5}};image.resolution=ImageResolution{300,150};
        for(int y=0;y<9;++y)for(int x=0;x<11;++x)for(int c=0;c<4;++c)put(image,x,y,c,c==3?(!alpha?maximum:unsigned((x+y)%3)*maximum/2):unsigned(x*7919+y*1601+c*4297+123)%(maximum+1));
        FilterOptions o;setSgDetail(o,SgOperation(mode),degree);o.sgHx=.5;o.sgHy=2;o.sgGain=3.25;o.sgStrength=1.25;o.amount=37;o.channels={true,false,true};o.mask={{1,1,10,8},true};
        auto result=filterTile(image,o,{0,0,11,9});
        for(int y=0;y<9;++y)for(int x=0;x<11;++x)for(int c=0;c<4;++c)require(std::abs(double(get(result,x,y,c))-double(reference(image,o,x,y,c)))<=1,"SG detail independent long-double reference");
        for(int y=0;y<9;y+=2)for(int x=0;x<11;x+=3){const auto tile=filterTile(image,o,{x,y,std::min(x+3,11),std::min(y+2,9)});for(int row=0;row<tile.buffer.height;++row)require(!std::memcmp(tile.buffer.row(row),result.buffer.row(y+row)+size_t(x)*image.buffer.pixelBytes(),tile.buffer.stride()),"SG detail tile continuity");}
        auto actual=filterTile(image,o,filterRegion(image,o));ImageDocument doc(image,{});require(doc.filter(o)&&doc.image().resolution==image.resolution&&doc.image().icc==image.icc,"SG detail commit/metadata");
        require(doc.undo()&&!doc.canUndo()&&doc.canRedo()&&doc.image().buffer.pixels==image.buffer.pixels,"SG detail one Undo");
        auto noop=o;noop.amount=0;require(!doc.filter(noop)&&doc.canRedo(),"SG zero amount loses Redo");require(doc.redo(),"SG detail Redo");
        const auto r=filterRegion(image,o);for(int y=r.top;y<r.bottom;++y)require(!std::memcmp(actual.buffer.row(y-r.top),doc.image().buffer.row(y)+size_t(r.left)*image.buffer.pixelBytes(),actual.buffer.stride()),"SG preview differs from commit");
        std::stop_source stop;stop.request_stop();bool cancelled=false;try{filterTile(image,o,{0,0,11,9},stop.get_token());}catch(const OperationCancelled&){cancelled=true;}require(cancelled,"SG detail cancellation");
    }
    for(int depth:{8,16})for(int side:{1,2,5})for(int mode=0;mode<8;++mode){
        PngImage constant{ImageBuffer(side,side,depth),false,{}};const unsigned maximum=depth==8?255:65535;
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)for(int c=0;c<4;++c)put(constant,x,y,c,c==3?maximum:100);
        FilterOptions o;setSgDetail(o,SgOperation(mode));auto result=filterTile(constant,o,{0,0,side,side});require(get(result,0,0,0)==(mode==7?100:mode==5?0:(maximum+1)/2),"constant/small image display baseline");
    }
}
void safety(){
    PngImage image{ImageBuffer(9,9,16),true,{}};for(size_t i=0;i<image.buffer.pixels.size();++i)image.buffer.pixels[i]=uint8_t(i*37+11);
    FilterOptions good;setSgDetail(good,SgOperation::Sharpen);ImageDocument document(image,{});document.transform(Transform::FlipH);document.undo();
    good.sgStrength=0;require(!document.filter(good)&&document.canRedo(),"zero sharpen changes history");
    for(int field=0;field<5;++field)for(double value:{0.,-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        auto bad=good;if(field==0)bad.sgHx=value;else if(field==1)bad.sgHy=value;else if(field==2)bad.sgGain=value;else if(field==3)bad.sgStrength=value;else bad.sgOperation=SgOperation(-1);
        if(field==3&&value==0)continue;bool rejected=false;try{document.filter(bad);}catch(const std::invalid_argument&){rejected=true;}require(rejected&&document.canRedo()&&document.image().buffer.pixels==image.buffer.pixels,"SG invalid input loses original/Redo");
    }
    ImageDocument limited(image,{},8);good.sgStrength=.5;bool rejected=false;try{limited.filter(good);}catch(const std::length_error&){rejected=true;}require(rejected&&!limited.dirty()&&!limited.canUndo(),"SG detail budget protection");
    auto raster=std::make_shared<RasterSelection>();raster->width=raster->height=9;raster->bits.resize(2);raster->bounds={0,0,9,9};raster->bits[0]=1ull<<10;good.mask.raster=raster;
    auto result=filterTile(image,good,{0,0,9,9});for(int y=0;y<9;++y)for(int x=0;x<9;++x)if(x!=1||y!=1)require(!std::memcmp(result.buffer.row(y)+x*8,image.buffer.row(y)+x*8,8),"SG raster outside mask");
}
void files(const char* input,const char* directory){
    std::ifstream stream(input,std::ios::binary);int32_t header[3]{};stream.read(reinterpret_cast<char*>(header),sizeof(header));require(header[0]==96&&header[1]==96&&(header[2]==8||header[2]==16),"quality header");PngImage image{ImageBuffer(96,96,header[2]),false,{}};stream.read(reinterpret_cast<char*>(image.buffer.pixels.data()),image.buffer.pixels.size());require(bool(stream),"quality input");
    for(int degree:{2,4})for(int mode=0;mode<8;++mode){FilterOptions o;setSgDetail(o,SgOperation(mode),SgDegree(degree));const auto name="p"+std::to_string(degree)+"-m"+std::to_string(mode);auto result=filterTile(image,o,{0,0,96,96});std::ofstream target(std::filesystem::path(directory)/(name+".raw"),std::ios::binary);target.write(reinterpret_cast<const char*>(result.buffer.pixels.data()),result.buffer.pixels.size());require(bool(target),"quality output");
        const auto op=sgOperator(o.sgDegree,o.sgOperation);std::vector<double> values(96*96*3);const double maximum=header[2]==8?255:65535;
        for(int y=0;y<96;++y)for(int x=0;x<96;++x)for(int c=0;c<3;++c){const auto center=get(image,x,y,c);std::array<double,49> delta{};for(int yy=-3;yy<=3;++yy)for(int xx=-3;xx<=3;++xx)delta[(yy+3)*7+xx+3]=double(get(image,x+xx,y+yy,c))-center;values[(y*96+x)*3+c]=op.combine(op.response(delta),center)/maximum;}
        std::ofstream raw(std::filesystem::path(directory)/(name+".double"),std::ios::binary);raw.write(reinterpret_cast<const char*>(values.data()),values.size()*sizeof(double));require(bool(raw),"signed quality output");}
}
}
int main(int argc,char** argv){try{if(argc==4&&std::string_view(argv[1])=="--files"){files(argv[2],argv[3]);return 0;}mathematics();images();safety();puts("SG signed derivatives/composition/display/alpha/tiles/history/safety passed");}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}}

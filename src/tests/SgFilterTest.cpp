#include "core/Filter.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <limits>
#include <tuple>
#include <fstream>

using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
unsigned get(const PngImage& im,int x,int y,int c){unsigned v{};std::memcpy(&v,im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,im.buffer.depth/8);return v;}
void put(PngImage& im,int x,int y,int c,unsigned v){std::memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,&v,im.buffer.depth/8);}
void mathematics(){
    double worst=0;
    for(auto degree:{SgDegree::Quadratic,SgDegree::Quartic})for(auto [dx,dy]:{std::pair{0,0},{1,0},{0,1},{2,0},{0,2},{1,1}}){
        const auto kernel=sgKernel(degree,dx,dy);
        for(int a=0;a<=int(degree);++a)for(int b=0;b<=int(degree)-a;++b){
            double moment=0;
            for(int y=-3;y<=3;++y)for(int x=-3;x<=3;++x)moment+=kernel[(y+3)*7+x+3]*std::pow(x,a)*std::pow(y,b);
            const auto expected=a==dx&&b==dy?(dx==2||dy==2?2.:1.):0.;
            worst=std::max(worst,std::abs(moment-expected));require(std::abs(moment-expected)<1e-10,"SG polynomial moment");
        }
        const auto transposed=sgKernel(degree,dy,dx),scaled=sgKernel(degree,dx,dy,2,.5);
        for(auto [hx,hy]:{std::pair{.001,1000.},std::pair{1000.,.001}}){
            const auto extreme=sgKernel(degree,dx,dy,hx,hy);const auto factor=std::pow(hx,dx)*std::pow(hy,dy);
            for(size_t i=0;i<49;++i)require(std::isfinite(extreme[i])&&std::abs(extreme[i]*factor-kernel[i])<1e-15,"SG spacing extrema");
        }
        for(int y=-3;y<=3;++y)for(int x=-3;x<=3;++x){
            const auto weight=kernel[(y+3)*7+x+3];
            require(std::abs(kernel[(y+3)*7-x+3]-(dx%2?-weight:weight))<1e-15,"SG X parity");
            require(std::abs(kernel[(-y+3)*7+x+3]-(dy%2?-weight:weight))<1e-15,"SG Y parity");
            require(std::abs(transposed[(x+3)*7+y+3]-weight)<1e-15,"SG transpose");
            require(std::abs(scaled[(y+3)*7+x+3]-weight/std::pow(2.,dx)/std::pow(.5,dy))<1e-15,"SG spacing");
        }
        // An impulse at offset (-x,-y) yields w(-x,-y). Odd derivatives reverse
        // sign if a convolution engine is accidentally substituted for correlation.
        if(dx==1&&dy==0){double forward=0,flipped=0;for(int y=-3;y<=3;++y)for(int x=-3;x<=3;++x){forward+=kernel[(y+3)*7+x+3]*(37+x);flipped+=kernel[(-y+3)*7-x+3]*(37+x);}require(std::abs(forward-1)<1e-12&&std::abs(flipped+1)<1e-12,"SG correlation direction");}
    }
    for(auto spacing:{0.,.0001,1001.,std::numeric_limits<double>::quiet_NaN()}){bool rejected=false;try{sgKernel(SgDegree::Quadratic,1,0,spacing);}catch(const std::invalid_argument&){rejected=true;}require(rejected,"invalid SG spacing accepted");}
    for(auto [p,dx,dy]:{std::tuple{3,0,0},{2,3,0},{4,2,1},{4,-1,0}}){bool rejected=false;try{sgKernel(SgDegree(p),dx,dy);}catch(const std::invalid_argument&){rejected=true;}require(rejected,"invalid SG derivative accepted");}
    printf("SG maximum double moment error: %.17g\n",worst);
}
void images(){
    for(int depth:{8,16})for(bool alpha:{false,true})for(auto degree:{SgDegree::Quadratic,SgDegree::Quartic})for(int side:{1,2,5,13}){
        const unsigned maximum=depth==8?255:65535;
        PngImage im{ImageBuffer(side,side,depth),alpha,{1,3,5,7}};im.resolution=ImageResolution{300,150};
        for(int y=0;y<side;++y)for(int x=0;x<side;++x)for(int c=0;c<4;++c)put(im,x,y,c,c==3?(!alpha?maximum:unsigned((x+y)%3)*maximum/2):unsigned(x*7919+y*1601+c*4297+123)%(maximum+1));
        FilterOptions options;setSgSmoothing(options,degree);options.amount=37;options.channels={true,false,true};options.mask={{0,0,side,side},true};
        auto expectedOptions=options;expectedOptions.kind=FilterKind::Custom;
        const auto expected=filterTile(im,expectedOptions,{0,0,side,side});
        // Read-only preset is resolved from its identity, never display fields.
        options.coefficients.fill(0);options.divisor=3;options.bias=111;
        const auto actual=filterTile(im,options,{0,0,side,side});
        require(expected.buffer.pixels==actual.buffer.pixels,"SG vs unchanged Custom engine");
        require(actual.icc==im.icc&&actual.resolution==im.resolution&&actual.hasAlpha==alpha,"SG metadata");
        for(int y=0;y<side;++y)for(int x=0;x<side;++x){
            require(get(actual,x,y,3)==get(im,x,y,3)&&get(actual,x,y,1)==get(im,x,y,1),"SG protected alpha/channel");
            if(alpha&&get(im,x,y,3)==0)for(int c=0;c<4;++c)require(get(actual,x,y,c)==get(im,x,y,c),"SG hidden RGB");
            auto tile=filterTile(im,options,{x,y,x+1,y+1});require(std::memcmp(tile.buffer.row(0),actual.buffer.row(y)+size_t(x)*im.buffer.pixelBytes(),im.buffer.pixelBytes())==0,"SG tile halo");
        }
        ImageDocument document(im,{});const bool changed=document.filter(options);require(document.image().buffer.pixels==actual.buffer.pixels,"SG commit differs");
        if(changed){require(document.undo()&&!document.canUndo()&&document.canRedo()&&document.image().buffer.pixels==im.buffer.pixels,"SG single Undo");
            auto noop=options;noop.amount=0;require(!document.filter(noop)&&document.canRedo(),"SG no-op loses Redo");
            require(document.redo()&&document.image().buffer.pixels==actual.buffer.pixels,"SG Redo");}
        std::stop_source cancelled;cancelled.request_stop();bool stopped=false;try{filterTile(im,options,{0,0,side,side},cancelled.get_token());}catch(const OperationCancelled&){stopped=true;}require(stopped,"SG cancellation");
    }
    for(int depth:{8,16})for(auto degree:{SgDegree::Quadratic,SgDegree::Quartic}){
        PngImage polynomial{ImageBuffer(17,17,depth),false,{}};const unsigned base=depth==8?12:12345;
        // Sum of monomials remains in range; internal region has no clamping.
        for(int y=0;y<17;++y)for(int x=0;x<17;++x)for(int c=0;c<4;++c)put(polynomial,x,y,c,c==3?(depth==8?255:65535):base+unsigned((x-8)*(x-8)+(y-8)*(y-8)));
        FilterOptions options;setSgSmoothing(options,degree);auto output=filterTile(polynomial,options,{3,3,14,14});
        for(int y=3;y<14;++y)for(int x=3;x<14;++x)for(int c=0;c<3;++c)require(get(output,x-3,y-3,c)==get(polynomial,x,y,c),"SG quadratic reproduction");
        for(int y=0;y<17;++y)for(int x=0;x<17;++x)for(int c=0;c<3;++c)put(polynomial,x,y,c,base);
        ImageDocument constant(polynomial,{});require(!constant.filter(options)&&!constant.canUndo(),"SG constant creates history");
        ImageDocument budget(polynomial,{},4);bool rejected=false;try{budget.filter(options);}catch(const std::length_error&){rejected=true;}require(rejected&&!budget.dirty()&&!budget.canUndo(),"SG budget protection");
        PngImage fourth{ImageBuffer(7,7,depth),false,{}};
        for(int y=-3;y<=3;++y)for(int x=-3;x<=3;++x)for(int c=0;c<4;++c)put(fourth,x+3,y+3,c,c==3?(depth==8?255:65535):20+unsigned(x*x*x*x+y*y*y*y));
        if(degree==SgDegree::Quartic){auto output4=filterTile(fourth,options,{3,3,4,4});require(get(output4,0,0,0)==20,"SG fourth-degree reproduction");}
        for(int y=0;y<17;++y)for(int x=0;x<17;++x)for(int c=0;c<3;++c)put(polynomial,x,y,c,100);
        for(int c=0;c<3;++c)put(polynomial,8,8,c,140);
        const auto impulse=filterTile(polynomial,options,{0,0,17,17});const auto kernel=sgKernel(degree);
        for(int y=-3;y<=3;++y)for(int x=-3;x<=3;++x)require(get(impulse,8+x,8+y,0)==unsigned(std::round(100+40*kernel[(-y+3)*7-x+3])),"SG impulse response");
    }
}
void files(const char* input,const char* output){
    std::ifstream stream(input,std::ios::binary);int32_t header[3]{};stream.read(reinterpret_cast<char*>(header),sizeof(header));
    require(header[0]==96&&header[1]==96&&(header[2]==8||header[2]==16),"quality input header");
    PngImage image{ImageBuffer(header[0],header[1],header[2]),false,{}};stream.read(reinterpret_cast<char*>(image.buffer.pixels.data()),image.buffer.pixels.size());require(bool(stream),"quality input bytes");
    for(int p:{2,4,0}){FilterOptions options;if(p)setSgSmoothing(options,SgDegree(p));else{options.kind=FilterKind::Gaussian;options.size=7;}
        const auto result=filterTile(image,options,{0,0,96,96});std::ofstream target(std::filesystem::path(output)/("p"+std::to_string(p)+".raw"),std::ios::binary);target.write(reinterpret_cast<const char*>(result.buffer.pixels.data()),result.buffer.pixels.size());require(bool(target),"quality output");}
}
}
int main(int argc,char** argv){try{if(argc==4&&std::string_view(argv[1])=="--files"){files(argv[2],argv[3]);return 0;}mathematics();images();puts("SG coefficients, precision, alpha, tiles, history and safety passed");}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}}

#include "core/Filter.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <limits>

using namespace aldibas;
namespace {
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
unsigned get(const PngImage& im,int x,int y,int c){x=std::clamp(x,0,im.buffer.width-1);y=std::clamp(y,0,im.buffer.height-1);unsigned value{};memcpy(&value,im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,im.buffer.depth/8);return value;}
void put(PngImage& im,int x,int y,int c,unsigned value){memcpy(im.buffer.row(y)+size_t(x)*im.buffer.pixelBytes()+c*im.buffer.depth/8,&value,im.buffer.depth/8);}
double median(std::vector<double> values){std::sort(values.begin(),values.end());return values.size()%2?values[values.size()/2]:(values[values.size()/2-1]+values[values.size()/2])/2;}
double light(std::array<double,3> bgr){return .2126*bgr[2]+.7152*bgr[1]+.0722*bgr[0];}
PngImage reference(const PngImage& input,const FilterOptions& o,FilterDiagnostics& stats){
    PngImage output=input;const double maximum=input.buffer.depth==8?255:65535;
    struct Sample{std::array<double,3> color;int x,y;};
    for(int y=0;y<input.buffer.height;++y)for(int x=0;x<input.buffer.width;++x){
        if(!o.mask.contains(x,y)||(input.hasAlpha&&!get(input,x,y,3)))continue;++stats.eligible;
        std::vector<Sample> samples;
        for(int dy=-o.size/2;dy<=o.size/2;++dy)for(int dx=-o.size/2;dx<=o.size/2;++dx){int px=std::clamp(x+dx,0,input.buffer.width-1),py=std::clamp(y+dy,0,input.buffer.height-1);if(!input.hasAlpha||get(input,px,py,3))samples.push_back({{double(get(input,px,py,0)),double(get(input,px,py,1)),double(get(input,px,py,2))},px,py});}
        const std::array<double,3> center{double(get(input,x,y,0)),double(get(input,x,y,1)),double(get(input,x,y,2))};auto candidate=center;bool detected=false;
        auto decide=[&](const std::vector<double>& values,double current){const auto m=median(values);std::vector<double> errors;for(auto value:values)errors.push_back(std::abs(value-m));const auto threshold=std::max(o.hampel.k*1.4826*median(errors),o.hampel.minimum*maximum/255);return std::pair{std::abs(current-m)>threshold,m};};
        if(o.hampel.color==HampelColor::Independent){for(int c=0;c<3;++c)if(o.channels[2-c]){std::vector<double> values;for(const auto& s:samples)values.push_back(s.color[c]);auto [outlier,m]=decide(values,center[c]);if(outlier){detected=true;candidate[c]=m;}}}
        else{std::vector<double> values;for(const auto& s:samples)values.push_back(light(s.color));const auto [outlier,m]=decide(values,light(center));detected=outlier;if(outlier){double distance=std::numeric_limits<double>::infinity();int spatial=999;for(const auto& s:samples){const auto delta=std::abs(light(s.color)-m);const auto square=(s.x-x)*(s.x-x)+(s.y-y)*(s.y-y);if(delta<distance||(delta==distance&&square<spatial)){distance=delta;spatial=square;candidate=s.color;}}}}
        bool changed=false;for(int c=0;c<3;++c){const auto value=unsigned(std::clamp(std::round(center[c]+(candidate[c]-center[c])*o.amount/100),0.,maximum));put(output,x,y,c,value);changed|=value!=center[c];}stats.detected+=detected;stats.changed+=changed;
    }
    return output;
}
void statistics(){
    std::array<double,4> values{0,20,10,30};auto copy=values;require(sampleMedian(values,MedianPolicy::Upper)==20&&sampleMedian(copy,MedianPolicy::Mean)==15,"median policies");
    for(int depth:{8,16}){const double scale=depth==8?1:257;Neighborhood n;n.count=9;for(size_t i=0;i<9;++i)n.samples[i]={{100*scale,100*scale,100*scale},int(i%3),int(i/3)};
        HampelOptions o;for(double difference:{1.,2.}){const std::array<double,3> center{(100+difference)*scale,100*scale,100*scale};n.samples[4].bgr=center;o.color=HampelColor::Independent;const auto result=hampelDecision(n,center,1,1,255*scale,o,{true,true,true});require(result.detected==(difference>1)&&result.bgr[0]==(difference>1?100*scale:center[0]),"MAD0 strict threshold/depth scaling");}
        o.minimum=0;n.samples[4].bgr={101*scale,100*scale,100*scale};require(hampelDecision(n,n.samples[4].bgr,1,1,255*scale,o,{true,true,true}).detected,"MAD0 zero floor");
    }
    Neighborhood colors;colors.count=9;for(size_t i=0;i<9;++i)colors.samples[i]={i%3==0?std::array<double,3>{100,0,0}:i%3==1?std::array<double,3>{0,100,0}:std::array<double,3>{0,0,100},int(i%3),int(i/3)};colors.samples[4].bgr={255,255,255};
    HampelOptions independent{HampelColor::Independent,3,1},grouped;
    const auto a=hampelDecision(colors,colors.samples[4].bgr,1,1,255,independent,{true,true,true}),b=hampelDecision(colors,colors.samples[4].bgr,1,1,255,grouped,{false,false,false});
    require(a.detected&&a.bgr==std::array<double,3>{0,0,0},"independent channel color artifact fixture");
    require(b.detected&&std::any_of(colors.samples.begin(),colors.samples.begin()+9,[&](auto v){return v.bgr==b.bgr;}),"group must use existing RGB triplet despite disabled channels");
    Neighborhood even;even.count=2;even.samples[0]={{10,10,10},0,0};even.samples[1]={{21,21,21},1,0};independent.k=.5;independent.minimum=0;require(hampelDecision(even,{21,21,21},1,0,255,independent,{true,true,true}).bgr[0]==15.5,"even median mean");
    Neighborhood equal;equal.count=9;for(auto& p:equal.samples)p={{1000,1000,1000},1,1};equal.samples[4].bgr={2063,1000,639};
    require(!hampelDecision(equal,equal.samples[4].bgr,1,1,65535,grouped,{true,true,true}).detected&&hampelDecision(equal,equal.samples[4].bgr,1,1,65535,HampelOptions{HampelColor::Independent,3,1},{true,true,true}).detected,"equal-lightness color outlier caveat");
}
void images(){
    for(int depth:{8,16})for(bool alpha:{false,true})for(int size:{3,5,7})for(auto color:{HampelColor::Independent,HampelColor::LumaRgb})for(int amount:{0,37,100}){
        const unsigned maximum=depth==8?255:65535;PngImage im{ImageBuffer(11,9,depth),alpha,{1,3,5,7}};im.resolution=ImageResolution{300,150};
        for(int y=0;y<9;++y)for(int x=0;x<11;++x)for(int c=0;c<4;++c)put(im,x,y,c,c==3?(!alpha?maximum:unsigned((x+y)%3)*maximum/2):unsigned(x*7919+y*1601+c*4297+123)%(maximum+1));
        FilterOptions o;o.kind=FilterKind::Hampel;o.size=size;o.amount=amount;o.hampel={color,.75,.5};o.channels={true,false,true};o.mask={{1,1,10,8},true};FilterDiagnostics expectedStats,actualStats;
        const auto expected=reference(im,o,expectedStats),actual=filterTile(im,o,{0,0,11,9},{},&actualStats);
        require(actual.buffer.pixels==expected.buffer.pixels,"Hampel independent sorted reference");require(actualStats.eligible==expectedStats.eligible&&actualStats.detected==expectedStats.detected&&actualStats.changed==expectedStats.changed,"Hampel detection/change counts");
        FilterDiagnostics total;for(int y=0;y<9;y+=2)for(int x=0;x<11;x+=3){FilterDiagnostics d;const auto tile=filterTile(im,o,{x,y,std::min(x+3,11),std::min(y+2,9)},{},&d);total.eligible+=d.eligible;total.detected+=d.detected;total.changed+=d.changed;for(int row=0;row<tile.buffer.height;++row)require(!memcmp(tile.buffer.row(row),actual.buffer.row(y+row)+size_t(x)*im.buffer.pixelBytes(),tile.buffer.stride()),"Hampel tile halo");}
        require(total.eligible==actualStats.eligible&&total.detected==actualStats.detected&&total.changed==actualStats.changed,"tiled diagnostics count mismatch");
        ImageDocument doc(im,{});const bool changed=doc.filter(o);require(changed==(expected.buffer.pixels!=im.buffer.pixels)&&doc.image().buffer.pixels==expected.buffer.pixels&&doc.image().icc==im.icc&&doc.image().resolution==im.resolution,"Hampel commit/metadata/no-op");if(changed){require(doc.undo()&&!doc.canUndo()&&doc.canRedo()&&doc.image().buffer.pixels==im.buffer.pixels,"Hampel single Undo");auto zero=o;zero.amount=0;require(!doc.filter(zero)&&doc.canRedo(),"zero amount loses Redo");require(doc.redo()&&doc.image().buffer.pixels==expected.buffer.pixels,"Hampel Redo");}
    }
    for(int side:{1,2,5})for(int size:{3,5,7}){PngImage im{ImageBuffer(side,side,16),true,{}};for(int y=0;y<side;++y)for(int x=0;x<side;++x)for(int c=0;c<4;++c)put(im,x,y,c,c==3?(x+y?0:65535):12345);FilterOptions o;o.kind=FilterKind::Hampel;o.size=size;FilterDiagnostics d;const auto result=filterTile(im,o,{0,0,side,side},{},&d);require(result.buffer.pixels==im.buffer.pixels&&d.eligible==1&&!d.detected&&!d.changed,"small/transparent neighborhood");}
}
void safety(){
    PngImage im{ImageBuffer(7,7,8),false,{}};for(size_t i=0;i<im.buffer.pixels.size();++i)im.buffer.pixels[i]=uint8_t(i*37+11);ImageDocument doc(im,{});doc.transform(Transform::FlipH);doc.undo();FilterOptions o;o.kind=FilterKind::Hampel;
    for(int field=0;field<3;++field)for(double value:{-.1,1000.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){auto bad=o;if(field==0)bad.hampel.k=value;else if(field==1)bad.hampel.minimum=value;else bad.hampel.color=HampelColor(-1);bool rejected=false;try{doc.filter(bad);}catch(const std::invalid_argument&){rejected=true;}require(rejected&&doc.canRedo()&&doc.image().buffer.pixels==im.buffer.pixels,"invalid input loses original/Redo");}
    std::stop_source stop;stop.request_stop();bool cancelled=false;try{filterTile(im,o,{0,0,7,7},stop.get_token());}catch(const OperationCancelled&){cancelled=true;}require(cancelled,"Hampel cancellation");ImageDocument limited(im,{},4);bool rejected=false;try{limited.filter(o);}catch(const std::length_error&){rejected=true;}require(rejected&&!limited.dirty(),"Hampel budget failure");
    auto raster=std::make_shared<RasterSelection>();raster->width=raster->height=7;raster->bounds={0,0,7,7};raster->bits.resize(1);raster->bits[0]=1ull<<24;o.mask.raster=raster;auto result=filterTile(im,o,{0,0,7,7});for(int y=0;y<7;++y)for(int x=0;x<7;++x)if(x!=3||y!=3)require(!memcmp(result.buffer.row(y)+x*4,im.buffer.row(y)+x*4,4),"Hampel outside raster mask");
}
void files(const char* input,const char* directory){
    std::ifstream f(input,std::ios::binary);int32_t header[3]{};f.read(reinterpret_cast<char*>(header),sizeof(header));require(header[0]==96&&header[1]==96&&(header[2]==8||header[2]==16),"quality header");PngImage im{ImageBuffer(96,96,header[2]),false,{}};f.read(reinterpret_cast<char*>(im.buffer.pixels.data()),im.buffer.pixels.size());require(bool(f),"quality input");
    for(int size:{3,5,7})for(int mode:{0,1,2})for(double k:{1.5,3.,5.})for(int minimum:{1,0,4}){
        if((mode==2&&(k!=3||minimum!=1))||(minimum!=1&&(size!=3||k!=3||mode==2)))continue;
        FilterOptions o;o.kind=mode==2?FilterKind::Median:FilterKind::Hampel;o.size=size;o.hampel={HampelColor(mode==1?1:0),k,double(minimum)};FilterDiagnostics d;const auto out=filterTile(im,o,{0,0,96,96},{},&d);auto name=std::to_string(size)+"-"+std::to_string(mode)+"-"+std::to_string(int(k*10))+"-"+std::to_string(minimum);std::ofstream file(std::filesystem::path(directory)/(name+".raw"),std::ios::binary);file.write(reinterpret_cast<const char*>(out.buffer.pixels.data()),out.buffer.pixels.size());require(bool(file),"quality output");std::ofstream stats(std::filesystem::path(directory)/(name+".txt"));stats<<d.eligible<<' '<<d.detected<<' '<<d.changed;
    }
}
}
int main(int argc,char** argv){try{if(argc==4&&std::string_view(argv[1])=="--files"){files(argv[2],argv[3]);return 0;}statistics();images();safety();puts("Hampel: median compatibility, sorted reference, MAD0, RGB, alpha, diagnostics, tiles, history and protection passed");}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}}

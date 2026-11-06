#include "Filter.h"
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace aldibas {
void setSgSmoothing(FilterOptions& o,SgDegree degree) {
    const auto kernel=sgKernel(degree);
    o.kind=FilterKind::SgSmooth; o.sgDegree=degree; o.size=7;
    o.coefficients=kernel; o.divisor=1; o.bias=0;
}
void setSgDetail(FilterOptions& o,SgOperation operation,SgDegree degree) {
    (void)sgOperator(degree,operation);
    o.kind=FilterKind::SgDetail;o.sgOperation=operation;o.sgDegree=degree;o.size=7;
    o.sgHx=o.sgHy=o.sgGain=1;o.sgStrength=.5;
    o.coefficients.fill(0);o.divisor=1;o.bias=0;
}
void resetFilterKernel(FilterOptions& o) {
    if(o.kind==FilterKind::SgSmooth) {setSgSmoothing(o,SgDegree::Quadratic); return;}
    if(o.kind==FilterKind::SgDetail) {setSgDetail(o,o.sgOperation);return;}
    if(o.kind==FilterKind::Hampel){o.size=3;o.hampel={};return;}
    if(o.size!=3 && o.size!=5 && o.size!=7) throw std::invalid_argument("係数のサイズは3・5・7から選択してください。");
    o.coefficients.fill(0); o.coefficients[size_t(o.size/2)*7+o.size/2]=1; o.divisor=1; o.bias=0;
}
void validateFilter(const FilterOptions& o) {
    if(int(o.kind)<0 || int(o.kind)>int(FilterKind::Hampel) || (o.size!=3 && o.size!=5 && o.size!=7))
        throw std::invalid_argument("種類とサイズ（3・5・7）を選択してください。");
    if(o.kind==FilterKind::SgSmooth && (o.size!=7 || (o.sgDegree!=SgDegree::Quadratic && o.sgDegree!=SgDegree::Quartic)))
        throw std::invalid_argument("SG平滑化は7×7・2次または4次を選択してください。");
    if(o.kind==FilterKind::SgDetail){
        if(o.size!=7)throw std::invalid_argument("SG微分・輪郭のサイズは7×7です。");
        (void)sgOperator(o.sgDegree,o.sgOperation,o.sgHx,o.sgHy,o.sgGain,o.sgStrength);
    }
    if(o.kind==FilterKind::Hampel)validateHampel(o.hampel);
    if(o.amount<0 || o.amount>100) throw std::invalid_argument("適用率は0～100%で指定してください。");
    if(o.kind==FilterKind::Noise && (o.parameter<0 || o.parameter>100))
        throw std::invalid_argument("ノイズ幅は0～100%で指定してください。");
    if(o.kind==FilterKind::Mosaic && (o.parameter<1 || o.parameter>128))
        throw std::invalid_argument("モザイクのブロックは1～128pxで指定してください。");
    if(o.angle<0 || o.angle>3) throw std::invalid_argument("ぶれの方向を一覧から選択してください。");
    if(!std::isfinite(o.divisor) || std::abs(o.divisor)<.000001 || std::abs(o.divisor)>1000000)
        throw std::invalid_argument("除数の絶対値は0.000001～1000000で指定してください。0にはできません。");
    if(!std::isfinite(o.bias) || std::abs(o.bias)>255)
        throw std::invalid_argument("バイアスは8bit基準で−255～255の数値を指定してください。");
    for(double value:o.coefficients) if(!std::isfinite(value) || std::abs(value)>1000000)
        throw std::invalid_argument("係数は±1000000以内の有限な数値で指定してください。");
}
Rect filterRegion(const PngImage& image,const FilterOptions& o) {
    Rect r{0,0,image.buffer.width,image.buffer.height};
    if(o.mask.active() || o.mask.raster) {
        const auto b=o.mask.raster?o.mask.raster->bounds:o.mask.region;
        r={std::max(0,b.left),std::max(0,b.top),std::min(r.right,b.right),std::min(r.bottom,b.bottom)};
    }
    return r;
}
namespace {
uint32_t noiseHash(uint32_t value) { value^=value>>16; value*=0x7feb352du; value^=value>>15; value*=0x846ca68bu; return value^(value>>16); }
}
PngImage filterTile(const PngImage& image,const FilterOptions& o,Rect r,std::stop_token stop,FilterDiagnostics* diagnostics) {
    if(diagnostics)*diagnostics={};
    checkCancellation(stop);
    validateFilter(o);
    const auto& src=image.buffer;
    if(r.left<0 || r.top<0 || r.right>src.width || r.bottom>src.height || r.right<=r.left || r.bottom<=r.top)
        throw std::invalid_argument("フィルタの処理範囲が不正です。");
    PngImage result{ImageBuffer(r.width(),r.height(),src.depth),image.hasAlpha,image.icc};
    result.resolution=image.resolution;
    for(int y=r.top;y<r.bottom;++y) {checkCancellation(stop); std::memcpy(result.buffer.row(y-r.top),src.row(y)+size_t(r.left)*src.pixelBytes(),result.buffer.stride());}
    if(o.kind!=FilterKind::Hampel && (!o.amount || !std::any_of(o.channels.begin(),o.channels.end(),[](bool v){return v;}))) return result;
    const int unit=src.depth/8;
    const double maximum=src.depth==16?65535:255;
    auto sample=[&](int x,int y,int c) {
        x=std::clamp(x,0,src.width-1); y=std::clamp(y,0,src.height-1);
        const auto* pixel=src.row(y)+size_t(x)*src.pixelBytes()+c*unit;
        if(unit==1) return double(*pixel);
        uint16_t value{}; std::memcpy(&value,pixel,sizeof(value)); return double(value);
    };
    auto alpha=[&](int x,int y){return image.hasAlpha?sample(x,y,3)/maximum:1.0;};
    auto selected=[&](int x,int y){return o.mask.contains(x,y) && alpha(x,y)!=0;};
    auto output=[&](int x,int y,int c,double value) {
        const double original=sample(x,y,c);
        const auto rounded=uint16_t(std::clamp(std::round(original+(value-original)*o.amount/100.0),0.0,maximum));
        auto* pixel=result.buffer.row(y-r.top)+size_t(x-r.left)*src.pixelBytes()+c*unit;
        if(unit==1) *pixel=static_cast<uint8_t>(rounded);
        else std::memcpy(pixel,&rounded,sizeof(rounded));
        return rounded!=original;
    };
    if(o.kind==FilterKind::Median || o.kind==FilterKind::Hampel){
        for(int y=r.top;y<r.bottom;++y)for(int x=r.left;x<r.right;++x){
            if((x-r.left)%32==0)checkCancellation(stop);
            if(!selected(x,y))continue;
            const auto neighbors=collectNeighborhood(x,y,o.size,src.width,src.height,sample,alpha);
            if(o.kind==FilterKind::Median){
                for(int c=0;c<3;++c)if(o.channels[2-c]){
                    std::array<double,49> values{};for(size_t i=0;i<neighbors.count;++i)values[i]=neighbors.samples[i].bgr[c];
                    output(x,y,c,sampleMedian(std::span(values.data(),neighbors.count),MedianPolicy::Upper));
                }
            }else{
                if(diagnostics)++diagnostics->eligible;
                const auto decision=hampelDecision(neighbors,{sample(x,y,0),sample(x,y,1),sample(x,y,2)},x,y,maximum,o.hampel,o.channels);
                bool changed=false;
                for(int c=0;c<3;++c)if(decision.replace[c])changed=output(x,y,c,decision.bgr[c])||changed;
                if(diagnostics){diagnostics->detected+=decision.detected;diagnostics->changed+=changed;}
            }
        }
        return result;
    }
    if(o.kind==FilterKind::Mosaic) {
        const int side=o.parameter;
        for(int by=r.top/side*side;by<r.bottom;by+=side) for(int bx=r.left/side*side;bx<r.right;bx+=side) {
            checkCancellation(stop);
            std::array<double,3> sums{}; double weights=0;
            for(int y=by;y<std::min(by+side,src.height);++y) for(int x=bx;x<std::min(bx+side,src.width);++x) {
                const auto a=alpha(x,y); weights+=a;
                for(int c=0;c<3;++c) sums[c]+=sample(x,y,c)*a;
            }
            for(int y=std::max(by,r.top);y<std::min(by+side,r.bottom);++y) for(int x=std::max(bx,r.left);x<std::min(bx+side,r.right);++x)
                if(selected(x,y) && weights>0) for(int c=0;c<3;++c) if(o.channels[2-c]) output(x,y,c,sums[c]/weights);
        }
        return result;
    }
    if(o.kind==FilterKind::SgDetail){
        const auto operation=sgOperator(o.sgDegree,o.sgOperation,o.sgHx,o.sgHy,o.sgGain,o.sgStrength);
        for(int y=r.top;y<r.bottom;++y)for(int x=r.left;x<r.right;++x){
            if((x-r.left)%128==0)checkCancellation(stop);
            if(!selected(x,y))continue;
            for(int c=0;c<3;++c)if(o.channels[2-c]){
                const auto original=sample(x,y,c);std::array<double,49> deltas{};
                for(int ky=0;ky<7;++ky)for(int kx=0;kx<7;++kx){
                    const int px=x+kx-3,py=y+ky-3;
                    deltas[ky*7+kx]=alpha(px,py)*(sample(px,py,c)-original);
                }
                const auto response=operation.response(deltas);
                output(x,y,c,operation.display(operation.combine(response,original),maximum));
            }
        }
        return result;
    }
    std::array<double,49> kernel{};
    int side=o.kind==FilterKind::Sharpen || o.kind==FilterKind::Sobel?3:o.size;
    double divisor=1,bias=0,sum=0; bool positive=true;
    if(o.kind==FilterKind::SgSmooth) kernel=sgKernel(o.sgDegree);
    else if(o.kind==FilterKind::Custom) {kernel=o.coefficients; divisor=o.divisor; bias=o.bias*maximum/255;}
    else if(o.kind==FilterKind::Sharpen) {kernel[1]=-1; kernel[7]=-1; kernel[8]=5; kernel[9]=-1; kernel[15]=-1;}
    else {
        std::array<double,7> row{}; row[0]=1;
        for(int i=1;i<side;++i) row[i]=row[i-1]*(side-i)/i;
        for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
            double weight=1;
            if(o.kind==FilterKind::Gaussian) weight=row[x]*row[y];
            if(o.kind==FilterKind::Blur) weight=(side/2+1-std::abs(x-side/2))*(side/2+1-std::abs(y-side/2));
            if(o.kind==FilterKind::Motion) weight=o.angle==0?y==side/2:o.angle==1?x==y:o.angle==2?x==side/2:x+y==side-1;
            kernel[size_t(y)*7+x]=weight;
        }
        divisor=0; for(double value:kernel) divisor+=value;
    }
    for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
        const auto weight=kernel[size_t(y)*7+x]; sum+=weight; if(weight<0) positive=false;
    }
    constexpr int sobelX[9]{-1,0,1,-2,0,2,-1,0,1},sobelY[9]{-1,-2,-1,0,0,0,1,2,1};
    for(int y=r.top;y<r.bottom;++y) for(int x=r.left;x<r.right;++x) {
        if((x-r.left)%128==0) checkCancellation(stop);
        if(!selected(x,y)) continue;
        for(int c=0;c<3;++c) {
            if(!o.channels[2-c]) continue;
            const double original=sample(x,y,c);
            double value=original;
            if(o.kind==FilterKind::Invert) value=maximum-original;
            else if(o.kind==FilterKind::Noise) {
                const uint32_t hash=noiseHash(uint32_t(x)*0x9e3779b9u^uint32_t(y)*0x85ebca6bu^uint32_t(c)*0xc2b2ae35u^o.seed);
                value=original+(double(hash)/4294967295.0*2-1)*o.parameter/100.0*maximum;
            } else if(o.kind==FilterKind::Sobel) {
                double gx=0,gy=0;
                for(int ky=0;ky<3;++ky) for(int kx=0;kx<3;++kx) {
                    const int px=x+kx-1,py=y+ky-1;
                    const auto v=original+(sample(px,py,c)-original)*alpha(px,py);
                    gx+=v*sobelX[ky*3+kx]; gy+=v*sobelY[ky*3+kx];
                }
                value=std::hypot(gx,gy);
            } else {
                double total=0,weights=0;
                for(int ky=0;ky<side;++ky) for(int kx=0;kx<side;++kx) {
                    const auto weight=kernel[size_t(ky)*7+kx]; if(weight==0) continue;
                    const int px=x+kx-side/2,py=y+ky-side/2;
                    const auto a=alpha(px,py),v=sample(px,py,c);
                    if(positive) {total+=weight*a*v; weights+=weight*a;}
                    else total+=weight*(original+(v-original)*a);
                }
                value=positive?(weights>0?total/weights*sum/divisor:original*sum/divisor):total/divisor;
                value+=bias;
            }
            output(x,y,c,value);
        }
    }
    return result;
}

bool ImageDocument::filter(const FilterOptions& options) {
    validateFilter(options);
    const bool grouped=options.kind==FilterKind::Hampel && options.hampel.color==HampelColor::LumaRgb;
    if(!options.amount || (!grouped && !std::any_of(options.channels.begin(),options.channels.end(),[](bool v){return v;}))) return false;
    const auto r=filterRegion(image_,options);
    if(r.right<=r.left || r.bottom<=r.top) return false;
    if(size_t(r.width())*image_.buffer.pixelBytes()>historyLimit_/size_t(r.height()))
        throw std::length_error("フィルタに必要なUndo履歴がメモリ上限を超えます。");
    auto result=filterTile(image_,options,r);
    return commitFilter(options,std::move(result.buffer));
}
bool ImageDocument::commitFilter(const FilterOptions& options,ImageBuffer result) {
    validateFilter(options);
    const auto r=filterRegion(image_,options);
    return commitAdjustment(r,std::move(result));
}
bool ImageDocument::commitAdjustment(Rect r,ImageBuffer result) {
    if(r.left<0 || r.top<0 || r.right>image_.buffer.width || r.bottom>image_.buffer.height)
        throw std::invalid_argument("補正範囲が不正です。");
    if(r.width()<=0 || r.height()<=0 || result.width!=r.width() || result.height!=r.height() || result.depth!=image_.buffer.depth)
        throw std::invalid_argument("フィルタ結果の寸法・深度が一致しません。");
    if(result.pixels.size()>historyLimit_) throw std::length_error("補正結果がUndo履歴のメモリ上限を超えます。");
    bool changed=false;
    for(int y=0;y<r.height() && !changed;++y)
        changed=std::memcmp(result.row(y),image_.buffer.row(y+r.top)+size_t(r.left)*image_.buffer.pixelBytes(),result.stride())!=0;
    return changed && commit(std::move(result),r);
}
}

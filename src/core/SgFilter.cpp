#include "SgFilter.h"
#include "SgKernels.generated.h"
#include <cmath>
#include <stdexcept>

namespace aldibas {
std::array<double,49> sgKernel(SgDegree degree,int dx,int dy,double hx,double hy) {
    if(!std::isfinite(hx) || !std::isfinite(hy) || hx<.001 || hx>1000 || hy<.001 || hy>1000)
        throw std::invalid_argument("SGの画素間隔は0.001～1000で指定してください。");
    for(const auto& kernel:detail::SgKernels) if(kernel.degree==int(degree) && kernel.dx==dx && kernel.dy==dy) {
        auto weights=kernel.weights;
        const auto scale=std::pow(hx,dx)*std::pow(hy,dy);
        for(auto& weight:weights) weight/=scale;
        return weights;
    }
    throw std::invalid_argument("SGの次数または微分方向が不正です。");
}
SgOperator sgOperator(SgDegree degree,SgOperation operation,double hx,double hy,double gain,double strength) {
    if(int(operation)<0 || int(operation)>int(SgOperation::Sharpen))throw std::invalid_argument("SGの処理を一覧から選択してください。");
    if(!std::isfinite(gain) || gain<.001 || gain>1000)throw std::invalid_argument("SGの表示ゲインは0.001～1000で指定してください。");
    if(!std::isfinite(strength) || strength<0 || strength>2)throw std::invalid_argument("SGの強調係数λは0～2で指定してください。");
    SgOperator result{operation};result.gain=gain;result.strength=strength;
    const int dx[]{1,0,2,0,1,1,2,2},dy[]{0,1,0,2,1,0,0,0};
    result.first=sgKernel(degree,dx[int(operation)],dy[int(operation)],hx,hy);
    if(operation==SgOperation::Gradient){result.second=sgKernel(degree,0,1,hx,hy);result.paired=true;}
    if(operation==SgOperation::Laplacian || operation==SgOperation::Sharpen){
        const auto yy=sgKernel(degree,0,2,hx,hy);
        for(size_t i=0;i<49;++i)result.first[i]+=yy[i];
    }
    return result;
}
std::array<double,2> SgOperator::response(std::span<const double,49> deltas) const {
    std::array<double,2> result{};
    for(size_t i=0;i<49;++i){result[0]+=first[i]*deltas[i];if(paired)result[1]+=second[i]*deltas[i];}
    return result;
}
double SgOperator::combine(std::array<double,2> signedResponse,double original) const {
    if(operation==SgOperation::Gradient)return std::hypot(signedResponse[0],signedResponse[1]);
    if(operation==SgOperation::Sharpen)return original-strength*signedResponse[0];
    return signedResponse[0];
}
double SgOperator::display(double raw,double maximum) const {
    if(operation==SgOperation::Sharpen)return raw;
    return (operation==SgOperation::Gradient?0:maximum/2)+gain*raw;
}
}

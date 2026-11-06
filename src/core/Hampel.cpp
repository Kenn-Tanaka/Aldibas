#include "Hampel.h"
#include <cmath>
#include <limits>
#include <stdexcept>

namespace aldibas {
void validateHampel(const HampelOptions& o){
    if(o.color!=HampelColor::Independent && o.color!=HampelColor::LumaRgb)throw std::invalid_argument("Hampelのカラー方式を選択してください。");
    if(!std::isfinite(o.k)||o.k<.5||o.k>10)throw std::invalid_argument("Hampelの判定係数kは0.5～10で指定してください。");
    if(!std::isfinite(o.minimum)||o.minimum<0||o.minimum>255)throw std::invalid_argument("Hampelの最小偏差は8bit基準で0～255にしてください。");
}
namespace {
double light(std::array<double,3> bgr){return .2126*bgr[2]+.7152*bgr[1]+.0722*bgr[0];}
}
HampelDecision hampelDecision(const Neighborhood& n,std::array<double,3> center,int x,int y,double maximum,
    const HampelOptions& o,std::array<bool,3> rgbChannels){
    HampelDecision result{center};
    std::array<double,49> values{},deviations{};
    auto outlier=[&](double value){
        const auto median=sampleMedian(std::span(values.data(),n.count),MedianPolicy::Mean);
        for(size_t i=0;i<n.count;++i)deviations[i]=std::abs(values[i]-median);
        const auto mad=sampleMedian(std::span(deviations.data(),n.count),MedianPolicy::Mean);
        return std::pair{std::abs(value-median)>std::max(o.k*1.4826*mad,o.minimum*maximum/255),median};
    };
    if(o.color==HampelColor::Independent){
        for(int c=0;c<3;++c)if(rgbChannels[2-c]){
            for(size_t i=0;i<n.count;++i)values[i]=n.samples[i].bgr[c];
            const auto [detected,median]=outlier(center[c]);
            if(detected){result.bgr[c]=median;result.replace[c]=true;result.detected=true;}
        }
    }else{
        for(size_t i=0;i<n.count;++i)values[i]=light(n.samples[i].bgr);
        const auto [detected,median]=outlier(light(center));
        if(detected){
            double closest=std::numeric_limits<double>::infinity();int distance=std::numeric_limits<int>::max();size_t best=0;
            for(size_t i=0;i<n.count;++i){
                const auto& sample=n.samples[i];const auto difference=std::abs(light(sample.bgr)-median);
                const int dx=sample.x-x,dy=sample.y-y,spatial=dx*dx+dy*dy;
                if(difference<closest || (difference==closest && spatial<distance)){closest=difference;distance=spatial;best=i;}
            }
            result.bgr=n.samples[best].bgr;result.replace={true,true,true};result.detected=true;
        }
    }
    return result;
}
}

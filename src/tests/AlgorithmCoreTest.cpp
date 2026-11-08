#include "core/Hampel.h"
#include "core/SgFilter.h"
#include <cmath>
#include <cstdio>
#include <stdexcept>

using namespace aldibas;

namespace {
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
}

int main(){
    try{
        std::array<double,4> even{9,1,7,3};
        require(sampleMedian(even,MedianPolicy::Mean)==5,"even median");

        auto neighborhood=collectNeighborhood(0,0,3,2,2,
            [](int x,int y,int channel){return double(10+channel*10+x+y);},
            [](int x,int y){return x==1&&y==1?0:255;});
        require(neighborhood.count==8,"alpha-aware neighborhood count");
        require(neighborhood.samples[0].x==0&&neighborhood.samples[0].y==0,"clamped neighborhood order");

        HampelOptions options{HampelColor::Independent,3,0};
        std::array<double,3> center{200,210,220};
        for(size_t i=0;i<neighborhood.count;++i)
            neighborhood.samples[i].bgr={10,20,30};
        const auto decision=hampelDecision(neighborhood,center,0,0,255,options,{true,true,true});
        require(decision.detected&&decision.replace==std::array<bool,3>{true,true,true},"Hampel outlier mask");
        require(decision.bgr==std::array<double,3>{10,20,30},"Hampel replacement values");

        const auto smooth=sgKernel(SgDegree::Quadratic);
        double sum=0;
        for(double weight:smooth)sum+=weight;
        require(std::abs(sum-1)<1e-12,"SG smoothing normalization");
        auto derivative=sgKernel(SgDegree::Quadratic,1,0);
        double derivativeSum=0;
        for(double weight:derivative)derivativeSum+=weight;
        require(std::abs(derivativeSum)<1e-12,"SG derivative zero sum");
        const auto gradient=sgOperator(SgDegree::Quadratic,SgOperation::Gradient);
        require(gradient.paired,"SG paired gradient");
        return 0;
    }catch(const std::exception& e){
        std::fprintf(stderr,"%s\n",e.what());
        return 1;
    }
}

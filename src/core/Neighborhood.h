#pragma once
#include <algorithm>
#include <array>
#include <span>

namespace aldibas {
enum class MedianPolicy { Upper, Mean };
double sampleMedian(std::span<double> values,MedianPolicy policy);
struct NeighborhoodSample { std::array<double,3> bgr;int x,y; };
struct Neighborhood { std::array<NeighborhoodSample,49> samples{};size_t count{}; };
// Clamp against the image, never the output tile/selection; preserve grid order
// and repeated border samples. Partially transparent samples have equal weight.
template<class Read,class Alpha>
Neighborhood collectNeighborhood(int x,int y,int side,int width,int height,Read read,Alpha alpha){
    Neighborhood result;
    for(int dy=-side/2;dy<=side/2;++dy)for(int dx=-side/2;dx<=side/2;++dx){
        const auto px=std::clamp(x+dx,0,width-1),py=std::clamp(y+dy,0,height-1);
        if(alpha(px,py)>0)result.samples[result.count++]={{read(px,py,0),read(px,py,1),read(px,py,2)},px,py};
    }
    return result;
}
}

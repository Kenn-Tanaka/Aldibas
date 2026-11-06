#include "Neighborhood.h"
#include <stdexcept>
namespace aldibas {
double sampleMedian(std::span<double> values,MedianPolicy policy){
    if(values.empty())throw std::invalid_argument("中央値を計算する画素がありません。");
    const auto middle=values.begin()+values.size()/2;
    std::nth_element(values.begin(),middle,values.end());
    if(policy==MedianPolicy::Mean && values.size()%2==0)return (*middle+*std::max_element(values.begin(),middle))/2;
    return *middle;
}
}

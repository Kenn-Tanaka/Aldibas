#pragma once
#include "ImageDocument.h"
#include "BackgroundJob.h"
#include "SgFilter.h"
#include "Hampel.h"

namespace aldibas {
enum class FilterKind { Sharpen, Gaussian, Average, Blur, Median, Noise, Sobel, Mosaic, Invert, Motion, Custom, SgSmooth, SgDetail, Hampel };
struct FilterOptions {
    FilterKind kind{FilterKind::Gaussian};
    int size{3},amount{100},parameter{8},angle{};
    std::array<bool,3> channels{true,true,true}; // RGB
    std::array<double,49> coefficients{}; // Rows use a fixed stride of seven.
    double divisor{1},bias{}; // Bias is expressed in 8-bit units, also for 16-bit images.
    uint32_t seed{1};
    SelectionMask mask;
    SgDegree sgDegree{SgDegree::Quadratic};
    SgOperation sgOperation{SgOperation::X};
    double sgHx{1},sgHy{1},sgGain{1},sgStrength{.5};
    HampelOptions hampel;
};
void setSgSmoothing(FilterOptions& options,SgDegree degree);
void setSgDetail(FilterOptions& options,SgOperation operation,SgDegree degree=SgDegree::Quadratic);
void resetFilterKernel(FilterOptions& options);
void validateFilter(const FilterOptions& options);
Rect filterRegion(const PngImage& image,const FilterOptions& options);
PngImage filterTile(const PngImage& image,const FilterOptions& options,Rect region,std::stop_token stop = {},FilterDiagnostics* diagnostics = nullptr);
}

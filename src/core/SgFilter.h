#pragma once
#include <array>
#include <span>

namespace aldibas {
enum class SgDegree { Quadratic=2, Quartic=4 };
// Correlation kernels, x right / y down.
std::array<double,49> sgKernel(SgDegree degree,int dx=0,int dy=0,double hx=1,double hy=1);
enum class SgOperation { X, Y, XX, YY, XY, Gradient, Laplacian, Sharpen };
struct SgOperator {
    SgOperation operation;
    std::array<double,49> first{},second{};
    bool paired{};
    double gain{1},strength{.5};
    // Deltas are alpha * (neighbor - center). Zero-sum kernels use this
    // equivalent centered form so a constant has exactly zero response.
    std::array<double,2> response(std::span<const double,49> deltas) const;
    double combine(std::array<double,2> signedResponse,double original) const;
    double display(double raw,double maximum) const;
};
SgOperator sgOperator(SgDegree degree,SgOperation operation,double hx=1,double hy=1,double gain=1,double strength=.5);
}

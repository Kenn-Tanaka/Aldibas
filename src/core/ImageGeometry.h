#pragma once
#include "ImageDocument.h"
#include <stop_token>
namespace aldibas {
double normalizedRotation(double angle);
GeometrySize rotationSize(int width,int height,double angle);
PngImage renderResize(const PngImage&,int width,int height,Resampling,std::stop_token stop={});
PngImage renderRotation(const PngImage&,const RotationOptions&,std::stop_token stop={});
}

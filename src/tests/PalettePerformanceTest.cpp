#include "core/PaletteQuantizer.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace aldibas;
int main(int argc,char** argv){int n=argc>1?std::atoi(argv[1]):512;int k=argc>2?std::atoi(argv[2]):256;bool varied=argc>3&&std::atoi(argv[3])!=0;std::vector<Rgba8> pixels(size_t(n)*n);std::uint32_t state=123456789;for(auto& p:pixels){auto next=[&](){state=1664525*state+1013904223;return std::uint8_t(state>>24);};p={next(),next(),next(),varied?next():std::uint8_t(255)};}auto start=std::chrono::steady_clock::now();auto result=quantizePalette(pixels,n,n,k,PaletteFormat::Png8,1.f,true);auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();std::printf("size=%d colors=%d varied_alpha=%d palette=%zu seconds=%.3f\n",n,k,int(varied),result.palette.size(),elapsed);return result.indices.size()==pixels.size()?0:1;}

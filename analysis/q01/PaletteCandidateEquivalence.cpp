#include "core/PaletteQuantizer.h"
#include <cstdio>
#include <vector>
namespace aldibas {
PaletteResult quantizePaletteCandidateAlphaPruned(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteCandidateAdaptive(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteCandidateAdaptiveFast(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
}
using namespace aldibas;
int main(){
 unsigned state=419;int cases=0;for(int pattern=0;pattern<6;++pattern)for(int width:{1,19,81})for(int colors:{2,3,16,64,256})for(float strength:{0.f,.5f,1.f})for(bool serp:{false,true}){
  int height=width==1?37:41;std::vector<Rgba8> image(size_t(width)*height);auto rng=[&](){state=1664525u*state+1013904223u;return std::uint8_t(state>>24);};
  for(auto& p:image){p={rng(),rng(),rng(),rng()};if(pattern==0)p.a=0;else if(pattern==1)p.a=255;else if(pattern==2)p.a=p.a<128?0:255;else if(pattern==3)p.a=p.a<26?255:p.a;else if(pattern==4)p.a=p.a<230?255:p.a;else p.a=p.a<16?0:p.a;}
  auto a=quantizePaletteCandidateAdaptive(image,width,height,colors,PaletteFormat::Png8,strength,serp,{});
  auto b=quantizePaletteCandidateAdaptiveFast(image,width,height,colors,PaletteFormat::Png8,strength,serp,{});
  auto c=quantizePaletteCandidateAlphaPruned(image,width,height,colors,PaletteFormat::Png8,strength,serp,{});
  if(a.palette!=b.palette||a.indices!=b.indices||a.palette!=c.palette||a.indices!=c.indices){std::fprintf(stderr,"different pattern=%d width=%d colors=%d strength=%.1f serp=%d\n",pattern,width,colors,strength,serp);return 1;}++cases;
 }
 std::printf("%d cases identical palettes and indices for both optimizations\n",cases);return 0;
}

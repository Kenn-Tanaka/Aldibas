#include "core/Composite.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
using namespace aldibas;
int main(){
 PngImage target{ImageBuffer(3840,2160,8),true,{}},source{ImageBuffer(3840,2160,8),false,{}};
 for(size_t i=0;i<target.buffer.pixels.size();i+=4){for(int c=0;c<3;++c){target.buffer.pixels[i+c]=std::uint8_t((i+c*43)%251);source.buffer.pixels[i+c]=std::uint8_t((i+c*71)%253);}target.buffer.pixels[i+3]=std::uint8_t((i/4)%256);source.buffer.pixels[i+3]=255;}
 auto generic=source;generic.hasAlpha=true;CompositeOptions options{0,0,100,BlendMode::Normal,false};Rect area{0,0,3840,2160};
 for(int iter=0;iter<3;++iter){auto time=[&](const PngImage& s){auto begin=std::chrono::steady_clock::now();auto out=compositeTile(target,s,options,area);double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();return std::pair{std::move(out),ms};};
 auto a=time(source);auto b=time(generic);if(a.first.buffer.pixels!=b.first.buffer.pixels||a.first.hasAlpha!=b.first.hasAlpha)return 1;std::printf("iteration=%d fast_ms=%.3f generic_ms=%.3f identical=1\n",iter+1,a.second,b.second);}
}

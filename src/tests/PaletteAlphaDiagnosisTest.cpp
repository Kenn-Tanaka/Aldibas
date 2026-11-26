#include "core/PaletteQuantizer.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>
namespace aldibas {PaletteResult quantizePaletteUncached(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);}
using namespace aldibas;
void require(bool value,const char* text){if(!value)throw std::runtime_error(text);}
struct Stats{double mae{},bias{};int maxError{},changed{},opaque{},opaqueBad{};};
Stats summarize(const std::vector<Rgba8>& p,const PaletteResult& r,const PaletteResult& ref){Stats s;for(size_t i=0;i<p.size();++i){auto a=r.palette[r.indices[i]].a;int diff=int(a)-p[i].a;s.mae+=std::abs(diff);s.bias+=diff;s.maxError=std::max(s.maxError,std::abs(diff));s.changed+=a!=ref.palette[ref.indices[i]].a;if(p[i].a==255){++s.opaque;s.opaqueBad+=a!=255;}}s.mae/=p.size();s.bias/=p.size();return s;}
int main(){try{
 constexpr int width=256,height=8;
 for(int scenario=0;scenario<5;++scenario)for(int reverse=0;reverse<2;++reverse)for(int serp=0;serp<2;++serp)for(int diffusion=0;diffusion<2;++diffusion){
  std::vector<Rgba8> p; p.reserve(width*height);
  constexpr int boundary[]{0,1,15,16,127,128,239,240,254,255};
  for(int y=0;y<height;++y)for(int x=0;x<width;++x){int pos=reverse?width-1-x:x;int a=scenario==0?pos:scenario==1?boundary[pos%10]:scenario==2?255:scenario==3?(pos%3==0?0:pos%3==1?128:255):pos;int r=scenario==4?(pos*7+y*19)%256:64,g=scenario==4?(pos*3+y*37)%256:128,b=scenario==4?(255-pos+y*13)%256:192;p.push_back({std::uint8_t(r),std::uint8_t(g),std::uint8_t(b),std::uint8_t(a)});}
  auto original=p;auto got=quantizePalette(p,width,height,256,PaletteFormat::Png8,float(diffusion),bool(serp));auto ref=quantizePaletteUncached(p,width,height,256,PaletteFormat::Png8,float(diffusion),bool(serp),{});
  require(p==original,"input modified");require(got.palette==ref.palette,"comparison palette changed");require(got.indices.size()==p.size()&&ref.indices.size()==p.size(),"index count");
  auto a=summarize(p,got,ref),b=summarize(p,ref,ref);
  std::printf("scenario=%d reverse=%d serpentine=%d diffusion=%d palette=%zu cached_mae=%.4f exact_mae=%.4f cached_bias=%.4f exact_bias=%.4f max=%d/%d differing_alpha=%d opaque_changed=%d/%d exact_opaque_changed=%d\n",scenario,reverse,serp,diffusion,got.palette.size(),a.mae,b.mae,a.bias,b.bias,a.maxError,b.maxError,a.changed,a.opaqueBad,a.opaque,b.opaqueBad);
  if(scenario==0&&!reverse&&!serp&&!diffusion){std::printf("gradient_palette_alpha=");for(auto c:got.palette)std::printf("%u,",unsigned(c.a));std::printf("\n");for(int x:{0,1,2,15,16,31,32,127,128,239,240,254,255})std::printf("alpha=%d cached=%u exact=%u cached_index=%u exact_index=%u\n",x,unsigned(got.palette[got.indices[x]].a),unsigned(ref.palette[ref.indices[x]].a),unsigned(got.indices[x]),unsigned(ref.indices[x]));}
  if(scenario==2)require(a.opaqueBad==0&&b.opaqueBad==0,"opaque-only changed alpha");
 }
 return 0;
 }catch(const std::exception& e){std::fprintf(stderr,"Q01 diagnosis: %s\n",e.what());return 1;}}

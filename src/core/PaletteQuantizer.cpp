#include "PaletteQuantizer.h"
#include "BackgroundJob.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <random>
#include <stdexcept>
namespace aldibas { namespace {
using V=std::array<float,4>;
constexpr float alphaWeight=1.2f;
const auto& srgbLut(){static const auto v=[] {std::array<float,256> t{};for(int i=0;i<256;++i){float x=i/255.f;t[i]=x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);}return t;}();return v;}
float root(float x){static const auto t=[] {std::array<float,4097> a{};for(size_t i=0;i<a.size();++i)a[i]=std::cbrt(float(i)/4096.f);return a;}();x=std::clamp(x,0.f,1.f)*4096.f;int i=std::min(int(x),4095);return t[i]+(t[i+1]-t[i])*(x-i);}
V lab(float r,float g,float b,float a){float l=root(.4122214708f*r+.5363325363f*g+.0514459929f*b),m=root(.2119034982f*r+.6806995451f*g+.1073969566f*b),s=root(.0883024619f*r+.2817188376f*g+.6299787005f*b);return {.2104542553f*l+.7936177850f*m-.0040720468f*s,1.9779984951f*l-2.4285922050f*m+.4505937099f*s,.0259040371f*l+.7827717662f*m-.8086757660f*s,alphaWeight*a};}
float linearToSrgb(float x){x=std::clamp(x,0.f,1.f);return x<=.0031308f?12.92f*x:1.055f*std::pow(x,1.f/2.4f)-.055f;}
std::uint8_t byte(float x){return std::uint8_t(std::clamp(int(std::lround(x*255.f)),0,255));}
V toLab(Rgba8 p,bool png){const auto& t=srgbLut();return lab(t[p.r],t[p.g],t[p.b],png?p.a/255.f:1.f);}
Rgba8 fromLab(const V& q,bool png){float l=q[0]+.3963377774f*q[1]+.2158037573f*q[2],m=q[0]-.1055613458f*q[1]-.0638541728f*q[2],s=q[0]-.0894841775f*q[1]-1.2914855480f*q[2];l=l*l*l;m=m*m*m;s=s*s*s;return {byte(linearToSrgb(4.0767416621f*l-3.3077115913f*m+.2309699292f*s)),byte(linearToSrgb(-1.2684380046f*l+2.6097574011f*m-.3413193965f*s)),byte(linearToSrgb(-.0041960863f*l-.7034186147f*m+1.7076147010f*s)),png?std::max<std::uint8_t>(1,byte(q[3]/alphaWeight)):std::uint8_t(255)};}
float distance(const V& a,const V& b,bool png){float d=0;for(int i=0;i<(png?4:3);++i){float t=a[i]-b[i];d+=t*t;}return d;}
unsigned key(Rgba8 p,bool png){return png?(unsigned(p.r>>3)<<13)|(unsigned(p.g>>3)<<8)|(unsigned(p.b>>4)<<4)|(p.a>>4):(unsigned(p.r>>2)<<12)|(unsigned(p.g>>2)<<6)|(p.b>>2);}
struct Bin {std::uint64_t count{},r{},g{},b{},a{};};
struct Sample {V value;std::uint64_t weight;Rgba8 color;};
bool transparent(Rgba8 p,bool png){return png?p.a==0:p.a<128;}
}
static std::vector<Rgba8> buildPaletteImpl(std::span<const Rgba8> pixels,int colors,PaletteFormat format,std::stop_token stop){
 checkCancellation(stop);
 colors=std::clamp(colors,2,256);bool png=format==PaletteFormat::Png8;
 std::vector<Bin> bins(1u<<18);std::vector<std::uint32_t> active;bool hasTransparent=false;
 size_t scanned=0;for(auto p:pixels){if((scanned++ & 4095)==0)checkCancellation(stop);if(transparent(p,png)){hasTransparent=true;continue;}auto k=key(p,png);auto& b=bins[k];if(!b.count)active.push_back(k);++b.count;b.r+=p.r;b.g+=p.g;b.b+=p.b;b.a+=p.a;}
 std::vector<Rgba8> result;if(hasTransparent)result.push_back({0,0,0,0});if(active.empty())return result;
 std::vector<Sample> samples;samples.reserve(active.size());for(auto k:active){auto& b=bins[k];auto avg=[&](std::uint64_t n){return std::uint8_t((n+b.count/2)/b.count);};Rgba8 p{avg(b.r),avg(b.g),avg(b.b),png?avg(b.a):std::uint8_t(255)};samples.push_back({toLab(p,png),b.count,p});}
 bins.clear();bins.shrink_to_fit();int k=std::min<int>(colors-int(hasTransparent),int(samples.size()));std::vector<Rgba8> palette;
 if(int(samples.size())<=k){for(auto& s:samples)palette.push_back(s.color);}else{
  std::mt19937_64 rng(42);std::vector<V> centers;centers.reserve(k);std::vector<double> weights(samples.size());std::vector<float> nearest(samples.size(),std::numeric_limits<float>::infinity());
  for(int c=0;c<k;++c){checkCancellation(stop);for(size_t i=0;i<samples.size();++i)weights[i]=double(samples[i].weight)*(c?nearest[i]:1.0);double total=std::accumulate(weights.begin(),weights.end(),0.0);if(total<=0)break;double pick=std::generate_canonical<double,53>(rng)*total;size_t idx=0;while(idx+1<weights.size()&&pick>=weights[idx]){pick-=weights[idx];++idx;}centers.push_back(samples[idx].value);for(size_t i=0;i<samples.size();++i)nearest[i]=std::min(nearest[i],distance(samples[i].value,centers.back(),png));}
  std::vector<int> assignment(samples.size(),-1);for(int iter=0;iter<20;++iter){checkCancellation(stop);std::vector<std::array<double,4>> sums(centers.size());std::vector<std::uint64_t> counts(centers.size());bool changed=false;for(size_t i=0;i<samples.size();++i){if((i&4095)==0)checkCancellation(stop);int best=0;float d=distance(samples[i].value,centers[0],png);for(int j=1;j<int(centers.size());++j){float v=distance(samples[i].value,centers[j],png);if(v<d){d=v;best=j;}}changed|=assignment[i]!=best;assignment[i]=best;counts[best]+=samples[i].weight;for(int n=0;n<4;++n)sums[best][n]+=double(samples[i].value[n])*samples[i].weight;}for(size_t j=0;j<centers.size();++j)if(counts[j])for(int n=0;n<4;++n)centers[j][n]=float(sums[j][n]/counts[j]);if(!changed)break;}
  for(auto& c:centers)palette.push_back(fromLab(c,png));
 }
 std::stable_sort(palette.begin(),palette.end(),[&](auto a,auto b){return toLab(a,png)[0]<toLab(b,png)[0];});
 result.insert(result.end(),palette.begin(),palette.end());
 return result;
}
static std::vector<std::uint8_t> mapPaletteImpl(std::span<const Rgba8> pixels,int width,int height,
    std::span<const Rgba8> palette,PaletteFormat format,float strength,bool serpentine,std::stop_token stop){
 checkCancellation(stop);
 if(width<=0||height<=0||size_t(width)>std::numeric_limits<size_t>::max()/size_t(height)||pixels.size()!=size_t(width)*size_t(height))throw std::invalid_argument("invalid palette image dimensions");
 if(!std::isfinite(strength)||palette.empty()||palette.size()>256)throw std::invalid_argument("invalid palette or dither strength");
 strength=std::clamp(strength,0.f,1.f);
 const bool png=format==PaletteFormat::Png8,hasTransparent=palette.front().a==0;
 PaletteResult result{{palette.begin(),palette.end()},std::vector<std::uint8_t>(pixels.size())};
 if(hasTransparent && palette.size()==1)return result.indices;
 std::vector<V> labs,linear;for(auto p:result.palette){labs.push_back(toLab(p,png));float a=p.a/255.f;auto& t=srgbLut();linear.push_back({t[p.r]*(png?a:1),t[p.g]*(png?a:1),t[p.b]*(png?a:1),a});}
 std::vector<std::int16_t> cache(1u<<18,-1);std::vector<V> current(size_t(width)+2),next(size_t(width)+2);int first=hasTransparent?1:0;
 for(int y=0;y<height;++y){checkCancellation(stop);int dir=serpentine&&(y&1)?-1:1;for(int x=dir==1?0:width-1;x>=0&&x<width;x+=dir){size_t pos=size_t(y)*width+x;auto p=pixels[pos];if(hasTransparent&&transparent(p,png)){result.indices[pos]=0;continue;}float a=png?p.a/255.f:1;auto& t=srgbLut();V v{t[p.r]*(png?a:1),t[p.g]*(png?a:1),t[p.b]*(png?a:1),a};for(int c=0;c<(png?4:3);++c)v[c]+=current[size_t(x)+1][c];v[3]=png?std::clamp(v[3],0.f,1.f):1.f;for(int c=0;c<3;++c)v[c]=std::clamp(v[c],0.f,png?v[3]:1.f);
  int chosen=first;if(png&&v[3]<=1.f/255.f){if(hasTransparent)chosen=0;else for(int j=1;j<int(result.palette.size());++j)if(result.palette[j].a<result.palette[chosen].a)chosen=j;}else{float divisor=png?v[3]:1.f;float r=v[0]/divisor,g=v[1]/divisor,b=v[2]/divisor;Rgba8 ck{byte(linearToSrgb(r)),byte(linearToSrgb(g)),byte(linearToSrgb(b)),byte(v[3])};unsigned id=key(ck,png);if(cache[id]>=0)chosen=cache[id];else{auto q=lab(r,g,b,v[3]);auto begin=labs.begin()+first;int mid=int(std::lower_bound(begin,labs.end(),q[0],[](const V& c,float l){return c[0]<l;})-labs.begin());float best=std::numeric_limits<float>::infinity();for(int d:{-1,1})for(int j=d<0?mid-1:mid;j>=first&&j<int(labs.size());j+=d){float dl=labs[j][0]-q[0];if(dl*dl>=best)break;float dist=distance(q,labs[j],png);if(dist<best){best=dist;chosen=j;}}cache[id]=std::int16_t(chosen);}}
  result.indices[pos]=std::uint8_t(chosen);if(strength==0)continue;struct Neighbor{int x,y,w;};Neighbor neighbors[]{{x+dir,y,7},{x-dir,y+1,3},{x,y+1,5},{x+dir,y+1,1}};int total=0;for(auto n:neighbors)if(n.x>=0&&n.x<width&&n.y<height&&!transparent(pixels[size_t(n.y)*width+n.x],png))total+=n.w;if(!total)continue;for(auto n:neighbors)if(n.x>=0&&n.x<width&&n.y<height&&!transparent(pixels[size_t(n.y)*width+n.x],png)){auto& dst=(n.y==y?current:next)[size_t(n.x)+1];for(int c=0;c<(png?4:3);++c)dst[c]+=(v[c]-linear[chosen][c])*strength*float(n.w)/total;}
 }current.swap(next);std::fill(next.begin(),next.end(),V{});}return result.indices;
}
#ifndef quantizePalette
std::vector<Rgba8> buildPalette(std::span<const Rgba8> pixels,int colors,PaletteFormat format,std::stop_token stop) {
    return buildPaletteImpl(pixels,colors,format,stop);
}
std::vector<std::uint8_t> mapPalette(std::span<const Rgba8> pixels,int width,int height,
    std::span<const Rgba8> palette,PaletteFormat format,float strength,bool serpentine,std::stop_token stop) {
    return mapPaletteImpl(pixels,width,height,palette,format,strength,serpentine,stop);
}
#endif
PaletteResult quantizePalette(std::span<const Rgba8> pixels,int width,int height,int colors,PaletteFormat format,float strength,bool serpentine,std::stop_token stop){
 auto palette=buildPaletteImpl(pixels,colors,format,stop);
 auto indices=mapPaletteImpl(pixels,width,height,palette,format,strength,serpentine,stop);
 return {std::move(palette),std::move(indices)};
}
}

#include "core/PaletteQuantizer.h"
#include <windows.h>
#include <psapi.h>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
namespace aldibas {
PaletteResult quantizePaletteCandidateAlphaPruned(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
void q01ProfileMark(int phase){static std::chrono::steady_clock::time_point last;auto now=std::chrono::steady_clock::now();if(phase)std::printf("phase_%d=%.6f\n",phase-1,std::chrono::duration<double>(now-last).count());last=now;}
PaletteResult quantizePaletteProfile_baseline(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteProfile_adaptive_untagged(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteProfile_adaptive(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteCandidateCapped(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteCandidateMinimal(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteCandidateAdaptiveFast(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
PaletteResult quantizePaletteCandidateAdaptive(std::span<const Rgba8>,int,int,int,PaletteFormat,float,bool,std::stop_token);
}
using namespace aldibas;
std::uint64_t hash(std::span<const Rgba8> pixels){std::uint64_t h=1469598103934665603ull;for(auto p:pixels)for(auto v:{p.r,p.g,p.b,p.a}){h^=v;h*=1099511628211ull;}return h;}
int main(int argc,char** argv){
 if(argc!=3)return 2;const int mode=std::atoi(argv[1]),width=std::atoi(argv[2]);if(mode<0||mode>8||(width!=3840&&width!=7680))return 2;
 const int height=width*9/16;std::vector<Rgba8> pixels(size_t(width)*height);std::uint32_t state=12345;
 for(auto& p:pixels){auto rnd=[&](){state=1664525u*state+1013904223u;return std::uint8_t(state>>24);};p={rnd(),rnd(),rnd(),rnd()};if(p.a<13)p.a=0;else if(p.a>=192)p.a=255;}
 const auto before=hash(pixels);PROCESS_MEMORY_COUNTERS_EX memory{};memory.cb=sizeof(memory);if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory)))return 3;auto baseline=memory.PrivateUsage;
 const auto start=std::chrono::steady_clock::now();PaletteResult result;
 if(mode==0)result=quantizePalette(pixels,width,height,256,PaletteFormat::Png8,1.f,true);
 else if(mode==1)result=quantizePaletteCandidateCapped(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else if(mode==2)result=quantizePaletteCandidateMinimal(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else if(mode==3)result=quantizePaletteCandidateAdaptive(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else if(mode==4)result=quantizePaletteCandidateAdaptiveFast(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else if(mode==5)result=quantizePaletteProfile_baseline(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else if(mode==6)result=quantizePaletteProfile_adaptive(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else if(mode==7)result=quantizePaletteProfile_adaptive_untagged(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 else result=quantizePaletteCandidateAlphaPruned(pixels,width,height,256,PaletteFormat::Png8,1.f,true,{});
 const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
 if(!GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory)))return 3;
 if(result.indices.size()!=pixels.size())return 4;
 std::uint64_t digest=hash(result.palette);for(auto i:result.indices){digest^=i;digest*=1099511628211ull;}
 size_t transparentBad=0,opaqueBad=0,opaque=0,invalid=0;for(size_t i=0;i<pixels.size();++i){auto idx=result.indices[i];if(idx>=result.palette.size()){++invalid;continue;}auto a=result.palette[idx].a;transparentBad+=pixels[i].a==0&&a!=0;opaque+=pixels[i].a==255;opaqueBad+=pixels[i].a==255&&a!=255;}
 std::printf("mode=%d width=%d height=%d seconds=%.4f baseline_private=%llu peak_commit=%llu palette=%zu opaque=%zu opaque_bad=%zu transparent_bad=%zu invalid=%zu hash=%llu output_hash=%llu\n",mode,width,height,seconds,(unsigned long long)baseline,(unsigned long long)memory.PeakPagefileUsage,result.palette.size(),opaque,opaqueBad,transparentBad,invalid,(unsigned long long)before,(unsigned long long)digest);
 return hash(pixels)!=before||result.indices.size()!=pixels.size()||result.palette.size()>256||invalid||transparentBad||((mode!=0&&mode!=5)&&opaqueBad)?1:0;
}

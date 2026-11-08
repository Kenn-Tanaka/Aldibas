#include "core/PaletteQuantizer.h"
#include "core/BackgroundJob.h"
#include <cstdio>
#include <stdexcept>
#include <vector>
using namespace aldibas;
void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
int main(){try{
 for(auto mode:{PaletteFormat::Gif,PaletteFormat::Png8}){
  std::vector<Rgba8> p(12,{80,100,120,0});auto a=quantizePalette(p,4,3,2,mode);check(a.palette==std::vector<Rgba8>{{0,0,0,0}}&&a.indices==std::vector<std::uint8_t>(12,0),"all transparent");
  p={{0,0,0,0},{0,0,0,255},{255,255,255,255},{255,0,0,127},{0,255,0,128},{0,0,255,1}};a=quantizePalette(p,3,2,2,mode,0);check(a.palette.size()==2&&a.palette[0]==Rgba8{0,0,0,0},"two colors");for(size_t i=0;i<p.size();++i){bool t=mode==PaletteFormat::Gif?p[i].a<128:p[i].a<=1;check((a.indices[i]==0)==t,"transparency isolation");}
  p={{0,0,0,255},{255,255,255,255}};a=quantizePalette(p,2,1,256,mode,0);check(a.palette.size()==2&&a.palette[a.indices[0]]==p[0]&&a.palette[a.indices[1]]==p[1],"black and white");
  p.clear();for(int i=0;i<256;++i)p.push_back({std::uint8_t(i),std::uint8_t(255-i),std::uint8_t(i*7),std::uint8_t(mode==PaletteFormat::Gif?255:i)});a=quantizePalette(p,16,16,16,mode,1,true);auto b=quantizePalette(p,16,16,16,mode,1,true);check(a.palette==b.palette&&a.indices==b.indices&&a.palette.size()<=16,"determinism");for(auto idx:a.indices)check(idx<a.palette.size(),"index range");
 }
 std::stop_source stop;stop.request_stop();bool canceled=false;try{std::vector<Rgba8> input(16,{1,2,3,255});quantizePalette(input,4,4,2,PaletteFormat::Png8,1,true,stop.get_token());}catch(const OperationCancelled&){canceled=true;}check(canceled,"pre-canceled reduction");
 bool rejected=false;try{std::vector<Rgba8> p;quantizePalette(p,0,1,2,PaletteFormat::Gif);}catch(const std::invalid_argument&){rejected=true;}check(rejected,"invalid dimensions");return 0;
 }catch(const std::exception& e){std::fprintf(stderr,"%s\n",e.what());return 1;}}

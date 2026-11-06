// Optional evaluation CLI; external photographs are never required by CTest.
#include "io/WicImageIO.h"
#include <chrono>
#include <cstdio>
using namespace aldibas;
uint64_t hash(const std::vector<uint8_t>& b){uint64_t h=14695981039346656037ull;for(auto x:b){h^=x;h*=1099511628211ull;}return h;}
int wmain(int argc,wchar_t** argv){if(argc!=6||FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;try{
    WicImageIO io;auto source=io.load(argv[1]);const auto before=hash(source.buffer.pixels);JpegOptions jpeg;jpeg.quality=_wtoi(argv[3]);WebPOptions webp;webp.quality=_wtoi(argv[3]);webp.method=_wtoi(argv[4]);webp.lossless=_wtoi(argv[5])!=0;
    const auto start=std::chrono::steady_clock::now();io.save(argv[2],source,false,jpeg,1,webp);const auto end=std::chrono::steady_clock::now();auto decoded=io.load(argv[2]);
    if(hash(source.buffer.pixels)!=before||decoded.buffer.width!=source.buffer.width||decoded.buffer.height!=source.buffer.height||decoded.icc!=source.icc)throw std::runtime_error("natural save original/metadata mismatch");
    if(isWebPPath(argv[2])&&webp.lossless&&source.buffer.depth==8&&decoded.buffer.pixels!=source.buffer.pixels)throw std::runtime_error("lossless natural image mismatch");
    printf("{\"width\":%d,\"height\":%d,\"encode_ms\":%.3f,\"bytes\":%llu}\n",source.buffer.width,source.buffer.height,std::chrono::duration<double,std::milli>(end-start).count(),static_cast<unsigned long long>(std::filesystem::file_size(argv[2])));
    CoUninitialize();return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}}

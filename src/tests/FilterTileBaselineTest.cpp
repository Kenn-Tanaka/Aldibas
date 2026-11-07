#include "gfx/Canvas.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <type_traits>
namespace aldibas {struct HighPrecisionDisplayTestAccess {
    static const auto& tiles(const Canvas& c){return c.tiles_;}
    static const auto& filtered(const Canvas& c){return c.filterTiles_;}
    static int side(const Canvas& c){return int(std::min(1024u,c.context_->GetMaximumBitmapSize()));}
};}
using namespace aldibas;
int wmain(int argc,wchar_t**){
    if(FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)))return 2;
    try{
        constexpr int width=7680,height=4320;auto window=CreateWindowExW(0,L"STATIC",L"tile measurement",WS_POPUP,0,0,1920,1080,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);if(!window)throw std::runtime_error("window");
        {PngImage source{ImageBuffer(width,height,8),false,{}};for(int y=0;y<height;++y){auto* p=source.buffer.row(y);for(int x=0;x<width;++x,p+=4){p[0]=BYTE(x+y);p[1]=BYTE(x*3+y);p[2]=BYTE(x+y*3);p[3]=255;}}
        PngImage patch{ImageBuffer(100,100,8),false,{}};std::memset(patch.buffer.pixels.data(),255,patch.buffer.pixels.size());
        Rect region{3000,2000,3100,2100};View view;view.fit(source.buffer,1920,1080);Canvas canvas;WicImageIO io([](HMONITOR){return MonitorProfile{};});
        canvas.draw(window,io,source,view,{});auto& base=HighPrecisionDisplayTestAccess::tiles(canvas);if(base.empty())throw std::runtime_error("no tiles");
        const auto side=HighPrecisionDisplayTestAccess::side(canvas);size_t outside{},inside{};
        for(const auto& [key,tile]:base){int l=key.first*side,t=key.second*side,r=std::min(l+side,width),b=std::min(t+side,height);if(l<region.right && r>region.left && t<region.bottom && b>region.top)++inside;else ++outside;}
        std::decay_t<decltype(base)> sourceTiles;if(argc>1)sourceTiles=base;
        for(int i=0;i<3;++i){if(argc>1)canvas.invalidateFilterPreview();else canvas.clearImage();auto begin=std::chrono::steady_clock::now();canvas.draw(window,io,source,view,{}, {},{},0,0,{}, {},{},false,-1,nullptr,{}, {},-1,&patch,DisplayChannel::Normal,region);auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
            const auto& current=HighPrecisionDisplayTestAccess::tiles(canvas);const auto& filtered=HighPrecisionDisplayTestAccess::filtered(canvas);if(filtered.size()!=inside)throw std::runtime_error("affected tile count changed");unsigned long long uploaded{};size_t unchanged{};
            for(auto& [key,tile]:filtered){auto size=tile->GetPixelSize();uploaded+=uint64_t(size.width)*size.height*8;}
            if(argc>1){for(auto& [key,tile]:sourceTiles){auto found=current.find(key);if(found!=current.end() && found->second.Get()==tile.Get())++unchanged;}if(unchanged!=outside)throw std::runtime_error("unaffected source tile replaced");}
            else {for(auto& [key,tile]:current){auto size=tile->GetPixelSize();uploaded+=uint64_t(size.width)*size.height*8;}}
            printf("generation=%d visible_tiles=%zu affected_tiles=%zu unaffected_tiles_reuploaded=%zu uploaded_bytes=%llu elapsed_ms=%.3f\n",i+1,inside+outside,inside,argc>1?size_t(0):outside,uploaded,elapsed);}
        }DestroyWindow(window);CoUninitialize();return 0;
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());CoUninitialize();return 1;}
}

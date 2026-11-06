#include "gfx/Canvas.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>

using namespace aldibas;

int main(int argc, char**) {
    try {
        ComPtr<ID3D11Device> d3d;
        check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,&d3d,nullptr,nullptr),"WARP device");
        ComPtr<IDXGIDevice> dxgi;
        check(d3d.As(&dxgi),"DXGI device");
        ComPtr<ID2D1Device> device;
        check(D2D1CreateDevice(dxgi.Get(),nullptr,&device),"D2D device");
        ComPtr<ID2D1DeviceContext> context;
        check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&context),"D2D context");
        context->SetDpi(96,96);
        for (float scale : {0.19f,0.3333f,0.65f,1.f,1.25f}) for (BYTE alpha : {BYTE(128),BYTE(255)}) {
            View view{3.3f,4.7f,scale};
            const int width=2051,height=2049;
            const auto size=D2D1::SizeU(UINT(std::ceil(width*scale))+12,UINT(std::ceil(height*scale))+12);
            auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
            ComPtr<ID2D1Bitmap1> target;
            check(context->CreateBitmap(size,nullptr,0,props,&target),"target");
            context->SetTarget(target.Get());
            context->BeginDraw();
            context->Clear(D2D1::ColorF(D2D1::ColorF::White));
            for (int y=0;y<height;y+=1024) for (int x=0;x<width;x+=1024) {
                Rect rect{x,y,std::min(x+1024,width),std::min(y+1024,height)};
                std::vector<BYTE> pixels(std::size_t(rect.width())*rect.height()*4);
                for (std::size_t p=0;p<pixels.size();p+=4) {
                    pixels[p]=32; pixels[p+1]=48; pixels[p+2]=64; pixels[p+3]=alpha;
                }
                auto sourceProps=props; sourceProps.bitmapOptions=D2D1_BITMAP_OPTIONS_NONE;
                ComPtr<ID2D1Bitmap1> tile;
                check(context->CreateBitmap(D2D1::SizeU(rect.width(),rect.height()),pixels.data(),rect.width()*4,sourceProps,&tile),"tile");
                auto dest=view.tileBounds(rect);
                // Optional reproduction of the previous fractional-edge renderer.
                if (argc>1) dest=D2D1::RectF(view.x+x*scale,view.y+y*scale,
                    view.x+rect.right*scale,view.y+rect.bottom*scale);
                context->DrawBitmap(tile.Get(),dest,1,D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
            }
            check(context->EndDraw(),"render");
            context->SetTarget(nullptr);
            props.bitmapOptions=D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
            ComPtr<ID2D1Bitmap1> readback;
            check(context->CreateBitmap(size,nullptr,0,props,&readback),"readback");
            check(readback->CopyFromBitmap(nullptr,target.Get(),nullptr),"copy");
            D2D1_MAPPED_RECT mapped{};
            check(readback->Map(D2D1_MAP_OPTIONS_READ,&mapped),"map");
            const auto* reference=mapped.bits+10*mapped.pitch+10*4;
            bool uniform=true;
            const auto bounds=view.tileBounds({0,0,width,height});
            for (int y=int(bounds.top)+1;y<int(bounds.bottom)-1;++y)
                for (int x=int(bounds.left)+1;x<int(bounds.right)-1;++x)
                    for (int c=0;c<4;++c)
                        if (std::abs(int(mapped.bits[y*mapped.pitch+x*4+c])-int(reference[c]))>1) uniform=false;
            check(readback->Unmap(),"unmap");
            if (!uniform) {
                std::fprintf(stderr,"tile seam: scale=%g alpha=%u\n",scale,unsigned(alpha));
                return 1;
            }
        }
        std::puts("tile rendering: 5 scales, opaque and translucent passed");
        return 0;
    } catch (const std::exception& ex) { std::fprintf(stderr,"%s\n",ex.what()); return 1; }
}

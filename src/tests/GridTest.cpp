#include "gfx/Grid.h"
#include "io/WicImageIO.h"
#include <d3d11.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace aldibas;
namespace {
void require(bool v,const char* text) {if(!v) throw std::runtime_error(text);}
void geometry() {
    GridSettings s;
    require(gridLayout(s,{0,0,100,100},0,0,1,100,100).vertical.empty(),"default grid is not off");
    s.enabled=true; s.spacingX=10; s.spacingY=20;
    auto a=gridLayout(s,{0,0,200,200},3.3f,4.7f,1,100,100);
    require(a.vertical.front()==13.5f && a.horizontal.front()==24.5f,"image origin/spacing/snap");
    auto panned=gridLayout(s,{0,0,200,200},-7.7f,-15.3f,1,100,100);
    require(panned.vertical.front()==2.5f && panned.horizontal.front()==4.5f,"pan anchor");
    auto zoomedOut=gridLayout(s,{0,0,2000,2000},3.3f,4.7f,.1f,100,100);
    require(zoomedOut.vertical.front()==11.5f && zoomedOut.horizontal.front()==12.5f,"zoom/density suppression");
    for(auto lines:{zoomedOut.vertical,zoomedOut.horizontal}) for(size_t i=1;i<lines.size();++i) require(lines[i]-lines[i-1]>=8,"dense grid");
    s.spacingX=s.spacingY=8;
    auto expanded=gridLayout(s,{-16,-16,16,16},20,20,1,64,64);
    require(expanded.vertical==std::vector<float>({12.5f,20.5f,28.5f}) && expanded.clip.left==4,"negative composite extent/origin");
    s.spacingX=s.spacingY=1;
    auto large=gridLayout(s,{0,0,100000000,100000000},-17.3f,-9.6f,.00001f,320,240);
    require(large.vertical.size()<=41 && large.horizontal.size()<=31,"large image work is unbounded");
    require(gridLayout(s,{0,0,100,100},1000,1000,1,100,100).vertical.empty(),"outside image");
    require(gridLayout(s,{0,0,100,100},0,0,std::numeric_limits<float>::quiet_NaN(),100,100).vertical.empty(),"invalid view");
    s.opacity=0; require(gridLayout(s,{0,0,100,100},0,0,1,100,100).horizontal.empty(),"zero opacity");
}
void raster() {
    ComPtr<ID3D11Device> d3d; check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,nullptr,0,D3D11_SDK_VERSION,&d3d,nullptr,nullptr),"WARP");
    ComPtr<IDXGIDevice> dxgi; check(d3d.As(&dxgi),"DXGI");
    ComPtr<ID2D1Device> device; check(D2D1CreateDevice(dxgi.Get(),nullptr,&device),"D2D");
    ComPtr<ID2D1DeviceContext> context; check(device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&context),"context");
    context->SetDpi(96,96);
    auto properties=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED),96,96);
    ComPtr<ID2D1Bitmap1> target; check(context->CreateBitmap({64,64},nullptr,0,properties,&target),"target");
    ComPtr<ID2D1SolidColorBrush> brush; check(context->CreateSolidColorBrush(D2D1::ColorF(0),&brush),"brush");
    for(bool enabled:{false,true}) {
        GridSettings s; s.enabled=enabled; s.spacingX=s.spacingY=12; s.color={255,0,0}; s.opacity=50;
        const auto layout=gridLayout(s,{0,0,48,48},8,8,1,64,64);
        context->SetTarget(target.Get()); context->BeginDraw();
        context->Clear(D2D1::ColorF(0x0000ff)); brush->SetColor(D2D1::ColorF(0));
        context->FillRectangle({8,8,56,56},brush.Get());
        drawGrid(*context.Get(),*brush.Get(),s,layout);
        require(context->GetAntialiasMode()==D2D1_ANTIALIAS_MODE_PER_PRIMITIVE && brush->GetColor().r==0,"drawing state not restored");
        check(context->EndDraw(),"draw"); context->SetTarget(nullptr);
        properties.bitmapOptions=D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        ComPtr<ID2D1Bitmap1> readback; check(context->CreateBitmap({64,64},nullptr,0,properties,&readback),"readback");
        check(readback->CopyFromBitmap(nullptr,target.Get(),nullptr),"copy");
        D2D1_MAPPED_RECT mapped{}; check(readback->Map(D2D1_MAP_OPTIONS_READ,&mapped),"map");
        auto rgb=[&](int x,int y,int c){return mapped.bits[y*mapped.pitch+x*4+2-c];};
        require(rgb(20,7,2)==255 && rgb(20,56,2)==255 && rgb(7,20,2)==255,"grid outside image");
        require(rgb(19,16,0)==0 && rgb(21,16,0)==0,"line wider than one pixel");
        require(std::abs(int(rgb(20,16,0))-(enabled?128:0))<=1 && rgb(20,16,2)==0,"color/opacity/on/off");
        check(readback->Unmap(),"unmap");
    }
}
}
int main() {try {geometry(); raster(); std::puts("grid geometry and raster passed"); return 0;} catch(const std::exception& ex) {std::fprintf(stderr,"%s\n",ex.what()); return 1;}}

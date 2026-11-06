#pragma once
#include "io/WicImageIO.h"
#include <d3d11.h>
#include <dxgi1_2.h>

namespace aldibas {
// Cached command list restores D2D's immediate-context state after the final pass.
class ScreenResolve {
public:
    void initialize(ID3D11Device* device);
    void resize(IDXGISwapChain1* swap);
    void releaseSize();
    void reset();
    IDXGISurface* surface()const{return surface_.Get();}
    void execute();
private:
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> immediate_;
    ComPtr<ID3D11VertexShader> vertex_;
    ComPtr<ID3D11PixelShader> pixel_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<IDXGISurface> surface_;
    ComPtr<ID3D11CommandList> commands_;
};
}

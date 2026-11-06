#include "ScreenResolve.h"
#include "ScreenVertex.h"
#include "ScreenPixel.h"

namespace aldibas {
void ScreenResolve::initialize(ID3D11Device* device) {
    device_=device;device_->GetImmediateContext(&immediate_);
    check(device_->CreateVertexShader(ScreenVertex,sizeof(ScreenVertex),nullptr,&vertex_),"最終表示の頂点処理を作成できません。");
    check(device_->CreatePixelShader(ScreenPixel,sizeof(ScreenPixel),nullptr,&pixel_),"最終表示の量子化処理を作成できません。");
    D3D11_RASTERIZER_DESC desc{};desc.FillMode=D3D11_FILL_SOLID;desc.CullMode=D3D11_CULL_NONE;desc.DepthClipEnable=TRUE;
    check(device_->CreateRasterizerState(&desc,&raster_),"最終表示の描画状態を作成できません。");
}
void ScreenResolve::releaseSize(){commands_.Reset();surface_.Reset();}
void ScreenResolve::reset(){releaseSize();raster_.Reset();pixel_.Reset();vertex_.Reset();immediate_.Reset();device_.Reset();}
void ScreenResolve::resize(IDXGISwapChain1* swap) {
    releaseSize();
    ComPtr<ID3D11Texture2D> back;
    check(swap->GetBuffer(0,IID_PPV_ARGS(&back)),"最終表示面を取得できません。");
    D3D11_TEXTURE2D_DESC desc{};back->GetDesc(&desc);
    desc.Format=DXGI_FORMAT_R16G16B16A16_UNORM;desc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    check(device_->CreateTexture2D(&desc,nullptr,&texture),"16bit表示面を作成できません。");
    check(texture.As(&surface_),"16bit表示面を取得できません。");
    ComPtr<ID3D11ShaderResourceView> input;ComPtr<ID3D11RenderTargetView> output;
    check(device_->CreateShaderResourceView(texture.Get(),nullptr,&input),"16bit表示面を参照できません。");
    check(device_->CreateRenderTargetView(back.Get(),nullptr,&output),"最終表示面を設定できません。");
    ComPtr<ID3D11DeviceContext> deferred;
    check(device_->CreateDeferredContext(0,&deferred),"最終表示のコマンドを作成できません。");
    const D3D11_VIEWPORT viewport{0,0,float(desc.Width),float(desc.Height),0,1};
    deferred->RSSetViewports(1,&viewport);deferred->RSSetState(raster_.Get());
    deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    deferred->VSSetShader(vertex_.Get(),nullptr,0);deferred->PSSetShader(pixel_.Get(),nullptr,0);
    auto* rtv=output.Get();deferred->OMSetRenderTargets(1,&rtv,nullptr);
    auto* srv=input.Get();deferred->PSSetShaderResources(0,1,&srv);
    deferred->Draw(3,0);
    check(deferred->FinishCommandList(FALSE,&commands_),"最終表示のコマンドを確定できません。");
}
void ScreenResolve::execute(){immediate_->ExecuteCommandList(commands_.Get(),TRUE);}
}

// Exercise the exact DXBC used by the GRE R4 lens. Readback is test-only.
#define NOMINMAX
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
namespace code {
#include "GammaPostR4.bytecode.h"
}
using Microsoft::WRL::ComPtr;
using Row=std::array<float,4>;
static void check(HRESULT hr){assert(SUCCEEDED(hr));}
int main(){
    ComPtr<ID3D11Device> gpu;
    ComPtr<ID3D11DeviceContext> ctx;
    check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
        D3D11_SDK_VERSION,&gpu,nullptr,&ctx));
    ComPtr<ID3D11ComputeShader> cs;
    check(gpu->CreateComputeShader(code::autofocusCS,sizeof(code::autofocusCS),nullptr,&cs));
    ctx->CSSetShader(cs.Get(),nullptr,0);
    std::array<Row,12> params{};
    D3D11_BUFFER_DESC b={};
    b.ByteWidth=sizeof(params);b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ComPtr<ID3D11Buffer> cb;
    check(gpu->CreateBuffer(&b,nullptr,&cb));
    ctx->CSSetConstantBuffers(0,1,cb.GetAddressOf());
    D3D11_TEXTURE2D_DESC d={};
    d.Width=4;d.Height=d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R32_FLOAT;d.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    ComPtr<ID3D11Texture2D> state,read;
    ComPtr<ID3D11UnorderedAccessView> uav;
    check(gpu->CreateTexture2D(&d,nullptr,&state));
    check(gpu->CreateUnorderedAccessView(state.Get(),nullptr,&uav));
    d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(gpu->CreateTexture2D(&d,nullptr,&read));
    for(unsigned height:{720u,1080u,1440u}){
        // Only the 25 centre samples are accessed. A narrow test image saves VRAM.
        const unsigned width=128;
        params[0]={float(width),float(height),1.f/width,1.f/height};
        params[2]={0,-1,16,0};
        d.Width=width;d.Height=height;d.Usage=D3D11_USAGE_DEFAULT;
        d.CPUAccessFlags=0;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        d.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
        ComPtr<ID3D11Texture2D> positions,mask;
        ComPtr<ID3D11ShaderResourceView> z,weapon;
        check(gpu->CreateTexture2D(&d,nullptr,&positions));
        check(gpu->CreateShaderResourceView(positions.Get(),nullptr,&z));
        d.Format=DXGI_FORMAT_R8_UNORM;
        std::vector<unsigned char> bits(width*height,255);
        D3D11_SUBRESOURCE_DATA data={bits.data(),width,0};
        check(gpu->CreateTexture2D(&d,&data,&mask));
        check(gpu->CreateShaderResourceView(mask.Get(),nullptr,&weapon));
        ctx->CSSetShaderResources(8,1,weapon.GetAddressOf());
        auto scene=[&](float metres,bool branch=false){
            std::vector<Row> pixels(width*height,Row{0,0,metres,0});
            if(branch)for(unsigned y=0;y<height;y++)pixels[y*width+width/2][2]=.35f;
            ctx->UpdateSubresource(positions.Get(),0,nullptr,pixels.data(),width*sizeof(Row),0);
            ctx->CSSetShaderResources(1,1,z.GetAddressOf());
        };
        for(int hz:{30,60,144}){
            params[3]={1.f/hz,0,2,4};
            params[11]={0,0,0,0};
            const float zero[4]={};
            ctx->ClearUnorderedAccessViewFloat(uav.Get(),zero);
            auto run=[&](float seconds){
                ctx->UpdateSubresource(cb.Get(),0,nullptr,params.data(),0,0);
                ctx->CSSetUnorderedAccessViews(0,1,uav.GetAddressOf(),nullptr);
                for(int i=0;i<int(std::round(seconds*hz));i++)ctx->Dispatch(1,1,1);
                ID3D11UnorderedAccessView* none=nullptr;
                ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
                ctx->CopyResource(read.Get(),state.Get());
                D3D11_MAPPED_SUBRESOURCE map{};
                check(ctx->Map(read.Get(),0,D3D11_MAP_READ,0,&map));
                Row lens{};memcpy(lens.data(),map.pData,sizeof(lens));
                ctx->Unmap(read.Get(),0);
                return lens;
            };
            scene(8,true);assert(run(.5f)[1]==0);
            scene(.65f);assert(run(.12f)[1]==0);
            Row focused=run(.56f);
            assert(std::abs(1/focused[0]-.65f)<.01f);
            assert(std::abs(focused[1]*1440.f/height-7)<.1f);
            params[11][1]=1;assert(run(.25f)[1]<.1f);
            params[11]={0,0,0,1};assert(run(.45f)[1]<.1f);
            params[11]={0,0,1,0};assert(run(.45f)[1]<.1f);
            params[11]={0,0,0,0};scene(2.5f);assert(run(.5f)[1]<.1f);
            params[11][0]=1;assert(run(.55f)[1]>1);
            scene(15);assert(run(.7f)[1]<.1f);
            printf("%up %dHz close %.3fm radius %.2fpx dwell, branch, ADS, weapon, motion, inspection and far OK\n",
                height,hz,1/focused[0],focused[1]);
        }
    }
}

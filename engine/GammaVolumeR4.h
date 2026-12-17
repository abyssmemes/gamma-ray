#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#ifndef GAMMA_AIR_API_DEFINED
#include "GammaAirApi.h"
#endif

namespace GammaVolumeR4 {
using Microsoft::WRL::ComPtr;
using GammaAirApi::Row;
struct Params {
    float shadow[16];
    Row camera,sun,air,wind;
    Row low[9],high[9],doors[12],ends[12],walls,puffs[12],media[12];
    void local(const GammaAirApi::Frame& f){
        wind.w=float(f.count);
        memcpy(low,f.low,sizeof low);memcpy(high,f.high,sizeof high);
        memcpy(doors,f.doors,sizeof doors);memcpy(ends,f.ends,sizeof ends);
        walls=f.walls;
        memcpy(puffs,f.p,sizeof puffs);memcpy(media,f.media,sizeof media);
    }
};
static_assert(sizeof(Params)==75*16,"R4 scatter CB layout");
struct Field {
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11ShaderResourceView> read[2];
    ComPtr<ID3D11UnorderedAccessView> write[2];
    ComPtr<ID3D11SamplerState> linear,pcf;
    ComPtr<ID3D11ComputeShader> density,seed,step;
    ComPtr<ID3D11Buffer> constants;
    bool init(ID3D11Device* d){
        if(FAILED(d->CreateDeferredContext(0,&ctx)))return false;
        static const char source[]=
#include "GammaVolumeR4.inc"
        ;
        auto compile=[&](const char* entry,ID3D11ComputeShader** cs){
            ComPtr<ID3DBlob> code,error;
            if(FAILED(D3DCompile(source,sizeof(source)-1,"GammaVolumeR4",nullptr,nullptr,entry,"cs_5_0",
                D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error))){
                if(error)OutputDebugStringA((const char*)error->GetBufferPointer());
                return false;
            }
            return SUCCEEDED(d->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,cs));
        };
        if(!compile("scatterDensityCS",&density)||!compile("scatterSeedCS",&seed)||!compile("scatterStepCS",&step))return false;
        D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof(Params);cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        if(FAILED(d->CreateBuffer(&cb,nullptr,&constants)))return false;
        D3D11_SAMPLER_DESC s{};
        s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;s.MaxLOD=D3D11_FLOAT32_MAX;
        s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;s.ComparisonFunc=D3D11_COMPARISON_NEVER;
        if(FAILED(d->CreateSamplerState(&s,&linear)))return false;
        s.Filter=D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;s.ComparisonFunc=D3D11_COMPARISON_LESS_EQUAL;
        if(FAILED(d->CreateSamplerState(&s,&pcf)))return false;
        D3D11_TEXTURE3D_DESC t{};t.Width=t.Depth=32;t.Height=16;t.MipLevels=1;
        t.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;t.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        for(unsigned i=0;i<2;i++){
            ComPtr<ID3D11Texture3D> volume;
            if(FAILED(d->CreateTexture3D(&t,nullptr,&volume))||
               FAILED(d->CreateShaderResourceView(volume.Get(),nullptr,&read[i]))||
               FAILED(d->CreateUnorderedAccessView(volume.Get(),nullptr,&write[i])))return false;
        }
        return true;
    }
    bool update(ID3D11DeviceContext* main,const Params& p,ID3D11ShaderResourceView* shadow,ID3D11ShaderResourceView* cloud=nullptr){
        if(!ctx||(p.sun.w>0&&!shadow))return false;
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&p,0,0);
        ctx->CSSetConstantBuffers(0,1,constants.GetAddressOf());
        ctx->CSSetSamplers(0,1,pcf.GetAddressOf());ctx->CSSetSamplers(2,1,linear.GetAddressOf());
        ctx->CSSetShaderResources(0,1,&shadow);
        ctx->CSSetShaderResources(47,1,&cloud);
        ID3D11UnorderedAccessView* empty=nullptr;
        ID3D11ShaderResourceView* none=nullptr;
        auto run=[&](ID3D11ComputeShader* cs,UINT index){
            ctx->CSSetShader(cs,nullptr,0);
            if(cs!=density.Get())ctx->CSSetShaderResources(45,1,read[1-index].GetAddressOf());
            ctx->CSSetUnorderedAccessViews(0,1,write[index].GetAddressOf(),nullptr);
            ctx->Dispatch(8,4,8);
            ctx->CSSetUnorderedAccessViews(0,1,&empty,nullptr);
            ctx->CSSetShaderResources(45,1,&none);
        };
        run(density.Get(),1);run(seed.Get(),0);run(step.Get(),1);run(step.Get(),0);
        ComPtr<ID3D11CommandList> commands;
        if(FAILED(ctx->FinishCommandList(FALSE,&commands)))return false;
        main->ExecuteCommandList(commands.Get(),TRUE);
        return true;
    }
};
}

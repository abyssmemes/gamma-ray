#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <vector>
#include <stdexcept>
#include <cstring>

namespace GammaGeometry {
using Microsoft::WRL::ComPtr;
// One request word per immutable cluster. A fixed address, rather than
// AppendStructuredBuffer, gives every cluster a slot even at full demand.
struct Feedback {
    struct Bounds {float x,y,z,r;};
    struct Camera {
        float origin[3],height;
        float right[3],tx;
        float up[3],ty;
        float front[3];UINT count;
    };
    struct Page {
        ComPtr<ID3D11Buffer> staging;
        ComPtr<ID3D11Query> ready;
        UINT64 serial=0;
    };
    static constexpr UINT frames=3;
    Page pages[frames];
    ComPtr<ID3D11Buffer> directory,requests,constant;
    ComPtr<ID3D11ShaderResourceView> bounds;
    ComPtr<ID3D11UnorderedAccessView> output;
    ComPtr<ID3D11ComputeShader> kernel;
    std::vector<UINT> demand;
    Camera submitted{};
    UINT64 sent=0,received=0,skipped=0;
    static constexpr UINT videoBytes(UINT n){return sizeof(Camera)+n*(sizeof(Bounds)+4);}
    static constexpr UINT cpuBytes(UINT n){return (frames+1)*n*4;}
    static void require(HRESULT status){if(FAILED(status))throw std::runtime_error("geometry page feedback");}
    void open(ID3D11Device* dev,const std::vector<Bounds>& info){
        if(info.empty()||info.size()>4096)throw std::runtime_error("invalid page count");
        const UINT n=UINT(info.size());
        demand.assign(n,0);
        static constexpr char code[]=R"(
          cbuffer RequestView:register(b0){
              float3 eye;float height;
              float3 right;float tx;
              float3 up;float ty;
              float3 forward;uint count;
          }
          StructuredBuffer<float4> sphere:register(t0);
          RWStructuredBuffer<uint> demand:register(u0);
          [numthreads(64,1,1)]
          void requestCS(uint id:SV_DispatchThreadID){
              if(id>=count)return;
              float4 p=sphere[id];
              float3 d=p.xyz-eye;
              float z=dot(d,forward);
              float radius=p.w;
              float gap=max(0,length(d)-radius);
              // One extra metre guards fast turns. A small region around the
              // viewer also receives detail behind the eye for local shadows.
              bool inside=z+radius>=0&&
                  abs(dot(d,right))<=max(z,0)*tx+radius*sqrt(1+tx*tx)+1&&
                  abs(dot(d,up))<=max(z,0)*ty+radius*sqrt(1+ty*ty)+1;
              float pixels=height*radius/max(.01,ty*max(1,z-radius));
              demand[id]=gap<=14?3:(inside&&gap<512&&pixels>=6?(pixels>=64?2:1):0);
          }
        )";
        ComPtr<ID3DBlob> blob,errors;
        HRESULT hr=D3DCompile(code,sizeof code-1,"page feedback",nullptr,nullptr,"requestCS","cs_5_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&errors);
        if(FAILED(hr)&&errors)throw std::runtime_error((const char*)errors->GetBufferPointer());
        require(hr);
        require(dev->CreateComputeShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&kernel));
        D3D11_BUFFER_DESC d{};d.ByteWidth=sizeof(Camera);d.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        require(dev->CreateBuffer(&d,nullptr,&constant));
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;d.ByteWidth=n*sizeof(Bounds);
        d.StructureByteStride=sizeof(Bounds);d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        D3D11_SUBRESOURCE_DATA data{info.data(),0,0};
        require(dev->CreateBuffer(&d,&data,&directory));
        require(dev->CreateShaderResourceView(directory.Get(),nullptr,&bounds));
        d.BindFlags=D3D11_BIND_UNORDERED_ACCESS;d.ByteWidth=n*4;d.StructureByteStride=4;
        require(dev->CreateBuffer(&d,nullptr,&requests));
        require(dev->CreateUnorderedAccessView(requests.Get(),nullptr,&output));
        d={};d.ByteWidth=n*4;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        D3D11_QUERY_DESC query{D3D11_QUERY_EVENT,0};
        for(auto& p:pages){
            require(dev->CreateBuffer(&d,nullptr,&p.staging));
            require(dev->CreateQuery(&query,&p.ready));
        }
    }
    bool issue(ID3D11DeviceContext* ctx,Camera camera){
        camera.count=UINT(demand.size());
        if(sent&&!std::memcmp(&camera,&submitted,sizeof camera))return false;
        auto& p=pages[sent%frames];
        if(p.serial){++skipped;return false;}
        submitted=camera;
        ctx->UpdateSubresource(constant.Get(),0,nullptr,&camera,0,0);
        ctx->CSSetConstantBuffers(0,1,constant.GetAddressOf());
        ctx->CSSetShader(kernel.Get(),nullptr,0);
        ctx->CSSetShaderResources(0,1,bounds.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0,1,output.GetAddressOf(),nullptr);
        ctx->Dispatch((camera.count+63)/64,1,1);
        ID3D11ShaderResourceView* noRead=nullptr;ID3D11UnorderedAccessView* noWrite=nullptr;
        ID3D11Buffer* none=nullptr;
        ctx->CSSetShaderResources(0,1,&noRead);ctx->CSSetUnorderedAccessViews(0,1,&noWrite,nullptr);
        ctx->CSSetConstantBuffers(0,1,&none);ctx->CSSetShader(nullptr,nullptr,0);
        ctx->CopyResource(p.staging.Get(),requests.Get());ctx->End(p.ready.Get());
        p.serial=++sent;
        return true;
    }
    bool poll(ID3D11DeviceContext* ctx){
        Page* latest=nullptr;
        for(auto& p:pages)if(p.serial){
            auto hr=ctx->GetData(p.ready.Get(),nullptr,0,D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if(hr==S_FALSE)continue;
            require(hr);
            if(p.serial>received&&(!latest||p.serial>latest->serial))latest=&p;
        }
        if(!latest)return false;
        D3D11_MAPPED_SUBRESOURCE m{};
        auto hr=ctx->Map(latest->staging.Get(),0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&m);
        if(hr==DXGI_ERROR_WAS_STILL_DRAWING)return false;
        require(hr);
        const auto bytes=demand.size()*sizeof(UINT);
        bool changed=std::memcmp(demand.data(),m.pData,bytes)!=0;
        if(changed)std::memcpy(demand.data(),m.pData,bytes);
        ctx->Unmap(latest->staging.Get(),0);
        received=latest->serial;
        // All prior copies were queued on this same immediate context.
        for(auto& p:pages)if(p.serial<=received)p.serial=0;
        return changed;
    }
};
}

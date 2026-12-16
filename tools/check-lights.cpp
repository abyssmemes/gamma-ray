// Isolated DX11 compute test. No scene files, game window or swap chain.
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cassert>
#include <cstdio>
#include <random>
#include "GammaLightGrid.h"
#ifdef GAMMA_COMPARE_DX12
#include "GammaCompute12.h"
#include <vector>
#endif
using Microsoft::WRL::ComPtr;
using namespace GammaLighting;
static const char* sections[]={
#include "GammaHorizon.inc"
};
static const char* test=R"(
RWStructuredBuffer<float4> sums:register(u7);
[numthreads(64,1,1)]
void gridCheck(uint id:SV_DispatchThreadID){
    float3 pos=lightBase+float3(int(id%32)-8,int(id/1024)-4,int((id/32)%32)-8)*8;
    if(id%3==1)pos+=float3(.001,2.1,-.001);
    if(id%3==2)pos+=float3(-1.5,-.01,.01);
    uint2 bits=lightCandidates(pos);
    float n=countbits(bits.x)+countbits(bits.y);
    float3 light=0;
    [loop]while(any(bits)){
        float3 direction;
        light+=nextLight(bits,pos,direction);
    }
    sums[id]=float4(light,n);
}
)";
static void ok(HRESULT result){
    if(FAILED(result)){printf("DX11 error %08x\n",unsigned(result));std::abort();}
}
#ifdef GAMMA_COMPARE_DX12
#include "check-rate-map.inl"
#endif
int main(){
    Grid grid;
    std::istringstream file("# two point lights\n  -9 0 0 1 1 .2 .1 4 # red\n 0 8 8 2 1 .1 .2 0\n");
    assert(grid.read(file)&&grid.count==2);
    for(auto row:{"1 2 3 4","0 0 0 0 1 1 1 1","0 0 0 2 1 1 1 1 x","0 0 0 5 nan 1 1 1"}){
        std::istringstream bad(row);
        assert(!grid.read(bad)&&grid.count==2);
    }
    std::string many;
    for(int i=0;i<65;i++)many+="0 0 0 2 1 1 1 1\n";
    std::istringstream overflow(many);
    assert(!grid.read(overflow)&&grid.count==2);
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ok(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&device,nullptr,&ctx));
    std::string source;
    for(auto part:sections)source+=part;
    source+=test;
    ComPtr<ID3DBlob> code,errors;
    HRESULT hr=D3DCompile(source.data(),source.size(),nullptr,nullptr,nullptr,"gridCheck","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&errors);
    if(FAILED(hr)&&errors)puts((char*)errors->GetBufferPointer());
    ok(hr);
    ComPtr<ID3D11ComputeShader> cs;
    ok(device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cs));
    ctx->CSSetShader(cs.Get(),nullptr,0);
    ComPtr<ID3D11Buffer> constants,output,copy;
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(Grid);desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ok(device->CreateBuffer(&desc,nullptr,&constants));
    ctx->CSSetConstantBuffers(7,1,constants.GetAddressOf());
    constexpr unsigned samples=16384;
    desc.ByteWidth=samples*16;desc.StructureByteStride=16;
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    ok(device->CreateBuffer(&desc,nullptr,&output));
    ComPtr<ID3D11UnorderedAccessView> uav;
    ok(device->CreateUnorderedAccessView(output.Get(),nullptr,&uav));
    desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=desc.MiscFlags=desc.StructureByteStride=0;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ok(device->CreateBuffer(&desc,nullptr,&copy));
#ifdef GAMMA_COMPARE_DX12
    ComPtr<IDXGIDevice> dxgi;
    ok(device.As(&dxgi));
    ComPtr<IDXGIAdapter> adapter;
    ok(dxgi->GetAdapter(&adapter));
    DXGI_ADAPTER_DESC model{};
    ok(adapter->GetDesc(&model));
    printf("Testing DX11 and DX12 on %ls\n",model.Description);
    std::vector<float> other(samples*4);
    GammaCompute12::GridPass dx12(adapter.Get(),code->GetBufferPointer(),code->GetBufferSize(),sizeof(Grid),samples*16);
    checkRates(dx12.device());
#endif
    std::mt19937 random(970);
    for(int pass=0;pass<4;pass++){
        if(pass!=2)grid={};
        if(pass==1||pass==3){
            for(int i=0;i<64;i++){
                auto offset=[&](int n){return float(int(random()%(n*2))-n);};
                Point p{offset(110),offset(50),offset(110),11+offset(8),.23f,.79f,.32f,1+i*.05f};
                if(pass==3)p={0,0,0,8,1,.2f,.3f,1};
                assert(grid.add(p));
            }
            assert(!grid.add(grid.points[0]));
        }
        const float cam=pass==2?-24.f:0;
        assert(grid.rebuild(cam,0,0,pass!=2));
        assert(!grid.rebuild(cam+.5f,.5f,.5f));
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&grid,0,0);
        ctx->CSSetUnorderedAccessViews(7,1,uav.GetAddressOf(),nullptr);
        ctx->Dispatch(samples/64,1,1);
        ID3D11UnorderedAccessView* none=nullptr;
        ctx->CSSetUnorderedAccessViews(7,1,&none,nullptr);
        ctx->CopyResource(copy.Get(),output.Get());
#ifdef GAMMA_COMPARE_DX12
        dx12.dispatch(&grid,other.data(),samples/64);
#endif
        D3D11_MAPPED_SUBRESOURCE mapped{};
        ok(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&mapped));
        const auto data=static_cast<const float*>(mapped.pData);
        double checked=0;
        float error=0,peak=0;
        for(unsigned id=0;id<samples;id++){
            float x=grid.x+(int(id%32)-8)*8,y=grid.y+(int(id/1024)-4)*8,z=grid.z+(int((id/32)%32)-8)*8;
            if(id%3==1){x+=.001f;y+=2.1f;z-=.001f;}
            if(id%3==2){x-=1.5f;y-=.01f;z+=.01f;}
            const auto mask=grid.at(x,y,z);
            float rgb[3]{};
            unsigned candidates=0;
            for(unsigned i=0;i<grid.count;i++){
                const auto& p=grid.points[i];
                candidates+=mask.has(i);
                float dx=p.x-x,dy=p.y-y,dz=p.z-z;
                float sq=dx*dx+dy*dy+dz*dz;
                float f=std::max(0.f,1-sq/(p.radius*p.radius));
                float flux=p.power*f*f/(.16f+sq);
                assert(!flux||mask.has(i));
                rgb[0]+=p.red*flux;rgb[1]+=p.green*flux;rgb[2]+=p.blue*flux;
            }
            const float* value=data+4*id;
            assert(value[3]==candidates);
#ifdef GAMMA_COMPARE_DX12
            assert(other[4*id+3]==candidates);
            for(int c=0;c<3;c++)assert(std::abs(other[4*id+c]-value[c])<.00001f*(1+rgb[c]));
#endif
            checked+=value[3];peak=std::max(peak,value[3]);
            for(int c=0;c<3;c++){
                float e=std::abs(rgb[c]-value[c])/(1+rgb[c]);
                assert(e<.00005f);
                error=std::max(error,e);
            }
        }
        ctx->Unmap(copy.Get(),0);
        printf("pass %d / %u samples / mean candidates %.3f / peak %.0f / max scaled error %.8f\n",pass,samples,checked/samples,peak,error);
        if(pass==3)assert(peak==64);
    }
}

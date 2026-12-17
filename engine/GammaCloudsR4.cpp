#define NOMINMAX
#include "GammaCloudsR4.h"
#include "GammaBudget.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <stdexcept>
namespace GammaCloudsR4 {
using Microsoft::WRL::ComPtr;
static void check(bool success,const char* reason){if(!success)throw std::runtime_error(reason);}
static void dx(HRESULT hr){check(SUCCEEDED(hr),"R4 cloud GPU resource");}
#include "GammaClouds.inl"
struct Frame {
    Input data;
    float driftX,driftZ;
};
static_assert(sizeof(Frame)==48,"R4 cloud constants");
struct Cache {
    GammaMemory::Ledger budget{{0,CloudLayer::bytes}};
    GammaMemory::Owner owner{budget,1};
    CloudLayer layer;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Buffer> cb;
    Frame frame{};
    unsigned updates=0;
    ~Cache(){
        layer={};owner.cancel();
        auto state=owner.snapshot();
        if(!state.empty())owner.release(state.live);
    }
    void open(ID3D11Device* dev){
        static const char shader[]=R"(
        cbuffer Sky:register(b0){
            float4 camera;float3 sun;float cover;float2 wind;float2 integrated;
        }
        static const float cloudPeriod=4096,cloudBase=840,cloudDepth=420;
        SamplerState cloudWrap:register(s4);
        float driftTime(){return camera.w;}
        #define breeze float4(wind,0,0)
        #define climate float4(0,0,cover,0)
        #define GAMMA_INTEGRATED_WIND
)"
#include "GammaCloudsR4.inc"
        ;
        auto compile=[&](const char* entry,const char* profile){
            ComPtr<ID3DBlob> code,error;
            auto hr=D3DCompile(shader,sizeof(shader)-1,"R4 clouds",nullptr,nullptr,entry,profile,
                D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&error);
            if(FAILED(hr)&&error)OutputDebugStringA((const char*)error->GetBufferPointer());
            dx(hr);return code;
        };
        device=dev;
        dx(dev->CreateDeferredContext(0,&ctx));
        D3D11_BUFFER_DESC constant{};constant.ByteWidth=sizeof(Frame);constant.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        dx(dev->CreateBuffer(&constant,nullptr,&cb));
        layer.init(dev,compile,false);
        check(layer.prepare(ctx.Get(),owner,true),"R4 cloud memory");
    }
    Output render(ID3D11DeviceContext* immediate,const Input& input){
        const auto& old=frame.data;
        float dt=input.time-old.time;
        auto square=[](float x){return x*x;};
        float travel=square(input.x-old.x)+square(input.y-old.y)+square(input.z-old.z);
        float turn=square(input.sunX-old.sunX)+square(input.sunY-old.sunY)+square(input.sunZ-old.sunZ);
        if(!updates||dt<0||dt>=.08f||travel>4||turn>.00001f||std::abs(old.cover-input.cover)>.025f){
            if(!updates||dt<0)frame={};
            else{
                frame.driftX+=std::min(.25f,dt)*(old.wx+input.wx)*.5f;
                frame.driftZ+=std::min(.25f,dt)*(old.wz+input.wz)*.5f;
            }
            frame.data=input;
            ctx->UpdateSubresource(cb.Get(),0,nullptr,&frame,0,0);
            layer.update(ctx.Get(),cb.Get(),true);
            ComPtr<ID3D11CommandList> commands;dx(ctx->FinishCommandList(FALSE,&commands));
            immediate->ExecuteCommandList(commands.Get(),TRUE);
            ++updates;
        }
        return {layer.dome.read.Get(),layer.shadow.read.Get(),updates};
    }
};
static std::unique_ptr<Cache> cache;
static bool failed=false;
Output update(ID3D11Device* device,ID3D11DeviceContext* context,const Input& input)noexcept try{
    if(!device||!context||failed||input.cover<=.001f)return {};
    if(!cache||cache->device.Get()!=device){
        cache=std::make_unique<Cache>();
        cache->open(device);
    }
    return cache->render(context,input);
}catch(...){
    OutputDebugStringA("R4: falling back to static cloud layers");
    cache.reset();failed=true;return {};
}
void release()noexcept{cache.reset();failed=false;}
}

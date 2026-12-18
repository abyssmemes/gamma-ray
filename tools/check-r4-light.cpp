#define NOMINMAX
#include "../engine/GammaLightR4.h"
#include <wrl/client.h>
#include <vector>
#include <cstdio>
#include <cassert>
#include <cmath>
#include <DirectXPackedVector.h>
using namespace GammaLightR4;
using Microsoft::WRL::ComPtr;
using namespace DirectX::PackedVector;
static void check(HRESULT hr){assert(SUCCEEDED(hr));}
static unsigned plane(void*,Vec,Vertex* v,unsigned){
    v[0]={-20,1,-20};v[1]={-20,1,20};v[2]={20,1,20};
    v[3]=v[0];v[4]=v[2];v[5]={20,1,-20};return 2;
}
int main(){
    ComPtr<ID3D11Device> dev;ComPtr<ID3D11DeviceContext> ctx;
    check(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&dev,nullptr,&ctx));
    Params p={{1,0,0,1},{0,1,0,1},{0,0,1,0},{0,0,0,1},{0,1,0,.1f},{1,1,1,0},{.1f,.1f,.1f,0},96,64,0,3};
    ComPtr<ID3D11Texture2D> src[2],stage;
    ComPtr<ID3D11ShaderResourceView> srv[2];
    D3D11_TEXTURE2D_DESC d={};
    d.Width=p.w;d.Height=p.h;d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    for(int i=0;i<2;i++){
        std::vector<XMHALF4> data(p.w*p.h);
        for(unsigned y=0;y<p.h;y++)for(unsigned x=0;x<p.w;x++){
            float z=32.f/std::max(.5f,float(y)-31.5f);
            data[y*p.w+x]=i?XMHALF4(.5f,.5f,.5f,0.f):XMHALF4(0.f,0.f,z,1.f);
            if(!i)data[y*p.w+x].w=0x3cff;
        }
        D3D11_SUBRESOURCE_DATA init={data.data(),p.w*8,0};
        check(dev->CreateTexture2D(&d,&init,&src[i]));check(dev->CreateShaderResourceView(src[i].Get(),nullptr,&srv[i]));
    }
    d.Width/=2;d.Height/=2;d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check(dev->CreateTexture2D(&d,nullptr,&stage));
    float visibility=1;
    auto draw=[&](unsigned flags){
        p.flags=flags;
        auto* view=compute(dev.Get(),ctx.Get(),srv[0].Get(),srv[1].Get(),p,{&p,plane});
        assert(view);
        ComPtr<ID3D11Resource> r;view->GetResource(&r);
        ctx->CopyResource(stage.Get(),r.Get());
        D3D11_MAPPED_SUBRESOURCE m={};
        check(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&m));
        auto* row=reinterpret_cast<XMHALF4*>(static_cast<char*>(m.pData)+m.RowPitch*22);
        float value=XMConvertHalfToFloat(row[24].x),z=XMConvertHalfToFloat(row[24].z);
        visibility=XMConvertHalfToFloat(row[24].w);
        ctx->Unmap(stage.Get(),0);
        auto s=status();
        printf("flags %u applied %u error %08x triangles %u builds %u dispatches %u RB %.5f %.5f AO %.5f\n",
            flags,s.active,unsigned(s.error),s.triangles,s.builds,s.dispatches,value,z,visibility);fflush(stdout);
        assert(std::isfinite(value));
        return value;
    };
    float a=draw(Reflection),b=draw(Reflection|Direct12);
    assert(std::abs(a)>.001f&&std::abs(a-b)<.001f);
    if(!(status().active&Direct12))return 2;
    float shade=draw(Direct12|Shadow);
    if(!(status().active&Shadow))return 3;
    assert(shade<-.1f);
    float reflected=draw(Direct12|Reflection|Mirror);
    assert(std::abs(reflected-b)>.0001f);
    assert(draw(Direct12|Bounce)>0);
    float shadeFog=draw(Direct12|Fog);
    p.sun.y=-1;
    assert(draw(Direct12|Fog)>shadeFog);
    p.sun.y=1;
    for(int i=0;i<4;i++)draw(Direct12|Rays|Reflection);
    assert(status().builds==1);
    p.eye.x=9;draw(Direct12|Shadow);assert(status().builds==2);
    // A step at x=50 occludes part of the horizon at the receiver x=48.
    std::vector<XMHALF4> step(p.w*p.h);
    for(unsigned y=0;y<p.h;y++)for(unsigned x=0;x<p.w;x++){
        float z=32.f/std::max(.5f,float(y)-31.5f);
        step[y*p.w+x]=XMHALF4(0,0,z*(x>=50?.90f:1.f),1.f);
    }
    ctx->UpdateSubresource(src[0].Get(),0,nullptr,step.data(),p.w*8,0);
    p.light.w=.5f;
    float spill=draw(Direct12|Contact);
    assert(spill>0&&visibility<.999f&&visibility>.3f);
    assert(std::abs(draw(Contact)-spill)<.001f);
    p.light.w=0;
    assert(draw(Contact)==0&&visibility<.999f);
    release();
    puts("R4 LIGHT OK");
}

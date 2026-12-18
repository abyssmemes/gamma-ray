#define NOMINMAX
#include "../engine/GammaLightR4.h"
#include "../engine/GammaFrame12.h"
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
    v[3]=v[0];v[4]=v[2];v[5]={20,1,-20};
    for(int i=0;i<6;++i){v[6+i]=v[i];v[6+i].y=-1;}
    return 4;
}
namespace test {
namespace frame=GammaFrame12;
static unsigned uploads=0;
static bool load(){
    ++uploads;
    frame::Vertex v[]={{-5,-5,0,0,0,-1,0,0},{0,5,0,0,0,-1,.5,1},{5,-5,0,0,0,-1,1,0}};
    unsigned short indices[]={0,1,2};
    frame::vertices(0,v,3);frame::indices(0,indices,3);
    unsigned dds[48]={};dds[0]=0x20534444;dds[1]=124;dds[3]=dds[4]=4;dds[7]=1;dds[22]=32;dds[23]=255;
    for(int i=1;i<=2;i++){
        for(int j=32;j<48;j++)dds[j]=i==1?0xff0000ff:0x80ff0000;
        frame::texture(i,reinterpret_cast<unsigned char*>(dds),sizeof dds);
    }
    return true;
}
static int deliveries=0;
static float depth=0,red=0,blue=0;
static float brightest=0;
static bool receive(const Params& p,bool hdr,const void* rgba,unsigned pitch,const void* z,unsigned zPitch){
    if(hdr){
        assert(pitch>=p.w*8);
        auto* row=reinterpret_cast<const XMHALF4*>(static_cast<const unsigned char*>(rgba)+p.h/2*pitch);
        brightest=XMConvertHalfToFloat(row[p.w/2].x);
        return true;
    }
    auto* color=static_cast<const unsigned char*>(rgba)+(p.h/2)*pitch+p.w/2*4;
    assert(z);
    auto* pixel=reinterpret_cast<const XMHALF4*>(static_cast<const unsigned char*>(z)+(p.h/2)*zPitch);
    depth=XMConvertHalfToFloat(pixel[p.w/2].z);red=color[0];blue=color[2];deliveries++;
    return true;
}
static float poseShift=0;
static void animated(const frame::Controls&,void* context,frame::Visit visit){
    frame::SkinVertex points[3]{};
    points[0].bind={-.7f,-.7f,0,0,0,-1,0,0};points[1].bind={0,.7f,0,0,0,-1,.5f,1};points[2].bind={.7f,-.7f,0,0,0,-1,1,0};
    for(auto& v:points)for(unsigned j=0;j<4;j++){v.joints[j]=static_cast<unsigned short>(j);v.weights[j]=.25f;}
    Vec model[]={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,2,1}};
    Vec bones[16]={};
    for(unsigned j=0;j<4;j++){
        memcpy(bones+4*j,model,sizeof(model));bones[4*j+3]={.5f+j+poseShift,0,0,1};
    }
    const unsigned short index[]={0,1,2};
    visit(context,{1,points,index,3,3,model,bones,4,"wall",false});
}
static void checkFrame(ID3D11Device* gpu,Params p){
    ComPtr<IDXGIDevice> dx;
    ComPtr<IDXGIAdapter> adapter;
    check(gpu->QueryInterface(IID_PPV_ARGS(&dx)));check(dx->GetAdapter(&adapter));
    frame::beginLevel();
    frame::material(1,"solid","wall");frame::material(2,"glass","window");
    for(unsigned i=1;i<=2;i++){
        float z=i==1?4.f:2.f;
        frame::Mesh m={0,0,3,0,0,3,i,0,{0,0,z,8},{{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,z,1}}};
        frame::mesh(m);
    }
    p.eye={0,0,0,0};p.sky={.5,.5,.5,0};p.sun={0,0,-1,0};p.flags=Hdr|Direct12|16|(65u<<23);
    frame::View view={p,{.1,.1,.1,0},{1,1,1,0},{200,true,0},0,true,load,receive};
    for(int mode=1;mode>=0;--mode){
        view.mode.transparency=mode!=0;
        for(int i=0;i<25;i++){
            ++view.frame;assert(frame::render(adapter.Get(),view,{}));
            assert(frame::submitted(view.frame));
            Sleep(3);
        }
        auto report=frame::report();
        printf("NATIVE draws %u + %u delivered %u red %.0f blue %.0f depth %.3f\n",
            report.opaque,report.transparent,report.returned,red,blue,depth);
        assert(report.opaque==1&&report.transparent==unsigned(mode)&&deliveries>1);
        assert(std::abs(depth-4)<.01f&&red>50);
        if(mode)assert(blue>50);else assert(blue<10);
        assert(status().history==1);
    }
    view.camera.eye.x=4;view.frame++;
    assert(frame::render(adapter.Get(),view,{}));
    assert(status().history==0);
    view.ready=[](){return false;};
    auto submitted=frame::report().frames;
    ++view.frame;assert(frame::render(adapter.Get(),view,{}));
    assert(frame::report().frames==submitted);
    view.ready=nullptr;
    view.camera.eye.x=0;view.mode.peak=5;view.curve.x=20;
    for(int i=0;i<15;i++){
        view.frame++;
        assert(frame::render(adapter.Get(),view,{}));Sleep(3);
    }
    printf("NATIVE HDR FP16 red %.3f peak 5\n",brightest);
    assert(brightest>1&&brightest<=5&&uploads==1);
    view.mode.peak=0;view.curve.x=1;
    ++view.frame;assert(frame::render(adapter.Get(),view,{}));
    assert(uploads==1&&frame::report().frames>submitted);
    // A skinned triangle two metres to the right blocks the angled sun,
    // without covering the centre sample. Move only its bones to clear it.
    view.camera.sun={.70710678f,0,-.70710678f,0};
    view.camera.light={1,1,1,0};view.camera.flags=Direct12|Shadow|Hdr;
    view.gather=animated;
    const auto readShadow=[&](bool enabled,float shift){
        view.mode.rayGeometry=enabled;poseShift=shift;
        for(int i=0;i<14;i++){
            ++view.frame;assert(frame::render(adapter.Get(),view,{&view,plane}));Sleep(3);
        }
        assert(frame::report().bodies==1&&frame::report().bones==4&&std::abs(depth-4)<.01f);
        assert(frame::report().rayTriangles==unsigned(enabled));
        return red;
    };
    float clear=readShadow(false,0),shade=readShadow(true,0),moved=readShadow(true,2);
    printf("SKIN DXR red %.0f -> %.0f -> %.0f\n",clear,shade,moved);
    assert(clear>shade+15&&std::abs(clear-moved)<2);
    frame::endLevel();
}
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
        printf("flags %u applied %u probe %u resolve %u history %u error %08x triangles %u builds %u dispatches %u RB %.5f %.5f AO %.5f\n",
            flags,s.active,s.probeDraws,s.resolves,s.history,unsigned(s.error),s.triangles,s.builds,s.dispatches,value,z,visibility);fflush(stdout);
        assert(std::isfinite(value));
        return value;
    };
    float a=draw(Reflection),b=draw(Reflection|Direct12);
    assert(std::abs(a)>.001f&&std::abs(a-b)<.001f);
    if(!(status().active&Direct12))return 2;
    const unsigned atlas=Direct12|Reflection|Probe|(75u<<23);
    float covered=draw(atlas);
    assert(std::abs(covered-b)>.0001f);
    assert(status().probeDraws==6&&status().resolves==2&&status().history==0);
    draw(atlas);assert(status().probeDraws==6&&status().history==1);
    p.eye.x=3;draw(atlas);assert(status().probeDraws==12&&!status().history);
    p.eye.x=0;
    float shade=draw(Direct12|Shadow);
    if(!(status().active&Shadow))return 3;
    assert(shade<-.1f);
    float reflected=draw(Direct12|Reflection|Mirror);
    assert(std::abs(reflected-b)>.0001f);
    assert(draw(Direct12|Bounce)>0);
    float shadeFog=draw(Direct12|Fog);
    // The room has a floor. Aim the fog ray through the open side.
    p.sun.y=0;p.sun.x=1;
    assert(draw(Direct12|Fog)>shadeFog);
    p.sun.y=1;p.sun.x=0;
    float direct=draw(Direct12|Bounce);
    assert(draw(Direct12|Bounce|Second)>direct);
    assert(status().transport==2);
    p.forward.w=-.65f;
    draw(Direct12|Reflection|Mirror|Water);
    auto* water=waterView();
    assert(water&&status().transport==4);
    ComPtr<ID3D11Resource> planeTexture;
    water->GetResource(&planeTexture);
    ctx->CopyResource(stage.Get(),planeTexture.Get());
    D3D11_MAPPED_SUBRESOURCE planeMap={};
    check(ctx->Map(stage.Get(),0,D3D11_MAP_READ,0,&planeMap));
    auto* wet=reinterpret_cast<XMHALF4*>(static_cast<char*>(planeMap.pData)+planeMap.RowPitch*22);
    float planeZ=XMConvertHalfToFloat(wet[24].w);
    float energy=XMConvertHalfToFloat(wet[24].x);
    auto* above=reinterpret_cast<XMHALF4*>(planeMap.pData);
    assert(above[24].w==0&&energy>0&&std::abs(planeZ-1.664f)<.01f);
    ctx->Unmap(stage.Get(),0);
    printf("Water hit depth %.4f light %.5f\n",planeZ,energy);
    draw(Direct12|Shadow);assert(!waterView());
    p.forward.w=0;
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
    test::checkFrame(dev.Get(),p);
    puts("R4 LIGHT OK");
}

#define NOMINMAX
#include "GammaPostR4.h"
#include "GammaLightR4.h"
#include "GammaFrame12.h"
#include <wrl/client.h>
#include <mutex>
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <memory>
namespace GammaPostR4 {
using Microsoft::WRL::ComPtr;
namespace code {
#include "GammaPostR4.bytecode.h"
}
struct Options {
    unsigned revision=0,mask=0,quality=0,cm=0,radius=0,periphery=0;
};
struct Stats {
    unsigned applied=0,mask=0,frames=0,w=0,h=0,history=0;
    int state=0;
    unsigned weapon=0,aim=0,motion=0,highlights=0;
};
static std::mutex guard;
static Options requested;
static GammaFrame12::Controls worldOptions{};
static Stats stats;
static unsigned skyState=0;
unsigned skyFlags(unsigned* quality){
    std::lock_guard<std::mutex> lock(guard);
    if(quality)*quality=requested.quality&3;
    return requested.mask;
}
bool controlsDof(){
    std::lock_guard<std::mutex> lock(guard);
    // Keep the stock path on renderer failure, MSAA and when no GRE
    // post-processing profile is active. Never toggle the console flag.
    return (requested.mask&31)!=0 && stats.state>=0 && stats.state!=2;
}
void recordSky(unsigned state){
    std::lock_guard<std::mutex> lock(guard);
    skyState=state;
}

// A request is not a completed pass. Publish applied revision only after
// execution on the immediate context. Negative states denote fallback.
extern "C" __declspec(dllexport) int __cdecl GammaHorizonOptionsV1(const int* data,unsigned count,char* text,unsigned size){
    if(!text||size<128||(count!=0&&count!=4))return 0;
    std::lock_guard<std::mutex> lock(guard);
    if(count){
        if(!data||((unsigned(data[0])>>16)&127)>100||unsigned(data[0])>0x7fffffffu||((unsigned(data[0])>>23)&127)>95||(unsigned(data[1])&15)>11||((unsigned(data[1])>>6)&511)>400||unsigned(data[1])>65535||unsigned(data[2])>50000||
           (data[2]!=0&&data[2]<22)||(unsigned(data[3])&255)>24||((unsigned(data[3])>>11)&2047)>1500||unsigned(data[3])>>31)return 0;
        requested={requested.revision+1,unsigned(data[0]),unsigned(data[1])&15,unsigned(data[2]),unsigned(data[3])&255};
        worldOptions={(unsigned(data[3])>>11)&2047,bool(data[3]&256),(unsigned(data[3])>>9)&3,.01f*data[2],
            float(data[3]&255),float(unsigned(data[3])>>22)/16.f};
        worldOptions.characters=!(data[1]&16);worldOptions.hands=!(data[1]&32);
        worldOptions.rayGeometry=!(data[1]&32768);
        if((data[1]>>6)&511)worldOptions.actorDistance=(unsigned(data[1])>>6)&511;
    }
    const auto light=GammaLightR4::status();
    const auto world=GammaFrame12::report();
    return sprintf_s(text,size,"%u|%u|%u|%u|%u|%u|%d|%u|%u|%u|%u|%u|%u|%u|%u|%u|%d|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%u|%d|%u|%u|%u|%u",requested.revision,stats.applied,
        stats.mask,stats.frames,stats.w,stats.h,stats.state,stats.history,skyState,stats.weapon,stats.aim,stats.motion,light.active,light.triangles,light.builds,light.dispatches,light.error,
        light.probeDraws,light.resolves,light.history,light.transport,stats.highlights,world.frames,world.opaque,world.transparent,
        world.triangles,world.textures,world.returned,world.error,world.bodies,world.hands,world.bones,world.rayTriangles)>0;
}

struct Target {
    ComPtr<ID3D11Texture2D> image;
    ComPtr<ID3D11ShaderResourceView> read;
    ComPtr<ID3D11RenderTargetView> write;
    bool create(ID3D11Device* gpu,unsigned w,unsigned h,DXGI_FORMAT fmt,bool writable=true,bool blurMips=false){
        D3D11_TEXTURE2D_DESC desc={};
        desc.Width=w;desc.Height=h;desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        if(blurMips&&w>=4&&h>=4){desc.MipLevels=3;desc.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;}
        desc.Format=fmt;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE|(writable?D3D11_BIND_RENDER_TARGET:0);
        return SUCCEEDED(gpu->CreateTexture2D(&desc,nullptr,&image))&&
            SUCCEEDED(gpu->CreateShaderResourceView(image.Get(),nullptr,&read))&&
            (!writable||SUCCEEDED(gpu->CreateRenderTargetView(image.Get(),nullptr,&write)));
    }
};
static Target highlights;
static unsigned highlightFrame=~0u;
ID3D11RenderTargetView* highlightTarget(ID3D11Device* dev,unsigned w,unsigned h,unsigned frame){
    highlightFrame=~0u;
    if(!dev){highlights={};return nullptr;}
    D3D11_TEXTURE2D_DESC d={};
    if(highlights.image)highlights.image->GetDesc(&d);
    if(d.Width!=w||d.Height!=h){
        highlights={};
        if(!highlights.create(dev,w,h,DXGI_FORMAT_R11G11B10_FLOAT)){
            highlights={};return nullptr;
        }
    }
    highlightFrame=frame;
    return highlights.write.Get();
}
struct Constants {
    Vec viewport,grade,optics,clock,right,up,forward,oldRight,oldUp,oldForward,step,focusMode;
};
static_assert(sizeof(Constants)==12*16,"R4 Horizon constant layout");
struct Post {
    ID3D11Device* owner=nullptr;
    unsigned width=0,height=0,layers=0,current=0;
    DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
    View previous{};
    Options last{};
    bool ready=false,valid=false;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Buffer> params;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11ComputeShader> focus;
    ComPtr<ID3D11PixelShader> ao,resolve,prefilter,bloom,finish;
    Target raw,history[2],half,glare,contact,weapon;
    ComPtr<ID3D11PixelShader> silhouette;
    ComPtr<ID3D11DepthStencilState> nearDepth;
    unsigned maskFrame=~0u;
    float motion=0;
    ComPtr<ID3D11ShaderResourceView> lensState;
    ComPtr<ID3D11UnorderedAccessView> lensOut;
    bool init(ID3D11Device* gpu,const D3D11_TEXTURE2D_DESC& desc,unsigned mask){
        width=desc.Width;height=desc.Height;format=desc.Format;owner=gpu;layers=mask&30;
        if(FAILED(gpu->CreateDeferredContext(0,&ctx)))return false;
        D3D11_BUFFER_DESC cb={};cb.ByteWidth=sizeof(Constants);cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SAMPLER_DESC s={};
        s.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU=s.AddressV=s.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        s.ComparisonFunc=D3D11_COMPARISON_NEVER;s.MaxAnisotropy=1;s.MaxLOD=D3D11_FLOAT32_MAX;
        if(FAILED(gpu->CreateBuffer(&cb,nullptr,&params))||FAILED(gpu->CreateSamplerState(&s,&sampler))||
            FAILED(gpu->CreateVertexShader(code::fullscreenVS,sizeof(code::fullscreenVS),nullptr,&vs))||
            FAILED(gpu->CreateComputeShader(code::autofocusCS,sizeof(code::autofocusCS),nullptr,&focus)))return false;
#define POST_PIXEL(entry,target) if(FAILED(gpu->CreatePixelShader(code::entry,sizeof(code::entry),nullptr,&target)))return false
        POST_PIXEL(contactPS,ao);POST_PIXEL(resolvePS,resolve);POST_PIXEL(lensPrefilterPS,prefilter);
        POST_PIXEL(bloomPS,bloom);POST_PIXEL(finishPS,finish);
#undef POST_PIXEL
        const auto fp=DXGI_FORMAT_R16G16B16A16_FLOAT;
        if(!raw.create(gpu,width,height,format,false)||!history[0].create(gpu,width,height,fp)||
           ((mask&16)&&!history[1].create(gpu,width,height,fp))||
           ((mask&4)&&!half.create(gpu,(width+1)/2,(height+1)/2,fp,true,true))||
           ((mask&8)&&!contact.create(gpu,(width+1)/2,(height+1)/2,fp))||
           ((mask&2)&&!glare.create(gpu,(width+3)/4,(height+3)/4,DXGI_FORMAT_R11G11B10_FLOAT)))return false;
        if(mask&4){
            D3D11_DEPTH_STENCIL_DESC depth={};
            depth.DepthEnable=TRUE;depth.DepthFunc=D3D11_COMPARISON_GREATER_EQUAL;
            depth.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
            if(!weapon.create(gpu,width,height,DXGI_FORMAT_R8_UNORM)||
               FAILED(gpu->CreateDepthStencilState(&depth,&nearDepth))||
               FAILED(gpu->CreatePixelShader(code::weaponPS,sizeof(code::weaponPS),nullptr,&silhouette)))return false;
            D3D11_TEXTURE2D_DESC l={};
            l.Width=4;l.Height=l.ArraySize=l.SampleDesc.Count=l.MipLevels=1;
            l.Format=DXGI_FORMAT_R32_FLOAT;l.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
            ComPtr<ID3D11Texture2D> state;
            if(FAILED(gpu->CreateTexture2D(&l,nullptr,&state))||
               FAILED(gpu->CreateShaderResourceView(state.Get(),nullptr,&lensState))||
               FAILED(gpu->CreateUnorderedAccessView(state.Get(),nullptr,&lensOut)))return false;
        }
        ready=true;
        return true;
    }
    // rmNear renders first-person models in [0,.02]. Test against that
    // depth before the world can draw over it. Never modify game depth.
    void mark(ID3D11DeviceContext* main,ID3D11DepthStencilView* depth,unsigned frame){
        if(!ready||!weapon.write||!depth||last.quality>=8)return;
        ComPtr<ID3D11Resource> resource;
        ComPtr<ID3D11Texture2D> image;
        depth->GetResource(&resource);
        if(FAILED(resource.As(&image)))return;
        D3D11_TEXTURE2D_DESC d={};
        image->GetDesc(&d);
        if(d.SampleDesc.Count!=1||d.Width!=width||d.Height!=height)return;
        const float black[4]={};
        ctx->ClearRenderTargetView(weapon.write.Get(),black);
        D3D11_VIEWPORT vp={0,0,float(width),float(height),.02001f,1};
        ctx->RSSetViewports(1,&vp);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetShader(silhouette.Get(),nullptr,0);
        ctx->OMSetDepthStencilState(nearDepth.Get(),0);
        ctx->OMSetRenderTargets(1,weapon.write.GetAddressOf(),depth);
        ctx->Draw(3,0);
        ComPtr<ID3D11CommandList> commands;
        if(SUCCEEDED(ctx->FinishCommandList(FALSE,&commands))){
            main->ExecuteCommandList(commands.Get(),TRUE);
            maskFrame=frame;
        }
    }
    bool draw(ID3D11DeviceContext* main,ID3D11Resource* frame,ID3D11RenderTargetView* back,
              ID3D11ShaderResourceView* z,const View& v,const Options& opts,bool& retained){
        const auto mask=opts.mask;
        Vec diff={v.eye.x-previous.eye.x,v.eye.y-previous.eye.y,v.eye.z-previous.eye.z,0};
        const float alignment=v.forward.x*previous.forward.x+v.forward.y*previous.forward.y+v.forward.z*previous.forward.z;
        bool continuity=valid&&previous.frame+1==v.frame&&alignment>.8f&&
            diff.x*diff.x+diff.y*diff.y+diff.z*diff.z<9&&v.delta<.25f&&
            std::abs(v.up.w-previous.up.w)<.12f&&last.cm==opts.cm&&last.mask==mask&&last.quality==opts.quality;
        retained=continuity&&(mask&16);
        const auto& old=continuity?previous:v;
        const float dt=std::clamp(v.delta,.001f,.1f);
        const float speed=std::sqrt(diff.x*diff.x+diff.y*diff.y+diff.z*diff.z)/dt;
        const auto sq=[](float x){return x*x;};
        const float turn=std::sqrt(sq(v.forward.x-old.forward.x)+sq(v.forward.y-old.forward.y)+sq(v.forward.z-old.forward.z))/dt;
        const float moving=std::clamp(std::max((speed-.18f)/.85f,(turn-.13f)/.54f),0.f,1.f);
        motion=continuity?motion+(moving-motion)*(1-std::exp(-dt*(moving>motion?22.f:8.f))):0.f;
        diff.w=float(opts.periphery)*.01f;
        const bool hdrBloom=(mask&2)&&highlightFrame==v.frame&&highlights.read;
        Constants c={{float(width),float(height),1.f/width,1.f/height},v.grade,
            {opts.cm*.01f,opts.cm?std::min(24.f,opts.radius*height/1440.f):-1.f,float(opts.radius),v.bounce},
            {dt,retained?.72f:0.f,float(opts.quality&3),float(mask|(hdrBloom?32:0))},
            v.right,v.up,v.forward,old.right,old.up,old.forward,diff,{float(opts.quality>>2),v.aim,motion,maskFrame==v.frame?1.f:0.f}};
        ctx->CopyResource(raw.image.Get(),frame);
        ctx->UpdateSubresource(params.Get(),0,nullptr,&c,0,0);
        if((mask&4)&&!opts.cm){
            if(!continuity){
                const float zero[4]={};
                ctx->ClearUnorderedAccessViewFloat(lensOut.Get(),zero);
            }
            ctx->CSSetShader(focus.Get(),nullptr,0);
            ctx->CSSetConstantBuffers(0,1,params.GetAddressOf());
            ctx->CSSetShaderResources(1,1,&z);
            if(maskFrame==v.frame)ctx->CSSetShaderResources(8,1,weapon.read.GetAddressOf());
            ctx->CSSetUnorderedAccessViews(0,1,lensOut.GetAddressOf(),nullptr);
            ctx->Dispatch(1,1,1);
            ID3D11UnorderedAccessView* none=nullptr;
            ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
        }
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetConstantBuffers(0,1,params.GetAddressOf());
        ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
        ctx->PSSetShaderResources(0,1,raw.read.GetAddressOf());
        ctx->PSSetShaderResources(1,1,&z);
        if(maskFrame==v.frame)ctx->PSSetShaderResources(8,1,weapon.read.GetAddressOf());
        auto pass=[&](ID3D11PixelShader* ps,ID3D11RenderTargetView* target,unsigned div){
            D3D11_VIEWPORT vp={0,0,float((width+div-1)/div),float((height+div-1)/div),0,1};
            ctx->RSSetViewports(1,&vp);
            ctx->OMSetRenderTargets(1,&target,nullptr);
            ctx->PSSetShader(ps,nullptr,0);
            ctx->Draw(3,0);
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
        };
        if(mask&8){
            pass(ao.Get(),contact.write.Get(),2);
            ctx->PSSetShaderResources(2,1,contact.read.GetAddressOf());
        }
        if(retained)ctx->PSSetShaderResources(3,1,history[current^1].read.GetAddressOf());
        pass(resolve.Get(),history[current].write.Get(),1);
        ctx->PSSetShaderResources(4,1,history[current].read.GetAddressOf());
        if(mask&4){
            ctx->PSSetShaderResources(5,1,lensState.GetAddressOf());
            pass(prefilter.Get(),half.write.Get(),2);
            if(width>=7&&height>=7)ctx->GenerateMips(half.read.Get());
            ctx->PSSetShaderResources(6,1,half.read.GetAddressOf());
        }
        if(mask&2){
            if(hdrBloom)ctx->PSSetShaderResources(9,1,highlights.read.GetAddressOf());
            pass(bloom.Get(),glare.write.Get(),4);
            ctx->PSSetShaderResources(7,1,glare.read.GetAddressOf());
        }
        pass(finish.Get(),back,1);
        ComPtr<ID3D11CommandList> commands;
        if(FAILED(ctx->FinishCommandList(FALSE,&commands)))return false;
        main->ExecuteCommandList(commands.Get(),TRUE);
        if(mask&16)current^=1;
        previous=v;valid=true;last=opts;
        return true;
    }
};
static std::unique_ptr<Post> pass;
void markWeapon(ID3D11DeviceContext* main,ID3D11DepthStencilView* depth,unsigned frame){
    if(pass)pass->mark(main,depth,frame);
}
void release(){
    pass.reset();highlights={};highlightFrame=~0u;
    std::lock_guard<std::mutex> lock(guard);
    stats={};
}
void render(ID3D11Device* gpu,ID3D11DeviceContext* main,ID3D11RenderTargetView* back,
            ID3D11ShaderResourceView* positions,const View& view){
    Options options;
    {std::lock_guard<std::mutex> lock(guard);options=requested;}
    options.periphery=(options.mask>>16)&127;
    options.mask&=31;
    const unsigned contacts=view.linearContact?(options.mask&8):0;
    options.mask&=~contacts;
    if(!options.mask){
        if(pass)release();
        std::lock_guard<std::mutex> lock(guard);
        stats.applied=options.revision;stats.mask=contacts;stats.state=contacts?1:0;
        return;
    }
    auto fail=[](int why){
        std::lock_guard<std::mutex> lock(guard);
        stats.mask=0;stats.state=why;
    };
    if(!gpu||!main||!back){fail(-1);return;}
    ComPtr<ID3D11Resource> resource;
    ComPtr<ID3D11Texture2D> texture;
    back->GetResource(&resource);
    if(FAILED(resource.As(&texture))){fail(-1);return;}
    D3D11_TEXTURE2D_DESC d={};
    texture->GetDesc(&d);
    if(d.SampleDesc.Count!=1||d.ArraySize!=1||d.MipLevels!=1||
       (d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM&&d.Format!=DXGI_FORMAT_B8G8R8A8_UNORM)){fail(-2);return;}
    D3D11_SHADER_RESOURCE_VIEW_DESC zd={};
    if(positions)positions->GetDesc(&zd);
    bool depth=positions&&zd.ViewDimension==D3D11_SRV_DIMENSION_TEXTURE2D;
    if(depth){
        ComPtr<ID3D11Resource> res;
        ComPtr<ID3D11Texture2D> pos;
        positions->GetResource(&res);
        D3D11_TEXTURE2D_DESC pd={};
        if(SUCCEEDED(res.As(&pos)))pos->GetDesc(&pd);
        depth=pd.Width==d.Width&&pd.Height==d.Height&&pd.SampleDesc.Count==1;
    }
    if(!depth){positions=nullptr;options.mask&=3;}
    if(!(options.mask&3)&&!depth){fail(-3);return;}
    if(!pass||pass->owner!=gpu||pass->width!=d.Width||pass->height!=d.Height||pass->format!=d.Format||
       pass->layers!=(options.mask&30)){
        pass=std::make_unique<Post>();
        if(!pass->init(gpu,d,options.mask)){fail(-4);return;}
    }
    if(!pass->ready){fail(-4);return;}
    bool retained=false;
    if(!pass->draw(main,resource.Get(),back,positions,view,options,retained)){fail(-5);return;}
    std::lock_guard<std::mutex> lock(guard);
    stats.applied=options.revision;stats.mask=options.mask|contacts;stats.state=depth?1:2;
    stats.highlights=(options.mask&2)&&highlightFrame==view.frame&&highlights.read;
    stats.weapon=pass->maskFrame==view.frame;stats.aim=unsigned(1000*view.aim);stats.motion=unsigned(1000*pass->motion);
    stats.w=d.Width;stats.h=d.Height;stats.frames++;if(retained)stats.history++;
}
}

GammaFrame12::Controls GammaFrame12::controls(){
    std::lock_guard<std::mutex> lock(GammaPostR4::guard);
    return GammaPostR4::worldOptions;
}
void GammaFrame12::acknowledge(const View& v,unsigned mask){
    std::lock_guard<std::mutex> lock(GammaPostR4::guard);
    auto& out=GammaPostR4::stats;
    out.applied=GammaPostR4::requested.revision;
    out.mask=mask;out.w=v.camera.w;out.h=v.camera.h;out.state=3;++out.frames;
    const auto native=report();
    out.highlights=(mask&2)!=0;out.weapon=native.hands>0;
    out.aim=out.weapon?v.camera.quality>>8:0;out.motion=0;
    out.history=GammaLightR4::status().history;
    GammaPostR4::skyState=0;
}

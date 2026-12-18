#include "../../xrEngine/GammaPlay.h"
// Capture R4 after the final pass. Never wait on the GPU for an editor frame.
static void GammaPlayPresent(IDXGISwapChain* chain){
    auto* host=GammaPlayActive;
    if(!host->wantsFrame(host->self))return;
    ID3D11Texture2D* src=nullptr;
    if(FAILED(chain->GetBuffer(0,__uuidof(ID3D11Texture2D),(void**)&src)))return;
    D3D11_TEXTURE2D_DESC d{};
    src->GetDesc(&d);
    const bool bgra=d.Format==DXGI_FORMAT_B8G8R8A8_UNORM;
    if(d.SampleDesc.Count!=1||(!bgra&&d.Format!=DXGI_FORMAT_R8G8B8A8_UNORM)){src->Release();return;}
    ID3D11Device* gpu=nullptr;
    ID3D11DeviceContext* ctx=nullptr;
    src->GetDevice(&gpu);
    gpu->GetImmediateContext(&ctx);
    struct Transfer {
        ID3D11Texture2D* target=nullptr;
        unsigned width=0,height=0;
        bool pending=false,paired=false;
        DXGI_FORMAT format=DXGI_FORMAT_UNKNOWN;
        ID3D11Texture2D* positions=nullptr;
        GammaPlay::Camera camera{};
        void reset(){
            if(target)target->Release();
            if(positions)positions->Release();
            target=positions=nullptr;pending=paired=false;
        }
        ~Transfer(){reset();}
    };
    static Transfer slot;
    if(slot.target&&(slot.width!=d.Width||slot.height!=d.Height||slot.format!=d.Format)){
        slot.reset();
    }
    if(!slot.target){
        d.Usage=D3D11_USAGE_STAGING;d.BindFlags=0;d.MiscFlags=0;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        gpu->CreateTexture2D(&d,nullptr,&slot.target);
        slot.width=d.Width;slot.height=d.Height;slot.format=d.Format;
    }
    if(slot.target&&slot.pending){
        D3D11_MAPPED_SUBRESOURCE map{};
        if(SUCCEEDED(ctx->Map(slot.target,0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&map))){
            D3D11_MAPPED_SUBRESOURCE z{};
            if(!slot.paired||SUCCEEDED(ctx->Map(slot.positions,0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&z))){
                host->frame(host->self,map.pData,d.Width,d.Height,map.RowPitch,bgra,&slot.camera,z.pData,z.RowPitch);
                if(slot.paired)ctx->Unmap(slot.positions,0);
                slot.pending=false;
            }
            ctx->Unmap(slot.target,0);
        }
    }
    if(slot.target&&!slot.pending){
        slot.paired=false;
        const auto& p=Device.vCameraPosition;
        const auto& f=Device.vCameraDirection;
        const auto& up=Device.vCameraTop;
        slot.camera={p.x,p.y,-p.z,f.x,f.y,-f.z,up.x,up.y,-up.z,Device.mProject._22};
        auto* rt=RImplementation.Target;
        if(host->needsDepth(host->self)&&rt&&rt->rt_Position&&RImplementation.currentViewPort==MAIN_VIEWPORT){
            auto* resource=rt->rt_Position->pTexture->surface_get();
            ID3D11Texture2D* pos=nullptr;
            if(resource&&SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D),(void**)&pos))){
                D3D11_TEXTURE2D_DESC desc{};
                pos->GetDesc(&desc);
                if(desc.Format==DXGI_FORMAT_R16G16B16A16_FLOAT&&desc.SampleDesc.Count==1&&desc.Width==d.Width&&desc.Height==d.Height){
                    if(!slot.positions){
                        desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.MiscFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
                        gpu->CreateTexture2D(&desc,nullptr,&slot.positions);
                    }
                    if(slot.positions){
                        ctx->CopyResource(slot.positions,pos);
                        slot.paired=true;
                    }
                }
                pos->Release();
            }
            if(resource)resource->Release();
        }
        ctx->CopyResource(slot.target,src);
        slot.pending=true;
    }
    ctx->Release();gpu->Release();src->Release();
}

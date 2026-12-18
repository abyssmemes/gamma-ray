// Standalone R4 owns its swap chain. Inside GRE only the host presents.
// The remaining D3D11 boot and UI commands use the host's D3D12 queue.
#include "../../xrEngine/GammaPlay.h"
HRESULT GammaRasterOnHost(void*,ID3D11Device**,ID3D11DeviceContext**,D3D_FEATURE_LEVEL*);
static HRESULT GammaRasterDevice(D3D_DRIVER_TYPE driver,UINT flags,D3D_FEATURE_LEVEL* levels,UINT count,
        DXGI_SWAP_CHAIN_DESC* desc,IDXGISwapChain** chain,ID3D11Device** device,
        D3D_FEATURE_LEVEL* level,ID3D11DeviceContext** context){
    *chain=nullptr;
    auto* host=GammaPlayActive;
    if(host&&host->surface){
        void* queue=nullptr;
        if(host->surface(host->self,&queue,nullptr,nullptr,0,nullptr)&&queue){
            const auto hr=GammaRasterOnHost(queue,device,context,level);
            if(SUCCEEDED(hr)){
                desc->Windowed=TRUE;
                Msg("* GRE: legacy R4 raster commands routed to host D3D12 queue");
                return hr;
            }
            Msg("! GRE: D3D11On12 unavailable (0x%08x), using compatibility raster",hr);
        }
    }
    static HMODULE d3d=LoadLibraryExW(L"d3d11.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!d3d)return E_NOINTERFACE;
    if(host){
        auto create=reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(d3d,"D3D11CreateDevice"));
        desc->Windowed=TRUE;
        if(!create)return E_NOINTERFACE;
        return create(nullptr,driver,nullptr,flags,levels,count,D3D11_SDK_VERSION,device,level,context);
    }
    auto standalone=reinterpret_cast<decltype(&D3D11CreateDeviceAndSwapChain)>(GetProcAddress(d3d,"D3D11CreateDeviceAndSwapChain"));
    if(!standalone)return E_NOINTERFACE;
    return standalone(nullptr,driver,nullptr,flags,levels,count,D3D11_SDK_VERSION,desc,chain,device,level,context);
}
static HRESULT GammaOffscreen(ID3D11Device* gpu,const DXGI_SWAP_CHAIN_DESC& source,ID3D11Texture2D** out){
    D3D11_TEXTURE2D_DESC d={};
    d.Width=source.BufferDesc.Width;d.Height=source.BufferDesc.Height;
    d.MipLevels=1;d.ArraySize=1;d.Format=source.BufferDesc.Format;
    d.SampleDesc=source.SampleDesc;d.BindFlags=D3D11_BIND_RENDER_TARGET;
    return gpu->CreateTexture2D(&d,nullptr,out);
}
HRESULT GammaBackBuffer(ID3D11Texture2D** out){
    *out=nullptr;
    if(HW.m_pSwapChain)return HW.m_pSwapChain->GetBuffer(0,__uuidof(ID3D11Texture2D),reinterpret_cast<void**>(out));
    auto it=HW.viewPortsRTZB.find(MAIN_VIEWPORT);
    if(it==HW.viewPortsRTZB.end()||!it->second.baseRT)return E_FAIL;
    ID3D11Resource* resource=nullptr;
    it->second.baseRT->GetResource(&resource);
    if(!resource)return E_FAIL;
    *out=static_cast<ID3D11Texture2D*>(resource);
    return S_OK;
}

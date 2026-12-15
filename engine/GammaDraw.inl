#include "../../xrCDB/GammaSpatial.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
namespace GammaDraw {
using Microsoft::WRL::ComPtr;
static const char shader[]=
#include "GammaBridge.inc"
;
struct Vertex { Fvector p,n;unsigned material; };
struct Frame { Fmatrix vp,view; };
struct Bridge {
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vb[3],constants;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11Query> coverage;
    bool sampled=false,confirmed=false;
    unsigned count[3]{};
    bool compile(const char* stage,const char* target,ID3DBlob** out){
        ComPtr<ID3DBlob> err;
        HRESULT hr=D3DCompile(shader,sizeof(shader)-1,"GammaBridge",nullptr,nullptr,stage,target,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,out,err.GetAddressOf());
        if(FAILED(hr))Msg("! Gamma shader: %s",err?(char*)err->GetBufferPointer():stage);
        return SUCCEEDED(hr);
    }
    bool create(const CDB::MODEL* model){
        auto* dev=HW.pDevice;
        if(FAILED(dev->CreateDeferredContext(0,ctx.GetAddressOf())))return false;
        ComPtr<ID3DBlob> vert,pix;
        if(!compile("VS","vs_5_0",vert.GetAddressOf())||!compile("PS","ps_5_0",pix.GetAddressOf()))return false;
        if(FAILED(dev->CreateVertexShader(vert->GetBufferPointer(),vert->GetBufferSize(),nullptr,vs.GetAddressOf()))||
           FAILED(dev->CreatePixelShader(pix->GetBufferPointer(),pix->GetBufferSize(),nullptr,ps.GetAddressOf())))return false;
        D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32_UINT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        if(FAILED(dev->CreateInputLayout(elements,3,vert->GetBufferPointer(),vert->GetBufferSize(),layout.GetAddressOf())))return false;
        D3D11_BUFFER_DESC b{};
        b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;b.ByteWidth=sizeof(Frame);b.Usage=D3D11_USAGE_DEFAULT;
        if(FAILED(dev->CreateBuffer(&b,nullptr,constants.GetAddressOf())))return false;
        for(int i=0;i<3;i++){
            auto* p=GammaSpatial::part(model,i);
            const auto* v=p->model.get_verts();
            std::vector<Vertex> vertices;
            for(int j=0;j<p->model.get_tris_count();++j){
                const auto& tri=p->model.get_tris()[j];
                Fvector ab,ac,n;
                ab.sub(v[tri.verts[1]],v[tri.verts[0]]);ac.sub(v[tri.verts[2]],v[tri.verts[0]]);
                n.crossproduct(ab,ac).normalize_safe();
                for(auto k:tri.verts)vertices.push_back(Vertex{v[k],n,p->surfaces[j]});
            }
            count[i]=unsigned(vertices.size());
            b.BindFlags=D3D11_BIND_VERTEX_BUFFER;b.ByteWidth=sizeof(Vertex)*count[i];b.Usage=D3D11_USAGE_IMMUTABLE;
            D3D11_SUBRESOURCE_DATA init{vertices.data(),0,0};
            if(FAILED(dev->CreateBuffer(&b,&init,vb[i].GetAddressOf())))return false;
        }
        D3D11_DEPTH_STENCIL_DESC z{};
        z.DepthEnable=TRUE;z.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;z.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        z.StencilEnable=TRUE;z.StencilReadMask=255;z.StencilWriteMask=127;
        z.FrontFace={D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_REPLACE,D3D11_COMPARISON_ALWAYS};
        z.BackFace=z.FrontFace;
        if(FAILED(dev->CreateDepthStencilState(&z,depth.GetAddressOf())))return false;
        D3D11_RASTERIZER_DESC r{};
        r.FillMode=D3D11_FILL_SOLID;r.CullMode=D3D11_CULL_NONE;r.DepthClipEnable=TRUE;
        if(FAILED(dev->CreateRasterizerState(&r,raster.GetAddressOf())))return false;
        D3D11_QUERY_DESC q{D3D11_QUERY_OCCLUSION,0};
        return SUCCEEDED(dev->CreateQuery(&q,coverage.GetAddressOf()));
    }
    void render(const CDB::MODEL* model){
        auto* immediate=HW.pContext;
        if(sampled&&!confirmed){
            UINT64 pixels=0;
            if(immediate->GetData(coverage.Get(),&pixels,sizeof pixels,D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK){
                sampled=false;
                if(pixels>0){
                    confirmed=true;
                    Msg("* Gamma bridge: %llu depth samples passed",pixels);
                }
            }
        }
        ComPtr<ID3D11RenderTargetView> a,b;
        ComPtr<ID3D11DepthStencilView> z;
        ID3D11RenderTargetView* targets[2]{};
        immediate->OMGetRenderTargets(2,targets,z.GetAddressOf());
        a.Attach(targets[0]);b.Attach(targets[1]);
        if(!a||!b||!z)return;
        D3D11_VIEWPORT viewport{};UINT num=1;
        immediate->RSGetViewports(&num,&viewport);
        if(!num)return;
        Frame frame{Device.mFullTransform,Device.mView};
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&frame,0,0);
        ctx->OMSetRenderTargets(2,targets,z.Get());ctx->OMSetDepthStencilState(depth.Get(),1);
        ctx->RSSetViewports(1,&viewport);ctx->RSSetState(raster.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->IASetInputLayout(layout.Get());
        ctx->VSSetShader(vs.Get(),nullptr,0);ctx->VSSetConstantBuffers(0,1,constants.GetAddressOf());
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        UINT stride=sizeof(Vertex),offset=0,submitted=0;
        CFrustum f;f.CreateFromMatrix(Device.mFullTransform,FRUSTUM_P_ALL);
        const bool measure=!sampled&&!confirmed;
        if(measure)ctx->Begin(coverage.Get());
        for(int i=0;i<3;i++){
            u32 mask=f.getMask();
            if(!f.testAABB(&GammaSpatial::part(model,i)->bounds.min.x,mask))continue;
            ctx->IASetVertexBuffers(0,1,vb[i].GetAddressOf(),&stride,&offset);
            ctx->Draw(count[i],0);++submitted;
        }
        if(measure)ctx->End(coverage.Get());
        ComPtr<ID3D11CommandList> list;
        if(FAILED(ctx->FinishCommandList(FALSE,list.GetAddressOf())))return;
        immediate->ExecuteCommandList(list.Get(),TRUE);
        if(measure)sampled=true;
        if(confirmed)GammaSpatial::draws(submitted);
    }
};
static Bridge* active=nullptr;
static bool failed=false;
static void render(){
    if(!g_pGameLevel||!strstr(Core.Params,"-gamma_seam")||failed)return;
    auto* model=g_pGameLevel->ObjectSpace.GetStaticModel();
    if(!GammaSpatial::part(model,0))return;
    if(!active){
        active=new Bridge;
        if(!RImplementation.o.dx10_gbuffer_opt||!active->create(model)){
            Msg("! Gamma bridge: requires DX11 optimized G-buffer");
            failed=true;return;
        }
    }
    active->render(model);
}
}
void GammaReleaseBridge(){delete GammaDraw::active;GammaDraw::active=nullptr;GammaDraw::failed=false;}

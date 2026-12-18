#include "../../xrCDB/GammaSpatial.h"
#include "../../xrCDB/GammaLand.h"
#include "../../xrCDB/GammaPass.h"
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include "../../xrEngine/GammaBatch.h"
#include "../../xrEngine/GammaRegionPlan.h"
#include "../../xrEngine/GammaHeadroom.h"
#include <wrl/client.h>
#include "GammaStand.h"
namespace GammaCutR4 { extern std::vector<Fvector> fragments,stairRim,gateRim; }
namespace GammaAtlasR4 {
    extern bool indirect;
    bool sheltered();
}
namespace GammaDraw {
using Microsoft::WRL::ComPtr;
static const char shader[]=
#include "GammaBridge.inc"
;
struct Vertex { Fvector p,n;unsigned material;float blend,tip; };
// Render-only ground cover. A blade starts inside one triangle, so its base
// follows that exact facet, even where the neighbouring grid belongs to another mesh.
static void cover(std::vector<Vertex>& out,const Vertex* tri,unsigned seed,const GammaPass::Road* route=nullptr){
    auto random=[&](){seed=seed*1664525u+1013904223u;return float(seed>>8)/16777216.f;};
    const float a=random(),b=random()*(1-a),c=1-a-b;
    const Fvector& n=tri[0].n;
    Fvector p;p.mul(tri[0].p,a).mad(tri[1].p,b).mad(tri[2].p,c);
    const float trail=route?route->sample(-p.z).x:255.7f+.34f*(p.z-494.f)+1.6f*sinf((494.f-p.z)*.136f);
    const float edge=_abs(p.x-trail);
    if(n.y<.81f || edge<(route?3.45f:1.58f) || (!route&&p.y<8) || (edge<2.1f && random()<.8f))return;
    const float blend=route?.55f:tri[0].blend*a+tri[1].blend*b+tri[2].blend*c;
    const float patch=.5f+.25f*sinf(p.x*1.31f+p.z*.52f)+.25f*sinf(p.x*.83f-p.z*1.1f);
    if(random()>patch+.14f)return;
    const float height=(.12f+.23f*random()+.12f*blend)*(.45f+patch);
    for(int k=0;k<6;k++){
        const float angle=random()*6.283185f,dx=cosf(angle),dz=sinf(angle);
        const float half=.011f+random()*.017f;
        Fvector l=p,r=p,t=p;
        l.x+=dx*half;l.z+=dz*half;r.x-=dx*half;r.z-=dz*half;
        l.y-=.012f;r.y-=.012f;
        t.y+=height*(.45f+.6f*random());t.x+=height*(.13f+dz*.48f);t.z-=height*dx*.48f;
        out.push_back({l,n,7,blend,0});out.push_back({r,n,7,blend,0});out.push_back({t,n,7,blend,1});
    }
}
struct Frame { Fmatrix vp,view; Fvector4 clock,eye; };
static void passGeometry(const GammaPass::Road& road,const GammaSpatial::Part& part,int index,
    std::vector<Vertex>& vertices,Fbox& bounds){
    const auto* v=part.model.get_verts();
    bounds.invalidate();
    auto append=[&](Fvector a,Fvector b,Fvector c,int id){
        float s=-(a.z+b.z+c.z)/3.f;
        if((s<600?0:s<750?1:2)!=index)return;
        Fvector n;n.mknormal(a,b,c);
        Vertex facet[3];
        unsigned k=0;
        for(auto p:{a,b,c}){
            Fvector normal=n;
            if(id>=0&&id<GammaPass::gridFaces){
                const int stride=GammaPass::width;
                int j=int(-p.z)-447,i=int(p.x)+129,r=j*stride+i;
                if(i>0&&i+1<stride&&j>0&&j+1<GammaPass::depth)
                    normal.set(v[r-1].y-v[r+1].y,2,v[r+stride].y-v[r-stride].y).normalize();
            }
            bounds.modify(p);
            float x=p.x-road.sample(-p.z).x;
            facet[k]={p,normal,8,x,0};vertices.push_back(facet[k++]);
        }
        if(id>=0&&id<GammaPass::gridFaces)cover(vertices,facet,unsigned(id)*2654435761u,&road);
    };
    for(int j=0;j<part.model.get_tris_count();j++){
        if(part.surfaces[j]==9)continue;
        const auto* t=part.model.get_tris()[j].verts;
        append(v[t[0]],v[t[1]],v[t[2]],j);
    }
    for(unsigned j=0;j<part.water.size();++j){
        const auto& pool=GammaBiome::roadPools[j];
        const float s=-pool.z;
        if((s<600?0:s<750?1:2)!=index)continue;
        auto corner=[&](float dx,float dz){
            Fvector p{pool.x+dx*pool.rx,part.water[j],pool.z+dz*pool.rz};
            bounds.modify(p);vertices.push_back({p,{0,1,0},15,dx,dz});
        };
        constexpr float a=1.16f;
        corner(-a,-a);corner(-a,a);corner(a,a);
        corner(-a,-a);corner(a,a);corner(a,-a);
    }
    const auto& f=GammaCutR4::fragments;
    for(size_t j=0;j<f.size();j+=3)append(f[j],f[j+1],f[j+2],-1);
    bounds.grow(.6f);
}
#include "../../xrEngine/GammaMemoryMonitor.inl"
#include "GammaTrailR4.inl"
#include "GammaFarGroves.inl"
struct Bridge {
    Trail trail;
    FarGroves farTrees;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11Buffer> vb[5],constants;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11Query> coverage;
    bool sampled=false,confirmed=false;
    unsigned count[5]{};
    Fbox bounds[5];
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
        if(!GammaAtlasR4::stems.empty()&&!strstr(Core.Params,"-gamma_cpu_groves")){
            ComPtr<ID3DBlob> c,v,p;
            GammaAtlasR4::indirect=compile("CSCanopy","cs_5_0",c.GetAddressOf())&&
                compile("VSCanopy","vs_5_0",v.GetAddressOf())&&compile("PSCanopy","ps_5_0",p.GetAddressOf())&&
                farTrees.create(dev,c.Get(),v.Get(),p.Get());
            if(!GammaAtlasR4::indirect)Msg("! Gamma canopy: CPU fallback");
        }
        D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R32G32B32_FLOAT,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R32_UINT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,28,D3D11_INPUT_PER_VERTEX_DATA,0}
        };
        if(FAILED(dev->CreateInputLayout(elements,4,vert->GetBufferPointer(),vert->GetBufferSize(),layout.GetAddressOf())))return false;
        D3D11_BUFFER_DESC b{};
        b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;b.ByteWidth=sizeof(Frame);b.Usage=D3D11_USAGE_DEFAULT;
        if(FAILED(dev->CreateBuffer(&b,nullptr,constants.GetAddressOf())))return false;
        auto* route=GammaPass::road(model);
        for(int i=0;i<5;i++){
            std::vector<Vertex> vertices;
            if(i==3){
                const auto& rim=GammaCutR4::gateRim;
                if(rim.empty())continue;
                bounds[i].invalidate();
                for(size_t j=0;j<rim.size();j+=3){
                    Fvector normal;normal.mknormal(rim[j],rim[j+1],rim[j+2]);
                    for(unsigned k=0;k<3;k++){
                        const auto& p=rim[j+k];bounds[i].modify(p);
                        vertices.push_back({p,normal,14,0,0});
                    }
                }
            }
            else if(i==4){
                const auto* atlas=GammaAtlas::current(model);
                if(!atlas||!atlas->shaft.flights)break;
                const auto* p=GammaSpatial::part(model,6);
                if(!p)break;
                bounds[i]=p->bounds;
                auto tri=[&](Fvector a,Fvector b,Fvector c,unsigned id){
                    Fvector n;n.mknormal(a,b,c);
                    for(auto point:{a,b,c}){
                        bounds[i].modify(point);
                        vertices.push_back(Vertex{point,n,id,bounds[i].max.y-point.y,0});
                    }
                };
                const auto* v=p->model.get_verts();
                for(int j=0;j<p->model.get_tris_count();++j){
                    const auto* t=p->model.get_tris()[j].verts;
                    if(p->surfaces[j]!=12){tri(v[t[0]],v[t[1]],v[t[2]],p->surfaces[j]);continue;}
                    // Two triangles per collision ramp. Visual treads straddle
                    // its plane, so the controller never bounces on the nosing.
                    const auto &a=v[t[0]],&b=v[t[1]],&c=v[t[2]];
                    const float dy=(b.y-a.y)/14.f,dz=(b.z-a.z)/14.f;
                    auto strip=[&](float z0,float y0,float z1,float y1,unsigned id){
                        Fvector p0{a.x,y0,z0},p1{a.x,y1,z1},p2{c.x,y1,z1},p3{c.x,y0,z0};
                        tri(p0,p1,p2,id);tri(p0,p2,p3,id);
                    };
                    for(int k=0;k<14;k++){
                        float y=a.y+dy*(k+.5f),z=a.z+dz*k;
                        strip(z,k?y-dy:a.y,z,y,13);
                        strip(z,y,z+dz,y,12);
                        if(k==13)strip(b.z,y,b.z,b.y,13);
                    }
                    ++j;
                }
                const auto& rim=GammaCutR4::stairRim;
                for(size_t j=0;j<rim.size();j+=3)tri(rim[j],rim[j+1],rim[j+2],14);
                Msg("* Gamma stair: R4 %u triangles, %u rim",unsigned(vertices.size()/3),unsigned(rim.size()/3));
            }
            else if(route)passGeometry(*route,*GammaSpatial::part(model,1),i,vertices,bounds[i]);
            else {
            auto* p=GammaSpatial::part(model,i);
            bounds[i]=p->bounds;
            const auto* v=p->model.get_verts();
            const auto* land=GammaLand::shading(model,i);
            vertices.reserve(p->model.get_tris_count()*(land?15:3));
            for(int j=0;j<p->model.get_tris_count();++j){
                const auto& tri=p->model.get_tris()[j];
                if(land){
                    Vertex facet[3];
                    for(int k=0;k<3;k++){
                        unsigned id=tri.verts[k];
                        facet[k]={v[id],land[id].normal,6,land[id].blend,0};
                        vertices.push_back(facet[k]);
                    }
                    cover(vertices,facet,(unsigned(j)+81937u*i)*2654435761u);
                    continue;
                }
                Fvector ab,ac,n;
                ab.sub(v[tri.verts[1]],v[tri.verts[0]]);ac.sub(v[tri.verts[2]],v[tri.verts[0]]);
                n.crossproduct(ab,ac).normalize_safe();
                for(auto k:tri.verts)vertices.push_back(Vertex{v[k],n,p->surfaces[j],0,0});
            }
            if(land){
                auto append=[&](const Fvector* f,unsigned size){
                    for(unsigned j=0;j<size;j+=3){
                        float z=(f[j].z+f[j+1].z+f[j+2].z)/3;
                        if((z>=480?0:z>=464?1:2)!=i)continue;
                        Fvector n;n.mknormal(f[j],f[j+1],f[j+2]);
                        for(int k=0;k<3;++k){
                            const auto& pt=f[j+k];
                            bounds[i].modify(pt);
                            float t=std::clamp((480.f-pt.z)/16.f,0.f,1.f);
                            vertices.push_back({pt,n,6,t*t*(3-2*t),0});
                        }
                    }
                };
                append(GammaCutR4::fragments.data(),unsigned(GammaCutR4::fragments.size()));
            }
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
    void render(const CDB::MODEL* model,ID3D11RenderTargetView* color,ID3D11RenderTargetView* position,ID3D11DepthStencilView* z){
        trail.service(model);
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
        // An empty native sector can leave the occlusion pass bound until the
        // next RCache draw. Bind the actual scene MRTs even on an empty road.
        ID3D11RenderTargetView* targets[2]{position,color};
        if(!position||!color||!z)return;
        D3D11_VIEWPORT viewport{};UINT num=1;
        immediate->RSGetViewports(&num,&viewport);
        if(!num)return;
        const auto& eye=Device.vCameraPosition;
        farTrees.prepare(ctx.Get(),trail.monitor.policy.level!=0);
        Frame frame{Device.mFullTransform,Device.mView,
            {Device.fTimeGlobal,float(GammaAtlasR4::batches.size()*20),GammaAtlasR4::viewDepth()+4.f,std::max(Device.mProject._11,Device.mProject._22)},
            {eye.x,eye.y,eye.z,float(farTrees.size)}};
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&frame,0,0);
        ctx->OMSetRenderTargets(2,targets,z);ctx->OMSetDepthStencilState(depth.Get(),1);
        ctx->RSSetViewports(1,&viewport);ctx->RSSetState(raster.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);ctx->IASetInputLayout(layout.Get());
        ctx->VSSetShader(vs.Get(),nullptr,0);ctx->VSSetConstantBuffers(0,1,constants.GetAddressOf());
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->PSSetConstantBuffers(0,1,constants.GetAddressOf());
        UINT stride=sizeof(Vertex),offset=0,submitted=0;
        CFrustum f;f.CreateFromMatrix(Device.mFullTransform,FRUSTUM_P_ALL);
        const bool measure=!sampled&&!confirmed;
        if(measure)ctx->Begin(coverage.Get());
        for(int i=0;i<5;i++){
            if(!count[i])continue;
            u32 mask=f.getMask();
            if(!f.testAABB(&bounds[i].min.x,mask))continue;
            ctx->IASetVertexBuffers(0,1,vb[i].GetAddressOf(),&stride,&offset);
            ctx->Draw(count[i],0);++submitted;
        }
        trail.draw(ctx.Get(),f);
        farTrees.render(ctx.Get(),constants.Get());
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
static void render(ID3D11RenderTargetView* color,ID3D11RenderTargetView* position,ID3D11DepthStencilView* z){
    if(!g_pGameLevel||failed||(!strstr(Core.Params,"-gamma_seam")&&!strstr(Core.Params,"-gamma_land")&&!strstr(Core.Params,"-gamma_yanov")))return;
    auto* model=g_pGameLevel->ObjectSpace.GetStaticModel();
    if(!GammaSpatial::part(model,0))return;
    if(strstr(Core.Params,"-gamma_yanov")&&!GammaPass::road(model))return;
    if(!active){
        active=new Bridge;
        if(!RImplementation.o.dx10_gbuffer_opt||!active->create(model)){
            Msg("! Gamma bridge: requires DX11 optimized G-buffer");
            failed=true;return;
        }
    }
    active->render(model,color,position,z);
}
}
void GammaReleaseBridge(){delete GammaDraw::active;GammaDraw::active=nullptr;GammaDraw::failed=false;}

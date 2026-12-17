#include "../engine/GammaHorizon.cpp"
#include <cassert>
#include <chrono>
using namespace GammaHorizon;
using Scene=StaticScene;
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;for(auto section:shaderSections)shader+=section;
    auto compile=[&](const char* name,const char* profile){
        ComPtr<ID3DBlob> code,err;
        auto hr=D3DCompile(shader.data(),shader.size(),"groups",nullptr,nullptr,name,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        dx(hr);return code;
    };
    GammaMemory::Ledger ledger({8<<20,16<<20});
    for(UINT groups:{8u,64u,512u}){
    Scene scene(ledger);
    const D3D11_INPUT_ELEMENT_DESC attributes[]={
        {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"NORMAL",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,16,D3D11_INPUT_PER_VERTEX_DATA,0},
        {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,20,D3D11_INPUT_PER_VERTEX_DATA,0}};
    scene.initGroups(d.Get(),compile,attributes);
    auto buffer=[&](UINT bytes,UINT flags,const void* data=nullptr){
        D3D11_BUFFER_DESC b{};b.ByteWidth=bytes;b.BindFlags=flags;
        D3D11_SUBRESOURCE_DATA src{data};ComPtr<ID3D11Buffer> out;
        dx(d->CreateBuffer(&b,data?&src:nullptr,&out));return out;
    };
    D3D11_TEXTURE2D_DESC z{};z.Width=z.Height=64;z.MipLevels=z.ArraySize=z.SampleDesc.Count=1;
    z.Format=DXGI_FORMAT_R32_TYPELESS;z.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    constexpr UINT items=8192,runs=4;
    auto camera=buffer(sizeof(View),D3D11_BIND_CONSTANT_BUFFER);
    View view{};view.forward={0,0,1};view.up={0,1,0};view.right={1,0,0};view.tx=1;view.ty=.66f;
    view.viewport[0]=view.viewport[1]=64;view.culling=1;
    ctx->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
    ctx->VSSetConstantBuffers(0,1,camera.GetAddressOf());
    float occluder[64*64]{};
    for(int i=0;i<64*64;i++)if(i%64>31)occluder[i]=.25f;
    D3D11_SUBRESOURCE_DATA init{occluder,64*sizeof(float)};
    ComPtr<ID3D11Texture2D> depth;dx(d->CreateTexture2D(&z,&init,&depth));
    scene.allocateGroups(d.Get(),depth.Get(),items,2*groups*runs);
    scene.cells.resize(groups);scene.sets.resize(groups);scene.textures.all.resize(runs);
    scene.textures.constants=buffer(sizeof(TextureBank::SurfaceConstants),D3D11_BIND_CONSTANT_BUFFER);
    Scene::Mapped verts[3*runs]{};
    unsigned short ix[3*runs]{};
    for(UINT i=0;i<3*runs;i++){
        ix[i]=i;verts[i].v.p={i%3==0?-.3f:.3f,i%3==2?.25f:-.25f,0};
        verts[i].material=i/3;
    }
    auto vb=buffer(sizeof verts,D3D11_BIND_VERTEX_BUFFER,verts);
    auto ib=buffer(sizeof ix,D3D11_BIND_INDEX_BUFFER,ix);
    for(UINT i=0;i<groups;i++){
        auto& c=scene.cells[i];c.current=0;c.stride=sizeof(Scene::Mapped);
        c.index={i,{3*runs,runs},{-.3f,-.25f,0},{.3f,.25f,0}};
        c.runs=std::make_unique<Scene::Run[]>(runs);c.runCount=runs;
        for(UINT r=0;r<runs;r++)c.runs[r]={r,r*3,3};
        c.mesh=vb;
        if(i%2){c.reuse=ib;c.reuseBytes=sizeof ix;}
        for(UINT j=0;j<items/groups;j++){
            // Right half hidden. Vary counts per mesh, including all-hidden meshes.
            bool right=i%4==1||(i%4!=0&&((j/2)%2));
            float z0=j%2?90.f:30.f;
            scene.placements.push_back({i,{(right?.45f:-.45f)*z0,0,z0},1,0});
        }
    }
    scene.poseSlot.resize(items);scene.chosenMesh.resize(items);
    scene.regions.resize(1);scene.regions[0].current=0;
    scene.regions[0].index={0,{items,UINT_MAX},{-75,-1,29},{75,1,91}};
    scene.records.resize(2*items);scene.commands.resize(2*groups*runs);
    scene.planGroups(0,0);
    z.Format=DXGI_FORMAT_D32_FLOAT;z.BindFlags=D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> target;ComPtr<ID3D11DepthStencilView> dsv;
    dx(d->CreateTexture2D(&z,nullptr,&target));dx(d->CreateDepthStencilView(target.Get(),nullptr,&dsv));
    D3D11_VIEWPORT vp{0,0,64,64,0,1};ctx->RSSetViewports(1,&vp);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,1,0);
    auto filter=[&](bool both){scene.filterGroups(ctx.Get(),camera.Get(),nullptr,0,dsv.Get(),both,64,64);};
    auto verify=[&](bool both){
        D3D11_BUFFER_DESC desc{};scene.gpu.commands->GetDesc(&desc);
        desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        desc.BindFlags=desc.MiscFlags=0;
        ComPtr<ID3D11Buffer> copy;dx(d->CreateBuffer(&desc,nullptr,&copy));
        ctx->CopyResource(copy.Get(),scene.gpu.commands.Get());
        D3D11_MAPPED_SUBRESOURCE map{};dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&map));
        auto gpu=static_cast<const Scene::Command*>(map.pData);
        assert(scene.earlyCount==items/2&&scene.lateCount==items/2&&scene.commandCount==2*groups*runs);
        for(UINT i=0;i<groups;i++)for(int pass:{Scene::Early,Scene::Late}){
            if(!both&&pass==Scene::Early)continue;
            const auto span=scene.sets[i].pass[pass];
            for(UINT r=0;r<runs;r++){
                auto cmd=gpu[span.arg+r];
                assert(cmd.instance==span.first&&cmd.base==(i%2?0:span.first));
                assert(cmd.first==3*r&&cmd.vertices==3);
                assert(cmd.count==(i%4==1?0:i%4==0?span.count:span.count/2));
            }
        }
        ctx->Unmap(copy.Get(),0);
    };
    scene.prepareGroups(ctx.Get(),view,1);
    filter(false);verify(false);
    filter(true);verify(true);
    scene.extraAtomics[0]=scene.extraAtomics[1]=0;scene.needsDispatch=true;
    filter(true);verify(true);
    D3D11_QUERY_DESC query{D3D11_QUERY_PIPELINE_STATISTICS,0};
    ComPtr<ID3D11Query> stats;
    dx(d->CreateQuery(&query,&stats));
    std::vector<double> build,submit;
    using Clock=std::chrono::steady_clock;
    for(UINT trial=0;trial<13;trial++){
        if(!trial)ctx->Begin(stats.Get());
        auto a=Clock::now();
        scene.prepareGroups(ctx.Get(),view,trial+2);
        auto b=Clock::now();
        filter(true);
        for(int pass:{Scene::Early,Scene::Late})scene.drawGroups(ctx.Get(),pass,true,false,nullptr,true);
        auto c=Clock::now();
        if(!trial)ctx->End(stats.Get());
        if(trial>=2){
            build.push_back(std::chrono::duration<double,std::micro>(b-a).count());
            submit.push_back(std::chrono::duration<double,std::micro>(c-b).count());
        }
        verify(true); // synchronize outside timed interval
        if(!trial){
            D3D11_QUERY_DATA_PIPELINE_STATISTICS counts{};
            HRESULT hr=ctx->GetData(stats.Get(),&counts,sizeof counts,0);
            assert(hr==S_OK&&counts.IAPrimitives==items/2*runs);
        }
    }
    std::sort(build.begin(),build.end());std::sort(submit.begin(),submit.end());
    printf("%u groups, %u indirect draws: CPU median prepare %.1f us, filter + submit %.1f us\n",
        groups,scene.commandCount,build[5],submit[5]);
    ctx->ClearState();
    }
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

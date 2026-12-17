#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace GammaHorizon;
using Scene=StaticScene;
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;for(auto section:shaderSections)shader+=section;
    auto compile=[&](const char* name,const char* profile){
        ComPtr<ID3DBlob> code,err;
        auto hr=D3DCompile(shader.data(),shader.size(),"lamp",nullptr,nullptr,name,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        dx(hr);return code;
    };
    GammaMemory::Ledger ledger({8<<20,16<<20});
    LampShadows lamps(ledger);Weather weather(ledger);Scene scene(ledger);Stream stream;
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
    ComPtr<ID3D11Texture2D> depth;dx(d->CreateTexture2D(&z,nullptr,&depth));
    scene.allocateGroups(d.Get(),depth.Get(),6,12);
    scene.cells.resize(3);scene.sets.resize(3);scene.textures.all.resize(3);
    scene.textures.constants=buffer(sizeof(TextureBank::SurfaceConstants),D3D11_BIND_CONSTANT_BUFFER);
    scene.textures.wind=true;
    scene.textures.all[1].d.flags=1|128|64;
    auto& leaf=scene.textures.all[1];
    UINT alpha[2]={0x00ffffff,0xffffffff};z.Width=2;z.Height=1;z.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    D3D11_SUBRESOURCE_DATA init{alpha,8,0};
    dx(d->CreateTexture2D(&z,&init,&leaf.live.image[0]));
    dx(d->CreateShaderResourceView(leaf.live.image[0].Get(),nullptr,&leaf.live.view[0]));leaf.live.top=0;
    D3D11_SAMPLER_DESC filter{};filter.Filter=D3D11_FILTER_MIN_MAG_MIP_POINT;
    filter.AddressU=filter.AddressV=filter.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
    filter.ComparisonFunc=D3D11_COMPARISON_NEVER;filter.MaxLOD=1;
    dx(d->CreateSamplerState(&filter,&scene.textures.sampler));
    for(UINT i=0;i<3;i++){
        auto& c=scene.cells[i];c.current=0;c.stride=sizeof(Scene::Mapped);
        c.index={i,{6,0},{-.48f,0,0},{.48f,1.6f,0}};
        c.runs=std::make_unique<Scene::Run[]>(1);c.runCount=1;c.runs[0]={i,0,6};
        Scene::Mapped verts[6]{};
        for(int k=0;k<6;k++){
            auto& a=verts[k];a.u=k==1||k==4||k==5?1.f:0.f;a.t=k==2||k==3||k==5?1.f:0.f;
            a.v.p={.96f*(a.u-.5f),1.6f*a.t,0};a.v.normal=0x0080ff80;a.v.rgb=0xffffffff;
            a.material=i;
        }
        c.mesh=buffer(sizeof verts,D3D11_BIND_VERTEX_BUFFER,verts);
    }
    scene.placements={{0,{8,-.8f,3},1,0},{1,{1.6f,-.8f,3},1,0},{2,{-1.6f,-.8f,3},1,0}};
    scene.poseSlot.resize(3);scene.chosenMesh.resize(3);
    scene.regions.resize(1);scene.regions[0].current=0;
    scene.regions[0].index={0,{3,UINT_MAX},{-12,-6,-4},{12,6,8}};
    scene.records.resize(12);scene.commands.resize(12);
    scene.planGroups(0,0);
    Scene::SkinWeight weights[6]{};for(auto& a:weights)a.weight[0]=255;
    assert(scene.bindSkin(d.Get(),0,weights,6,1));
    View view{};view.forward={0,0,1};view.up={0,1,0};view.right={1,0,0};view.tx=1;view.ty=.66f;
    view.viewport[0]=view.viewport[1]=64;
    auto camera=buffer(sizeof view,D3D11_BIND_CONSTANT_BUFFER,&view);
    weather.constants=buffer(sizeof weather.data,D3D11_BIND_CONSTANT_BUFFER);
    auto& data=weather.data;
    data.climate.w=3;data.cycle.z=2;data.lampPos[0]={0,0,0,10};data.lampPos[1]={0,.4f,0,10};
    data.sunDir={.6f,.8f,0,1};
    ctx->VSSetConstantBuffers(0,1,camera.GetAddressOf());
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
    ComPtr<ID3D11RasterizerState> raster;dx(d->CreateRasterizerState(&rs,&raster));ctx->RSSetState(raster.Get());
    D3D11_DEPTH_STENCIL_DESC state{};state.DepthEnable=TRUE;state.DepthFunc=D3D11_COMPARISON_GREATER_EQUAL;
    state.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;
    ComPtr<ID3D11DepthStencilState> ds;dx(d->CreateDepthStencilState(&state,&ds));ctx->OMSetDepthStencilState(ds.Get(),0);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    auto draw=[&](float time,UINT expected){
        view.time=time;ctx->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
        scene.prepareGroups(ctx.Get(),view,1);
        auto old=lamps.builds;
        lamps.update(d.Get(),ctx.Get(),weather,scene,stream,nullptr,view,0,nullptr,camera.Get());
        scene.finishMovement();
        check(lamps.builds==old+expected,"unexpected shadow refresh count");
    };
    constexpr UINT side=LampShadows::side;
    D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=side;
    desc.ArraySize=desc.SampleDesc.Count=desc.MipLevels=1;desc.Format=DXGI_FORMAT_R16_TYPELESS;
    desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;dx(d->CreateTexture2D(&desc,nullptr,&copy));
    auto face=[&](UINT slice){
        ComPtr<ID3D11Resource> src;lamps.map->GetResource(&src);
        ctx->CopySubresourceRegion(copy.Get(),0,0,0,0,src.Get(),slice,nullptr);
        D3D11_MAPPED_SUBRESOURCE m{};dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&m));
        std::vector<UINT16> out(side*side);
        for(UINT y=0;y<side;y++)memcpy(out.data()+y*side,(char*)m.pData+y*m.RowPitch,2*side);
        ctx->Unmap(copy.Get(),0);return out;
    };
    auto has=[&](const auto& a,UINT x){return a[side*128+x]>0;};
    draw(0,2);
    auto rest=face(4);
    // Static, empty centre, transparent half of foliage and opaque half.
    assert(has(rest,60)&&!has(rest,128)&&!has(rest,186)&&has(rest,206));
    auto pose=scene.skin.palette.now[0];pose.row[0][3]=-8;
    assert(scene.poseSkin(&pose,1));draw(.01f,2);
    assert(!scene.movePlacement(0,{13,0,3},0));
    assert(!scene.movePlacement(0,{-8,0,3},0));
    auto actor=face(4),second=face(10);
    assert(has(actor,60)&&has(actor,128)&&!has(actor,186)&&has(actor,206)&&actor!=second);
    draw(.02f,0);assert(face(4)==actor&&face(10)==second);
    data.lampPos[1].x=.38f;draw(.03f,1);
    auto moved=face(10);assert(face(4)==actor&&moved!=second);
    data.lampPos[0].y=.25f;draw(.04f,1);
    auto shifted=face(4);assert(shifted!=actor&&face(10)==moved);
    data.wind={5,0,1,1};draw(.2f,2);
    auto windy=face(4);assert(windy!=shifted);
    for(UINT y=0;y<side;y++)for(UINT x=0;x<155;x++)assert(windy[y*side+x]==shifted[y*side+x]);
    LampShadows::enabled=false;draw(.21f,0);assert(!data.localShadow[0]&&!data.localShadow[1]);
    D3D11_BUFFER_DESC cb{};cb.ByteWidth=sizeof data;cb.Usage=D3D11_USAGE_STAGING;cb.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Buffer> staging;dx(d->CreateBuffer(&cb,nullptr,&staging));
    ctx->CopyResource(staging.Get(),weather.constants.Get());
    D3D11_MAPPED_SUBRESOURCE m{};dx(ctx->Map(staging.Get(),0,D3D11_MAP_READ,0,&m));
    for(float weight:static_cast<const Weather::Data*>(m.pData)->localShadow)assert(weight==0);
    ctx->Unmap(staging.Get(),0);
    LampShadows::enabled=true;draw(.3f,2);assert(data.localShadow[0]==1&&data.localShadow[1]==1);
    ctx->ClearState();scene.unbindSkin();
    puts("D16: articulated caster, static and cutout foliage, wind, two independent moving lights and cache OK");
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

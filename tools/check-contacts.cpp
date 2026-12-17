#include "../engine/GammaHorizon.cpp"
#include <DirectXPackedVector.h>
#include <array>
#include <cassert>
using namespace GammaHorizon;
using Row=std::array<float,4>;
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;for(auto section:shaderSections)shader+=section;
    shader+=R"(
RWStructuredBuffer<float4> samples:register(u4);
[numthreads(4,1,1)]
void contactsCS(uint index:SV_GroupIndex){
    PlacementInput tree=(PlacementInput)0;
    tree.originScale=float4(-1,0,0,1);
    tree.rotation=float2(1,0);
    Building v=(Building)0;
    v.position=float3(index==1?0:1.25,index==2?1.62:index==3?3:1,0);
    if(response.w>0&&index==3)v.position.y=0;
    v.normal=float4(.5,1,.5,0);
    SurfacePixel colour=instanceVS(v,0,tree,0);
    DepthPoint z=instanceDepthVS(v,0,tree,0);
    ShadowPoint cast=instanceShadowVS(v,0,tree,0);
    float4 depthError=abs(z.pos-colour.clip);
    float4 shadeError=abs(cast.pos-shadowClip(colour.delta));
    float3 rest=rotatePlacement(v.position,tree)+tree.originScale.xyz-camera.xzy;
    samples[index]=float4(colour.delta.x-rest.x,colour.motion.x,
        dot(depthError,float4(1,1,1,1)),dot(shadeError,float4(1,1,1,1)));
})";
    auto compile=[&](const char* entry,const char* profile){
        ComPtr<ID3DBlob> code,err;
        HRESULT hr=D3DCompile(shader.data(),shader.size(),"contacts",nullptr,nullptr,entry,profile,
            D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((const char*)err->GetBufferPointer());
        dx(hr);return code;
    };
    GammaMemory::Ledger ledger({0,16<<20});Weather w(ledger);
    w.initContacts(d.Get(),compile);
    auto constants=[&](UINT size,const void* content=nullptr){
        D3D11_BUFFER_DESC b{};b.ByteWidth=size;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA src{content,0,0};
        ComPtr<ID3D11Buffer> buffer;dx(d->CreateBuffer(&b,content?&src:nullptr,&buffer));return buffer;
    };
    w.constants=constants(sizeof w.data);auto camera=constants(sizeof(View));
    View view{};view.right={1,0,0};view.up={0,1,0};view.forward={0,0,1};
    view.alt=1.78f;view.tx=view.ty=1;view.plantMotion=1;
    w.data.climate.w=3;w.data.sunDir={.6f,.8f,0,1};w.data.lampPos[0]={0,3,-1,8};
    TextureBank::SurfaceConstants material{};material[13]=1;
    auto surface=constants(sizeof material,material);
    ctx->CSSetConstantBuffers(1,1,surface.GetAddressOf());
    auto probe=compile("contactsCS","cs_5_0");
    ComPtr<ID3D11ComputeShader> cs;dx(d->CreateComputeShader(probe->GetBufferPointer(),probe->GetBufferSize(),nullptr,&cs));
    D3D11_BUFFER_DESC desc{};desc.ByteWidth=4*sizeof(Row);desc.StructureByteStride=sizeof(Row);
    desc.BindFlags=D3D11_BIND_UNORDERED_ACCESS;desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    ComPtr<ID3D11Buffer> result;dx(d->CreateBuffer(&desc,nullptr,&result));
    ComPtr<ID3D11UnorderedAccessView> output;dx(d->CreateUnorderedAccessView(result.Get(),nullptr,&output));
    auto staging=[&](UINT bytes){
        D3D11_BUFFER_DESC b{};b.ByteWidth=bytes;b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> buffer;dx(d->CreateBuffer(&b,nullptr,&buffer));return buffer;
    };
    auto readout=staging(desc.ByteWidth),cells=staging(Weather::grassBytes);
    auto pose=[&](){
        ctx->CopyResource(cells.Get(),w.grass.Get());D3D11_MAPPED_SUBRESOURCE m{};
        dx(ctx->Map(cells.Get(),0,D3D11_MAP_READ,0,&m));
        std::array<float,12> values;
        static_assert(sizeof values==Weather::grassStride);
        memcpy(values.data(),(char*)m.pData+Weather::grassStride,sizeof values);
        for(float f:values)assert(std::isfinite(f));
        ctx->Unmap(cells.Get(),0);return values;
    };
    D3D11_BUFFER_DESC history{};w.grass->GetDesc(&history);
    history.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    dx(d->CreateBuffer(&history,nullptr,&w.oldGrass));
    dx(d->CreateShaderResourceView(w.oldGrass.Get(),nullptr,&w.oldGrassRead));
    auto remember=[&](){ctx->CopyResource(w.oldGrass.Get(),w.grass.Get());};
    auto geometry=[&](float pass,bool blade=false){
        material[12]=material[15]=blade?1.f:0.f;material[13]=blade?0.f:1.f;
        ctx->UpdateSubresource(surface.Get(),0,nullptr,material,0,0);
        w.data.clock.z=pass;w.bind(ctx.Get());
        ctx->CSSetShader(cs.Get(),nullptr,0);
        ctx->CSSetShaderResources(18,1,w.grassRead.GetAddressOf());
        ctx->CSSetShaderResources(26,1,w.oldGrassRead.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(4,1,output.GetAddressOf(),nullptr);ctx->Dispatch(1,1,1);
        ID3D11UnorderedAccessView* noOutput=nullptr;ID3D11ShaderResourceView* none=nullptr;
        ctx->CSSetUnorderedAccessViews(4,1,&noOutput,nullptr);
        for(UINT slot:{18u,26u})ctx->CSSetShaderResources(slot,1,&none);
        ctx->CopyResource(readout.Get(),result.Get());
        D3D11_MAPPED_SUBRESOURCE m{};dx(ctx->Map(readout.Get(),0,D3D11_MAP_READ,0,&m));
        std::array<Row,4> values;memcpy(values.data(),m.pData,sizeof values);ctx->Unmap(readout.Get(),0);
        for(auto a:values)assert(a[2]<1e-5f&&a[3]<1e-5f);
        assert(values[1][0]==0&&values[3][0]==0);
        return values;
    };
    for(int hz:{30,60,144}){
        w.grassTime=-1;view.camX=0;view.eyeStep={};view.alt=1.78f;
        Vec feet{0,0,0};
        auto update=[&](int frame,bool touch,float crouch=0){
            view.time=float(frame)/hz;w.data.clock={1.f/hz,0,0,0};
            ctx->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
            w.updateGrass(ctx.Get(),view,camera.Get(),true,touch,&feet,crouch);
        };
        update(0,false);remember();
        for(int i=1;i<=hz/2;i++)update(i,true);
        auto hold=pose();assert(hold[2]>.50f&&hold[2]<.65f&&hold[8]>.14f&&hold[8]<=.20001f);
        auto blade=geometry(0,true);
        assert(blade[0][0]>.35f&&std::abs(blade[0][0]+blade[0][1])<1e-5f);
        remember();
        update(hz/2,true);assert(hold==pose());
        for(float pass:{0.f,2.f,3.f,7.f,13.f,22.f}){
            auto v=geometry(pass);
            assert(std::abs(v[0][0]-hold[8])<1e-5f&&v[2][0]>.14f);
        }
        view.eyeStep={.25f,-.56f,0};view.camX=.25f;view.alt=1.22f;
        update(hz/2+1,true,1);
        auto low=geometry(2);
        assert(low[2][0]==0&&std::abs(low[2][1]-hold[8])<1e-5f&&low[0][0]>.14f&&
            std::abs(low[0][0]+low[0][1]-hold[8])<1e-5f);
        remember();view.eyeStep={};
        update(hz/2+1,true,1);
        auto paused=geometry(2);
        assert(paused[0][1]==0&&paused[2][1]==0);
        view.camX=4;
        for(int i=hz/2+2;i<3*hz;i++)update(i,false);
        auto rest=pose();
        assert(std::abs(rest[2])<.001&&std::abs(rest[8])<.001);
        view.camX=0;update(3*hz,true);assert(pose()[2]>.001);
        view.camX=16;update(3*hz+1,false);assert(pose()[2]==0&&pose()[8]==0);
        printf("%d Hz: blade %.5f, limb %.5f, recovery %.6f / %.6f, projection and crouch OK\n",
            hz,hold[2],hold[8],rest[2],rest[8]);
    }
    // Drive the water pass without rain slots. The character must leave
    // a world-locked ring even when precipitation is not running.
    using Trail=GammaContact::Trail;
    assert(w.trail.advance(0,-.5f,0,.25f,.2f,true)==Trail::None);
    assert(w.trail.advance(.1f,-.5f,0,.25f,-.2f,true)==Trail::Entry);
    constexpr UINT S=Weather::rippleSide;
    D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;
    ComPtr<ID3D11RasterizerState> raster;dx(d->CreateRasterizerState(&rs,&raster));
    ctx->RSSetState(raster.Get());ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetConstantBuffers(0,1,camera.GetAddressOf());
    D3D11_TEXTURE2D_DESC img{};img.Width=img.Height=S;
    img.Format=DXGI_FORMAT_R16G16_FLOAT;img.ArraySize=img.SampleDesc.Count=img.MipLevels=1;
    img.Usage=D3D11_USAGE_STAGING;img.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> copy;dx(d->CreateTexture2D(&img,nullptr,&copy));
    ComPtr<ID3D11Resource> field;w.rippleField->GetResource(&field);
    struct Wave {double energy=0,radius=0;int count=0;};
    auto sampleWater=[&](float t,float cam,float x,float z){
        view.camX=cam;view.camZ=0;view.time=w.lastTime=t;
        ctx->UpdateSubresource(camera.Get(),0,nullptr,&view,0,0);
        memcpy(w.data.footsteps,w.trail.rings,sizeof w.trail.rings);
        w.bind(ctx.Get());w.drawRipples(ctx.Get());
        ComPtr<ID3D11ShaderResourceView> active;ctx->PSGetShaderResources(22,1,&active);
        if(t>w.trail.end){assert(!active);return Wave{};}
        assert(active.Get()==w.rippleField.Get());
        ID3D11ShaderResourceView* nullView=nullptr;ctx->PSSetShaderResources(22,1,&nullView);
        ctx->CopyResource(copy.Get(),field.Get());D3D11_MAPPED_SUBRESOURCE m{};
        dx(ctx->Map(copy.Get(),0,D3D11_MAP_READ,0,&m));
        Wave result;
        for(UINT j=0;j<S;j++){
            auto* row=(const UINT16*)((const char*)m.pData+j*m.RowPitch);
            for(UINT i=0;i<S;i++){
                float u=DirectX::PackedVector::XMConvertHalfToFloat(row[i*2]);
                float v=DirectX::PackedVector::XMConvertHalfToFloat(row[i*2+1]);
                double power=u*u+v*v;
                assert(std::isfinite(power));if(power<1e-9)continue;
                double dx=(i+.5)/64-8+std::round(cam*64)/64-x,dz=(j+.5)/64-8-z;
                double r=std::sqrt(dx*dx+dz*dz);
                assert(r<.52&&std::abs(dx*v-dz*u)<.001);
                result.energy+=power;result.radius+=r*power;result.count++;
            }
        }
        ctx->Unmap(copy.Get(),0);
        if(result.energy>0)result.radius/=result.energy;
        return result;
    };
    auto early=sampleWater(.30f,0,-.5f,.25f),moved=sampleWater(.30f,.625f,-.5f,.25f);
    auto late=sampleWater(.64f,0,-.5f,.25f),end=sampleWater(.91f,0,-.5f,.25f);
    assert(early.count>50&&early.energy>0&&std::abs(early.energy-moved.energy)<.001);
    assert(std::abs(early.radius-moved.radius)<.0001&&late.radius>early.radius+.07);
    assert(end.energy<early.energy*.01&&sampleWater(1,0,0,0).energy==0);
    printf("Water entry: %d texels, radius %.4f -> %.4f m, late energy %.7f, camera shift OK\n",
        early.count,early.radius,late.radius,end.energy/early.energy);
    w.trail={};w.trail.advance(1,-.5f,0,.25f,-.2f,true);
    assert(w.trail.advance(1.2f,0,0,.25f,-.2f,true)==Trail::Step);
    assert(sampleWater(1.36f,0,0,.25f).energy>0);
    w.trail={};w.trail.advance(2,-.5f,0,.25f,-.2f,true);
    assert(w.trail.advance(2.1f,-.2f,0,.25f,.1f,true)==Trail::Exit);
    assert(sampleWater(2.3f,0,-.5f,.25f).energy>0);
    puts("Water step and exit OK");
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

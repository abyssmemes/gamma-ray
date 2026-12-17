#include "../engine/GammaHorizon.cpp"
#include <DirectXPackedVector.h>
#include <cassert>
using namespace GammaHorizon;
using Volume=ScatterVolume;
constexpr int X=Volume::x,Y=Volume::y,Z=Volume::z,N=X*Y*Z;
struct Cell {double trans,collision,order,flux;};
using Grid=std::vector<Cell>;
static int indexOf(int x,int y,int z){return x+X*(y+Y*z);}
// Push energy outwards from each emitter in double precision, independently
// of the GPU kernel that gathers incoming flux at each receiver.
static Grid advance(const Grid& g){
    Grid next=g;
    double source=0,outgoing=0;
    for(auto& c:next){source+=c.order;c.order=0;}
    for(int z=0;z<Z;z++)for(int y=0;y<Y;y++)for(int x=0;x<X;x++){
        const double start=g[indexOf(x,y,z)].order/6;
        for(int axis=0;axis<3;axis++)for(int sign:{-1,1}){
            int p[]={x,y,z};double energy=start;
            for(int i=0;i<3;i++){
                p[axis]+=sign;
                if(unsigned(p[0])>=X||unsigned(p[1])>=Y||unsigned(p[2])>=Z)break;
                auto& c=next[indexOf(p[0],p[1],p[2])];
                c.flux+=energy;c.order+=energy*c.collision;
                energy*=c.trans;
            }
        }
    }
    for(auto& c:next)outgoing+=c.order;
    assert(outgoing<=source*.902+1e-7);
    return next;
}
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    std::string shader;for(auto section:shaderSections)shader+=section;
    shader+=R"(
[numthreads(4,4,4)]
void filterWallCS(uint3 id:SV_DispatchThreadID){
    float3 delta=float3(id.x==0?-.075:id.x==1?.73:id.x==2?.74:1.2,.75,.75);
    float2 f=localOrders(delta,1);
    scatterWrite[id]=float4(f,0,0);
})";
    auto compile=[&](const char* entry,const char* target){
        ComPtr<ID3DBlob> code,err;
        auto hr=D3DCompile(shader.data(),shader.size(),"scatter",nullptr,nullptr,entry,target,
            D3DCOMPILE_OPTIMIZATION_LEVEL3|(target[0]=='c'?D3DCOMPILE_IEEE_STRICTNESS:0),0,&code,&err);
        if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
        dx(hr);return code;
    };
    Volume v;v.init(d.Get(),compile);
    View view{};Weather::Data data{};
    data.fog={.02f,.12f,0,3};data.water.z=1;data.sunDir={.6f,.8f,0,1};
    auto constant=[&](auto& item){
        D3D11_BUFFER_DESC desc{};desc.ByteWidth=sizeof(item);desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA src{&item};
        ComPtr<ID3D11Buffer> out;dx(d->CreateBuffer(&desc,&src,&out));return out;
    };
    auto camera=constant(view),weather=constant(data);
    ctx->CSSetConstantBuffers(0,1,camera.GetAddressOf());
    ctx->CSSetConstantBuffers(3,1,weather.GetAddressOf());
    auto resource=[&](int k){
        ComPtr<ID3D11Resource> r;v.grid[k].read->GetResource(&r);return r;
    };
    auto read=[&](int k){
        D3D11_TEXTURE3D_DESC desc{};
        desc.Width=X;desc.Height=Y;desc.Depth=Z;desc.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.MipLevels=1;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture3D> tex;dx(d->CreateTexture3D(&desc,nullptr,&tex));
        ctx->CopyResource(tex.Get(),resource(k).Get());
        D3D11_MAPPED_SUBRESOURCE map{};dx(ctx->Map(tex.Get(),0,D3D11_MAP_READ,0,&map));
        Grid g(N);
        for(int z=0;z<Z;z++)for(int y=0;y<Y;y++){
            auto row=(const UINT16*)((const char*)map.pData+z*map.DepthPitch+y*map.RowPitch);
            auto channel=[&](){return DirectX::PackedVector::XMConvertHalfToFloat(*row++);};
            for(int x=0;x<X;x++)g[indexOf(x,y,z)]={channel(),channel(),channel(),channel()};
        }
        ctx->Unmap(tex.Get(),0);return g;
    };
    D3D11_SAMPLER_DESC sd{};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sd.MaxLOD=D3D11_FLOAT32_MAX;
    ComPtr<ID3D11SamplerState> filter;dx(d->CreateSamplerState(&sd,&filter));
    ctx->PSSetSamplers(2,1,filter.GetAddressOf());ctx->CSSetSamplers(2,1,filter.GetAddressOf());
    auto inject=[&](){
        v.dispatch(ctx.Get(),v.density.Get(),1);v.dispatch(ctx.Get(),v.seed.Get(),0);
        return read(0);
    };
    auto seed=inject();
    double low=1,high=0;
    for(auto& c:seed){
        assert(std::isfinite(c.order)&&c.order>=0&&c.order<=c.collision&&c.flux==0);
        low=std::min(low,c.trans);high=std::max(high,c.trans);
    }
    assert(high-low>.1);
    Grid ref=seed;
    double worst=0;
    for(int i=1;i<=3;i++){
        ref=advance(ref);
        v.dispatch(ctx.Get(),v.step.Get(),i&1);
        auto actual=read(i&1);
        for(int j=0;j<N;j++){
            assert(std::isfinite(actual[j].flux)&&actual[j].order>=0);
            worst=std::max({worst,std::abs(actual[j].order-ref[j].order),std::abs(actual[j].flux-ref[j].flux)});
        }
    }
    printf("%d cells, transmission %.5f..%.5f, three orders max absolute error %.6f\n",N,low,high,worst);
    if(worst>.004)throw std::runtime_error("CPU/GPU scatter error");
    // A dark receiver next to a single illuminated cell.
    std::vector<UINT16> grid(N*4);
    for(int i=0;i<N;i++){
        grid[4*i]=DirectX::PackedVector::XMConvertFloatToHalf(.5f);
        grid[4*i+1]=DirectX::PackedVector::XMConvertFloatToHalf(.45f);
    }
    grid[indexOf(16,8,16)*4+2]=DirectX::PackedVector::XMConvertFloatToHalf(.45f);
    ctx->UpdateSubresource(resource(0).Get(),0,nullptr,grid.data(),X*8,X*Y*8);
    v.dispatch(ctx.Get(),v.step.Get(),1);
    auto lit=read(1);
    assert(std::abs(lit[indexOf(17,8,16)].flux-.075)<.0001&&lit[indexOf(20,8,16)].flux==0);
    LocalAir air;
    air.lo={-12,-6,-12};air.hi={1.5f,6,12};
    air.addRoom({1.5f,-6,-12},{12,6,12});
    air.connect(0,1,0,{1.5f,-1,-1},{1.5f,1,1},0,0);
    auto wall=[&](float door,int emitter,int row){
        air.doors[0].open=door;
        air.publish(data,view,true);
        ctx->UpdateSubresource(weather.Get(),0,nullptr,&data,0,0);
        for(int i=0;i<N;i++)grid[4*i+2]=0;
        grid[indexOf(emitter,row,16)*4+2]=DirectX::PackedVector::XMConvertFloatToHalf(.45f);
        ctx->UpdateSubresource(resource(0).Get(),0,nullptr,grid.data(),X*8,X*Y*8);
        v.dispatch(ctx.Get(),v.step.Get(),1);
        return read(1);
    };
    for(int direction:{-1,1}){
        int src=direction>0?16:17;
        for(float opening:{0.f,.5f,1.f}){
            auto received=wall(opening,src,8);
            for(int i=1;i<=3;i++){
                double flux=received[indexOf(src+direction*i,8,16)].flux;
                assert(std::abs(flux-.075*opening*std::pow(.5,i-1))<.0001);
            }
        }
        assert(wall(1,src,10)[indexOf(src+direction,10,16)].flux==0);
    }
    // A closed room must stay dark even after paths change direction.
    wall(0,16,8);
    v.dispatch(ctx.Get(),v.step.Get(),0);v.dispatch(ctx.Get(),v.step.Get(),1);
    auto closed=read(1);
    for(int z=0;z<Z;z++)for(int y=0;y<Y;y++)for(int x=17;x<X;x++)
        assert(closed[indexOf(x,y,z)].flux==0);
    data.sunDir={.6f,.8f,0,1};
    ctx->UpdateSubresource(weather.Get(),0,nullptr,&data,0,0);
    auto sealed=inject();
    assert(sealed[indexOf(16,8,16)].order==0&&sealed[indexOf(17,8,16)].order==0);
    assert(sealed[indexOf(16,14,16)].order>0);
    printf("Closed room, half-open and full portal, both directions, 3-cell paths, diagonal sun OK\n");
    LocalAir offsetRoom;
    offsetRoom.lo={.735f,-6,-12};offsetRoom.hi={12,6,12};
    offsetRoom.opaqueWalls[0]=true;
    offsetRoom.publish(data,view,true);
    ctx->UpdateSubresource(weather.Get(),0,nullptr,&data,0,0);
    auto filterCode=compile("filterWallCS","cs_5_0");
    ComPtr<ID3D11ComputeShader> sample;
    dx(d->CreateComputeShader(filterCode->GetBufferPointer(),filterCode->GetBufferSize(),nullptr,&sample));
    for(int side=0;side<2;side++){
        for(int i=0;i<N;i++)grid[4*i+3]=DirectX::PackedVector::XMConvertFloatToHalf((i%X>=16)==bool(side)?1.f:0.f);
        ctx->UpdateSubresource(resource(0).Get(),0,nullptr,grid.data(),X*8,X*Y*8);
        v.dispatch(ctx.Get(),sample.Get(),1);
        auto values=read(1);
        for(int x=0;x<4;x++)assert(values[x].trans==double((x>=2)==bool(side)));
    }
    puts("Trilinear isolation on both sides of an off-grid wall OK");
    for(bool reverse:{true,false}){
        LocalAir gap;
        gap.lo=reverse?offsetRoom.lo:Vec{-12,-6,-12};
        gap.hi=reverse?offsetRoom.hi:Vec{.6f,6,12};
        gap.addRoom(reverse?Vec{-12,-6,-12}:offsetRoom.lo,reverse?Vec{.6f,6,12}:offsetRoom.hi);
        gap.opaqueWalls[0]=gap.opaqueWalls[1]=true;
        gap.publish(data,view,true);
        ctx->UpdateSubresource(weather.Get(),0,nullptr,&data,0,0);
        for(int i=0;i<N;i++)grid[4*i+3]=DirectX::PackedVector::XMConvertFloatToHalf(1.f);
        ctx->UpdateSubresource(resource(0).Get(),0,nullptr,grid.data(),X*8,X*Y*8);
        v.dispatch(ctx.Get(),sample.Get(),1);
        auto values=read(1);
        assert(values[0].trans==1&&values[1].trans==0&&values[2].trans==1);
    }
    puts("Sub-cell gap in both room orders OK");
    data.airWalls={};
    data.sunDir={0,1,0,1};data.fog={.12f,0,0,1};
    ctx->UpdateSubresource(weather.Get(),0,nullptr,&data,0,0);
    auto slab=inject();
    double total=0,err=0;
    for(int i=0;i<Y;i++){
        const double expected=.9*(1-std::exp(-.18))*std::exp(-.18*i);
        const auto value=slab[indexOf(10,Y-1-i,8)].order;
        err=std::max(err,std::abs(expected-value));total+=value;
    }
    printf("Sun attenuation max error %.6f, intercepted scatter %.6f\n",err,total);
    if(err>.0003||std::abs(total-.9*(1-std::exp(-.18*Y)))>.002)throw std::runtime_error("Incident flux error");
    data.fog={0,0,0,1};ctx->UpdateSubresource(weather.Get(),0,nullptr,&data,0,0);
    v.update(ctx.Get(),camera.Get(),3);
    for(auto& c:read(1))assert(c.flux==0&&c.trans==1&&c.order==0);
    v.update(ctx.Get(),camera.Get(),0);
    ComPtr<ID3D11ShaderResourceView> bound;ctx->PSGetShaderResources(45,1,&bound);assert(!bound);
    puts("Dark neighbour, clear air and disable OK");
    compile("airPS","ps_5_0");compile("composePS","ps_5_0");
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

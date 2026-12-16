#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace GammaHorizon;
int wmain()try{
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    GammaMemory::Ledger ledger({32<<20,64<<20});
    {
        auto stream=std::make_unique<Stream>();
        StaticScene scene(ledger);Forest forest;
        LampShadows lamps(ledger);Weather weather(ledger);
        std::string source;
        for(auto section:shaderSections)source+=section;
        forest.init(d.Get(),[&](const char* name,const char* target){
            ComPtr<ID3DBlob> code,err;
            auto hr=D3DCompile(source.data(),source.size(),"forest",nullptr,nullptr,name,target,
                D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&err);
            if(FAILED(hr)&&err)throw std::runtime_error((char*)err->GetBufferPointer());
            dx(hr);return code;
        });
        D3D11_TEXTURE2D_DESC desc{};desc.Width=desc.Height=16;
        desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_R32_TYPELESS;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> depth;dx(d->CreateTexture2D(&desc,nullptr,&depth));
        forest.allocate(d.Get(),depth.Get(),16,16);
        Forest::Storage terrain;
        terrain.init(d.Get(),24,1089,false,false);
        std::vector<Sample> planar(1089,{10,0,0,10,0,0});
        ctx->UpdateSubresource(terrain.buffer.Get(),0,nullptr,planar.data(),0,0);
        std::fill(forest.owners.begin(),forest.owners.end(),64u<<16);
        ctx->UpdateSubresource(forest.map.buffer.Get(),0,nullptr,forest.owners.data(),0,0);
        auto cb=[&](UINT size){
            D3D11_BUFFER_DESC b{};b.ByteWidth=size;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
            ComPtr<ID3D11Buffer> constant;dx(d->CreateBuffer(&b,nullptr,&constant));return constant;
        };
        View v{};v.forward={0,0,1};v.right={1,0,0};v.up={0,1,0};v.tx=v.ty=1;
        v.camZ=64;v.alt=14;v.foliage=1;
        auto view=cb(sizeof v);weather.constants=cb(sizeof weather.data);
        weather.data.climate.w=3;weather.data.cycle.z=4;
        weather.data.sunDir={.6f,.8f,0,1};weather.data.wind={4,1,.8f,.5f};
        for(int i=0;i<4;i++)weather.data.lampPos[i]={float(i*8-12),14,float(i*6),80};
        D3D11_DEPTH_STENCIL_DESC ds{};ds.DepthEnable=TRUE;ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ALL;
        ds.DepthFunc=D3D11_COMPARISON_GREATER_EQUAL;
        ComPtr<ID3D11DepthStencilState> zs;dx(d->CreateDepthStencilState(&ds,&zs));
        ctx->OMSetDepthStencilState(zs.Get(),0);
        D3D11_RASTERIZER_DESC rs{};rs.FillMode=D3D11_FILL_SOLID;rs.CullMode=D3D11_CULL_NONE;rs.DepthClipEnable=TRUE;
        ComPtr<ID3D11RasterizerState> raster;dx(d->CreateRasterizerState(&rs,&raster));ctx->RSSetState(raster.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetConstantBuffers(0,1,view.GetAddressOf());
        auto draw=[&](Forest* trees,float time){
            v.time=time;ctx->UpdateSubresource(view.Get(),0,nullptr,&v,0,0);
            lamps.update(d.Get(),ctx.Get(),weather,scene,*stream,terrain.view.Get(),v,0,trees,view.Get());
        };
        auto read=[&](){
            ComPtr<ID3D11Resource> image;lamps.map->GetResource(&image);
            ComPtr<ID3D11Texture2D> tex,download;dx(image.As(&tex));
            tex->GetDesc(&desc);desc.BindFlags=desc.MiscFlags=0;
            desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            dx(d->CreateTexture2D(&desc,nullptr,&download));
            ctx->CopyResource(download.Get(),tex.Get());
            std::vector<UINT16> result(desc.Width*desc.Height*desc.ArraySize);
            for(UINT i=0;i<desc.ArraySize;i++){
                D3D11_MAPPED_SUBRESOURCE map{};dx(ctx->Map(download.Get(),i,D3D11_MAP_READ,0,&map));
                for(UINT y=0;y<desc.Height;y++)memcpy(result.data()+(i*desc.Height+y)*desc.Width,
                    (char*)map.pData+y*map.RowPitch,desc.Width*2);
                ctx->Unmap(download.Get(),i);
            }
            return result;
        };
        draw(&forest,0);assert(lamps.builds==4);
        auto initial=read();
        for(int i=0;i<4;i++){
            const UINT span=6*lamps.side*lamps.side;
            auto first=initial.begin()+span*i;
            auto filled=std::count_if(first,first+span,[](UINT16 z){return z!=0;});
            printf("Lamp %d: %lld samples\n",i,(long long)filled);
            if(!filled)throw std::runtime_error("No procedural shadows");
        }
        v.forward.z=-1;
        draw(&forest,.01f);assert(lamps.builds==4);
        draw(&forest,.50f);assert(lamps.builds==8);
        auto moved=read();
        UINT changed=0;for(size_t i=0;i<moved.size();i++)changed+=initial[i]!=moved[i];
        if(!changed)throw std::runtime_error("No wind response");
        printf("Wind changed %u depths\n",changed);
        weather.data.wind={};
        draw(&forest,.51f);assert(lamps.builds==12);
        assert(read()!=moved);
        draw(&forest,1.51f);assert(lamps.builds==12);
        draw(nullptr,1.52f);assert(lamps.builds==16);
        for(auto value:read())assert(value==0);
        v.camZ=119;
        weather.data.wind={-4,1,.5f,.3f};
        draw(&forest,2);assert(lamps.builds==20);
        draw(&forest,2.02f);assert(lamps.builds==20);
        draw(&forest,2.5f);assert(lamps.builds==24);
        // GPU timing covers four new cube maps per update with no game content.
        D3D11_QUERY_DESC descQ{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
        ComPtr<ID3D11Query> timing,begin,end;
        dx(d->CreateQuery(&descQ,&timing));descQ.Query=D3D11_QUERY_TIMESTAMP;
        dx(d->CreateQuery(&descQ,&begin));dx(d->CreateQuery(&descQ,&end));
        ctx->Begin(timing.Get());ctx->End(begin.Get());
        for(UINT i=0;i<12;i++)draw(&forest,3+i*.5f);
        ctx->End(end.Get());ctx->End(timing.Get());
        assert(lamps.builds==24+48);
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT result{};UINT64 start=0,finish=0;
        auto wait=[&](ID3D11Query* q,auto& dest){
            HRESULT hr;
            for(int i=0;i<2000;i++){
                hr=ctx->GetData(q,&dest,sizeof dest,0);
                if(hr==S_OK)return;
                dx(hr);Sleep(1);
            }
            throw std::runtime_error("Timestamp timeout");
        };
        wait(timing.Get(),result);wait(begin.Get(),start);wait(end.Get(),finish);
        if(!result.Disjoint&&result.Frequency)
            printf("Four 256px shadow cubes: %.4f ms average over 12 updates\n",1000.*(finish-start)/result.Frequency/12);
        ctx->ClearState();
    }
    assert(ledger.snapshot().total.empty());return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

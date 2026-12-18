// Each native submesh shares its original vertex/index buffers and texture.
// The compute pass writes one compacted IA stream and an indexed command
// per mesh, with a single diagnostic counter after the commands.
struct FarGroves {
    ComPtr<ID3D11Buffer> input,output,args,stats;
    ComPtr<ID3D11ShaderResourceView> seeds;
    ComPtr<ID3D11UnorderedAccessView> indices,counters;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11SamplerState> sampler;
    std::vector<ComPtr<ID3D11ShaderResourceView>> textures;
    std::vector<UINT> commands;
    ComPtr<ID3D11ComputeShader> cs;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Query> frequency,beginTime,endTime;
    std::vector<double> timings;
    bool waiting=false;
    unsigned size=0,peak=0,draws=0;
    struct Cell {
        Fbox bounds;
        Fvector center;
        float radius=0,grace=0;
        bool live=false;
        std::vector<unsigned> parts;
        Cell(){bounds.invalidate();}
    };
    std::vector<Cell> cells;
    std::vector<GammaAtlasR4::Stem> upload;
    GammaStreaming::ViewCache cone;
    unsigned capacity=0,maxSize=0,refresh=0,removed=0,shrinks=0;
    bool dirty=true;
    // Packed records have no geometry payload. A sudden 180 degree turn
    // can repopulate them from the CPU catalogue before this frame's draw.
    void prepare(ID3D11DeviceContext* ctx,bool pressure){
        if(!GammaAtlasR4::indirect)return;
        GammaAtlasR4::updateCone(cone);
        const auto& eye=Device.vCameraPosition;
        const bool outdoor=!GammaAtlasR4::sheltered();
        for(auto& cell:cells){
            if(cell.parts.empty())continue;
            const auto& p=cell.center;
            const bool wanted=outdoor&&cone.warm(p.x-eye.x,p.y-eye.y,p.z-eye.z,cell.radius);
            bool live=cone.retain(wanted,cell.grace,Device.fTimeDelta,pressure);
            if(cell.live==live)continue;
            if(!live)++removed;
            cell.live=live;dirty=true;
        }
        if(!dirty)return;
        upload.clear();
        for(const auto& cell:cells)if(cell.live)
            for(unsigned id:cell.parts)upload.push_back(GammaAtlasR4::stems[id]);
        const unsigned n=unsigned(upload.size());
        if(n>capacity||(!n&&capacity)||(capacity>1024&&n*3<capacity)){
            ComPtr<ID3D11Buffer> fresh;
            ComPtr<ID3D11ShaderResourceView> view;
            unsigned next=n?1024:0;
            while(next<n)next*=2;
            next=std::min(next,unsigned(GammaAtlasR4::stems.size()));
            D3D11_BUFFER_DESC desc{};
            desc.StructureByteStride=sizeof(GammaAtlasR4::Stem);desc.ByteWidth=desc.StructureByteStride*next;
            desc.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            D3D11_SHADER_RESOURCE_VIEW_DESC srv{};srv.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;srv.Buffer.NumElements=next;
            if(!next||(SUCCEEDED(HW.pDevice->CreateBuffer(&desc,nullptr,fresh.GetAddressOf()))&&
                SUCCEEDED(HW.pDevice->CreateShaderResourceView(fresh.Get(),&srv,view.GetAddressOf())))){
                if(next<capacity)++shrinks;
                capacity=next;input=fresh;seeds=view;
            }else if(n>capacity){
                GammaAtlasR4::indirect=false;size=0;Msg("! Gamma canopy: CPU fallback");return;
            }
        }
        size=n;dirty=false;++refresh;maxSize=std::max(maxSize,n);
        if(!size)return;
        D3D11_BOX range{0,0,0,UINT(size*sizeof(GammaAtlasR4::Stem)),1,1};
        ctx->UpdateSubresource(input.Get(),0,&range,upload.data(),0,0);
    }
    bool pending=false;
    bool create(ID3D11Device* dev,ID3DBlob* compute,ID3DBlob* vertex,ID3DBlob* pixel){
        auto& crowns=GammaAtlasR4::stems;
        size=unsigned(crowns.size());
        if(!size)return false;
        if(FAILED(dev->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,ps.GetAddressOf()))||
           FAILED(dev->CreateComputeShader(compute->GetBufferPointer(),compute->GetBufferSize(),nullptr,cs.GetAddressOf()))||
           FAILED(dev->CreateVertexShader(vertex->GetBufferPointer(),vertex->GetBufferSize(),nullptr,vs.GetAddressOf())))return false;
        const D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R16G16B16A16_SINT,0,24,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",1,DXGI_FORMAT_R32_UINT,1,0,D3D11_INPUT_PER_INSTANCE_DATA,1}
        };
        if(FAILED(dev->CreateInputLayout(elements,4,vertex->GetBufferPointer(),vertex->GetBufferSize(),layout.GetAddressOf())))return false;
        D3D11_SAMPLER_DESC sd{};
        sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;sd.MaxLOD=D3D11_FLOAT32_MAX;
        sd.ComparisonFunc=D3D11_COMPARISON_NEVER;sd.MaxAnisotropy=1;
        if(FAILED(dev->CreateSamplerState(&sd,sampler.GetAddressOf())))return false;
        unsigned first=0,count=0;
        for(auto& batch:GammaAtlasR4::batches){
            batch.diffuse->Load();
            ComPtr<ID3D11Resource> surface;
            surface.Attach(batch.diffuse->surface_get());
            auto* view=batch.diffuse->get_SRView();
            if(!view){Msg("! Gamma canopy: no SRV for %s",batch.diffuse->cName.c_str());return false;}
            textures.emplace_back(view);
            commands.insert(commands.end(),{batch.indices,0u,batch.start,batch.base,first});
            first+=batch.count;
        }
        if(first!=size)return false;
        commands.push_back(0);
        for(auto& t:crowns){
            t.offset=commands[t.batch*5+4];
            count+=t.leader;
        }
        D3D11_BUFFER_DESC b{};
        for(unsigned id=0;id<size;++id){
            const auto& t=crowns[id];
            if(t.cell>=cells.size())cells.resize(t.cell+1);
            auto& cell=cells[t.cell];
            const auto& p=t.sphere;
            cell.bounds.modify(Fvector{p.x-p.w,p.y-p.w,p.z-p.w});
            cell.bounds.modify(Fvector{p.x+p.w,p.y+p.w,p.z+p.w});
            cell.parts.push_back(id);
        }
        for(auto& cell:cells)if(!cell.parts.empty())cell.bounds.getsphere(cell.center,cell.radius);
        auto raw=[&](UINT words,UINT bind,UINT misc,ID3D11Buffer** buf,ID3D11UnorderedAccessView** uav){
            D3D11_BUFFER_DESC desc{};
            desc.BindFlags=bind|D3D11_BIND_UNORDERED_ACCESS;desc.ByteWidth=words*4;
            desc.MiscFlags=misc|D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
            D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.Format=DXGI_FORMAT_R32_TYPELESS;
            u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=words;u.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_RAW;
            return SUCCEEDED(dev->CreateBuffer(&desc,nullptr,buf))&&SUCCEEDED(dev->CreateUnorderedAccessView(*buf,&u,uav));
        };
        if(!raw(size,D3D11_BIND_VERTEX_BUFFER,0,output.GetAddressOf(),indices.GetAddressOf())||
           !raw(UINT(commands.size()),0,D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS,args.GetAddressOf(),counters.GetAddressOf()))return false;
        if(strstr(Core.Params,"-gamma_grove_survey")){
            b={};b.Usage=D3D11_USAGE_STAGING;b.CPUAccessFlags=D3D11_CPU_ACCESS_READ;b.ByteWidth=4;
            dev->CreateBuffer(&b,nullptr,stats.GetAddressOf());
        }
        if(strstr(Core.Params,"-gamma_zone_timing")){
            D3D11_QUERY_DESC stamp{D3D11_QUERY_TIMESTAMP,0};
            const D3D11_QUERY_DESC disjoint{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
            if(SUCCEEDED(dev->CreateQuery(&stamp,beginTime.GetAddressOf()))&&
               SUCCEEDED(dev->CreateQuery(&stamp,endTime.GetAddressOf())))
                dev->CreateQuery(&disjoint,frequency.GetAddressOf());
        }
        Msg("* Gamma canopy: %u GPU crowns, %u bytes",count,UINT(size*(sizeof(GammaAtlasR4::Stem)+4)+commands.size()*4));
        Msg("* Gamma canopy layout: %u parts %u commands",size,UINT(textures.size()));
        size=0;
        return true;
    }
    void render(ID3D11DeviceContext* ctx,ID3D11Buffer* frame){
        if(!size||!GammaAtlasR4::indirect||GammaAtlasR4::sheltered())return;
        if(stats&&pending){
            D3D11_MAPPED_SUBRESOURCE data{};
            if(HW.pContext->Map(stats.Get(),0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&data)==S_OK){
                peak=std::max(peak,*static_cast<unsigned*>(data.pData));pending=false;
                HW.pContext->Unmap(stats.Get(),0);
            }
        }
        // No blocking readback. Exclude all other benchmark cameras, the
        // near model pass and any samples with an unreliable clock.
        if(waiting){
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT f{};
            UINT64 a=0,b=0;
            auto* now=HW.pContext;
            if(now->GetData(frequency.Get(),&f,sizeof f,D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK&&
               now->GetData(beginTime.Get(),&a,sizeof a,D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK&&
               now->GetData(endTime.Get(),&b,sizeof b,D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK){
                if(!f.Disjoint&&f.Frequency&&b>=a)timings.push_back(1000.0*double(b-a)/f.Frequency);
                waiting=false;
            }
        }
        const bool profile=frequency&&!waiting&&draws%8==0&&_abs(Device.vCameraPosition.z+2209.f)<5;
        if(profile){ctx->Begin(frequency.Get());ctx->End(beginTime.Get());}
        ctx->UpdateSubresource(args.Get(),0,nullptr,commands.data(),0,0);
        ctx->CSSetShader(cs.Get(),nullptr,0);
        ctx->CSSetConstantBuffers(0,1,&frame);
        ctx->CSSetShaderResources(0,1,seeds.GetAddressOf());
        ID3D11UnorderedAccessView* uav[]={indices.Get(),counters.Get()};
        ctx->CSSetUnorderedAccessViews(0,2,uav,nullptr);
        ctx->Dispatch((size+63)/64,1,1);
        ID3D11UnorderedAccessView* none[2]{};
        ctx->CSSetUnorderedAccessViews(0,2,none,nullptr);
        ctx->IASetInputLayout(layout.Get());
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->VSSetShaderResources(0,1,seeds.GetAddressOf());
        ctx->PSSetSamplers(0,1,sampler.GetAddressOf());
        UINT stride=32,step=4,offset=0;
        ctx->IASetVertexBuffers(1,1,output.GetAddressOf(),&step,&offset);
        for(unsigned i=0;i<textures.size();++i){
            auto& batch=GammaAtlasR4::batches[i];
            ctx->IASetVertexBuffers(0,1,&batch.vb,&stride,&offset);
            ctx->IASetIndexBuffer(batch.ib,DXGI_FORMAT_R16_UINT,0);
            ctx->PSSetShaderResources(1,1,textures[i].GetAddressOf());
            ctx->DrawIndexedInstancedIndirect(args.Get(),20*i);
        }
        if(stats&&!pending&&draws%12==0){
            const UINT n=UINT((commands.size()-1)*4);
            D3D11_BOX box{n,0,0,n+4,1,1};
            ctx->CopySubresourceRegion(stats.Get(),0,0,0,0,args.Get(),0,&box);pending=true;
        }
        if(profile){ctx->End(endTime.Get());ctx->End(frequency.Get());waiting=true;}
        ++draws;
    }
    ~FarGroves(){
        GammaAtlasR4::indirect=false;
        if(!timings.empty()){
            std::sort(timings.begin(),timings.end());
            Msg("* Gamma canopy cost: %u samples median %.4f ms p95 %.4f ms",unsigned(timings.size()),
                timings[timings.size()/2],timings[timings.size()*95/100]);
        }
        if(refresh)Msg("* Gamma canopy paging: %u peak parts %u updates %u cells retired %u shrinks",maxSize,refresh,removed,shrinks);
        if(stats)Msg("* Gamma canopy: %u submissions, peak %u indirect trees",draws,peak);
    }
};

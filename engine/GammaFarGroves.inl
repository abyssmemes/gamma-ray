// One compute dispatch and one indirect draw for all non-local trees.
// The diagnostic pipeline query is optional and never gates rendering.
struct FarGroves {
    ComPtr<ID3D11Buffer> input,output,args;
    ComPtr<ID3D11ShaderResourceView> seeds,visible;
    ComPtr<ID3D11UnorderedAccessView> append;
    ComPtr<ID3D11ComputeShader> cs;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Query> stats;
    ComPtr<ID3D11Query> frequency,beginTime,endTime;
    std::vector<double> timings;
    bool waiting=false;
    unsigned size=0,peak=0,draws=0;
    bool pending=false;
    bool create(ID3D11Device* dev,ID3DBlob* compute,ID3DBlob* vertex,ID3DBlob* pixel){
        auto& crowns=GammaAtlasR4::crowns;
        size=unsigned(crowns.size());
        if(!size)return false;
        if(FAILED(dev->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,ps.GetAddressOf()))||
           FAILED(dev->CreateComputeShader(compute->GetBufferPointer(),compute->GetBufferSize(),nullptr,cs.GetAddressOf()))||
           FAILED(dev->CreateVertexShader(vertex->GetBufferPointer(),vertex->GetBufferSize(),nullptr,vs.GetAddressOf())))return false;
        D3D11_BUFFER_DESC b{};
        b.StructureByteStride=sizeof(GammaBiome::Crown);b.ByteWidth=b.StructureByteStride*size;
        b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;b.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        b.Usage=D3D11_USAGE_IMMUTABLE;
        D3D11_SUBRESOURCE_DATA init{crowns.data(),0,0};
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=size;
        if(FAILED(dev->CreateBuffer(&b,&init,input.GetAddressOf()))||
           FAILED(dev->CreateShaderResourceView(input.Get(),&s,seeds.GetAddressOf())))return false;
        b.Usage=D3D11_USAGE_DEFAULT;b.BindFlags|=D3D11_BIND_UNORDERED_ACCESS;
        D3D11_UNORDERED_ACCESS_VIEW_DESC u{};
        u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=size;u.Buffer.Flags=D3D11_BUFFER_UAV_FLAG_APPEND;
        if(FAILED(dev->CreateBuffer(&b,nullptr,output.GetAddressOf()))||
           FAILED(dev->CreateShaderResourceView(output.Get(),&s,visible.GetAddressOf()))||
           FAILED(dev->CreateUnorderedAccessView(output.Get(),&u,append.GetAddressOf())))return false;
        UINT command[4]={90,0,0,0};
        b={};b.ByteWidth=sizeof(command);b.MiscFlags=D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS;
        init.pSysMem=command;
        if(FAILED(dev->CreateBuffer(&b,&init,args.GetAddressOf())))return false;
        if(strstr(Core.Params,"-gamma_grove_survey")){
            D3D11_QUERY_DESC q{D3D11_QUERY_PIPELINE_STATISTICS,0};
            dev->CreateQuery(&q,stats.GetAddressOf());
        }
        if(strstr(Core.Params,"-gamma_zone_timing")){
            D3D11_QUERY_DESC stamp{D3D11_QUERY_TIMESTAMP,0};
            const D3D11_QUERY_DESC disjoint{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
            if(SUCCEEDED(dev->CreateQuery(&stamp,beginTime.GetAddressOf()))&&
               SUCCEEDED(dev->CreateQuery(&stamp,endTime.GetAddressOf())))
                dev->CreateQuery(&disjoint,frequency.GetAddressOf());
        }
        Msg("* Gamma canopy: %u GPU crowns, %u bytes",size,UINT(size*2*sizeof(GammaBiome::Crown)+sizeof(command)));
        return true;
    }
    void render(ID3D11DeviceContext* ctx,ID3D11Buffer* frame){
        if(!GammaAtlasR4::indirect||GammaAtlasR4::sheltered())return;
        if(stats&&pending){
            D3D11_QUERY_DATA_PIPELINE_STATISTICS data{};
            if(HW.pContext->GetData(stats.Get(),&data,sizeof(data),D3D11_ASYNC_GETDATA_DONOTFLUSH)==S_OK){
                peak=std::max(peak,unsigned(data.IAVertices/90));pending=false;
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
        UINT zero=0;
        ctx->CSSetShader(cs.Get(),nullptr,0);
        ctx->CSSetConstantBuffers(0,1,&frame);
        ctx->CSSetShaderResources(0,1,seeds.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0,1,append.GetAddressOf(),&zero);
        ctx->Dispatch((size+63)/64,1,1);
        ID3D11UnorderedAccessView* none=nullptr;
        ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
        ctx->CopyStructureCount(args.Get(),4,append.Get());
        ctx->IASetInputLayout(nullptr);
        ctx->VSSetShader(vs.Get(),nullptr,0);
        ctx->PSSetShader(ps.Get(),nullptr,0);
        ctx->VSSetShaderResources(0,1,visible.GetAddressOf());
        const bool sample=stats&&!pending&&draws%12==0;
        if(sample)ctx->Begin(stats.Get());
        ctx->DrawInstancedIndirect(args.Get(),0);
        if(sample){ctx->End(stats.Get());pending=true;}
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
        if(stats)Msg("* Gamma canopy: %u submissions, peak %u indirect trees",draws,peak);
    }
};

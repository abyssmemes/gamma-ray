// Diagnostic replay only. Run against this frame's completed depth and
// the original MRTs, before the real EQUAL pass overwrites all replay writes.
// No queries, repeated draws or readback in the interactive renderer.
struct DrawStats {
    struct Range {
        ComPtr<ID3D11Query> pipeline,covered,begin,end;
    };
    Range ranges[2][3];
    ComPtr<ID3D11DepthStencilState> noTest;
    bool pending=false;
    void init(ID3D11Device* dev){
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable=TRUE;d.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        d.DepthFunc=D3D11_COMPARISON_ALWAYS;
        dx(dev->CreateDepthStencilState(&d,&noTest));
        for(auto& pass:ranges)for(auto& r:pass){
            D3D11_QUERY_DESC q{D3D11_QUERY_PIPELINE_STATISTICS,0};
            dx(dev->CreateQuery(&q,&r.pipeline));
            q.Query=D3D11_QUERY_OCCLUSION;dx(dev->CreateQuery(&q,&r.covered));
            q.Query=D3D11_QUERY_TIMESTAMP;
            dx(dev->CreateQuery(&q,&r.begin));dx(dev->CreateQuery(&q,&r.end));
        }
    }
    void replay(ID3D11DeviceContext* ctx,StaticScene& scene,ID3D11DepthStencilState* equal,bool compact){
        for(int pass=0;pass<2;pass++){
            ctx->OMSetDepthStencilState(pass?equal:noTest.Get(),0);
            for(int k=0;k<3;k++){
                auto& r=ranges[pass][k];
                ctx->Begin(r.pipeline.Get());ctx->Begin(r.covered.Get());
                ctx->End(r.begin.Get());
                scene.drawGroups(ctx,StaticScene::Early,pass&&compact,false,nullptr,false,k+1);
                ctx->End(r.end.Get());
                ctx->End(r.covered.Get());ctx->End(r.pipeline.Get());
            }
        }
        pending=false;
    }
    template<class Read>std::string report(Read read,UINT64 frequency){
        check(!pending&&frequency,"material replay missing");
        std::string out=",\"materialReplay\":{";
        constexpr const char* names[]={"grass","cutout","solid"};
        for(int k=0;k<3;k++){
            if(k)out+=",";
            out+="\""+std::string(names[k])+"\":{";
            UINT64 all=0;
            for(int pass=0;pass<2;pass++){
                auto& r=ranges[pass][k];
                D3D11_QUERY_DATA_PIPELINE_STATISTICS stats{};
                UINT64 covered=0,a=0,b=0;
                read(r.pipeline.Get(),&stats,sizeof stats);
                read(r.covered.Get(),&covered,sizeof covered);
                read(r.begin.Get(),&a,sizeof a);read(r.end.Get(),&b,sizeof b);
                if(!pass)all=covered;
                check(covered<=all&&b>=a,"invalid replay depth or timestamp");
                out+=pass?",\"visible\":{":"\"unfiltered\":{";
                out+="\"pixels\":"+std::to_string(covered)+",\"psInvocations\":"+std::to_string(stats.PSInvocations)+
                    ",\"vertices\":"+std::to_string(stats.VSInvocations)+",\"gpuMs\":"+std::to_string((b-a)*1000./frequency)+"}";
            }
            out+="}";
        }
        return out+"}";
    }
};

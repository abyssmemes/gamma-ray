// Optional effects governor. Poll old GPU timestamps without flushing the
// queue. Never count VSync, window focus loss or the frame limiter as load.
struct EffectPolicy {
    unsigned level=0,heavy=0,light=0;
    float average=0;
    void observe(float ms){
        if(!(ms>0&&ms<200))return;
        average=average==0?ms:average+.12f*(ms-average);
        heavy=average>10.25f?heavy+1:0;
        light=average<8.1f?light+1:0;
        if(heavy>=18){level=std::min(2u,level+1);heavy=0;}
        if(light>=72){if(level)--level;light=0;}
    }
};
struct GpuBudget {
    struct Timing {
        ComPtr<ID3D11Query> clock,start,end;
        bool pending=false;
    };
    Timing ring[8];
    UINT slot=0,samples=0;
    bool recording=false;
    float lastMs=0;
    EffectPolicy policy{};
    void discardPending(){
        for(auto& q:ring)q.pending=false;
        policy.heavy=policy.light=0;policy.average=0;
    }
    void begin(ID3D11Device* dev,ID3D11DeviceContext* ctx,bool active){
        recording=false;
        if(!active){
            policy={};
            discardPending();
            return;
        }
        auto& q=ring[slot];
        if(!q.clock){
            D3D11_QUERY_DESC desc{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
            dx(dev->CreateQuery(&desc,&q.clock));
            desc.Query=D3D11_QUERY_TIMESTAMP;
            dx(dev->CreateQuery(&desc,&q.start));
            dx(dev->CreateQuery(&desc,&q.end));
        }
        if(q.pending){
            constexpr UINT flags=D3D11_ASYNC_GETDATA_DONOTFLUSH;
            D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock{};
            UINT64 start=0,end=0;
            if(ctx->GetData(q.clock.Get(),&clock,sizeof clock,flags)!=S_OK||
               ctx->GetData(q.end.Get(),&end,sizeof end,flags)!=S_OK||
               ctx->GetData(q.start.Get(),&start,sizeof start,flags)!=S_OK)return;
            if(!clock.Disjoint&&clock.Frequency&&end>start){
                lastMs=float((end-start)*1000./clock.Frequency);
                policy.observe(lastMs);
                ++samples;
            }
        }
        ctx->Begin(q.clock.Get());ctx->End(q.start.Get());recording=true;
    }
    void finish(ID3D11DeviceContext* ctx){
        if(!recording)return;
        auto& q=ring[slot];
        ctx->End(q.end.Get());ctx->End(q.clock.Get());
        q.pending=true;slot=(slot+1)%8;recording=false;
    }
};
static bool adaptiveEffects=true;
#ifdef GAMMA_MARSH_DEMO
static void verifyPolicy(){
    EffectPolicy p;
    for(int j=0;j<100;j++)p.observe(9);
    p.observe(35);
    check(!p.level,"quality fell after one spike");
    for(int j=0;j<60;j++)p.observe(14);
    check(p.level==2,"quality did not respond to load");
    for(int j=0;j<200;j++)p.observe(9.2f);
    check(p.level==2,"quality oscillation");
    for(int j=0;j<180;j++)p.observe(6);
    check(p.level==0,"quality did not recover");
}
#endif

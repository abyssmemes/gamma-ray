#include "../engine/GammaHorizon.cpp"
#include <cassert>
using namespace GammaHorizon;
using GammaGeometry::Feedback;
static void waitForFeedback(Feedback& f,ID3D11DeviceContext* ctx){
    // Blocking only on this test, never in the renderer.
    ctx->Flush();
    for(int i=0;i<1000&&f.received!=f.sent;i++){
        f.poll(ctx);
        if(f.received!=f.sent)Sleep(1);
    }
    assert(f.received==f.sent);
}
int wmain(int argc,wchar_t** argv)try{
    if(argc!=2)return 2;
    ComPtr<ID3D11Device> d;ComPtr<ID3D11DeviceContext> ctx;
    dx(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&ctx));
    Feedback::Camera eye{{0,0,0},1080,{1,0,0},1,{0,1,0},.66f,{0,0,1},0};
    Feedback fill;
    fill.open(d.Get(),std::vector<Feedback::Bounds>(4096,{0,0,50,4}));
    for(int i=0;i<3;i++){
        eye.origin[0]=float(i);eye.front[2]=i==1?-1.f:1.f;
        assert(fill.issue(ctx.Get(),eye));
    }
    eye.origin[0]=3;
    assert(!fill.issue(ctx.Get(),eye)&&fill.skipped==1);
    waitForFeedback(fill,ctx.Get());
    for(UINT word:fill.demand)assert(word==2);
    assert(fill.issue(ctx.Get(),eye));waitForFeedback(fill,ctx.Get());
    assert(!fill.issue(ctx.Get(),eye));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=desc.Height=16;desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_R32_TYPELESS;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> tex;dx(d->CreateTexture2D(&desc,nullptr,&tex));
    GammaMemory::Ledger ledger({32<<20,64<<20});
    {
        StaticScene s(ledger);
        s.open(argv[1],d.Get(),tex.Get());
        assert(s.feedback&&s.regions.size()==4);
        Camera cam{};cam.x=cam.z=0;
        s.update(d.Get(),cam,false);
        assert(s.rootsReady&&s.settled);
        auto actual=[&](){
            UINT bytes=0;
            for(auto& c:s.cells)if(c.mesh){
                D3D11_BUFFER_DESC desc{};
                c.mesh->GetDesc(&desc);bytes+=desc.ByteWidth+c.reuseBytes;
            }
            return bytes;
        };
        for(auto& g:s.regions){
            const auto& p=s.placements[g.first];
            s.visit(g,1,[&](const StaticScene::Placement& parent){
                assert(parent.s!=0&&parent.s==p.s&&parent.c==p.c&&parent.origin.z==p.origin.z);
            });
        }
        auto parents=s.pageBytes;assert(actual()==parents);
        for(auto& g:s.regions)assert(g.current==1);
        auto& f=*s.feedback;
        eye.origin[0]=0;
        f.issue(ctx.Get(),eye);waitForFeedback(f,ctx.Get());
        for(auto v:f.demand)assert(v>0);
        auto replan=[&](UINT budget){
            s.nearby.clear();s.selection.clear();
            for(auto& set:s.sets)set.keep=false;
            for(auto& cell:s.cells)cell.wanted=-1;
            s.planPages(0,0,budget);
            s.settled=false;
            for(auto& g:s.regions)assert(g.current>=0&&s.cells[g.index.count[1]].current==0);
            assert(s.pageBytes<=budget);
        };
        replan(parents);assert(s.pageMisses==4);
        replan(parents+49152);assert(s.pageMisses==3);
        s.update(d.Get(),cam,false);
        assert(s.batch!=nullptr);
        for(auto& g:s.regions)assert(g.current==1);
        s.update(d.Get(),cam,true);
        int active=0;for(auto& g:s.regions)active+=g.current==0;
        assert(active==1&&actual()==parents+49152);
        replan(StaticScene::limit);
        s.update(d.Get(),cam,true);
        for(auto& g:s.regions)assert(g.current==0);
        const auto peak=s.pageBytes;assert(actual()==peak);
        // Pixel demand 1 requests the intermediate representation.
        eye.origin[2]=-250;
        f.issue(ctx.Get(),eye);waitForFeedback(f,ctx.Get());
        for(auto v:f.demand)assert(v==1);
        replan(StaticScene::limit);
        for(auto& g:s.regions)assert(g.current==1&&g.wanted==2);
        s.update(d.Get(),cam,true);
        for(auto& g:s.regions)assert(g.current==2);
        assert(actual()==parents+4*38400&&actual()==s.pageBytes);
        View view{};view.forward.z=1;view.up.y=view.right.x=view.tx=1;view.ty=.66f;
        s.prepareGroups(ctx.Get(),view,1);
        assert(s.earlyCount==4&&s.triangles==1600);
        for(auto& g:s.regions)assert(s.sets[g.middle].pass[StaticScene::Early].count==1);
        eye.origin[2]=0;
        f.issue(ctx.Get(),eye);waitForFeedback(f,ctx.Get());
        replan(parents+38400);
        s.update(d.Get(),cam,true);
        active=0;
        for(auto& g:s.regions)active+=g.current==2;
        assert(active==1&&s.pageMisses==4&&actual()==parents+38400);
        eye.front[2]=-1;
        f.issue(ctx.Get(),eye);waitForFeedback(f,ctx.Get());
        for(auto v:f.demand)assert(!v);
        replan(parents);s.update(d.Get(),cam,true);
        for(auto& g:s.regions)assert(g.current==1);
        assert(s.drops==8);
        // Drop an in-flight request before its payload reaches publication.
        eye.front[2]=1;f.issue(ctx.Get(),eye);waitForFeedback(f,ctx.Get());
        replan(StaticScene::limit);s.update(d.Get(),cam,false);
        eye.front[2]=-1;f.issue(ctx.Get(),eye);waitForFeedback(f,ctx.Get());
        replan(parents);s.update(d.Get(),cam,true);
        assert(s.discarded==1&&actual()==parents);
        for(auto& g:s.regions)assert(g.current==1);
        printf("4096 GPU requests, queue saturation, delayed publish and cancel OK. Parent bytes %u, full %u, evictions %u\n",parents,peak,s.drops);
    }
    assert(ledger.snapshot().total.empty());
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

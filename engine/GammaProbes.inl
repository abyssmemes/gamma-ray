// GRI1/GRI2: one worker reads only entering bricks. The shader sees a complete
// 4x4x4 window or the previous complete window, never a partial replacement.
struct Probes {
    static constexpr UINT legacyBrick=512*6*8,brickBytes=512*7*8,bytes=64*brickBytes;
    static constexpr GammaMemory::Amount cost{bytes,bytes+64*legacyBrick+16};
    static inline bool visibility=true;
    UINT stride=brickBytes;
    struct Cell {
        int x,y,z;
        bool operator==(Cell b)const{return x==b.x&&y==b.y&&z==b.z;}
    };
    struct Header {UINT magic,hash;Cell first,size;} h{};
    static_assert(sizeof(Header)==32,"GRI1 layout");
    GammaMemory::Owner owner;
    FILE* file=nullptr;
    GammaTasks::Pool reader;
    std::unique_ptr<GammaTasks::Batch> batch;
    std::unique_ptr<unsigned char[]> staging;
    Cell base{},requested{};
    bool ready=false,changed[64]{};
    UINT uploads=0;
    Forest::Storage transfer;
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11Texture3D> volume;
    ComPtr<ID3D11ShaderResourceView> light;
    ComPtr<ID3D11UnorderedAccessView> output;
    ComPtr<ID3D11ComputeShader> compute;
    explicit Probes(GammaMemory::Ledger& ledger):owner(ledger,7){}
    ~Probes(){
        reader.close();
        if(file)fclose(file);
        if(owner.snapshot().live.ram)owner.release(cost);
    }
    void open(const wchar_t* scene){
        if(_wfopen_s(&file,(std::wstring(scene)+L".gri").c_str(),L"rb"))return;
        const auto& s=h.size;
        check(fread(&h,sizeof h,1,file)==1&&(h.magic==0x31495247||h.magic==0x32495247),"invalid GRI version");
        stride=h.magic==0x31495247?legacyBrick:brickBytes;
        check(
            s.x>0&&s.x<=64&&s.y>0&&s.y<=64&&s.z>0&&s.z<=64&&s.x*s.y*s.z<=512&&
            !_fseeki64(file,0,SEEK_END)&&_ftelli64(file)==32+stride*s.x*s.y*s.z,"invalid GRI");
        for(int v:{h.first.x,h.first.y,h.first.z})check(v>=-1250&&v<=1250,"invalid probe origin");
        FILE* raw=nullptr;
        check(!_wfopen_s(&raw,scene,L"rb"),"probe scene");
        std::unique_ptr<FILE,decltype(&fclose)> source(raw,&fclose);
        UINT dir[4]{};
        check(fread(dir,sizeof dir,1,raw)==1&&dir[0]==0x334d5247&&dir[1]<=4096&&dir[2]<=4096&&dir[3]<=65536,"GRI needs GRM3");
        long long left=16+36LL*(dir[1]+static_cast<long long>(dir[2]))+24LL*dir[3];
        rewind(raw);
        UINT hash=2166136261u;
        unsigned char chunk[4096];
        while(left){
            size_t n=size_t(std::min<long long>(left,sizeof chunk));
            check(fread(chunk,1,n,raw)==n,"probe directory");
            for(size_t j=0;j<n;j++)hash=(hash^chunk[j])*16777619u;
            left-=n;
        }
        check(hash==h.hash,"GRM3 directory changed, rebuild .gri");
    }
    template<class Compile> void init(ID3D11Device* dev,Compile& compile){
        if(!file)return;
        check(owner.ensure(cost)&&reader.open(1),"probe allocation");
        staging.reset(new unsigned char[bytes]);
        transfer.init(dev,8,bytes/8,false,false);
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth=16;cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        dx(dev->CreateBuffer(&cb,nullptr,&constants));
        D3D11_TEXTURE3D_DESC d{};
        d.Width=d.Height=32;d.Depth=32*6;d.MipLevels=1;
        d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
        d.BindFlags=D3D11_BIND_UNORDERED_ACCESS|D3D11_BIND_SHADER_RESOURCE;
        dx(dev->CreateTexture3D(&d,nullptr,&volume));
        dx(dev->CreateShaderResourceView(volume.Get(),nullptr,&light));
        dx(dev->CreateUnorderedAccessView(volume.Get(),nullptr,&output));
        auto code=compile("relightCS","cs_5_0");
        dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&compute));
        check(owner.commit(cost),"probe budget");
    }
    static void read(void* data,const std::atomic<bool>& cancelled){
        auto& p=*static_cast<Probes*>(data);
        auto first=p.h.first,s=p.h.size;
        for(int i=0;i<64;i++){
            if(cancelled.load())return;
            int x=p.requested.x+(i&3),y=p.requested.y+((i>>2)&3),z=p.requested.z+(i>>4);
            int slot=(x&3)+4*(y&3)+16*(z&3);
            auto inside=[](int a,int b){return a>=b&&a<b+4;};
            p.changed[slot]=!p.ready||!inside(x,p.base.x)||!inside(y,p.base.y)||!inside(z,p.base.z);
            if(!p.changed[slot])continue;
            auto* target=p.staging.get()+slot*p.stride;
            x-=first.x;y-=first.y;z-=first.z;
            if(x<0||x>=s.x||y<0||y>=s.y||z<0||z>=s.z){
                memset(target,0,p.stride);
                continue;
            }
            const UINT offset=32+p.stride*(x+s.x*(y+s.y*z));
            check(!_fseeki64(p.file,offset,SEEK_SET)&&fread(target,1,p.stride,p.file)==p.stride,"probe read");
        }
    }
    void stream(ID3D11DeviceContext* ctx,Cell target,bool sync){
        for(;;){
            if(batch){
                if(!sync&&!reader.completed())return;
                check(reader.wait(),"probe stream");
                batch.reset();
                if(requested==target){
                    for(UINT i=0;i<64;i++)if(changed[i]){
                        D3D11_BOX box{i*stride,0,0,(i+1)*stride,1,1};
                        ctx->UpdateSubresource(transfer.buffer.Get(),0,&box,staging.get()+box.left,0,0);
                        ++uploads;
                    }
                    base=target;ready=true;
                }
            }
            if(ready&&base==target)return;
            requested=target;
            batch=std::make_unique<GammaTasks::Batch>();
            check(batch->add(read,this)&&reader.submit(*batch),"probe submit");
            if(!sync)return;
        }
    }
    void update(ID3D11DeviceContext* ctx,const View& v,ID3D11Buffer* view,
                Forest& forest,const Weather& w,bool sync){
        if(!file)return;
        ID3D11ShaderResourceView* none=nullptr;
        ctx->PSSetShaderResources(19,1,&none);
        ctx->PSSetShaderResources(20,1,&none);
        auto origin=[](float x){return int(std::floor(x/8+.5f))-2;};
        Cell target{origin(v.camX),origin(v.alt),origin(v.camZ)};
        auto overlap=[](int b,int a,int n){return b+4>a&&b<a+n;};
        const auto a=h.first,s=h.size;
        bool needSky=stride==brickBytes&&visibility;
        bool active=w.data.climate.w>=3&&(needSky||w.data.cycle.w>0)&&overlap(target.x,a.x,s.x)&&
            overlap(target.y,a.y,s.y)&&overlap(target.z,a.z,s.z);
        if(active)stream(ctx,target,sync);
        // 1 = original layout, 2 = barriers and sky, 3 = GRI2 with legacy sampling.
        float mode=stride==legacyBrick?1.f:visibility?2.f:3.f;
        float offset[]={float(8*base.x),float(8*base.y),float(8*base.z),active&&ready?mode:0.f};
        ctx->UpdateSubresource(constants.Get(),0,nullptr,offset,0,0);
        ctx->PSSetConstantBuffers(4,1,constants.GetAddressOf());
        if(!offset[3])return;
        ctx->CSSetConstantBuffers(0,1,&view);
        ctx->CSSetConstantBuffers(4,1,constants.GetAddressOf());
        ctx->CSSetShaderResources(6,1,forest.lightDepth.GetAddressOf());
        ctx->CSSetShaderResources(15,1,forest.nearDepth.GetAddressOf());
        ctx->CSSetSamplers(0,1,forest.lightFilter.GetAddressOf());
        ctx->CSSetShaderResources(19,1,transfer.view.GetAddressOf());
        ctx->CSSetShader(compute.Get(),nullptr,0);
        ctx->CSSetUnorderedAccessViews(0,1,output.GetAddressOf(),nullptr);
        ctx->Dispatch(8,8,8);
        ID3D11UnorderedAccessView* clear=nullptr;
        ctx->CSSetUnorderedAccessViews(0,1,&clear,nullptr);
        for(UINT slot:{6u,15u,19u})ctx->CSSetShaderResources(slot,1,&none);
        ctx->CSSetShader(nullptr,nullptr,0);
        ctx->PSSetShaderResources(19,1,transfer.view.GetAddressOf());
        ctx->PSSetShaderResources(20,1,light.GetAddressOf());
    }
};

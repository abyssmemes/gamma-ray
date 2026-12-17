// GRM2 texture residency. One material = one shared set of 2 or 3 mip chains.
// Only the render thread touches D3D. The worker reads a bounded contiguous stripe.
struct TextureBank {
    static constexpr UINT MiB=1048576,limit=96*MiB,stripe=2*MiB;
    static constexpr int missing=99;
    using SurfaceConstants=float[20];
    struct Descriptor {
        UINT width,height,flags;
        float roughness,metallic,emission[3];
    };
    static_assert(sizeof(Descriptor)==32,"GRM2 material layout");
    struct Chain {
        ComPtr<ID3D11Texture2D> image[3];
        ComPtr<ID3D11ShaderResourceView> view[3];
        int top=missing;
    };
    struct Material {
        Descriptor d{};
        ComPtr<ID3D11Buffer> parameters;
        int published=-1;
        long long offset=0;
        UINT tail[13]{};
        int levels=0,wanted=missing;
        float preview[4]={1,1,1,1};
        float rough=1,metal=1;
        float glow[3]={1,1,1};
        float distance=1e9f;
        UINT last=0;
        Chain live;
        UINT width(int mip)const{return std::max(1u,d.width>>mip);}
        UINT height(int mip)const{return std::max(1u,d.height>>mip);}
        UINT planes()const{return d.flags&32?3:2;}
        UINT bytes(int mip)const{return mip==missing?0:tail[mip];}
        int coarse()const{return std::max(0,levels-7);}
        int demand()const{
            int mip=0;
            // Preserve detail in a small band when moving away from the camera.
            for(float edge=56;mip<coarse()&&distance>edge*(live.top<=mip?1.25f:1);edge*=2)++mip;
            return mip;
        }
    };
    struct Read {
        FILE* file=nullptr;
        long long offset=0;
        UINT length=0;
        std::unique_ptr<unsigned char[]> data;
        bool ok=false;
        static void run(void* user,const std::atomic<bool>& stop){
            auto& r=*static_cast<Read*>(user);
            r.ok=!stop.load()&&!_fseeki64(r.file,r.offset,SEEK_SET)&&
                fread(r.data.get(),1,r.length,r.file)==r.length;
        }
    } io;
    GammaMemory::Owner owner;
    GammaTasks::Pool worker;
    std::unique_ptr<GammaTasks::Batch> batch;
    std::vector<Material> all;
    std::vector<Material*> requests;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Buffer> constants;
    Material* pending=nullptr;
    Chain next;
    UINT stripeLimit=stripe,activeStripe=stripe;
    UINT cursor=0,readSize=0,frame=0,loads=0,shrinks=0,evictions=0,cancelled=0,peakRead=0;
    GammaMaterialRevision revision;
    unsigned long long bytesRead=0;
    bool settled=true,aging=false,wind=false,grass=false,neon=false;
    explicit TextureBank(GammaMemory::Ledger& ledger):owner(ledger,4){}
    ~TextureBank(){
        worker.close();
        if(io.file)fclose(io.file);
        io.data.reset();next={};constants.Reset();
        std::vector<Material>().swap(all);
        std::vector<Material*>().swap(requests);
        owner.cancel();
        const auto used=owner.snapshot();
        if(!used.empty())owner.release(used.live);
    }
    void open(const wchar_t* path,long long offset,long long size,ID3D11Device* device){
        check(!_wfopen_s(&io.file,path,L"rb"),"cannot open material stream");
        UINT n=0;
        check(!_fseeki64(io.file,offset,SEEK_SET)&&fread(&n,4,1,io.file)==1&&n&&n<=4096,"GRM2 material count");
        offset+=4;
        const GammaMemory::Amount directory{n*(sizeof(Material)+sizeof(Material*)),(1+std::min(256u,n))*sizeof(SurfaceConstants)};
        check(owner.ensure(directory),"material directory budget");
        all.resize(n);requests.reserve(n);
        D3D11_BUFFER_DESC cb{};
        cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;cb.ByteWidth=sizeof(SurfaceConstants);
        SurfaceConstants rigid{};
        D3D11_SUBRESOURCE_DATA initial{rigid,0,0};
        dx(device->CreateBuffer(&cb,&initial,&constants));
        // A shared UpdateSubresource per draw serializes D3D11On12. Cache
        // small material directories and update only on residency changes.
        for(UINT i=0;i<std::min(256u,n);i++)dx(device->CreateBuffer(&cb,nullptr,&all[i].parameters));
        check(owner.commit(directory),"material directory accounting");
        D3D11_SAMPLER_DESC filter{};
        filter.Filter=D3D11_FILTER_ANISOTROPIC;filter.MaxAnisotropy=8;
        filter.AddressU=filter.AddressV=filter.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        filter.MaxLOD=D3D11_FLOAT32_MAX;
        filter.ComparisonFunc=D3D11_COMPARISON_NEVER;
        dx(device->CreateSamplerState(&filter,&sampler));
        bool mapped=false;
        check(!_fseeki64(io.file,offset,SEEK_SET),"material directory seek");
        for(auto& m:all){
            auto& d=m.d;
            check(fread(&d,sizeof d,1,io.file)==1,"GRM2 material header");
            offset+=sizeof d;m.offset=offset;
            auto valid=[](float v,float hi){
                UINT bits;memcpy(&bits,&v,4);
                return (bits&0x7f800000)!=0x7f800000&&v>=0&&v<=hi;
            };
            auto dim=[](UINT v){return v&&v<=2048&&!(v&(v-1));};
            check(d.flags<4096&&(!(d.flags&1024)||(d.flags&(128|256))==128)&&
                (!(d.flags&(128|256|512))||(d.flags&1))&&(!(d.flags&64)||((d.flags&1)&&!(d.flags&16)))&&
                ((d.flags&63)?dim(d.width)&&dim(d.height):!d.width&&!d.height)&&
                valid(d.roughness,1)&&valid(d.metallic,1),"invalid GRM2 material");
            for(float v:d.emission)check(valid(v,64),"invalid GRM2 emission");
            wind|=(d.flags&(128|256))!=0;
            grass|=(d.flags&1024)!=0;
            neon|=(d.flags&2048)!=0;
            if(!(d.flags&63))continue;
            mapped=true;
            for(UINT k=std::max(d.width,d.height);k;k>>=1)++m.levels;
            for(int i=m.levels-1;i>=0;--i)m.tail[i]=m.tail[i+1]+m.width(i)*m.height(i)*4*m.planes();
            offset+=m.tail[0];
            check(offset<=size,"truncated GRM2 texture");
            // Last mip is adjacent to the next descriptor. Keep its colour as the
            // fallback while the first usable chain is pending or over budget.
            unsigned char avg[12]{};
            const UINT count=4*m.planes();
            check(!_fseeki64(io.file,offset-count,SEEK_SET)&&fread(avg,1,count,io.file)==count,"GRM2 preview");
            auto decode=[](float x){return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);};
            for(UINT j=0;j<3;++j){
                m.preview[j]=decode(avg[j]/255.f);
                if(count==12)m.glow[j]=decode(avg[8+j]/255.f);
            }
            m.preview[3]=avg[3]/255.f;m.rough=avg[6]/255.f;m.metal=avg[7]/255.f;
        }
        check(offset==size,"GRM2 texture file size");
        if(mapped)check(worker.open(1),"texture reader");
    }
    void begin(){
        ++frame;
        requests.clear();
        for(auto& m:all){m.distance=1e9f;m.wanted=missing;}
    }
    void request(UINT id,float distance){
        auto& m=all[id];
        if(!m.levels)return;
        if(m.distance==1e9f)requests.push_back(&m);
        m.distance=std::min(m.distance,distance);
        m.last=frame;
    }
    void release(Material& m,bool replacing=false){
        if(m.live.top==missing)return;
        const auto bytes=m.bytes(m.live.top);
        if(!replacing)revision.changed(m.d.flags);
        m.live={};
        check(owner.release({0,bytes}),"texture release");
    }
    void plan(UINT budget){
        aging=false;
        std::sort(requests.begin(),requests.end(),[](auto* a,auto* b){
            return a->distance==b->distance?a<b:a->distance<b->distance;
        });
        // Give visible materials a small complete chain before any close-up upgrades.
        for(auto* m:requests){
            int top=m->coarse();
            if(m->bytes(top)<=budget){budget-=m->bytes(top);m->wanted=top;}
        }
        for(auto* m:requests)if(m->wanted!=missing){
            const int goal=m->demand();
            while(m->wanted>goal){
                const UINT extra=m->bytes(m->wanted-1)-m->bytes(m->wanted);
                if(extra>budget)break;
                budget-=extra;--m->wanted;
            }
        }
        for(auto& m:all){
            // Retain full detail for a short glance, then only the small tail.
            if(m.distance==1e9f&&m.live.top!=missing&&frame-m.last<=30&&m.bytes(m.coarse())<=budget){
                aging=true;
                m.wanted=frame-m.last<=8&&m.bytes(m.live.top)<=budget?m.live.top:m.coarse();
                budget-=m.bytes(m.wanted);
            }
            if(m.wanted==missing&&m.live.top!=missing){release(m);++evictions;}
        }
    }
    void abandon(){
        next={};pending=nullptr;io.data.reset();owner.cancel();++cancelled;
    }
    void swapIn(){
        auto& m=*pending;
        const bool smaller=next.top>m.live.top;
        check(owner.commit({0,m.bytes(next.top)}),"texture accounting");
        release(m,true);
        revision.changed(m.d.flags);
        m.live=std::move(next);next={};pending=nullptr;
        io.data.reset();owner.cancel();
        if(smaller)++shrinks;else ++loads;
    }
    void schedule(){
        io.offset=pending->offset+pending->tail[0]-pending->bytes(next.top)+cursor;
        io.length=std::min(activeStripe,readSize-cursor);
        batch=std::make_unique<GammaTasks::Batch>();
        check(batch->add(Read::run,&io)&&worker.submit(*batch),"texture submission");
    }
    void start(Material& m,ID3D11Device* device,ID3D11DeviceContext* ctx){
        const int top=m.live.top==missing?m.coarse():m.live.top<m.wanted?m.wanted:m.live.top-1;
        readSize=m.live.top<top?0:m.bytes(top)-m.bytes(m.live.top);
        activeStripe=stripeLimit;
        if(!owner.ensure({std::min(activeStripe,readSize),m.bytes(top)}))return;
        pending=&m;next.top=top;cursor=0;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=m.width(top);d.Height=m.height(top);
        d.MipLevels=m.levels-top;d.ArraySize=d.SampleDesc.Count=1;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        for(UINT p=0;p<m.planes();++p){
            d.Format=p==1?DXGI_FORMAT_R8G8B8A8_UNORM:DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            dx(device->CreateTexture2D(&d,nullptr,&next.image[p]));
            dx(device->CreateShaderResourceView(next.image[p].Get(),nullptr,&next.view[p]));
            for(int i=std::max(top,m.live.top);i<m.levels;++i)
                ctx->CopySubresourceRegion(next.image[p].Get(),i-top,0,0,0,m.live.image[p].Get(),i-m.live.top,nullptr);
        }
        if(!readSize){swapIn();return;}
        io.data.reset(new unsigned char[std::min(activeStripe,readSize)]);
        schedule();
    }
    void upload(ID3D11DeviceContext* ctx){
        auto& m=*pending;
        const UINT end=cursor+io.length;
        UINT pos=0;
        for(int i=next.top;i<m.levels&&pos<end;++i){
            const UINT pitch=m.width(i)*4,plane=pitch*m.height(i);
            for(UINT p=0;p<m.planes()&&pos<end;++p,pos+=plane){
                if(pos+plane<=cursor)continue;
                const UINT from=std::max(pos,cursor),to=std::min(pos+plane,end);
                check(!((from-pos)%pitch)&&!((to-pos)%pitch),"unaligned texture stripe");
                D3D11_BOX box{0,(from-pos)/pitch,0,m.width(i),(to-pos)/pitch,1};
                ctx->UpdateSubresource(next.image[p].Get(),i-next.top,&box,io.data.get()+from-cursor,pitch,0);
            }
        }
        cursor=end;
        if(cursor==readSize)swapIn();else schedule();
    }
    void update(ID3D11Device* device,ID3D11DeviceContext* ctx,bool sync,UINT budget=limit){
        plan(budget);
        settled=false;
        do{
            if(batch){
                if(!sync&&!worker.completed())return;
                check(worker.wait()&&io.ok,"GRM2 texture read");
                batch.reset();
                bytesRead+=io.length;peakRead=std::max(peakRead,io.length);
                if(pending->wanted>next.top||pending->live.top<next.top||
                    resident()-pending->bytes(pending->live.top)+pending->bytes(next.top)>budget)abandon();
                else upload(ctx);
                if(!sync)return;
                if(batch)continue;
            }
            Material* candidate=nullptr;
            for(auto& m:all)if(m.live.top<m.wanted){candidate=&m;break;}
            if(!candidate)for(auto* m:requests){
                if(m->wanted>=m->live.top)continue;
                if(!candidate||m->live.top==missing)candidate=m;
                if(m->live.top==missing)break;
            }
            if(!candidate){settled=true;return;}
            start(*candidate,device,ctx);
            if(!pending&&candidate->live.top!=candidate->wanted)return;
        }while(sync);
    }
    UINT resident()const{
        return all.empty()?0:UINT(owner.snapshot().live.video)-(1+std::min<size_t>(256,all.size()))*sizeof(SurfaceConstants);
    }
    // Exercise only the small end of a real chain. This keeps author probes bounded.
    bool inspect(ID3D11Device* device,ID3D11DeviceContext* ctx){
        for(UINT id=0;id<all.size();++id){
            auto& m=all[id];
            const int coarse=m.coarse();
            if(!coarse)continue;
            auto set=[&](UINT budget,bool sync){
                begin();request(id,0);update(device,ctx,sync,budget);
            };
            set(0,true);
            check(!resident()&&!batch,"texture budget eviction");
            auto bytes=bytesRead;
            set(m.bytes(coarse),true);
            check(m.live.top==coarse&&bytesRead-bytes==m.bytes(coarse),"coarse texture read");
            set(m.bytes(coarse-1),false);
            check(batch&&m.live.top==coarse,"premature texture publication");
            set(m.bytes(coarse-1),true);
            check(m.live.top==coarse-1&&bytesRead-bytes==m.bytes(coarse-1),"mip tail reread");
            bytes=bytesRead;
            set(m.bytes(coarse),true);
            check(m.live.top==coarse&&bytesRead==bytes&&resident()==m.bytes(coarse),"mip demotion");
            set(m.bytes(coarse-1),false);
            const auto old=cancelled;
            set(0,true);
            const auto usage=owner.snapshot();
            check(cancelled==old+1&&!resident()&&!usage.held.video&&!usage.held.ram&&!pending&&!batch,
                "stale texture publication");
            return true;
        }
        return false;
    }
    void bind(ID3D11DeviceContext* ctx,UINT id){
        auto& m=all[id];
        const bool ready=m.live.top!=missing;
        const bool cutout=(m.d.flags&64)!=0;
        SurfaceConstants param={m.d.roughness,m.d.metallic,ready?(cutout?2.f:1.f):(cutout?-1.f:0.f),ready?float(m.live.top):-1.f,
            m.d.emission[0],m.d.emission[1],m.d.emission[2],ready&&m.planes()==3?1.f:0.f,
            m.preview[0],m.preview[1],m.preview[2],m.preview[3],
            (m.d.flags&128)?1.f:0.f,(m.d.flags&256)?1.f:0.f,(m.d.flags&512)?1.f:0.f,(m.d.flags&1024)?1.f:0.f,
            m.d.roughness*m.rough,m.d.metallic*m.metal,(m.d.flags&2048)?1.f:0.f,0};
        if(!ready){
            param[0]*=m.rough;param[1]*=m.metal;
            for(UINT j=0;j<3;++j)param[4+j]*=m.glow[j];
        }
        auto* buffer=m.parameters?m.parameters.Get():constants.Get();
        if(!m.parameters||m.published!=m.live.top){
            ctx->UpdateSubresource(buffer,0,nullptr,param,0,0);
            m.published=m.live.top;
        }
        ctx->VSSetConstantBuffers(1,1,&buffer);
        ctx->PSSetConstantBuffers(1,1,&buffer);
        ID3D11ShaderResourceView* maps[]={m.live.view[0].Get(),m.live.view[1].Get(),m.live.view[2].Get()};
        ctx->PSSetShaderResources(7,3,maps);
    }
};

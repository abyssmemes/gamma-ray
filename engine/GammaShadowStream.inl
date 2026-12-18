// Shared streaming for normal and shadow meshes. Stable descriptors retain
// the original offsets and slide windows. Only the main thread changes links.
template<bool reduced> struct GeometryStream {
    static constexpr const char* kind=reduced?"shadow":"geometry";
    static auto& vertices(Resources& r){return reduced?r.fastVB:r.vb;}
    static auto& indices(Resources& r){return reduced?r.fastIB:r.ib;}
    static auto& formats(Resources& r){return reduced?r.fastDC:r.dc;}
    struct Block {
        unsigned offset,size,stride;
        bool vertex,check;
        u32 crc;
        std::vector<bool> local;
        ComPtr<ID3D11Buffer> gpu;
        std::vector<unsigned> cuts;
    };
    struct Binding {
        Fvisual* owner;
        IRender_Mesh* mesh;
        unsigned vb,ib;
    };
    struct Region {
        std::vector<Block> blocks;
        std::vector<Binding> refs;
        unsigned lastNear=0,bytes=0,attached=0,retry=0;
        bool loaded=true,eligible=false;
        void index(Resources& r){
            if(blocks.size()!=vertices(r).size()+indices(r).size())return;
            for(auto* visual:r.visuals){
                auto* owner=dynamic_cast<Fvisual*>(visual);
                auto* mesh=dynamic_cast<IRender_Mesh*>(visual);
                if(reduced)mesh=owner?owner->m_fast:nullptr;
                if(!mesh)continue;
                auto vi=std::find(vertices(r).begin(),vertices(r).end(),mesh->p_rm_Vertices);
                auto ii=std::find(indices(r).begin(),indices(r).end(),mesh->p_rm_Indices);
                if(vi==vertices(r).end()||ii==indices(r).end())return;
                refs.push_back({owner,mesh,unsigned(vi-vertices(r).begin()),unsigned(ii-indices(r).begin())});
            }
            attached=unsigned(refs.size());
            eligible=attached!=0;
        }
        bool drop(Resources& r){
            const auto left=attached>768?attached-768:0;
            while(attached>left){
                auto& b=refs[--attached];
                if(reduced)b.owner->m_fast=nullptr;
                b.mesh->rm_geom.destroy();
                _RELEASE(b.mesh->p_rm_Vertices);
                _RELEASE(b.mesh->p_rm_Indices);
            }
            if(attached)return false;
            for(auto*& v:vertices(r))_RELEASE(v);
            for(auto*& i:indices(r))_RELEASE(i);
            loaded=false;return true;
        }
        void publish(Resources& r){
            for(unsigned i=0;i<blocks.size();++i){
                auto& block=blocks[i];
                if(block.vertex)vertices(r)[i]=block.gpu.Detach();
                else indices(r)[i-vertices(r).size()]=block.gpu.Detach();
            }
            loaded=true;
        }
        void attach(Resources& r){
            // Bound the number of resource-manager lookups per frame.
            unsigned end=std::min(attached+384u,unsigned(refs.size()));
            while(attached<end){
                auto& b=refs[attached++];
                auto* mesh=b.mesh;
                mesh->p_rm_Vertices=vertices(r)[b.vb];mesh->p_rm_Vertices->AddRef();
                mesh->p_rm_Indices=indices(r)[b.ib];mesh->p_rm_Indices->AddRef();
                mesh->rm_geom.create(formats(r)[b.vb].begin(),mesh->p_rm_Vertices,mesh->p_rm_Indices);
                if(reduced)b.owner->m_fast=mesh;
            }
        }
    } regions[GammaAtlas::capacity];
    struct Read {
        Region* region=nullptr;
        CStreamReader* source=nullptr;
        CStreamReader* vb=nullptr;
        CStreamReader* ib=nullptr;
        ID3D11Device* device=nullptr;
        Fvector shift{};
        unsigned zone=0;
        bool ok=false;
        void close(){
            if(vb)vb->close();
            if(ib)ib->close();
            if(source)FS.r_close(source);
            if(region)for(auto& b:region->blocks)b.gpu.Reset();
            *this={};
        }
        static void run(void* input,const std::atomic<bool>& cancel){
            auto& q=*static_cast<Read*>(input);
            std::vector<BYTE> data;
            for(auto& b:q.region->blocks){
                if(cancel.load())return;
                auto* file=b.vertex?q.vb:q.ib;
                if(!b.size||b.offset>file->length()||b.size>file->length()-b.offset)return;
                data.resize(b.size);
                file->seek(int(b.offset));file->r(data.data(),b.size);
                if(b.vertex){
                    if(b.stride<sizeof(Fvector)||b.size%b.stride)return;
                    for(unsigned i=0;i<b.size;i+=b.stride){
                        if(!b.local.empty()&&b.local[i/b.stride])continue;
                        Fvector p;memcpy(&p,data.data()+i,sizeof p);p.add(q.shift);
                        memcpy(data.data()+i,&p,sizeof p);
                    }
                }
                if(!b.cuts.empty()){
                    auto* f=reinterpret_cast<u16*>(data.data());
                    for(auto i:b.cuts)f[i+1]=f[i+2]=f[i];
                }
                if(b.check&&crc32(data.data(),b.size)!=b.crc)return;
                D3D11_BUFFER_DESC desc{};
                desc.BindFlags=b.vertex?D3D11_BIND_VERTEX_BUFFER:D3D11_BIND_INDEX_BUFFER;
                desc.Usage=D3D11_USAGE_IMMUTABLE;desc.ByteWidth=b.size;
                D3D11_SUBRESOURCE_DATA init{data.data(),0,0};
                if(FAILED(q.device->CreateBuffer(&desc,&init,b.gpu.GetAddressOf())))return;
            }
            q.ok=true;
        }
    } read;
    GammaTasks::Pool worker;
    std::unique_ptr<GammaTasks::Batch> batch;
    unsigned frame=~0u;
    ~GeometryStream(){
        worker.close();
        read.close();
        // Return ownership of detached descriptors before visual destruction.
        if(reduced)for(auto& region:regions)if(region.eligible)
            for(auto& b:region.refs)b.owner->m_fast=b.mesh;
    }
    void record(bool vertex,unsigned end,unsigned size,unsigned stride,const BYTE* data){
        auto& r=regions[mounting];
        const bool check=strstr(Core.Params,"-gamma_zone_tour")!=nullptr;
        r.blocks.push_back({end-size,size,stride,vertex,check,check&&!vertex?crc32(data,size):0,{},{},{}});
        r.bytes+=size;
    }
    void vertexHash(const BYTE* data,u32 size){
        auto& block=regions[mounting].blocks.back();
        if(block.check)block.crc=crc32(data,size);
    }
    bool start(unsigned i){
        auto& r=regions[i];
        const auto& zone=atlas->zones[i];
        string_path path;sprintf_s(path,"%s\\level.%s",zone.name,reduced?"geomx":"geom");
        read.source=FS.rs_open("$game_levels$",path);
        if(read.source){
            read.vb=read.source->open_chunk(fsL_VB);
            read.ib=read.source->open_chunk(fsL_IB);
        }
        read.device=HW.pDevice;read.zone=i;read.region=&r;read.shift=zone.offset;
        batch=std::make_unique<GammaTasks::Batch>();
        if(read.vb&&read.ib&&batch->add(Read::run,&read)&&worker.submit(*batch))return true;
        read.close();batch.reset();r.retry=frame+300;
        Msg("! Gamma %s: read unavailable %s",kind,zone.name);
        return false;
    }
    void finish(bool wanted){
        const auto i=read.zone;
        auto& r=regions[i];
        const auto& zone=atlas->zones[i];
        const bool success=worker.wait()&&read.ok;
        if(success&&wanted){
            r.publish(*resident[i]);
            Msg("* Gamma %s: restored %s %u bytes",kind,zone.name,r.bytes);
        }else if(!success){
            r.retry=frame+300;
            Msg("! Gamma %s: fallback %s",kind,zone.name);
        }
        batch.reset();read.close();
    }
    void bind(unsigned i,bool all){
        auto& r=regions[i];
        if(!r.loaded||r.attached==r.refs.size())return;
        do{r.attach(*resident[i]);}while(all&&r.attached<r.refs.size());
        if(r.attached==r.refs.size())Msg("* Gamma %s: bound %s %u",kind,atlas->zones[i].name,r.attached);
    }
    // A cut to a cold camera cannot use a previous frame. Only synchronise if
    // an actual draw would otherwise encounter an absent normal vertex buffer.
    void demand(unsigned i){
        auto& r=regions[i];
        if(!r.eligible||frame<r.retry)return;
        r.lastNear=Device.dwTimeGlobal;
        if(!r.loaded){
            Msg("* Gamma geometry: urgent %s frame %u",atlas->zones[i].name,frame);
            if(batch)finish(true);
            if(!r.loaded&&frame>=r.retry&&start(i))finish(true);
        }
        bind(i,true);
    }
    void update(unsigned current){
        if(frame==Device.dwFrame)return;
        frame=Device.dwFrame;
        const auto now=Device.dwTimeGlobal;
        const auto pressure=stream->monitor.policy.level;
        const auto& motion=stream->motion;
        const auto& eye=Device.vCameraPosition;
        const float farPlane=g_pGamePersistent->Environment().CurrentEnv->far_plane;
        unsigned pick=0;
        for(unsigned i=GammaAtlas::Pripyat;i<atlas->count;++i){
            auto& r=regions[i];
            if(!r.eligible)continue;
            const auto& zone=atlas->zones[i];
            const auto& box=zone.bounds;
            auto closeTo=[&](float x,float z){
                x-=std::clamp(x,box.min.x,box.max.x);z-=std::clamp(z,box.min.z,box.max.z);
                const float reach=pressure==2?95.f:pressure?165.f:280.f;
                const float distance=reduced?reach:farPlane+reach;
                return x*x+z*z<distance*distance;
            };
            const bool want=i==current||(stream->neighbours&(1u<<i))||(i<GammaAtlas::Underpass&&current<GammaAtlas::Underpass&&
                (closeTo(eye.x,eye.z)||closeTo(eye.x+motion.vx*motion.lead(),eye.z+motion.vz*motion.lead())));
            if(want||!r.lastNear)r.lastNear=now;
            if(batch&&read.zone==i){
                if(!worker.completed())continue;
                finish(want);
            }
            if(!want&&r.loaded&&now-r.lastNear>(pressure?550u:2000u)){
                if(r.drop(*resident[i]))Msg("* Gamma %s: retired %s %u bytes",kind,zone.name,r.bytes);
            }
            if(!want)continue;
            if(r.loaded)bind(i,false);
            else if(frame>=r.retry&&(!pick||i==current))pick=i;
        }
        if(!batch&&pick)start(pick);
    }
};
using ShadowStream=GeometryStream<true>;
using MainStream=GeometryStream<false>;
static ShadowStream* shadows=nullptr;
static MainStream* meshes=nullptr;
static void geometryBlock(bool alt,bool vertex,unsigned end,unsigned size,unsigned stride,const BYTE* data){
    // Jupiter currently has edited terrain indices and resident tree clones.
    if(mounting<GammaAtlas::Pripyat)return;
    if(alt&&shadows)shadows->record(vertex,end,size,stride,data);
    if(!alt&&meshes)meshes->record(vertex,end,size,stride,data);
}
template<class Base> struct Paged : Base {
    unsigned region=mounting;
    void Render(float lod)override{
        if(!this->p_rm_Vertices&&meshes)meshes->demand(region);
        if(this->p_rm_Vertices)Base::Render(lod);
    }
};

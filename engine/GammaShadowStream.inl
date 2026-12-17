// Optional, reduced shadow geometry. Preserve visual addresses, SWIs and
// regular meshes. Both native renderers fall back to the regular geometry
// when m_fast is null. Only the main thread changes these bindings.
struct ShadowStream {
    struct Block {
        unsigned offset,size,stride;
        bool vertex;
        ComPtr<ID3D11Buffer> gpu;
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
            if(blocks.size()!=r.fastVB.size()+r.fastIB.size())return;
            for(auto* visual:r.visuals){
                auto* owner=dynamic_cast<Fvisual*>(visual);
                if(!owner||!owner->m_fast)continue;
                auto* mesh=owner->m_fast;
                auto vi=std::find(r.fastVB.begin(),r.fastVB.end(),mesh->p_rm_Vertices);
                auto ii=std::find(r.fastIB.begin(),r.fastIB.end(),mesh->p_rm_Indices);
                if(vi==r.fastVB.end()||ii==r.fastIB.end())return;
                refs.push_back({owner,mesh,unsigned(vi-r.fastVB.begin()),unsigned(ii-r.fastIB.begin())});
            }
            attached=unsigned(refs.size());
            eligible=attached!=0;
        }
        void drop(Resources& r){
            for(unsigned i=0;i<attached;++i){
                auto& b=refs[i];
                b.owner->m_fast=nullptr;
                b.mesh->rm_geom.destroy();
                _RELEASE(b.mesh->p_rm_Vertices);
                _RELEASE(b.mesh->p_rm_Indices);
            }
            for(auto*& v:r.fastVB)_RELEASE(v);
            for(auto*& i:r.fastIB)_RELEASE(i);
            attached=0;loaded=false;
        }
        void publish(Resources& r){
            for(unsigned i=0;i<blocks.size();++i){
                auto& block=blocks[i];
                if(block.vertex)r.fastVB[i]=block.gpu.Detach();
                else r.fastIB[i-r.fastVB.size()]=block.gpu.Detach();
            }
            loaded=true;
        }
        void attach(Resources& r){
            // Bound the number of resource-manager lookups per frame.
            unsigned end=std::min(attached+384u,unsigned(refs.size()));
            while(attached<end){
                auto& b=refs[attached++];
                auto* mesh=b.mesh;
                mesh->p_rm_Vertices=r.fastVB[b.vb];mesh->p_rm_Vertices->AddRef();
                mesh->p_rm_Indices=r.fastIB[b.ib];mesh->p_rm_Indices->AddRef();
                mesh->rm_geom.create(r.fastDC[b.vb].begin(),mesh->p_rm_Vertices,mesh->p_rm_Indices);
                b.owner->m_fast=mesh;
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
                        Fvector p;memcpy(&p,data.data()+i,sizeof p);p.add(q.shift);
                        memcpy(data.data()+i,&p,sizeof p);
                    }
                }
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
    ~ShadowStream(){
        worker.close();
        read.close();
        // Return ownership of detached descriptors before visual destruction.
        for(auto& region:regions)if(region.eligible)
            for(auto& b:region.refs)b.owner->m_fast=b.mesh;
    }
    void update(unsigned current){
        if(frame==Device.dwFrame)return;
        frame=Device.dwFrame;
        const auto now=Device.dwTimeGlobal;
        const auto pressure=stream->monitor.policy.level;
        const auto& motion=stream->motion;
        const auto& eye=Device.vCameraPosition;
        unsigned pick=0;
        for(unsigned i=GammaAtlas::Pripyat;i<atlas->count;++i){
            auto& r=regions[i];
            if(!r.eligible)continue;
            const auto& zone=atlas->zones[i];
            const auto& box=zone.bounds;
            auto closeTo=[&](float x,float z){
                x-=std::clamp(x,box.min.x,box.max.x);z-=std::clamp(z,box.min.z,box.max.z);
                const float distance=pressure==2?95.f:pressure?165.f:280.f;
                return x*x+z*z<distance*distance;
            };
            const bool want=i==current||(stream->neighbours&(1u<<i))||(i<GammaAtlas::Underpass&&current<GammaAtlas::Underpass&&
                (closeTo(eye.x,eye.z)||closeTo(eye.x+motion.vx*motion.lead(),eye.z+motion.vz*motion.lead())));
            if(want||!r.lastNear)r.lastNear=now;
            if(batch&&read.zone==i){
                if(!worker.completed())continue;
                const bool success=worker.wait()&&read.ok;
                if(success&&want){
                    r.publish(*resident[i]);
                    Msg("* Gamma shadow: restored %s %u bytes",zone.name,r.bytes);
                }else if(!success){
                    r.retry=frame+300;
                    Msg("! Gamma shadow: fallback %s",zone.name);
                }
                batch.reset();read.close();
            }
            if(!want&&r.loaded&&now-r.lastNear>(pressure?550u:2000u)){
                r.drop(*resident[i]);
                Msg("* Gamma shadow: retired %s %u bytes",zone.name,r.bytes);
            }
            if(!want)continue;
            if(r.loaded){
                if(r.attached<r.refs.size()){
                    r.attach(*resident[i]);
                    if(r.attached==r.refs.size())Msg("* Gamma shadow: bound %s %u",zone.name,r.attached);
                }
            }else if(frame>=r.retry&&(!pick||i==current))pick=i;
        }
        if(batch||!pick)return;
        auto& region=regions[pick];
        const auto& zone=atlas->zones[pick];
        string_path path;sprintf_s(path,"%s\\level.geomx",zone.name);
        read.source=FS.rs_open("$game_levels$",path);
        if(read.source){
            read.vb=read.source->open_chunk(fsL_VB);
            read.ib=read.source->open_chunk(fsL_IB);
        }
        read.device=HW.pDevice;read.zone=pick;read.region=&region;read.shift=zone.offset;
        batch=std::make_unique<GammaTasks::Batch>();
        if(!read.vb||!read.ib||!batch->add(Read::run,&read)||!worker.submit(*batch)){
            read.close();batch.reset();region.retry=frame+300;
            Msg("! Gamma shadow: read unavailable %s",zone.name);
        }
    }
};
static ShadowStream* shadows=nullptr;
static void shadowBlock(bool alt,bool vertex,unsigned end,unsigned size,unsigned stride){
    // The Yanov passage modifies the Jupiter index buffers. Only pristine
    // native topology can be reconstructed from the archive by this path.
    if(!alt||!shadows||mounting<GammaAtlas::Pripyat)return;
    auto& r=shadows->regions[mounting];
    r.blocks.push_back({end-size,size,stride,vertex,{}});
    r.bytes+=size;
}

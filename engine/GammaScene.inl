// GRM1/2: small permanent directory, one asynchronous read, GPU-only resident meshes.
// The render thread owns scheduling and publication. No device calls on workers.
struct StaticScene {
    struct Vertex {Vec p;UINT normal,rgb;};
    struct Mapped {Vertex v;float u,t;UINT material;};
    struct Run {UINT material,first,count;};
    static_assert(sizeof(Mapped)==32,"GRM2 layout");
    struct Entry {UINT key,count[2];Vec lo,hi;};
    static_assert(sizeof(Vertex)==20&&sizeof(Entry)==36,"GRM1 layout");
    static constexpr UINT mib=1024*1024,maxVertices=196608;
    static constexpr UINT limit=44*mib; // GRM2 can need another 6 MiB during a swap
    bool trackRays=false;
    struct RaySurface {UINT normal,base,emission;float intensity;};
    static constexpr size_t rayRAM(UINT n){return size_t(n)*sizeof(Vec)+(n/3)*sizeof(RaySurface);}
    struct Cell {
        std::unique_ptr<RaySurface[]> raySurfaces;
        std::unique_ptr<Vec[]> rayVertices;
        UINT rayCount=0,rayVersion=0;
        Entry index{};
        long long offset=0;
        float distance=0;
        int current=-1,wanted=-1;
        ComPtr<ID3D11Buffer> mesh,reuse;
        bool alpha=false,deforms=false;
        UINT reuseBytes=0;
        std::unique_ptr<Run[]> runs;
        UINT runCount=0,stride=sizeof(Vertex);
        UINT bytes(int level)const{return index.count[level]*stride;}
    };
    struct Transfer {
        FILE* file=nullptr;
        Cell* cell=nullptr;
        int level=0;
        bool valid=false;
        std::unique_ptr<unsigned char[]> vertices;
        std::unique_ptr<Run[]> runs;
        UINT materials=0,runCount=0,reuseBytes=0;
        const TextureBank* table=nullptr; // descriptors are immutable until reader.close()
        UINT rayCount=0;
        bool failedRays=false;
        std::unique_ptr<RaySurface[]> raySurfaces;
        std::unique_ptr<Vec[]> rayVertices;
        // Optional cache for direct GRM3 draws. Preserve original vertex
        // indices for animation and indirect submission. Hash hits always
        // require a byte-exact match including UVs and wind pivots.
        static void indexRows(Transfer& t,UINT n){
            auto* rows=reinterpret_cast<const Mapped*>(t.vertices.get());
            auto* dst=t.vertices.get()+n*sizeof(Mapped);
            UINT table[4096]{},hits=0;
            for(UINT i=0;i<n;i++){
                UINT bits[3];memcpy(bits,&rows[i].v.p,sizeof bits);
                UINT hash=bits[0]*747796405u+bits[1]*2891336453u+bits[2]*277803737u;
                UINT& entry=table[hash>>20];
                if(entry&&!memcmp(&rows[entry-1],rows+i,sizeof(Mapped)))++hits;
                else entry=i+1;
                if(n<=65535)reinterpret_cast<unsigned short*>(dst)[i]=static_cast<unsigned short>(entry-1);
                else reinterpret_cast<UINT*>(dst)[i]=entry-1;
            }
            if(hits<n/5)t.reuseBytes=0;
        }
        static void read(void* raw,const std::atomic<bool>& cancelled){
            auto& t=*static_cast<Transfer*>(raw);
            if(cancelled.load())return;
            const auto& c=*t.cell;
            const auto& e=c.index;
            const auto n=e.count[t.level];
            // Byte reservations belong to the submitter. Commit virtual
            // memory and first-touch vertex storage on the I/O worker.
            t.vertices.reset(new(std::nothrow) unsigned char[c.bytes(t.level)+t.reuseBytes]);
            if(!t.vertices)return;
            if(_fseeki64(t.file,c.offset+(t.level?c.bytes(0):0),SEEK_SET)||
                fread(t.vertices.get(),c.stride,n,t.file)!=n)return;
            auto* data=reinterpret_cast<const Mapped*>(t.vertices.get());
            t.runCount=0;
            for(UINT i=0;i<n;++i){
                const Vec p=reinterpret_cast<const Vertex*>(t.vertices.get()+i*c.stride)->p;
                if(!(finite(p)&&p.x>=e.lo.x&&p.x<=e.hi.x&&p.y>=e.lo.y&&p.y<=e.hi.y&&
                    p.z>=e.lo.z&&p.z<=e.hi.z))return;
                if(t.materials){
                    const auto& v=data[i];
                    if(!finite({v.u,v.t,0})||std::abs(v.u)>65536||std::abs(v.t)>65536||
                        v.material>=t.materials)return;
                    if(!i||v.material!=data[i-1].material){
                        if(i%3||(i&&v.material<data[i-1].material))return;
                        ++t.runCount;
                    }
                }
            }
            if(t.runCount){
                t.runs.reset(new(std::nothrow) Run[t.runCount]);
                if(!t.runs)return;
                UINT index=0;
                for(UINT i=0;i<n;i+=3){
                    if(!i||data[i].material!=data[i-1].material)t.runs[index++]={data[i].material,i,0};
                    t.runs[index-1].count+=3;
                }
            }
            if(t.reuseBytes)indexRows(t,n);
            if(t.table&&!cancelled.load())captureCasters(t,data);
            t.valid=true;
        }
    } transfer;
    static bool finite(Vec p){
        // Check the exponent bits even in AXR builds using /fp:fast.
        auto regular=[](float f){UINT u;memcpy(&u,&f,4);return (u&0x7f800000)!=0x7f800000;};
        return regular(p.x)&&regular(p.y)&&regular(p.z);
    }
    GammaMemory::Owner owner;
    TextureBank textures;
    GammaTasks::Pool reader;
    std::unique_ptr<GammaTasks::Batch> batch;
    std::vector<Cell> cells;
    std::vector<Cell*> selection;
    ComPtr<ID3D11VertexShader> vs,shadow;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> mappedVS;
    ComPtr<ID3D11PixelShader> mappedPS;
    ComPtr<ID3D11InputLayout> mappedLayout;
    int centerX=INT_MAX,centerZ=INT_MAX,lookX=0,lookZ=0;
    unsigned pressure=0;
    void memoryPressure(unsigned value){
        if(value!=pressure){pressure=value;centerX=INT_MAX;}
    }
    void predict(const GammaStreaming::Motion& motion){
        const float seconds=motion.lead();
        int x=int(std::round(motion.vx*seconds/8))*8,z=int(std::round(motion.vz*seconds/8))*8;
        if(x!=lookX||z!=lookZ){lookX=x;lookZ=z;centerX=INT_MAX;}
    }
    UINT uploads=0,drops=0,discarded=0,visible=0,triangles=0,proxies=0,skipped=0;
    bool settled=false,allowBackgroundRoots=false;
    #include "GammaGroups.inl"
    #include "GammaInstanceDraw.inl"
    explicit StaticScene(GammaMemory::Ledger& budget):owner(budget,3),textures(budget),groupOwner(budget,5){}
    ~StaticScene(){
        reader.close();
        if(transfer.file)fclose(transfer.file);
        transfer.rayVertices.reset();transfer.raySurfaces.reset();
        transfer.vertices.reset();transfer.runs.reset();owner.cancel();
        std::vector<Cell>().swap(cells);
        std::vector<Cell*>().swap(selection);
        auto usage=owner.snapshot();
        if(!usage.empty())owner.release(usage.live);
        feedback.reset();skin={};gpu={};
        std::vector<Instance>().swap(records);std::vector<Instance>().swap(classified);
        std::vector<Command>().swap(commands);
        std::vector<Region>().swap(regions);std::vector<Region*>().swap(nearby);
        std::vector<unsigned short>().swap(poseSlot);std::vector<unsigned short>().swap(chosenMesh);
        std::vector<Placement>().swap(placements);std::vector<DrawSet>().swap(sets);
        groupOwner.cancel();
        const auto extra=groupOwner.snapshot();
        if(!extra.empty())groupOwner.release(extra.live);
    }
    template<class Compile>void init(ID3D11Device* device,Compile compile){
        auto code=compile("buildingVS","vs_5_0");
        dx(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs));
        const D3D11_INPUT_ELEMENT_DESC attributes[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,16,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,20,D3D11_INPUT_PER_VERTEX_DATA,0}};
        dx(device->CreateInputLayout(attributes,3,code->GetBufferPointer(),code->GetBufferSize(),&layout));
        code=compile("buildingShadowVS","vs_5_0");
        dx(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shadow));
        code=compile("buildingPS","ps_5_0");
        dx(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps));
        code=compile("mappedVS","vs_5_0");
        dx(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&mappedVS));
        dx(device->CreateInputLayout(attributes,4,code->GetBufferPointer(),code->GetBufferSize(),&mappedLayout));
        code=compile("mappedPS","ps_5_0");
        dx(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&mappedPS));
        initGroups(device,compile,attributes);
    }
    void open(const wchar_t* path,ID3D11Device* device,ID3D11Texture2D* depth){
        check(!_wfopen_s(&transfer.file,path,L"rb"),"cannot open GRM scene");
        FILE* file=transfer.file;
        UINT head[2]{};
        check(fread(head,sizeof(head),1,file)==1&&(head[0]==0x314d5247||head[0]==0x324d5247||head[0]==0x334d5247)&&head[1]&&head[1]<=4096,"GRM header");
        const bool mapped=head[0]==0x324d5247;
        GammaMemory::Amount directory{head[1]*(sizeof(Cell)+sizeof(Cell*)),0};
        check(owner.ensure(directory),"scene directory budget");
        cells.resize(head[1]);selection.reserve(head[1]);
        check(owner.commit(directory),"scene directory accounting");
        if(head[0]==0x334d5247){
            check(!_fseeki64(file,0,SEEK_END),"GRM3 seek");
            const auto length=_ftelli64(file);
            check(!_fseeki64(file,8,SEEK_SET),"GRM3 header");
            readGroups(path,file,head[1],length,device,depth);
            check(reader.open(1),"GRM3 reader");
            return;
        }
        long long offset=8+head[1]*sizeof(Entry);
        int previous=-1;
        for(auto& c:cells){
            if(mapped)c.stride=sizeof(Mapped);
            auto& e=c.index;
            check(fread(&e,sizeof e,1,file)==1&&e.key<4096&&int(e.key)>previous&&e.count[0]&&
                e.count[0]<=maxVertices&&e.count[1]<e.count[0]&&!(e.count[0]%3)&&!(e.count[1]%3),"GRM1 directory");
            previous=int(e.key);
            float x=float(e.key%64)*256-8192,z=float(e.key/64)*256-8192;
            check(finite(e.lo)&&finite(e.hi)&&e.lo.x<=e.hi.x&&e.lo.y<=e.hi.y&&e.lo.z<=e.hi.z&&
                e.lo.x>=x-256&&e.hi.x<=x+512&&e.lo.z>=z-256&&e.hi.z<=z+512&&
                e.lo.y>=-10000&&e.hi.y<=10000,"GRM1 bounds");
            c.offset=offset;offset+=c.bytes(0)+c.bytes(1);
        }
        check(!_fseeki64(file,0,SEEK_END),"GRM seek");
        if(mapped){
            textures.open(path,offset,_ftelli64(file),device);
            transfer.materials=UINT(textures.all.size());
        }else check(_ftelli64(file)==offset,"GRM1 file size");
        check(reader.open(1),"scene reader");
    }
    void releaseRays(Cell& c){
        if(c.rayCount)check(owner.release({rayRAM(c.rayCount),0}),"DXR host memory release");
        c.rayVertices.reset();c.raySurfaces.reset();c.rayCount=c.rayVersion=0;
    }
    void release(Cell& c){
        if(c.current<0)return;
        if(c.reuseBytes){
            c.reuse.Reset();check(groupOwner.release({0,c.reuseBytes}),"index cache release");
            c.reuseBytes=0;
        }
        releaseRays(c);
        c.mesh.Reset();
        c.runs.reset();
        check(owner.release({sizeof(Run)*c.runCount,c.bytes(c.current)}),"scene eviction");
        c.runCount=0;
        c.current=-1;++drops;
    }
    void plan(const Camera& camera){
        const int x=int(std::round(camera.x/16))*16,z=int(std::round(camera.z/16))*16;
        if(x==centerX&&z==centerZ)return;
        centerX=x;centerZ=z;settled=false;
        selection.clear();
        if(!regions.empty()){planGroups(x,z);return;}
        for(auto& c:cells){
            const auto& e=c.index;
            float dx=std::max(0.f,std::max(e.lo.x-x,x-e.hi.x));
            float dz=std::max(0.f,std::max(e.lo.z-z,z-e.hi.z));
            c.distance=std::sqrt(dx*dx+dz*dz);
            if(c.distance>(c.current<0?1920:2048)){
                c.wanted=-1;release(c);continue;
            }
            selection.push_back(&c);
        }
        std::sort(selection.begin(),selection.end(),[](Cell* a,Cell* b){
            return a->distance!=b->distance?a->distance<b->distance:a->index.key<b->index.key;
        });
        UINT remaining=limit;
        skipped=0;
        for(auto* c:selection){
            int level=c->index.count[1]&&c->distance>(c->current==0?448:384)?1:0;
            if(c->bytes(level)>remaining&&c->index.count[1])level=1;
            if(c->bytes(level)>remaining){
                release(*c);c->wanted=-1;++skipped;continue;
            }
            c->wanted=level;remaining-=c->bytes(level);
        }
    }
    // GRM3 vertex data is linear even when the raster path builds a secondary
    // index cache. Keep XYZ plus 16 bytes of shading data per triangle.
    static void captureCasters(Transfer& c,const Mapped* vertices){
        const auto& textures=*c.table;
        auto opaque=[&](const Run& run){return !(textures.all[run.material].d.flags&(64|128|256));};
        UINT n=0;
        for(UINT j=0;j<c.runCount;j++)if(opaque(c.runs[j]))n+=c.runs[j].count;
        if(!n)return;
        c.rayVertices.reset(new(std::nothrow) Vec[n]);
        c.raySurfaces.reset(new(std::nothrow) RaySurface[n/3]);
        if(!c.rayVertices||!c.raySurfaces){c.failedRays=true;return;}
        auto byte=[](float v){return UINT(std::clamp(v,0.f,1.f)*255+.5f);};
        for(UINT j=0;j<c.runCount;j++){
            const auto& run=c.runs[j];
            if(!opaque(run))continue;
            const auto& m=textures.all[run.material];
            const float intensity=std::max({.001f,m.d.emission[0],m.d.emission[1],m.d.emission[2]});
            for(UINT i=0;i<run.count;i+=3){
                const auto* tri=vertices+run.first+i;
                auto& surface=c.raySurfaces[c.rayCount/3];
                Vec u=tri[1].v.p+tri[0].v.p*(-1),v=tri[2].v.p+tri[0].v.p*(-1);
                Vec a{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
                a=a*(.5f/std::sqrt(std::max(a.dot(a),1e-24f)));
                surface={byte(a.x+.5f)|(byte(a.y+.5f)<<8)|(byte(a.z+.5f)<<16),0,0,intensity};
                for(int k=0;k<3;k++){
                    c.rayVertices[c.rayCount++]=tri[k].v.p;
                    float tint=0;
                    for(int t=0;t<3;t++)tint+=float((tri[t].v.rgb>>(8*k))&255)/765;
                    surface.base|=byte(std::sqrt(m.preview[k]*tint))<<(8*k);
                    surface.emission|=byte(m.d.emission[k]*m.glow[k]/intensity)<<(8*k);
                }
            }
        }
    }
    void publish(ID3D11Device* device){
        check(reader.wait()&&transfer.valid,"GRM page data");
        batch.reset();
        auto& c=*transfer.cell;
        check(regions.empty()||transfer.runCount==c.index.count[1],"GRM3 material batches");
        const int level=transfer.level;
        // A replan while reading may now require other pages to shrink first.
        const UINT previous=c.current<0?0:c.bytes(c.current);
        if(c.wanted==level&&owner.snapshot().live.video-previous+c.bytes(level)<=limit){
            D3D11_BUFFER_DESC d{};
            d.ByteWidth=c.bytes(level);d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data{transfer.vertices.get(),0,0};
            ComPtr<ID3D11Buffer> buffer;
            dx(device->CreateBuffer(&d,&data,&buffer));
            check(owner.commit({sizeof(Run)*transfer.runCount,d.ByteWidth}),"scene upload");
            if(c.current>=0&&c.current!=level)++lodRevision;
            release(c);
            c.runs=std::move(transfer.runs);c.runCount=transfer.runCount;
            c.mesh=buffer;c.current=level;++uploads;
            c.alpha=c.deforms=false;
            for(UINT j=0;j<c.runCount;++j){
                const UINT flags=textures.all[c.runs[j].material].d.flags;
                c.alpha|=(flags&64)!=0;
                c.deforms|=(flags&(128|256))!=0;
            }
            if(transfer.failedRays)trackRays=false;
            if(trackRays&&transfer.rayCount){
                check(owner.commit({rayRAM(transfer.rayCount),0}),"DXR host memory");
                c.rayVertices=std::move(transfer.rayVertices);
                c.raySurfaces=std::move(transfer.raySurfaces);
                c.rayCount=transfer.rayCount;c.rayVersion=uploads;
            }
            if(transfer.reuseBytes&&groupOwner.ensure({0,transfer.reuseBytes})){
                d.ByteWidth=transfer.reuseBytes;d.BindFlags=D3D11_BIND_INDEX_BUFFER;
                data.pSysMem=transfer.vertices.get()+c.bytes(0);
                dx(device->CreateBuffer(&d,&data,&c.reuse));
                c.reuseBytes=d.ByteWidth;
                check(groupOwner.commit({0,c.reuseBytes}),"index cache allocation");
            }
            // A sibling can arrive without a region switching ownership.
            if(!regions.empty()){
                ++sceneVersion;
                if(feedback)resolveGroup(&regions[sets[c.index.key].page]);
                else resolveGroups();
            }
        }else ++discarded;
        transfer.rayVertices.reset();transfer.raySurfaces.reset();
        transfer.vertices.reset();transfer.runs.reset();owner.cancel();
    }
    // Keep open directories, not every GPU mesh, once the neighbour
    // is behind the player. No wait on an outstanding read or GPU fence.
    unsigned retireCursor=0;
    bool retire(ID3D11Device* dev){
        if(batch){
            if(!reader.completed())return false;
            transfer.cell->wanted=-1;
            publish(dev);
        }
        if(textures.batch){
            if(!textures.worker.completed())return false;
            textures.worker.wait();textures.batch.reset();textures.abandon();
        }
        if(!retireCursor){
            selection.clear();nearby.clear();depthOrder.clear();
            for(auto& g:regions)g.current=g.wanted=-1;
            centerX=centerZ=INT_MAX;settled=false;rootsReady=false;
            textures.settled=false;plannedView=UINT_MAX;
            ++sceneVersion;needsDispatch=true;
        }
        unsigned left=6;
        while(retireCursor<cells.size()&&left){
            auto& c=cells[retireCursor++];
            if(c.current>=0){release(c);--left;}
        }
        while(retireCursor>=cells.size()&&retireCursor<cells.size()+textures.all.size()&&left){
            auto& m=textures.all[retireCursor++-cells.size()];
            if(m.live.top!=TextureBank::missing){textures.release(m);++textures.evictions;--left;}
        }
        return retireCursor==cells.size()+textures.all.size();
    }
    void resume(){
        retireCursor=0;
        centerX=centerZ=INT_MAX;settled=false;
    }
    void preload(ID3D11Device* dev,ID3D11DeviceContext* ctx){
        if(!transfer.materials)return;
        textures.begin();
        for(auto* c:selection)for(UINT i=0;i<c->runCount;i++)
            textures.request(c->runs[i].material,1e6f);
        textures.update(dev,ctx,false,imageLimit);
        lastView=UINT_MAX;
    }
    void update(ID3D11Device* device,const Camera& camera,bool sync){
        if(cells.empty())return;
        plan(camera);
        if(settled)return;
        if(feedback&&!rootsReady&&!allowBackgroundRoots)sync=true;
        do{
            if(batch){
                if(!sync&&!reader.completed())return;
                publish(device);
            }
            // Shrink distant groups first, leaving headroom for the next replacement.
            Cell* candidate=nullptr;
            if(feedback){
                while(pageCursor<selection.size()){
                    auto* page=selection[pageCursor];
                    if(page->wanted!=page->current){candidate=page;break;}
                    ++pageCursor;
                }
            }else for(auto* c:selection)if(c->wanted>=0&&c->wanted!=c->current){
                if(c->current==0){candidate=c;break;}
                if(!candidate)candidate=c;
            }
            if(!candidate){
                if(!regions.empty())trimGroups();
                if(feedback)rootsReady=true;
                settled=true;return;
            }
            auto& c=*candidate;
            UINT size=c.bytes(c.wanted);
            const UINT n=c.index.count[0];
            transfer.reuseBytes=!feedback&&!regions.empty()&&n>=768?n*(n<=65535?2u:4u):0;
            const auto base=size+sizeof(Run)*transfer.materials;
            const auto reserve=base+(trackRays&&!regions.empty()?rayRAM(n):0);
            if(transfer.reuseBytes&&!owner.ensure({reserve+transfer.reuseBytes,size}))transfer.reuseBytes=0;
            if(!owner.ensure({reserve,size})){
                check(reserve!=base&&owner.ensure({base,size}),"scene staging budget");
                trackRays=false;
            }
            transfer.cell=&c;transfer.level=c.wanted;transfer.valid=false;
            transfer.table=trackRays&&!regions.empty()?&textures:nullptr;
            transfer.rayCount=0;transfer.failedRays=false;
            batch=std::make_unique<GammaTasks::Batch>();
            check(batch->add(Transfer::read,&transfer)&&reader.submit(*batch),"scene submission");
        }while(sync);
    }
    static bool seen(const Entry& e,const View& view){
        const Vec center=(e.lo+e.hi)*.5f+Vec{-view.camX,-view.alt,-view.camZ};
        const Vec half=(e.hi+e.lo*(-1.f))*.5f;
        return view.sees(center,half+Vec{.02f,.02f,.02f});
    }
    std::vector<Cell*> depthOrder;
    std::vector<std::pair<UINT,UINT>> shadowRanges;
    UINT lastView=0,lastMesh=0,imageLimit=TextureBank::limit;
    void textureBudget(UINT bytes){
        if(imageLimit!=bytes){imageLimit=bytes;textures.settled=false;}
    }
    // prepareGroups has already applied frustum and LOD selection. A
    // light-only placement behind the eye needs no image-space glow.
    bool drawsTubes()const{
        if(!textures.neon)return false;
        for(const auto* cell:selection){
            if(cell->current<0)continue;
            if(!regions.empty()){
                const auto& set=sets[cell->index.key];
                if(!set.pass[Early].count&&!set.pass[Late].count)continue;
            }
            for(UINT j=0;j<cell->runCount;j++)
                if(textures.all[cell->runs[j].material].d.flags&2048)return true;
        }
        return false;
    }
    void streamTextures(ID3D11Device* dev,ID3D11DeviceContext* ctx,const View& view,bool sync,UINT revision){
        if(!transfer.materials)return;
        if(!regions.empty()){
            const bool changed=plannedTextures!=textures.loads+textures.evictions;
            prepareGroups(ctx,view,revision);
            if(!changed&&textures.settled&&!textures.aging&&lastView==revision&&lastMesh==sceneVersion)return;
            lastView=revision;lastMesh=sceneVersion;
            textures.begin();
            for(auto* c:selection)for(UINT i=0;i<c->runCount;++i){
                UINT id=c->runs[i].material;
                if(c->distance<1e9f)textures.request(id,c->distance);
                else if(sets[c->index.key].pass[Light].count&&(textures.all[id].d.flags&64))
                    textures.request(id,400);
            }
            textures.update(dev,ctx,sync,imageLimit);
            return;
        }
        if(textures.settled&&!textures.aging&&lastView==revision&&lastMesh==uploads+drops)return;
        lastView=revision;lastMesh=uploads+drops;
        textures.begin();
        for(auto* c:selection){
            const auto& e=c->index;
            if(!c->runCount||!seen(e,view))continue;
            auto gap=[](float v,float a,float b){return std::max(0.f,std::max(a-v,v-b));};
            Vec delta{gap(view.camX,e.lo.x,e.hi.x),gap(view.alt,e.lo.y,e.hi.y),gap(view.camZ,e.lo.z,e.hi.z)};
            const float distance=std::sqrt(delta.dot(delta));
            for(UINT i=0;i<c->runCount;++i)textures.request(c->runs[i].material,distance);
        }
        textures.update(dev,ctx,sync,imageLimit);
    }
    void draw(ID3D11DeviceContext* ctx,const View& view,bool light){
        if(cells.empty())return;
        if(!regions.empty()){drawGroups(ctx,light?Light:Early);return;}
        if(!light)visible=triangles=proxies=0;
        const bool mapped=transfer.materials&&!light;
        ctx->IASetInputLayout(mapped?mappedLayout.Get():layout.Get());
        ctx->VSSetShader(light?shadow.Get():mapped?mappedVS.Get():vs.Get(),nullptr,0);
        ctx->PSSetShader(light?nullptr:mapped?mappedPS.Get():ps.Get(),nullptr,0);
        if(mapped){
            ctx->PSSetSamplers(1,1,textures.sampler.GetAddressOf());
            ctx->PSSetConstantBuffers(1,1,textures.constants.GetAddressOf());
        }
        UINT stride=cells.front().stride,offset=0,last=UINT_MAX;
        for(auto* c:selection){
            if(c->current<0)continue;
            const auto& e=c->index;
            if(light){
                if(c->distance>416)continue;
            }else{
                if(view.culling>0&&!seen(e,view))continue;
                ++visible;triangles+=e.count[c->current]/3;proxies+=c->current;
            }
            ctx->IASetVertexBuffers(0,1,c->mesh.GetAddressOf(),&stride,&offset);
            if(!mapped)ctx->Draw(e.count[c->current],0);
            else for(UINT i=0;i<c->runCount;++i){
                const auto& run=c->runs[i];
                if(last!=run.material)textures.bind(ctx,last=run.material);
                ctx->Draw(run.count,run.first);
            }
        }
        if(mapped){
            ID3D11ShaderResourceView* none[3]{};
            ctx->PSSetShaderResources(7,3,none);
        }
        ID3D11Buffer* empty=nullptr;
        ctx->IASetVertexBuffers(0,1,&empty,&stride,&offset);
        ctx->IASetInputLayout(nullptr);
    }
};

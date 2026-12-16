// GRM1: small permanent directory, one asynchronous read, GPU-only resident meshes.
// The render thread owns scheduling and publication. No device calls on workers.
struct StaticScene {
    struct Vertex {Vec p;UINT normal,rgb;};
    struct Entry {UINT key,count[2];Vec lo,hi;};
    static_assert(sizeof(Vertex)==20&&sizeof(Entry)==36,"GRM1 layout");
    static constexpr UINT mib=1024*1024,maxVertices=196608;
    static constexpr UINT limit=44*mib; // plus 4 MiB reserved for swapping LODs
    struct Cell {
        Entry index{};
        long long offset=0;
        float distance=0;
        int current=-1,wanted=-1;
        ComPtr<ID3D11Buffer> mesh;
        UINT bytes(int level)const{return index.count[level]*UINT(sizeof(Vertex));}
    };
    struct Transfer {
        FILE* file=nullptr;
        Cell* cell=nullptr;
        int level=0;
        bool valid=false;
        std::unique_ptr<Vertex[]> vertices;
        static void read(void* raw,const std::atomic<bool>& cancelled){
            auto& t=*static_cast<Transfer*>(raw);
            if(cancelled.load())return;
            const auto& c=*t.cell;
            const auto& e=c.index;
            const auto n=e.count[t.level];
            if(_fseeki64(t.file,c.offset+(t.level?c.bytes(0):0),SEEK_SET)||
                fread(t.vertices.get(),sizeof(Vertex),n,t.file)!=n)return;
            for(UINT i=0;i<n;++i){
                const Vec p=t.vertices[i].p;
                if(!(finite(p)&&p.x>=e.lo.x&&p.x<=e.hi.x&&p.y>=e.lo.y&&p.y<=e.hi.y&&
                    p.z>=e.lo.z&&p.z<=e.hi.z))return;
            }
            t.valid=true;
        }
    } transfer;
    static bool finite(Vec p){
        // Check the exponent bits even in AXR builds using /fp:fast.
        auto regular=[](float f){UINT u;memcpy(&u,&f,4);return (u&0x7f800000)!=0x7f800000;};
        return regular(p.x)&&regular(p.y)&&regular(p.z);
    }
    GammaMemory::Owner owner;
    GammaTasks::Pool reader;
    std::unique_ptr<GammaTasks::Batch> batch;
    std::vector<Cell> cells;
    std::vector<Cell*> selection;
    ComPtr<ID3D11VertexShader> vs,shadow;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    int centerX=INT_MAX,centerZ=INT_MAX;
    UINT uploads=0,drops=0,discarded=0,visible=0,triangles=0,proxies=0,skipped=0;
    bool settled=false;
    explicit StaticScene(GammaMemory::Ledger& budget):owner(budget,3){}
    ~StaticScene(){
        reader.close();
        if(transfer.file)fclose(transfer.file);
        transfer.vertices.reset();owner.cancel();
        std::vector<Cell>().swap(cells);
        std::vector<Cell*>().swap(selection);
        auto usage=owner.snapshot();
        if(!usage.empty())owner.release(usage.live);
    }
    template<class Compile>void init(ID3D11Device* device,Compile compile){
        auto code=compile("buildingVS","vs_5_0");
        dx(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs));
        const D3D11_INPUT_ELEMENT_DESC attributes[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32_FLOAT,0,0,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"NORMAL",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,12,D3D11_INPUT_PER_VERTEX_DATA,0},
            {"COLOR",0,DXGI_FORMAT_R8G8B8A8_UNORM,0,16,D3D11_INPUT_PER_VERTEX_DATA,0}};
        dx(device->CreateInputLayout(attributes,3,code->GetBufferPointer(),code->GetBufferSize(),&layout));
        code=compile("buildingShadowVS","vs_5_0");
        dx(device->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&shadow));
        code=compile("buildingPS","ps_5_0");
        dx(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps));
    }
    void open(const wchar_t* path){
        check(!_wfopen_s(&transfer.file,path,L"rb"),"cannot open GRM1 scene");
        FILE* file=transfer.file;
        UINT head[2]{};
        check(fread(head,sizeof(head),1,file)==1&&head[0]==0x314d5247&&head[1]&&head[1]<=4096,"GRM1 header");
        GammaMemory::Amount directory{head[1]*(sizeof(Cell)+sizeof(Cell*)),0};
        check(owner.ensure(directory),"scene directory budget");
        cells.resize(head[1]);selection.reserve(head[1]);
        check(owner.commit(directory),"scene directory accounting");
        long long offset=8+head[1]*sizeof(Entry);
        int previous=-1;
        for(auto& c:cells){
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
        check(!_fseeki64(file,0,SEEK_END)&&_ftelli64(file)==offset,"GRM1 file size");
        check(reader.open(1),"scene reader");
    }
    void release(Cell& c){
        if(c.current<0)return;
        c.mesh.Reset();
        check(owner.release({0,c.bytes(c.current)}),"scene eviction");
        c.current=-1;++drops;
    }
    void plan(const Camera& camera){
        const int x=int(std::round(camera.x/16))*16,z=int(std::round(camera.z/16))*16;
        if(x==centerX&&z==centerZ)return;
        centerX=x;centerZ=z;settled=false;
        selection.clear();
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
    void publish(ID3D11Device* device){
        check(reader.wait()&&transfer.valid,"GRM1 page data");
        batch.reset();
        auto& c=*transfer.cell;
        const int level=transfer.level;
        // A replan while reading may now require other pages to shrink first.
        const UINT previous=c.current<0?0:c.bytes(c.current);
        if(c.wanted==level&&owner.snapshot().live.video-previous+c.bytes(level)<=limit){
            D3D11_BUFFER_DESC d{};
            d.ByteWidth=c.bytes(level);d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_VERTEX_BUFFER;
            D3D11_SUBRESOURCE_DATA data{transfer.vertices.get(),0,0};
            ComPtr<ID3D11Buffer> buffer;
            dx(device->CreateBuffer(&d,&data,&buffer));
            check(owner.commit({0,d.ByteWidth}),"scene upload");
            release(c);
            c.mesh=buffer;c.current=level;++uploads;
        }else ++discarded;
        transfer.vertices.reset();owner.cancel();
    }
    void update(ID3D11Device* device,const Camera& camera,bool sync){
        if(cells.empty())return;
        plan(camera);
        if(settled)return;
        do{
            if(batch){
                if(!sync&&!reader.completed())return;
                publish(device);
            }
            // Shrink distant groups first, leaving headroom for the next replacement.
            Cell* candidate=nullptr;
            for(auto* c:selection)if(c->wanted>=0&&c->wanted!=c->current){
                if(c->current==0){candidate=c;break;}
                if(!candidate)candidate=c;
            }
            if(!candidate){settled=true;return;}
            auto& c=*candidate;
            UINT size=c.bytes(c.wanted);
            check(owner.ensure({size,size}),"scene staging budget");
            transfer.cell=&c;transfer.level=c.wanted;transfer.valid=false;
            // fread fills every byte. Avoid zeroing a multi-MiB page on the render thread.
            transfer.vertices.reset(new Vertex[c.index.count[c.wanted]]);
            batch=std::make_unique<GammaTasks::Batch>();
            check(batch->add(Transfer::read,&transfer)&&reader.submit(*batch),"scene submission");
        }while(sync);
    }
    void draw(ID3D11DeviceContext* ctx,const View& view,bool light){
        if(cells.empty())return;
        if(!light)visible=triangles=proxies=0;
        ctx->IASetInputLayout(layout.Get());
        ctx->VSSetShader(light?shadow.Get():vs.Get(),nullptr,0);
        ctx->PSSetShader(light?nullptr:ps.Get(),nullptr,0);
        UINT stride=sizeof(Vertex),offset=0;
        for(auto* c:selection){
            if(c->current<0)continue;
            const auto& e=c->index;
            const Vec center=(e.lo+e.hi)*.5f+Vec{-view.camX,-view.alt,-view.camZ};
            const Vec half=(e.hi+e.lo*(-1.f))*.5f;
            if(light){
                if(c->distance>416)continue;
            }else{
                if(view.culling>0&&!view.sees(center,half+Vec{.02f,.02f,.02f}))continue;
                ++visible;triangles+=e.count[c->current]/3;proxies+=c->current;
            }
            ctx->IASetVertexBuffers(0,1,c->mesh.GetAddressOf(),&stride,&offset);
            ctx->Draw(e.count[c->current],0);
        }
        ID3D11Buffer* empty=nullptr;
        ctx->IASetVertexBuffers(0,1,&empty,&stride,&offset);
        ctx->IASetInputLayout(nullptr);
    }
};

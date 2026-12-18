// Immutable 32 m bands. Only the render thread owns D3D state. The worker
// receives a private strip and can finish even after the collision owner exits.
struct Trail {
    static constexpr unsigned columns=GammaBiome::columns,rows=32;
    struct Tile {
        Fbox bounds;
        ComPtr<ID3D11Buffer> vb;
        UINT count=0,want=0,live=0;
        float grace=0;
    };
    std::vector<Tile> tiles;
    struct Job {
        std::vector<Fvector> points;
        std::vector<float> water;
        std::vector<Vertex> output;
        UINT id=0,lod=0;
        static void execute(void* data,const std::atomic<bool>& cancel){
            auto& j=*static_cast<Job*>(data);
            auto& out=j.output;
            out.clear();
            const unsigned last=unsigned(j.points.size()/columns)-1;
            const unsigned step=j.lod==1?1:j.lod==2?2:4;
            auto emit=[&](unsigned a,unsigned b,unsigned c){
                const auto& p=j.points;
                Fvector n;n.mknormal(p[a],p[b],p[c]);
                Vertex tri[3];int k=0;
                for(unsigned idx:{a,b,c}){
                    const float lane=p[idx].x-p[idx/columns*columns+columns/2].x;
                    tri[k++]={p[idx],n,9,lane,0};
                }
                out.insert(out.end(),tri,tri+3);
                const float lateral=_abs(tri[0].blend);
                if(step==1&&lateral>2.65f&&lateral<79.f){
                    unsigned seed=1664525*(j.id*rows*columns+a)+1013904223u;
                    auto unit=[&](){seed=1664525*seed+1013904223;return float(seed>>8)/16777216.f;};
                    const auto u=unit(),v=unit()*(1-u);
                    Fvector root;root.mul(p[a],u).mad(p[b],v).mad(p[c],1-u-v);
                    float bank=tri[0].blend*u+tri[1].blend*v+tri[2].blend*(1-u-v);
                    if(_abs(bank)<2.36f)return;
                    float wet=.5f+.5f*sinf(root.z*.025f+root.x*.035f);
                    for(unsigned k=0;k<j.water.size();k++)if(GammaBiome::basins[k].weight(root.x,root.z)>.02f){
                        if(root.y<j.water[k]-.55f)return;
                        wet=1;
                    }
                    const float h=(.18f+.85f*wet)*(.4f+unit());
                    for(unsigned i=0;i<(wet>.8f?9u:5u);++i){
                        const float theta=unit()*PI_MUL_2;
                        Fvector l=root,r=root,t=root;
                        l.x+=.035f*cosf(theta);r.x-=.035f*cosf(theta);
                        l.z+=.035f*sinf(theta);r.z-=.035f*sinf(theta);
                        t.y+=h;t.x+=.16f*sinf(theta);t.z-=.16f*cosf(theta);
                        out.push_back({l,n,7,wet,0});out.push_back({r,n,7,wet,0});out.push_back({t,n,7,wet,1});
                    }
                }
            };
            for(unsigned r=0;r<last;r+=step){
                if(cancel.load())return;
                const UINT next=std::min(r+step,last);
                for(unsigned col=0;col+1<columns;col+=step){
                    unsigned a=r*columns+col,b=next*columns+col;
                    // Match every vertex across tile boundaries, including
                    // fine-to-coarse neighbours. Interior rows remain decimated.
                    if(!r)for(unsigned k=0;k<step;k++)emit(a+k,a+k+1,b);
                    else emit(a,a+step,b);
                    if(next==last)for(unsigned k=0;k<step;k++)emit(b+k,a+step,b+k+1);
                    else emit(b,a+step,b+step);
                }
            }
            // Never tilt a water plane to follow the descending trail. Clip
            // each horizontal water table to the row interval owned by this tile.
            for(unsigned k=0;k<j.water.size();k++){
                const auto& b=GammaBiome::basins[k];
                const float lo=std::max(j.points.back().z,b.z-b.rz*1.15f);
                const float hi=std::min(j.points.front().z,b.z+b.rz*1.15f);
                if(lo>=hi)continue;
                auto plane=[&](float side,float z){
                    out.push_back({{b.x+side*b.rx*1.15f,j.water[k],z},{0,1,0},15,side*1.15f,(z-b.z)/b.rz});
                };
                plane(-1,lo);plane(-1,hi);plane(1,hi);
                plane(-1,lo);plane(1,hi);plane(1,lo);
            }
        }
    } job;
    std::unique_ptr<GammaTasks::Batch> batch;
    GammaTasks::Pool worker;
    GammaStreaming::Motion prediction;
    GammaStreaming::ViewCache cone;
    GammaMemoryMonitor monitor;
    unsigned uploads=0,drops=0,drawn=0;
    UINT stamp=~0u;
    ~Trail(){
        worker.close();
        if(uploads)Msg("* Gamma trail: uploads %u drops %u drawn %u",uploads,drops,drawn);
    }
    void service(const CDB::MODEL* base){
        if(stamp==Device.dwFrame)return;
        stamp=Device.dwFrame;
        const auto* part=GammaSpatial::part(base,5);
        if(!part||!strstr(Core.Params,"-gamma_unified"))return;
        const auto* v=part->model.get_verts();
        const UINT last=part->model.get_verts_count()/columns-1;
        if(tiles.empty()){
            if(!worker.open(1))return;
            job.water=part->water;
            tiles.resize((last+rows-1)/rows);
            for(UINT i=0;i<tiles.size();++i){
                auto& b=tiles[i].bounds;b.invalidate();
                for(unsigned k=i*rows*columns;k<(std::min(last,(i+1)*rows)+1)*columns;k++)b.modify(v[k]);
                b.grow(2.f);
            }
        }
        const auto eye=Device.vCameraPosition;
        GammaAtlasR4::updateCone(cone);
        prediction.step(eye.x,eye.z,Device.fTimeDelta);
        Fvector ahead=eye;
        ahead.x+=prediction.vx*prediction.lead();ahead.z+=prediction.vz*prediction.lead();
        monitor.update(HW.pDevice);
        const unsigned pressure=monitor.policy.level;
        float best=FLT_MAX;unsigned request=~0u;
        for(unsigned i=0;i<tiles.size();++i){
            auto& tile=tiles[i];
            const auto& b=tile.bounds;
            auto distance=[&](Fvector p){
                p.x-=std::clamp(p.x,b.min.x,b.max.x);p.y-=std::clamp(p.y,b.min.y,b.max.y);
                p.z-=std::clamp(p.z,b.min.z,b.max.z);return p.magnitude();
            };
            float d=std::min(distance(eye),distance(ahead));
            const float radius=pressure==2?320.f:pressure?500.f:750.f;
            tile.want=d<65-12*pressure+(tile.live==1?15:0)?1:
                      d<185-30*pressure+(tile.live==2?25:0)?2:d<radius+(tile.live?40:0)?3:0;
            Fvector c;float radiusTile;b.getsphere(c,radiusTile);
            if(tile.want&&d>95.f&&!cone.retain(cone.warm(c.x-eye.x,c.y-eye.y,c.z-eye.z,radiusTile),
                tile.grace,Device.fTimeDelta,pressure!=0))tile.want=3;
            if(!tile.want&&tile.live){tile.vb.Reset();tile.live=tile.count=0;++drops;}
            if(!tile.want||tile.want==tile.live)continue;
            Fvector centre;float rad;b.getsphere(centre,rad);
            bool warm=cone.warm(centre.x-eye.x,centre.y-eye.y,centre.z-eye.z,rad);
            // Keep a coarse floor behind the player for instant reversals.
            float priority=d+(tile.live?100.f:0)+(warm?0.f:150.f);
            if(priority<best){request=i;best=priority;}
        }
        if(batch){
            if(!worker.completed())return;
            const bool ready=worker.wait();batch.reset();
            auto& tile=tiles[job.id];
            if(ready&&tile.want==job.lod&&!job.output.empty()){
                D3D11_BUFFER_DESC b{};b.Usage=D3D11_USAGE_IMMUTABLE;b.BindFlags=D3D11_BIND_VERTEX_BUFFER;
                b.ByteWidth=UINT(job.output.size()*sizeof(Vertex));
                D3D11_SUBRESOURCE_DATA src{job.output.data(),0,0};
                ComPtr<ID3D11Buffer> buffer;
                if(SUCCEEDED(HW.pDevice->CreateBuffer(&b,&src,buffer.GetAddressOf()))){
                    tile.vb=buffer;tile.count=UINT(job.output.size());tile.live=job.lod;++uploads;
                }
            }
            if(request==job.id&&tile.live==tile.want)return;
        }
        if(request==~0u)return;
        job.id=request;job.lod=tiles[request].want;
        job.points.assign(v+request*rows*columns,v+(std::min(last,(request+1)*rows)+1)*columns);
        batch=std::make_unique<GammaTasks::Batch>();
        if(!batch->add(Job::execute,&job)||!worker.submit(*batch))batch.reset();
    }
    void draw(ID3D11DeviceContext* ctx,CFrustum& f){
        UINT stride=sizeof(Vertex),offset=0;
        for(auto& tile:tiles)if(tile.vb){
            auto mask=f.getMask();
            if(!f.testAABB(&tile.bounds.min.x,mask))continue;
            ctx->IASetVertexBuffers(0,1,tile.vb.GetAddressOf(),&stride,&offset);
            ctx->Draw(tile.count,0);++drawn;
        }
    }
};

// Included inside StaticScene. In GRM3 cells[] holds unique geometry resources.
// Regions own placements, never mesh buffers. A resource stays pinned while
// any selected region still draws it, including a pending near/far handoff.
struct Placement {UINT mesh;Vec origin;float c,s;};
static_assert(sizeof(Placement)==24,"GRM3 placement");
struct Region {
    Entry index{}; // spatial key, number of placements, optional far mesh ID, bounds
    UINT first=0;
    int current=-1,wanted=-1;
    float distance=0;
    bool paired=false,paged=false;
    UINT priority=0,middle=UINT_MAX; // 0 full, 1 root, 2 optional intermediate
    bool hasFar()const{return index.count[1]!=UINT_MAX;}
};
static Vec transform(Vec v,const Placement& t,float scale){
    return {t.c*v.x+t.s*v.z,v.y*scale,-t.s*v.x+t.c*v.z};
}
struct Instance {
    Vec origin;float scale;
    float c,s;UINT start,runs;
    Vec center;UINT arg;
    Vec radius;UINT unused;
};
struct RangeDraw {UINT first=0,count=0,arg=0;bool fading=false;};
struct DrawSet {RangeDraw pass[3];UINT page=UINT_MAX;UINT mark=0,mirrorCount=0,detail=0;bool keep=false,missingCutout=false;};
// Indexed and linear indirect commands share a 20-byte stride. For a
// linear draw, word 3 is StartInstance. For indexed draws it is BaseVertex.
struct Command {UINT vertices,count,first,base,instance;};
static_assert(sizeof(Instance)==64&&sizeof(Command)==20,"indirect layout");
enum {Early=0,Late=1,Light=2};
std::unique_ptr<GammaGeometry::Feedback> feedback;
UINT pageMisses=0,pageBytes=0,pageCursor=0;
bool rootsReady=false;
std::vector<Placement> placements;
std::vector<Region> regions;
std::vector<Region*> nearby;
std::vector<DrawSet> sets;
std::vector<Instance> records,classified;
std::vector<Command> commands;
GammaMemory::Owner groupOwner;
UINT stamp=0,sceneVersion=0,plannedView=0,plannedVersion=0,lateCount=0,earlyCount=0,commandCount=0,drawCount=0;
unsigned long long expanded=0;
struct Resources {
    ComPtr<ID3D11Buffer> source,output,commands,minima,params,poses;
    ComPtr<ID3D11ShaderResourceView> sourceView,depth,minView;
    ComPtr<ID3D11UnorderedAccessView> outWrite,commandWrite,minWrite;
    ComPtr<ID3D11VertexShader> vs,shadow,depthVS;
    ComPtr<ID3D11PixelShader> mask,depthMask;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11ComputeShader> reduce,filter,spread;
} gpu;
static bool ordered(const Entry& e){
    return finite(e.lo)&&finite(e.hi)&&e.lo.x<=e.hi.x&&e.lo.y<=e.hi.y&&e.lo.z<=e.hi.z;
}
static float distanceTo(const Entry& e,Vec eye){
    auto gap=[](float v,float a,float b){return std::max(0.f,std::max(a-v,v-b));};
    const Vec d{gap(eye.x,e.lo.x,e.hi.x),gap(eye.y,e.lo.y,e.hi.y),gap(eye.z,e.lo.z,e.hi.z)};
    return std::sqrt(d.dot(d));
}
static Instance makeInstance(const Entry& e,const Placement& t){
    const float scale=std::sqrt(t.c*t.c+t.s*t.s);
    const Vec center=transform((e.lo+e.hi)*.5f,t,scale)+t.origin;
    const Vec h=(e.hi+e.lo*(-1.f))*.5f;
    const float a=std::abs(t.c),b=std::abs(t.s);
    // Match swayingPosition, including the vertical arc of the tip.
    const Vec radius{a*h.x+b*h.z+.80f,scale*h.y+.26f,b*h.x+a*h.z+.80f};
    return {t.origin,scale,t.c,t.s,0,0,center,0,radius,0};
}
// Previous object matrices for local moving GRM3 placements. Keep a bounded
// table of changed poses, indexed through the same compacted instance row
// as the current pose. The first change in a frame owns the history.
struct PriorTransform {Vec origin;float scale;float c,s;UINT index,pad;};
static constexpr UINT maxMoving=256;
PriorTransform previousPose[maxMoving]{};
std::vector<unsigned short> poseSlot,chosenMesh;
UINT detailMesh[1024]{}; // One-based mesh ID, indexed by family*4+level.
// Endpoint changes invalidate cached passes immediately. Subpixel blend
// weights may age by the already bounded lifetime of a mirror or far cascade.
UINT detailChanges=0,modelSwitches=0;
bool detailDirty=false,blendDetail=true;
UINT detailSignature=0,blendedModels=0,blendedRegions=0,plannedTextures=0;
UINT poseCount=0,lodRevision=0;
// Optional single articulated placement. Weights use packed GRM3 vertex
// order (after material sorting), not OBJ indices. Joint rows already
// include the inverse bind pose. No GPU storage for static-only worlds.
struct SkinWeight {unsigned char joint[4],weight[4];};
struct Joint {float row[3][4];};
static constexpr UINT jointLimit=64;
struct Skin {
    UINT placement=UINT_MAX,count=0;
    struct Palette {Joint now[jointLimit],before[jointLimit];} palette{};
    ComPtr<ID3D11Buffer> constants;
    ComPtr<ID3D11ShaderResourceView> weights;
    bool dirty=false,changed=false;
    Entry posed{};
} skin;
static_assert(sizeof(Joint)==48&&sizeof(SkinWeight)==8,"skin layout");
bool bindSkin(ID3D11Device* dev,UINT id,const SkinWeight* data,UINT size,UINT count){
    if(skin.count||!data||id>=placements.size()||!count||count>jointLimit)return false;
    const UINT mesh=placements[id].mesh;
    if(feedback||sets[mesh].detail||cells[mesh].index.count[0]!=size)return false;
    for(const auto& g:regions)if(id>=g.first&&id-g.first<g.index.count[0]&&(g.current!=0||g.hasFar()))return false;
    for(UINT i=0;i<size;i++){
        UINT sum=0;
        for(int k=0;k<4;k++){
            if(data[i].joint[k]>=count)return false;
            sum+=data[i].weight[k];
        }
        if(sum!=255)return false;
    }
    const GammaMemory::Amount bytes{0,size*sizeof(SkinWeight)+sizeof(Skin::Palette)};
    if(!groupOwner.ensure(bytes))return false;
    D3D11_BUFFER_DESC d{};
    d.ByteWidth=size*sizeof(SkinWeight);d.Usage=D3D11_USAGE_IMMUTABLE;
    d.BindFlags=D3D11_BIND_SHADER_RESOURCE;d.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    d.StructureByteStride=sizeof(SkinWeight);
    D3D11_SUBRESOURCE_DATA src{data,0,0};
    ComPtr<ID3D11Buffer> weights;
    dx(dev->CreateBuffer(&d,&src,&weights));
    dx(dev->CreateShaderResourceView(weights.Get(),nullptr,&skin.weights));
    d={};d.ByteWidth=sizeof(Skin::Palette);d.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    dx(dev->CreateBuffer(&d,nullptr,&skin.constants));
    check(groupOwner.commit(bytes),"skin budget");
    skin.count=count;skin.placement=id;skin.dirty=true;
    skin.posed=cells[mesh].index;
    for(UINT i=0;i<count;i++)for(int k=0;k<3;k++)
        skin.palette.now[i].row[k][k]=skin.palette.before[i].row[k][k]=1;
    ++sceneVersion;
    return true;
}
void unbindSkin(){
    if(!skin.count)return;
    UINT size=cells[placements[skin.placement].mesh].index.count[0];
    skin={};++sceneVersion;++lodRevision;
    check(groupOwner.release({0,size*sizeof(SkinWeight)+sizeof(Skin::Palette)}),"skin release");
}
bool poseSkin(const Joint* pose,UINT count){
    if(!pose||!count||count!=skin.count)return false;
    for(UINT i=0;i<count;i++)for(auto& row:pose[i].row)for(float v:row)if(!std::isfinite(v))return false;
    // All weights are nonnegative and sum to one. The union of the
    // joint-transformed bind boxes encloses every blended vertex. Keep the
    // animated bounds local to this placement, even for a shared mesh.
    auto bounds=cells[placements[skin.placement].mesh].index;
    const Vec centre=(bounds.lo+bounds.hi)*.5f,extent=(bounds.hi+bounds.lo*(-1))*.5f;
    for(UINT i=0;i<count;i++){
        auto range=[&](UINT axis,float& low,float& high){
            const auto& r=pose[i].row[axis];
            float mid=Vec{r[0],r[1],r[2]}.dot(centre)+r[3];
            float half=Vec{std::abs(r[0]),std::abs(r[1]),std::abs(r[2])}.dot(extent);
            low=i?std::min(low,mid-half):mid-half;
            high=i?std::max(high,mid+half):mid+half;
        };
        range(0,bounds.lo.x,bounds.hi.x);range(1,bounds.lo.y,bounds.hi.y);range(2,bounds.lo.z,bounds.hi.z);
    }
    if(!ordered(bounds))return false;
    skin.posed=bounds;
    std::copy_n(pose,count,skin.palette.now);
    skin.dirty=skin.changed=true;++sceneVersion;
    return true;
}
bool movePlacement(UINT id,Vec origin,float yaw){
    if(id>=placements.size()||!finite(origin)||!std::isfinite(yaw))return false;
    auto& p=placements[id];
    if(!poseSlot[id]&&poseCount==maxMoving)return false;
    const float scale=std::sqrt(p.c*p.c+p.s*p.s);
    Placement next{p.mesh,origin,std::cos(yaw)*scale,std::sin(yaw)*scale};
    auto group=std::upper_bound(regions.begin(),regions.end(),id,
        [](UINT i,const Region& g){return i<g.first;});
    if(group==regions.begin())return false;
    --group;
    // Movement is limited to the authored resident group. A merged
    // far proxy or a region change needs a different simulation owner.
    if(feedback||group->current!=0||group->hasFar())return false;
    auto fits=[&](const Entry& bounds){
        auto box=makeInstance(bounds,next);
        auto lo=box.center+box.radius*(-1),hi=box.center+box.radius;
        const auto& e=group->index;
        return lo.x>=e.lo.x&&lo.y>=e.lo.y&&lo.z>=e.lo.z&&hi.x<=e.hi.x&&hi.y<=e.hi.y&&hi.z<=e.hi.z;
    };
    // Returning to the bind pose, including unbindSkin(), must still fit.
    if(!fits(cells[p.mesh].index)||(id==skin.placement&&!fits(skin.posed)))return false;
    if(!poseSlot[id]){
        previousPose[poseCount]={p.origin,scale,p.c,p.s,id,0};
        poseSlot[id]=static_cast<unsigned short>(++poseCount);
    }
    p=next;++sceneVersion;
    return true;
}
void finishMovement(){
    if(skin.changed){
        std::copy_n(skin.palette.now,skin.count,skin.palette.before);
        skin.changed=false;skin.dirty=true;
    }
    if(!poseCount&&!detailDirty)return;
    detailDirty=false;
    for(UINT i=0;i<poseCount;i++)poseSlot[previousPose[i].index]=0;
    poseCount=0;plannedVersion=sceneVersion-1;
}
template<class Fn> void visit(const Region& group,int level,Fn fn){
    if(level==1||level==2){
        auto p=group.paged?placements[group.first]:Placement{0,{},1,0};
        p.mesh=level==2?group.middle:group.index.count[1];fn(p);return;
    }
    if(level==0)for(UINT i=0;i<group.index.count[0];++i)fn(placements[group.first+i]);
}
// Optional per-placement transforms from the Godot editor. Consume them
// before bounds, residency, shadow and DXR structures are constructed.
#ifdef GAMMA_MARSH_DEMO
std::wstring studioOverlay;
UINT studioChanges=0;
#endif
void readGroups(const wchar_t* path,FILE* file,UINT meshCount,long long length,ID3D11Device* device,ID3D11Texture2D* depth){
    UINT sizes[2]{};
    check(fread(sizes,sizeof sizes,1,file)==1&&sizes[0]&&sizes[0]<=4096&&sizes[1]>=sizes[0]&&sizes[1]<=65536,"GRM3 counts");
    const UINT groups=sizes[0],items=sizes[1];
#ifdef GAMMA_MARSH_DEMO
    std::unique_ptr<FILE,decltype(&fclose)> overlay(nullptr,&fclose);
    if(!studioOverlay.empty()){
        FILE* input=nullptr;
        check(!_wfopen_s(&input,studioOverlay.c_str(),L"rb"),"GRX1 file");
        overlay.reset(input);
        UINT head[4]{};
        check(fread(head,sizeof head,1,input)==1&&head[0]==0x31585247&&head[1]==meshCount&&
            head[2]==groups&&head[3]==items,"GRX1 header");
    }
#endif
    long long offset=16+(meshCount+groups)*sizeof(Entry)+items*sizeof(Placement);
    UINT totalRuns=0;
    for(UINT i=0;i<meshCount;++i){
        auto& c=cells[i];auto& e=c.index;
        check(fread(&e,sizeof e,1,file)==1,"mesh header");
        UINT detail=e.count[1]>>16;e.count[1]&=65535;
        if(detail){
            check(detail>=4&&detail<1024&&(detail&3)!=3&&!detailMesh[detail],"invalid detail family");
            detailMesh[detail]=i+1;
        }
        check(e.key==i&&e.count[0]&&e.count[0]<=maxVertices&&!(e.count[0]%3)&&
            e.count[1]&&e.count[1]<=4096&&e.count[1]<=e.count[0]/3&&ordered(e),"GRM3 mesh directory");
        for(Vec v:{e.lo,e.hi})check(std::abs(v.x)<=10000&&std::abs(v.y)<=10000&&std::abs(v.z)<=10000,"GRM3 mesh bounds");
        totalRuns+=e.count[1];
        c.stride=sizeof(Mapped);c.offset=offset;offset+=c.bytes(0);
    }
    check(totalRuns<=65536&&offset<length,"GRM3 directory size");
    const UINT capacity=items+GammaDetail::spare(items);
    const GammaMemory::Amount data{
        groups*(sizeof(Region)+sizeof(Region*))+items*(sizeof(Placement)+2*sizeof(unsigned short))+2*capacity*sizeof(Instance)+
        meshCount*sizeof(DrawSet)+2*totalRuns*sizeof(Command),0};
    check(groupOwner.ensure(data),"GRM3 directory budget");
    regions.resize(groups);nearby.reserve(groups);placements.resize(items);poseSlot.resize(items);
    chosenMesh.resize(items);sets.resize(meshCount);
    for(UINT i=4;i<1024;i++)if(detailMesh[i])sets[detailMesh[i]-1].detail=i;
    records.resize(2*capacity);commands.resize(2*totalRuns);
    check(groupOwner.commit(data),"GRM3 directory accounting");
    UINT used=0;
    UINT previous=0;
    bool paged=false;
    for(auto& g:regions){
        auto& e=g.index;
        check(fread(&e,sizeof e,1,file)==1&&(!used||e.key>previous)&&e.count[0]&&
            e.count[0]<=items-used&&ordered(e),"GRM3 group");
        if(!used)paged=(e.key&0x80000000u)!=0;
        previous=e.key;g.first=used;g.paged=paged;
        if(paged){
            check((e.key&0xff000000u)==0x80000000u&&e.count[0]==1,"GRM3 cluster");
            if(g.hasFar()&&(e.count[1]&0xff000000u)==0x80000000u){
                g.middle=(e.count[1]>>12)&4095u;
                e.count[1]&=4095u;
                check(g.middle<meshCount,"GRM3 intermediate page");
            }
            e.key=(e.key>>12)&4095;
        }else check(e.key<4096,"GRM3 group key");
        check(!g.hasFar()||e.count[1]<meshCount,"GRM3 parent page");
        check(fread(&placements[used],sizeof(Placement),e.count[0],file)==e.count[0],"GRM3 placements");
#ifdef GAMMA_MARSH_DEMO
        if(overlay){
            UINT group[2]{};
            check(!paged&&!g.hasFar()&&fread(group,sizeof group,1,overlay.get())==1&&
                group[0]==e.key&&group[1]==e.count[0],"GRX1 group");
            for(UINT j=0;j<e.count[0];++j){
                Placement changed{};
                auto& source=placements[used+j];
                check(fread(&changed,sizeof changed,1,overlay.get())==1&&changed.mesh==source.mesh,"GRX1 mesh");
                if(memcmp(&changed,&source,sizeof(Placement))){
                    source=changed;
                    ++studioChanges;
                }
            }
        }
#endif
        used+=e.count[0];
        const float x=float(e.key%64)*256-8192,z=float(e.key/64)*256-8192;
        // Derive conservative streaming bounds from the actual transformations.
        e.lo={1e6f,1e6f,1e6f};e.hi=e.lo*(-1);
        auto expand=[&](const Placement& p){
            check(p.mesh<meshCount&&finite(p.origin)&&finite({p.c,p.s,0}),"GRM3 transform");
            if(paged){
                auto& set=sets[p.mesh];
                check(cells[p.mesh].index.count[0]<=3*512&&!set.detail&&set.page==UINT_MAX,"GRM3 page limit");
                set.page=UINT(&g-regions.data());
            }
            const auto a=makeInstance(cells[p.mesh].index,p);
            check(a.scale>=.00009f&&a.scale<=1000.01f&&finite(a.center)&&finite(a.radius),"GRM3 scale");
            auto l=a.center+a.radius*(-1),h=a.center+a.radius;
            check(l.x>=x-520&&h.x<=x+776&&l.z>=z-520&&h.z<=z+776&&l.y>=-10001&&h.y<=10001,"GRM3 instance bounds");
            e.lo={std::min(e.lo.x,l.x),std::min(e.lo.y,l.y),std::min(e.lo.z,l.z)};
            e.hi={std::max(e.hi.x,h.x),std::max(e.hi.y,h.y),std::max(e.hi.z,h.z)};
        };
        visit(g,0,expand);
        if(g.hasFar())visit(g,1,expand);
        if(g.middle!=UINT_MAX){
            visit(g,2,expand);
            const auto n=cells[g.middle].index.count[0];
            check(n>cells[e.count[1]].index.count[0]&&n<cells[placements[g.first].mesh].index.count[0],
                  "GRM3 page hierarchy");
        }
    }
    check(used==items,"GRM3 placement count");
#ifdef GAMMA_MARSH_DEMO
    if(overlay)check(fgetc(overlay.get())==EOF&&!ferror(overlay.get()),"GRX1 length");
#endif
    if(paged){
        for(const auto& set:sets)check(set.page!=UINT_MAX,"unreferenced cluster page");
        using Feedback=GammaGeometry::Feedback;
        const GammaMemory::Amount memory{Feedback::cpuBytes(groups),Feedback::videoBytes(groups)};
        check(groupOwner.ensure(memory),"cluster feedback budget");
        std::vector<Feedback::Bounds> boxes;
        boxes.reserve(groups);
        for(auto& g:regions){
            auto center=(g.index.lo+g.index.hi)*.5f;
            const auto radius=g.index.hi+center*(-1);
            boxes.push_back({center.x,center.y,center.z,std::sqrt(radius.dot(radius))});
        }
        feedback=std::make_unique<Feedback>();
        feedback->open(device,boxes);
        check(groupOwner.commit(memory),"cluster feedback allocation");
    }
    textures.open(path,offset,length,device);
    transfer.materials=UINT(textures.all.size());
    allocateGroups(device,depth,capacity,2*totalRuns);
}
bool pin(Region& g,int level,UINT& available){
    ++stamp;
    unsigned long long extra=0;
    visit(g,level,[&](const Placement& p){
        auto& set=sets[p.mesh];
        if(set.mark!=stamp&&!set.keep)extra+=cells[p.mesh].bytes(0);
        set.mark=stamp;
    });
    if(extra>available)return false;
    available-=UINT(extra);
    visit(g,level,[&](const Placement& p){
        auto& set=sets[p.mesh];auto& c=cells[p.mesh];
        if(!set.keep){set.keep=true;selection.push_back(&c);}
        c.wanted=0;
    });
    return true;
}
void resolveGroup(Region* g){
    if(g->wanted<0||g->current==g->wanted)return;
    bool ready=true;
    visit(*g,g->wanted,[&](const Placement& p){if(cells[p.mesh].current<0)ready=false;});
    if(ready){if(g->current>=0)++lodRevision;g->current=g->wanted;++sceneVersion;}
    else if(feedback&&g->current<0&&g->hasFar()&&cells[g->index.count[1]].current>=0){
        g->current=1;++sceneVersion;
    }
}
void resolveGroups(){for(auto* g:nearby)resolveGroup(g);}
// In a paged GRM3 the root tier is guaranteed for the lifetime of the
// package. Demand affects refinement only, never the base coverage.
void planPages(int x,int z,UINT budget){
    UINT remaining=budget;
    pageMisses=0;pageCursor=0;
    for(auto& g:regions){
        g.paired=false;
        const int root=g.hasFar()?1:0;
        check(pin(g,root,remaining),"GRM3 root pages exceed cache");
        g.wanted=root;
        g.distance=distanceTo(g.index,{float(x),g.index.lo.y,float(z)});
        if(g.distance>2048){g.current=rootsReady?root:-1;continue;}
        g.priority=feedback->demand[&g-regions.data()];
        nearby.push_back(&g);
    }
    // Keep complete horizon coverage. Only refinement competes with other systems.
    const UINT reserve=remaining-remaining/(1u<<pressure);
    remaining-=reserve;
    std::sort(nearby.begin(),nearby.end(),[](const Region* a,const Region* b){
        if(a->priority!=b->priority)return a->priority>b->priority;
        if(a->distance!=b->distance)return a->distance<b->distance;
        return a->first<b->first;
    });
    for(auto* g:nearby)if(g->priority&&g->hasFar()){
        const bool intermediate=g->middle!=UINT_MAX;
        const int requested=g->priority==1&&intermediate?2:0;
        if(pin(*g,requested,remaining))g->wanted=requested;
        else{
            ++pageMisses;
            if(!requested&&intermediate&&pin(*g,2,remaining))g->wanted=2;
        }
        // Never keep drawing a page after its slot has been released.
        // The pinned root covers asynchronous changes in either direction.
        if(g->current>=0&&g->current!=g->wanted&&g->current!=1){
            g->current=1;++lodRevision;
        }
    }
    // Speculative intermediate pages consume leftovers only, after roots
    // and real GPU demand. They are not promoted into the draw list here.
    if(!pressure&&(lookX||lookZ))for(auto* g:nearby){
        if(g->priority||g->middle==UINT_MAX||g->distance>512)continue;
        if(distanceTo(g->index,{float(x+lookX),g->index.lo.y,float(z+lookZ)})<g->distance)
            pin(*g,2,remaining);
    }
    pageBytes=budget-remaining-reserve;
    resolveGroups();
    for(auto& c:cells)if(c.wanted<0)release(c);
}
void planGroups(int x,int z){
    ++sceneVersion;
    nearby.clear();skipped=0;
    for(auto& set:sets){set.keep=false;set.mark=0;}
    stamp=0;
    for(auto& c:cells)c.wanted=-1;
    if(feedback){planPages(x,z,limit);return;}
    for(auto& g:regions){
        g.paired=false;
        g.distance=distanceTo(g.index,{float(x),g.index.lo.y,float(z)});
        if(g.distance>(g.current<0?1920:2048)){g.wanted=g.current=-1;continue;}
        nearby.push_back(&g);
    }
    std::sort(nearby.begin(),nearby.end(),[](auto* a,auto* b){
        return a->distance!=b->distance?a->distance<b->distance:a->index.key<b->index.key;
    });
    UINT available=limit;
    for(auto* g:nearby){
        int level=g->hasFar()&&g->distance>(g->current==0?448:384)?1:0;
        if(!pin(*g,level,available)){
            if(level==0&&g->hasFar()&&pin(*g,1,available))level=1;
            else{g->wanted=g->current=-1;++skipped;continue;}
        }
        g->wanted=level;
    }
    resolveGroups();
    for(auto* g:nearby)if(g->current>=0&&g->wanted!=g->current&&!pin(*g,g->current,available))g->current=-1;
    // Optional pages never displace required geometry. One planning step
    // of padding lets the worker prefetch before the 384..448 m overlap.
    if(blendDetail){
        for(auto* g:nearby)if(g->wanted>=0&&g->hasFar()&&g->distance>=368&&g->distance<=464)
            g->paired=pin(*g,1-g->wanted,available);
        if(!pressure&&(lookX||lookZ))for(auto* g:nearby)if(g->wanted==1&&g->distance>464&&g->distance<=496){
            if(distanceTo(g->index,{float(x+lookX),g->index.lo.y,float(z+lookZ)})<=464)
                g->paired=pin(*g,0,available);
        }
        // Siblings need not have their own authored placement. Load only
        // families which have a selected member, within the same byte cap.
        for(UINT i=4;i<1024;i+=4){
            bool used=false;
            for(UINT j=i;j<i+3;j++)if(detailMesh[j]&&sets[detailMesh[j]-1].keep)used=true;
            if(!used)continue;
            for(UINT j=i;j<i+3;j++)if(detailMesh[j]){
                auto& c=cells[detailMesh[j]-1];
                auto& set=sets[c.index.key];
                if(set.keep||c.bytes(0)>available)continue;
                available-=c.bytes(0);set.keep=true;c.wanted=0;selection.push_back(&c);
            }
        }
    }
    for(auto& c:cells)if(c.wanted<0)release(c);
}
void trimGroups(){
    resolveGroups();
    if(feedback)return;
    for(auto& set:sets)set.keep=false;
    for(auto* g:nearby){
        auto retain=[&](const Placement& p){
            auto& set=sets[p.mesh];set.keep=true;
            if(blendDetail&&set.detail){
                const UINT base=set.detail&~3u;
                for(UINT j=base;j<base+3;++j)if(detailMesh[j]&&cells[detailMesh[j]-1].current>=0)
                    sets[detailMesh[j]-1].keep=true;
            }
        };
        visit(*g,g->current,retain);
        if(g->paired&&g->current>=0)visit(*g,1-g->current,retain);
    }
    for(auto* c:selection)if(!sets[c->index.key].keep){c->wanted=-1;release(*c);}
}

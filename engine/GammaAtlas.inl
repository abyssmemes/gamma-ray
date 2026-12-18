#include "GammaAtlas.h"
#include "../xrEngine/xrLevel.h"
namespace GammaAtlas {
static World world{};
static std::vector<Placement> catalog;
const Placement* objects(const CDB::MODEL* owner,unsigned& count){
    count=current(owner)?unsigned(catalog.size()):0;
    return count?catalog.data():nullptr;
}
void refresh(const CDB::MODEL* owner,const Placement* entries,unsigned count){
    if(!current(owner))return;
    if(!count){std::vector<Placement>().swap(catalog);return;}
    if(catalog.empty()){
        unsigned totals[capacity]{};
        for(unsigned i=0;i<count;i++)if(entries[i].zone<capacity)++totals[entries[i].zone];
        Msg("* Gamma atlas: registry Zaton %u Jupiter %u",totals[0],totals[1]);
        for(unsigned i=Pripyat;i<world.count;++i)Msg("* Gamma registry: %s %u",world.zones[i].name,totals[i]);
    }
    catalog.assign(entries,entries+count);
}
const World* current(const CDB::MODEL* owner){
    return owner&&owner==GammaSpatial::root&&world.count>=2&&world.sectors?&world:nullptr;
}
static unsigned sectorCount(LPCSTR name){
    auto* file=FS.r_open("$game_levels$",name);
    if(!file)return 0;
    auto* sectors=file->open_chunk(fsL_SECTORS);
    unsigned n=0;
    if(sectors){
        while(sectors->find_chunk(n))++n;
        sectors->close();
    }
    FS.r_close(file);
    return n;
}
static void translate(Fvector* v,int nv,CDB::TRI* t,int nt,void* context){
    const auto& w=*static_cast<const World*>(context);
    for(int i=0;i<nv;i++)v[i].add(w.offset);
    for(int i=0;i<nt;i++)t[i].sector+=w.sectorBase;
}
void load(CDB::MODEL* owner,Fbox& bounds,CDB::build_callback* callback){
    if(!strstr(Core.Params,"-gamma_atlas")||GammaSpatial::root||!callback||
       !strstr(FS.get_path("$level$")->m_Add,"zaton"))return;
    World w{};
    w.zaton=bounds;
    w.sectorBase=sectorCount("zaton\\level");
    w.sectors=sectorCount("jupiter\\level");
    if(!w.sectorBase||!w.sectors||w.sectorBase+w.sectors>=65535){
        Msg("! Gamma atlas: invalid sectors");return;
    }
    for(auto* path:{"jupiter\\level.geom","jupiter\\level.geomx","jupiter\\level.cform"})
        if(!FS.exist("$game_levels$",path)){Msg("! Gamma atlas: missing %s",path);return;}
    auto* file=FS.r_open("$game_levels$","jupiter\\level.cform");
    if(!file)return;
    hdrCFORM h{};
    if(file->length()>=sizeof h)file->r(&h,sizeof h);
    if(h.version!=CFORM_CURRENT_VERSION||h.vertcount<4||h.facecount<2||
       h.facecount>unsigned(INT_MAX-owner->get_tris_count())||
       sizeof h+sizeof(Fvector)*size_t(h.vertcount)+sizeof(CDB::TRI_DEPRECATED)*size_t(h.facecount)!=file->length()){
        Msg("! Gamma atlas: invalid CFORM");FS.r_close(file);return;
    }
    auto* v=(Fvector*)file->pointer();
    auto* f=(CDB::TRI_DEPRECATED*)(v+h.vertcount);
    for(unsigned i=0;i<h.facecount;i++){
        const auto& a=f[i];
        if(a.verts[0]>=h.vertcount||a.verts[1]>=h.vertcount||a.verts[2]>=h.vertcount||a.sector>=w.sectors){
            Msg("! Gamma atlas: bad face %u sector %u of %u",i,unsigned(a.sector),w.sectors);
            FS.r_close(file);return;
        }
    }
    // Zaton is the datum. Leave a strip between the full collision envelopes
    // for an authored connector, preserving all original triangles.
    w.offset.set(0,0,floorf((bounds.min.z-h.aabb.max.z-32.f)/16.f)*16.f);
    w.jupiter.set(w.global(h.aabb.min),w.global(h.aabb.max));
    bool pass=owner==GammaPass::native[0];
    const bool unified=strstr(Core.Params,"-gamma_unified")!=nullptr;
    std::unique_ptr<GammaSpatial::Part[]> data(new GammaSpatial::Part[unified?8:(pass?2:1)]);
    auto& p=data[0];p.base=owner->get_tris_count();p.bounds=w.jupiter;
    if(pass)GammaPass::native[1]=&p.model;
    struct Build {World* world;CDB::build_callback* materials;} args{&w,callback};
    if(unified){GammaPages::expect(&p.model,Jupiter);GammaCauseway::readLine();GammaCauseway::cutting=&p.model;}
    p.model.build(v,h.vertcount,(CDB::TRI*)f,h.facecount,[](Fvector* v,int nv,CDB::TRI* t,int nt,void* ctx){
        auto& b=*static_cast<Build*>(ctx);
        b.materials(v,nv,t,nt,nullptr);
        translate(v,nv,t,nt,b.world);
    },&args);
    GammaCauseway::cutting=nullptr;
    FS.r_close(file);
    bounds.modify(w.jupiter.min);bounds.modify(w.jupiter.max);
    w.zones[Zaton]={"zaton",w.zaton,{0,0,0},0,w.sectorBase,-1};
    w.zones[Jupiter]={"jupiter",w.jupiter,w.offset,w.sectorBase,w.sectors,0};
    w.count=2;
    int next=p.base+p.model.get_tris_count();
    unsigned parts=1;
    if(pass){
        GammaPass::build(data[1],next);
        next+=data[1].model.get_tris_count();++parts;
    }
    if(unified){
        GammaShaft::read(w.shaft);
        const auto& gate=GammaCauseway::to;
        w.gate.set(Fvector{gate.x-2.75f,gate.y+.08f,gate.z+21.f},Fvector{gate.x+2.25f,gate.y+4.8f,gate.z+61.f});
        std::ifstream index("gamma-zones.gru");
        std::string magic;unsigned version=0;
        index>>magic>>version;
        R_ASSERT2(magic=="GRU"&&version==1,"Missing SDK region layout");
        const char* names[]={"zaton","jupiter","pripyat","jupiter_underground","labx8"};
        unsigned sectors=w.sectorBase+w.sectors;
        for(unsigned i=0;i<capacity;++i){
            std::string key;Fvector offset{};Fbox expected{};
            index>>key>>offset.x>>offset.y>>offset.z>>expected.min.x>>expected.min.y>>expected.min.z
                 >>expected.max.x>>expected.max.y>>expected.max.z;
            R_ASSERT2(index&&key==names[i]&&_valid(offset)&&offset.square_magnitude()<8192.f*8192.f,"Invalid SDK layout");
            auto& zone=w.zones[i];
            if(i>=Pripyat){
                string_path path;
                sprintf_s(path,"%s\\level",names[i]);
                const auto count=sectorCount(path);
                R_ASSERT2(count&&sectors+count<65535,"Atlas sector overflow");
                sprintf_s(path,"%s\\level.cform",names[i]);
                auto* reader=FS.r_open("$game_levels$",path);
                R_ASSERT2(reader&&reader->length()>=sizeof(hdrCFORM),"Missing atlas CFORM");
                hdrCFORM hdr;reader->r(&hdr,sizeof hdr);
                R_ASSERT2(hdr.version==CFORM_CURRENT_VERSION&&hdr.vertcount>=4&&hdr.facecount>=2&&
                    hdr.facecount<unsigned(INT_MAX-next)&&sizeof hdr+sizeof(Fvector)*size_t(hdr.vertcount)+
                    sizeof(CDB::TRI_DEPRECATED)*size_t(hdr.facecount)==reader->length(),"Invalid atlas CFORM size");
                auto* points=(Fvector*)reader->pointer();
                auto* tris=(CDB::TRI_DEPRECATED*)(points+hdr.vertcount);
                for(unsigned k=0;k<hdr.facecount;++k){
                    const auto& tri=tris[k];
                    R_ASSERT2(tri.verts[0]<hdr.vertcount&&tri.verts[1]<hdr.vertcount&&tri.verts[2]<hdr.vertcount&&
                        tri.sector<count,"Invalid atlas triangle");
                }
                zone={names[i],hdr.aabb,offset,sectors,count,int(parts)};
                zone.bounds.min.add(offset);zone.bounds.max.add(offset);
                auto& package=data[parts++];
                package.base=next;package.bounds=zone.bounds;
                struct Context {Region* zone;CDB::build_callback* materials;} ctx{&zone,callback};
                GammaPages::expect(&package.model,i);
                if(w.shaft.flights&&(i==Pripyat||i==Lab)){
                    const unsigned sector=i==Pripyat?w.shaft.upper:w.shaft.lower;
                    const Fvector start{w.shaft.x,i==Pripyat?w.shaft.top:w.shaft.bottom,w.shaft.z};
                    R_ASSERT2(sector>=sectors&&sector<sectors+count&&zone.bounds.contains(start),"Stale stair landing");
                    GammaShaft::cutting=&w.shaft;
                }
                if(i==Pripyat){GammaCauseway::cutting=&package.model;GammaShaft::gate=&w;}
                package.model.build(points,hdr.vertcount,(CDB::TRI*)tris,hdr.facecount,[](Fvector* v,int nv,CDB::TRI* t,int nt,void* raw){
                    const auto& b=*static_cast<Context*>(raw);
                    b.materials(v,nv,t,nt,nullptr);
                    for(int k=0;k<nv;k++)v[k].add(b.zone->offset);
                    for(int k=0;k<nt;k++)t[k].sector+=b.zone->sectorBase;
                },&ctx);
                GammaShaft::cutting=nullptr;GammaShaft::gate=nullptr;
                GammaCauseway::cutting=nullptr;
                FS.r_close(reader);
                sectors+=count;next+=package.model.get_tris_count();
                bounds.modify(zone.bounds.min);bounds.modify(zone.bounds.max);++w.count;
                Msg("* Gamma region: %s package %d base %d faces %d sector %u count %u",zone.name,zone.package,
                    package.base,package.model.get_tris_count(),zone.sectorBase,count);
            }
            R_ASSERT2(zone.offset.similar(offset,.001f)&&zone.bounds.min.similar(expected.min,.02f)&&
                zone.bounds.max.similar(expected.max,.02f),"Atlas survey does not match installed levels");
        }
        Fvector a{},b{};
        index>>magic>>a.x>>a.y>>a.z>>b.x>>b.y>>b.z;
        R_ASSERT2(index&&magic=="trail"&&_valid(a)&&_valid(b)&&pass,"Invalid crossing");
        while(index>>magic){
            R_ASSERT2(magic=="threshold"&&w.linkCount<World::maxLinks,"Invalid GRU link");
            auto& t=w.links[w.linkCount];
            index>>t.a>>t.b>>t.entry.x>>t.entry.y>>t.entry.z>>t.exit.x>>t.exit.y>>t.exit.z;
            R_ASSERT2(index&&t.a<w.count&&t.b<w.count&&t.a!=t.b&&
                (t.a>=Underpass)!=(t.b>=Underpass)&&_valid(t.entry)&&_valid(t.exit),"Bad GRU endpoints");
            auto contains=[](Fbox bounds,const Fvector& p){bounds.grow(.5f);return bounds.contains(p);};
            R_ASSERT2(contains(w.zones[t.a].bounds,t.entry)&&contains(w.zones[t.b].bounds,t.exit),
                "GRU threshold outside its region");
            ++w.linkCount;
        }
        R_ASSERT2(index.eof()&&w.linkCount,"Missing interior links");
        for(unsigned i=0;i<w.linkCount;++i){
            const auto& t=w.links[i];
            R_ASSERT2((w.approach(t.a,t.entry,t.entry,1)&(1u<<t.b))&&
                (w.approach(t.b,t.exit,t.exit,1)&(1u<<t.a)),"Unreachable GRU link");
        }
        Msg("* Gamma thresholds: %u bidirectional pairs",w.linkCount);
        GammaCauseway::build(data[parts],next,data[0],data[w.zones[Pripyat].package],a,b);
        next+=data[parts].model.get_tris_count();++parts;
        if(w.shaft.flights){
            R_ASSERT(parts==6);
            GammaShaft::build(data[parts],next,w.shaft);
            next+=data[parts].model.get_tris_count();++parts;
        }
        GammaBiome::build(data[parts++],next,data[1],data[5],data[w.zones[Pripyat].package]);
    }
    world=w;
    GammaSpatial::publish(owner,data.release(),parts);
    Msg("* Gamma atlas: faces %d %u sectors %u %u shift %.3f",p.base,h.facecount,w.sectorBase,w.sectors,w.offset.z);
    for(auto& b:{w.zaton,w.jupiter})
        Msg("* Gamma atlas: box %.3f %.3f %.3f %.3f %.3f %.3f",b.min.x,b.min.y,b.min.z,b.max.x,b.max.y,b.max.z);
}
}

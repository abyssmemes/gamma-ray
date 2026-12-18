#include "../../xrCDB/GammaCut.h"
#include "../../xrCDB/GammaPass.h"
#include "../../xrCDB/GammaLand.h"
#include "../xrRender/FProgressive.h"

namespace GammaCutR4 {
// Clipped boundary fragments belong to the most detailed sliding window.
// Only lock progressive visuals that intersect the edit.
struct Fixed : public FProgressive {
    void Render(float) override{FProgressive::Render(1.f);}
};
static std::vector<unsigned> fixed;
struct Range {
    unsigned vb,first,count,ib,start,length;
    std::vector<Fvector> positions;
};
static std::vector<unsigned> shaders;
static std::vector<Range> ranges[2];
std::vector<Fvector> fragments,stairRim,gateRim;
static std::vector<Fvector> boundary[4];
static GammaPass::Edges sides;
static bool pass=false;
static void collect(IReader* data,int alt){
    if(!data->find_chunk(OGF_GCONTAINER))return;
    Range r{};
    r.vb=data->r_u32();r.first=data->r_u32();r.count=data->r_u32();
    r.ib=data->r_u32();r.start=data->r_u32();r.length=data->r_u32();
    if(data->find_chunk(OGF_SWIDATA)){
        data->advance(16);
        if(data->r_u32()){
            r.start+=data->r_u32();
            r.length=data->r_u16()*3;
        }
    }
    ranges[alt].push_back(std::move(r));
}
static void scan(IReader* fs,float dz=0){
    pass=GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel())!=nullptr;
    const float approach[]={-135,-42,-1000,-348};
    const auto* bounds=pass?approach:GammaCut::limits;
    if(shaders.empty())return;
    auto* visuals=fs->open_chunk(fsL_VISUALS);
    for(unsigned i=0;;i++){
        auto* chunk=visuals->open_chunk(i);
        if(!chunk)break;
        ogf_header h{};
        chunk->r_chunk_safe(OGF_HEADER,&h,sizeof h);
        if(std::find(shaders.begin(),shaders.end(),h.shader_id)!=shaders.end()&&
            h.bb.max.x>bounds[0]&&h.bb.min.x<bounds[1]&&
            h.bb.max.z+dz>bounds[2]&&h.bb.min.z+dz<bounds[3]){
            collect(chunk,0);
            if(h.type==MT_PROGRESSIVE)fixed.push_back(i);
            if(auto* fast=chunk->open_chunk(OGF_FASTPATH)){
                collect(fast,1);
                fast->close();
            }
        }
        chunk->close();
    }
    visuals->close();
    Msg("* Gamma R4 cut: %u normal, %u fast ranges",unsigned(ranges[0].size()),unsigned(ranges[1].size()));
    shaders.clear();
}
static void vertices(bool alt,unsigned id,const BYTE* data,unsigned count,unsigned stride){
    for(auto& r:ranges[alt])if(r.vb==id&&stride>=sizeof(Fvector)&&r.first<=count&&r.count<=count-r.first){
        r.positions.resize(r.count);
        for(unsigned i=0;i<r.count;i++)
            memcpy(&r.positions[i],data+(r.first+i)*stride,sizeof(Fvector));
    }
}
// The two approach roads follow the original facets exactly. Divide long
// edges for the curved surface coordinates, without adding a second deck.
static void pavement(Fvector a,Fvector b,Fvector c,int level=0){
    if(level<5&&std::max({_abs(a.z-b.z),_abs(a.z-c.z),_abs(b.z-c.z)})>2){
        Fvector ab,bc,ca;
        ab.add(a,b).mul(.5f);bc.add(b,c).mul(.5f);ca.add(c,a).mul(.5f);
        pavement(a,ab,ca,level+1);pavement(b,bc,ab,level+1);
        pavement(c,ca,bc,level+1);pavement(ab,bc,ca,level+1);
    }else fragments.insert(fragments.end(),{a,b,c});
}
static void indices(bool alt,unsigned id,unsigned short* data,unsigned count){
    unsigned n=0;
    double area=0;
    const auto* road=pass?GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel()):nullptr;
    for(auto& r:ranges[alt])if(r.ib==id&&r.start<=count&&r.length<=count-r.start){
        for(unsigned i=r.start;i+2<r.start+r.length;i+=3){
            auto* f=data+i;
            if(f[0]>=r.positions.size()||f[1]>=r.positions.size()||f[2]>=r.positions.size())continue;
            GammaCut::Slice cut;
            const auto &a=r.positions[f[0]],&b=r.positions[f[1]],&c=r.positions[f[2]];
            if(!cut.split(a,b,c,pass?GammaPass::rect:GammaCut::limits)){
                if(!alt&&road){
                    const float lo=-std::max({a.z,b.z,c.z}),hi=-std::min({a.z,b.z,c.z});
                    if((lo<444&&hi>350)||(lo<998&&hi>888)){
                        float x=road->sample(.5f*(lo+hi)).x;
                        if(std::min({a.x,b.x,c.x})<x+6+hi-lo&&std::max({a.x,b.x,c.x})>x-6-hi+lo){
                            pavement(a,b,c);f[1]=f[2]=f[0];
                        }
                    }
                }
                continue;
            }
            // Keep offsets stable for other visuals sharing these buffers.
            f[1]=f[2]=f[0];n++;
            area+=cut.inside.area();
            if(!alt&&pass)sides.collect(cut.inside);
            else if(!alt)GammaCut::collect(cut.inside,boundary);
            if(!alt)for(const auto& poly:cut.outside)poly.triangles([](Fvector a,Fvector b,Fvector c){
                if(pass)pavement(a,b,c);else fragments.insert(fragments.end(),{a,b,c});
            });
        }
    }
    if(n)Msg("* Gamma R4 cut: %s buffer %d faces %u area %.4f",alt?"fast":"normal",id,n,area);
}
static void finish(bool second=false){
    for(auto& batch:ranges)batch.clear();
    const auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    if(pass){
        if(second){
            auto* verts=GammaSpatial::part(base,1)->model.get_verts();
            R_ASSERT2(sides.stitch(verts,fragments),"Missing Yanov render rim");
            Msg("* Gamma pass: visual rim and fragments %u",unsigned(fragments.size()/3));
            sides=GammaPass::Edges{};
        }
        return;
    }
    if(!GammaLand::shading(base,0))return;
    std::vector<Fvector> rim;
    auto mesh=[&](int i)->const CDB::MODEL&{return GammaSpatial::part(base,i)->model;};
    if(GammaCut::stitch(boundary,mesh,rim)){
        fragments.insert(fragments.end(),rim.begin(),rim.end());
        Msg("* Gamma R4 cut: %u transition triangles",unsigned(rim.size()/3));
    }else{
        Msg("! Gamma R4 cut: missing render boundary, using physical rim");
        unsigned n=0;
        auto* p=GammaLand::border(n);
        fragments.insert(fragments.end(),p,p+n);
    }
    for(auto& edge:boundary)edge.clear();
}
}

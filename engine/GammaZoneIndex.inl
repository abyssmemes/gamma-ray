// Explicit authoring diagnostic. Export metric metadata only, once on
// the game thread, after the graph and server registry have been published.
namespace GammaZoneIndex {
static void survey(){
    static bool written=false;
    if(written)return;
    const auto& registry=ai().alife().objects().objects();
    if(registry.empty())return;
    written=true;
    FILE* out=nullptr;
    if(fopen_s(&out,"gamma-regions.csv","wb")){
        Msg("! Gamma survey: cannot write gamma-regions.csv");return;
    }
    const char* names[]={"zaton","jupiter","pripyat","jupiter_underground","labx8"};
    auto match=[&](LPCSTR name)->LPCSTR{
        for(const char* n:names)if(name&&!xr_strcmp(n,name))return n;
        return nullptr;
    };
    fputs("GRZ1\n",out);
    unsigned bounds=0,links=0,approaches=0;
    Fbox edges[2]{};
    bool present[2]={};
    for(const char* name:names){
        string_path path;
        sprintf_s(path,"%s\\level.cform",name);
        auto* file=FS.r_open("$game_levels$",path);
        if(!file)continue;
        hdrCFORM h{};
        if(file->length()>=sizeof h)file->r(&h,sizeof h);
        FS.r_close(file);
        if(h.version!=CFORM_CURRENT_VERSION||!h.vertcount||!h.facecount)continue;
        for(unsigned k=0;k<2;++k)if(name==names[1+k]){
            edges[k]=h.aabb;present[k]=true;
        }
        const auto& a=h.aabb.min;
        const auto& b=h.aabb.max;
        fprintf(out,"bounds,%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",name,a.x,a.y,a.z,b.x,b.y,b.z);
        ++bounds;
    }
    const auto& graph=ai().game_graph();
    auto link=[&](LPCSTR type,u32 i,u32 j,const Fvector& a,const Fvector& b){
        if(!graph.valid_vertex_id(i)||!graph.valid_vertex_id(j)||!_valid(a)||!_valid(b))return;
        const char* from=match(*graph.header().level(graph.vertex(i)->level_id()).name());
        const char* to=match(*graph.header().level(graph.vertex(j)->level_id()).name());
        if(!from||!to||from==to)return;
        fprintf(out,"%s,%s,%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n",type,from,to,a.x,a.y,a.z,b.x,b.y,b.z);
        ++links;
    };
    for(const auto& entry:registry){
        if(!entry.second)continue;
        auto* gate=smart_cast<CSE_ALifeLevelChanger*>(entry.second);
        if(gate)link("door",gate->m_tGraphID,gate->m_tNextGraphID,gate->o_Position,gate->m_tNextPosition);
    }
    for(u32 i=0;i<graph.header().vertex_count();++i){
        const auto* a=graph.vertex(i);
        // Survey only the two facing fringe bands. Retain candidates
        // on AI ground, not the outermost vertex of a distant backdrop.
        const auto region=match(*graph.header().level(a->level_id()).name());
        for(unsigned k=0;k<2;++k)if(present[k]&&region==names[1+k]){
            const auto& p=a->level_point();
            const auto& box=edges[k];
            if(!_valid(p)||p.x<box.min.x||p.x>box.max.x||p.z<box.min.z||p.z>box.max.z)continue;
            const float gap=k?box.max.z-p.z:p.z-box.min.z;
            if(gap>0.35f*(box.max.z-box.min.z))continue;
            fprintf(out,"approach,%s,%.6f,%.6f,%.6f\n",region,p.x,p.y,p.z);
            ++approaches;
        }
        CGameGraph::const_iterator it,end;
        graph.begin(i,it,end);
        for(;it!=end;++it){
            const auto j=graph.value(i,it);
            if(!graph.valid_vertex_id(j))continue;
            const auto* b=graph.vertex(j);
            if(a->level_id()!=b->level_id())link("graph",i,j,a->level_point(),b->level_point());
        }
    }
    fprintf(out,"end,%u,%u,%u\n",bounds,links,approaches);
    const bool valid=!ferror(out);
    if(fclose(out)||!valid||bounds!=5)Msg("! Gamma survey: incomplete region index");
    else Msg("* Gamma survey: %u bounds %u links",bounds,links);
}
}

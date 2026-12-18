// Authoring-only samples of world-space floor and ceiling heights. A graph
// transition can be in air, under a slab, or in the middle of a lift shaft.
namespace GammaDoorSurvey {
static void run(){
    auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    const auto* atlas=GammaAtlas::current(base);
    R_ASSERT(atlas&&atlas->count==GammaAtlas::capacity);
    auto* out=_fsopen("gamma-door-samples.csv","w",_SH_DENYWR);
    R_ASSERT(out);
    fputs("link,side,zone,x,z,y,ny,material,sector\n",out);
    CDB::COLLIDER ray;ray.ray_options(0);
    for(unsigned k=0;k<atlas->linkCount;++k){
        const auto& t=atlas->links[k];
        for(unsigned side=0;side<2;++side){
            const unsigned id=side?t.b:t.a;
            const auto& zone=atlas->zones[id];
            const auto& model=GammaSpatial::part(base,zone.package)->model;
            auto p=side?t.exit:t.entry;
            const auto* v=model.get_verts();
            const auto* triangles=model.get_tris();
            for(int iz=-48;iz<=48;++iz)for(int ix=-48;ix<=48;++ix){
                Fvector start{p.x+ix*.25f,zone.bounds.max.y+1,p.z+iz*.25f};
                ray.ray_query(&model,start,Fvector{0,-1,0},start.y-zone.bounds.min.y+1);
                for(auto* hit=ray.r_begin();hit!=ray.r_end();++hit){
                    if(!GammaNavigation::solid(u16(hit->material)))continue;
                    const auto& f=triangles[hit->id];
                    Fvector n;n.mknormal(v[f.verts[0]],v[f.verts[1]],v[f.verts[2]]);
                    fprintf(out,"%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%u,%u\n",
                        k,side,id,start.x,start.z,start.y-hit->range,n.y,unsigned(hit->material),unsigned(hit->sector));
                }
            }
        }
    }
    R_ASSERT(!ferror(out));fclose(out);
    Msg("* Gamma doorway: %u portals sampled at 0.25 m",atlas->linkCount);
}
}

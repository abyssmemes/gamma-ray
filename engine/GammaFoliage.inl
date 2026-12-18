namespace GammaAtlasR4 {
static CDetailManager* foliage[GammaAtlas::capacity]{};
static unsigned outside[GammaAtlas::capacity]{};
static unsigned visited=0,detailZone=0;
static unsigned cameraZone(){
    return atlas?atlas->region(Device.vCameraPosition):0;
}
// A Jupiter MT_LOD parent owns the complete tree. Selecting an individual
// MT_TREE could place just the bark, a twig or a detached crown.
template<class Base> struct Planted final : Base {
    void place(dxRender_Visual* resource,Fvector shift){
        this->Copy(resource);
        this->xform.c.add(shift);
        auto& vis=this->vis;
        vis.box.min.add(shift);vis.box.max.add(shift);vis.sphere.P.add(shift);
    }
};
static Fmatrix treePose(dxRender_Visual* part){
    return part->Type==MT_TREE_PM?static_cast<Tree<FTreeVisual_PM>*>(part)->pose():
        static_cast<Tree<FTreeVisual_ST>*>(part)->pose();
}
static void plantTrail(){
    if(!atlas||!groves.empty()||atlas->count<5)return;
    auto* strip=GammaSpatial::part(g_pGameLevel->ObjectSpace.GetStaticModel(),5);
    if(!strip)return;
    std::vector<FLOD*> trees,bushes;
    for(auto* v:resident[1]->visuals){
        if(v->Type!=MT_LOD)continue;
        auto* group=static_cast<FLOD*>(v);
        if(group->children.empty()||!std::all_of(group->children.begin(),group->children.end(),
            [](dxRender_Visual* c){return c->Type==MT_TREE_PM||c->Type==MT_TREE_ST;}))continue;
        // Hanging algae are exported as small tree groups as well. They
        // belong on branches and cables, never planted upright on soil.
        const bool hanging=std::any_of(group->children.begin(),group->children.end(),[](dxRender_Visual* c){
            if(!c->shader||!c->shader->E[0]||!c->shader->E[0]->passes.size())return false;
            auto& pass=c->shader->E[0]->passes[0];
            return pass->T&&!pass->T->empty()&&strstr(pass->T->front().second->cName.c_str(),"trees_tina")!=nullptr;
        });
        if(hanging)continue;
        const float h=v->vis.box.max.y-v->vis.box.min.y;
        if(h>6&&h<21&&group->children.size()>1)trees.push_back(group);
        else if(h>1&&h<3.6f)bushes.push_back(group);
    }
    using Key=std::tuple<ID3D11Buffer*,ID3D11Buffer*,CTexture*,unsigned,unsigned,unsigned>;
    std::map<Key,unsigned> ids;
    bool supported=true;
    if(trees.empty())return;
    const auto* road=GammaPass::road(g_pGameLevel->ObjectSpace.GetStaticModel());
    const auto* grid=strip->model.get_verts();
    const int last=strip->model.get_verts_count()/GammaBiome::columns-1;
    auto lane=[&](float z){
        if(z>-1250.f)return road->sample(-z).x;
        const int row=std::clamp(int((grid[0].z-z)*last/(grid[0].z-grid[last*GammaBiome::columns].z)+.5f),0,last);
        return grid[row*GammaBiome::columns+GammaBiome::mid].x;
    };
    unsigned count=0;
    auto* seeds=GammaBiome::plants(g_pGameLevel->ObjectSpace.GetStaticModel(),count);
    std::map<std::pair<int,int>,unsigned> cells;
    for(unsigned i=0;i<count;i++){
        const auto& seed=seeds[i];
        const auto& p=seed.root;
        auto& pool=seed.shrub&&!bushes.empty()?bushes:trees;
        auto* v=pool[(seed.seed>>8)%pool.size()];
        if(_abs(p.x-lane(p.z))<19.f){
            // Near the track choose a compact model that still fits on
            // bends. The seed and trunk stay at the physics location.
            float best=-FLT_MAX;
            for(unsigned trial=0;trial<24;trial++){
                auto* candidate=pool[((seed.seed>>8)+trial*173u)%pool.size()];
                const auto& box=candidate->vis.box;
                const float radius=(box.max.x-box.min.x)*.59f;
                const float span=.5f*(box.max.z-box.min.z);
                float room=_abs(p.x-lane(p.z))-radius;
                for(float delta:{-span,span})room=std::min(room,_abs(p.x-lane(p.z+delta))-radius);
                if(room>best){best=room;v=candidate;}
                if(room>(p.z>-1250.f?3.4f:1.8f))break;
            }
        }
        auto key=std::make_pair(int(floorf(p.x/24)),int(floorf(p.z/24)));
        auto slot=cells.emplace(key,unsigned(groves.size()));
        if(slot.second){groves.emplace_back();groves.back().bounds.invalidate();}
        const unsigned cellID=slot.first->second;
        auto& cell=groves[cellID];
        // The original mesh origin may be anywhere inside its bounds.
        // A full span on either side remains conservative without a clone.
        Fvector span;span.sub(v->vis.box.max,v->vis.box.min);
        cell.bounds.modify(Fvector{p.x-span.x,p.y-.18f,p.z-span.z});
        cell.bounds.modify(Fvector{p.x+span.x,p.y+span.y,p.z+span.z});
        float range=.63f+.37f*float(seed.seed&255u)/255.f;
        const auto& box=v->vis.box;
        Fvector center;box.getcenter(center);
        const auto pivot=treePose(v->children.front()).c;
        if(pivot.x>=box.min.x&&pivot.x<=box.max.x&&pivot.z>=box.min.z&&pivot.z<=box.max.z)center=pivot;
        Fvector shift;shift.sub(p,center);shift.y=p.y-box.min.y-.18f;
        Fvector sphere;sphere.add(v->vis.sphere.P,shift);
        bool leader=true;
        for(auto* child:v->children){
            cell.items.push_back({child,nullptr,p,shift,seed.shrub,range});
            if(seed.shrub)continue;
            auto* m=static_cast<FTreeVisual*>(child);
            if(m->rm_geom->vb_stride!=32||!m->shader||!m->shader->E[0]||
                !m->shader->E[0]->passes.size()){supported=false;continue;}
            auto& pass=m->shader->E[0]->passes[0];
            if(!pass->T||pass->T->empty()){supported=false;continue;}
            auto* tex=pass->T->front().second._get();
            unsigned start=m->iBase,n=m->dwPrimitives*3;
            if(child->Type==MT_TREE_PM){
                auto* pm=static_cast<Tree<FTreeVisual_PM>*>(child);
                start+=pm->firstIndex;n=pm->indexCount;
            }
            if(!tex||!n){supported=false;continue;}
            Key key{m->p_rm_Vertices,m->p_rm_Indices,tex,start,n,m->vBase};
            const auto slot=ids.emplace(key,unsigned(batches.size()));
            if(slot.second)batches.push_back({m->p_rm_Vertices,m->p_rm_Indices,tex,start,n,m->vBase,0});
            const unsigned batch=slot.first->second;
            ++batches[batch].count;
            auto pose=treePose(child);pose.c.add(shift);
            stems.push_back({{pose.i.x,pose.i.y,pose.i.z,0},{pose.j.x,pose.j.y,pose.j.z,0},
                {pose.k.x,pose.k.y,pose.k.z,0},{pose.c.x,pose.c.y,pose.c.z,p.y},
                {sphere.x,sphere.y,sphere.z,v->vis.sphere.R+1.f},batch,0,unsigned(leader),cellID});
            leader=false;
        }
    }
    if(!supported){batches.clear();stems.clear();Msg("! Gamma canopy: unsupported source, using native groups");}
    Msg("* Gamma stands: %u complete tree sources, %u bushes, %u mesh batches",unsigned(trees.size()),unsigned(bushes.size()),unsigned(batches.size()));
    foliageStats.placed=count;
    Msg("* Gamma trail: %u native vegetation instances in %u cells",count,unsigned(groves.size()));
}
// Anchor the layer to the surveyed grade, so raising the camera reveals
// lowland mist below it. Keep different vertical datums for the two roads.
Fvector4 lowMist(){
    const auto& p=Device.vCameraPosition;
    Fvector4 none{};none.set(0,0,0,0);
    if(!atlas||atlas->count<GammaAtlas::capacity||!g_pGameLevel||!g_pGamePersistent)return none;
    const auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    const auto& env=*g_pGamePersistent->Environment().CurrentEnv;
    const float weather=.0017f+.0036f*std::clamp(env.rain_density,0.f,1.f)+
        .004f*std::clamp(env.lowland_fog_density,0.f,1.f);
    auto feather=[](float t){t=std::clamp(t,0.f,1.f);return t*t*(3.f-2*t);};
    float h=0,slope=0,density=0;
    const float z=-p.z;
    if(z>395&&z<912){
        const auto* road=GammaPass::road(base);
        if(!road)return none;
        const auto knot=road->sample(z);
        h=knot.y;slope=(road->sample(z-16).y-road->sample(z+16).y)/32.f;
        density=feather((z-395)/75)*feather((912-z)/75)*feather((115-_abs(knot.x-p.x))/75);
    }else if(z>1860&&z<2730){
        const auto* strip=GammaSpatial::part(base,5);
        if(!strip)return none;
        const auto& m=strip->model;
        const int last=m.get_verts_count()/GammaBiome::columns-1;
        auto floor=[&](int row){return m.get_verts()[row*GammaBiome::columns+GammaBiome::mid];};
        auto sample=[&](float south){
            const float r=std::clamp((south+floor(0).z)*last/(floor(0).z-floor(last).z),0.f,float(last));
            int i=std::min(int(r),last-1);
            return floor(i).y+(r-i)*(floor(i+1).y-floor(i).y);
        };
        h=sample(z);slope=std::clamp((sample(z-40)-sample(z+40))/80.f,-.06f,.06f);
        density=feather((z-1860)/155)*feather((2730-z)/135)*feather((630-_abs(p.x))/260);
    }
    return {h+.95f,slope,density*weather,Device.fTimeGlobal*.17f};
}
bool sheltered(){
    return atlas&&(atlas->shaft.contains(Device.vCameraPosition)||cameraZone()>=GammaAtlas::Underpass);
}
void mountDetails(CRender& r){
    if(!active||!atlas||!r.Details)return;
    foliage[0]=r.Details;detailZone=0;
    plantTrail();
    for(unsigned region=0;region<atlas->count;region++){
        const auto& zone=atlas->zones[region];
        float maximum=-1;
        for(unsigned i=zone.sectorBase;i<zone.sectorBase+zone.sectors;i++){
            auto* root=static_cast<CSector*>(r.Sectors[i])->root();
            if(!root)continue;
            float size=root->vis.box.getvolume();
            if(size>maximum){maximum=size;outside[region]=i;}
        }
        if(!region||region>=GammaAtlas::Underpass)continue;
        string_path path;sprintf_s(path,"%s\\level.details",zone.name);
        if(!FS.exist("$game_levels$",path))continue;
        foliage[region]=xr_new<CDetailManager>();
        foliage[region]->Load();
    }
    if(foliage[1])Msg("* Gamma atlas: foliage %u %u exterior %u %u",unsigned(r.Details->objects.size()),unsigned(foliage[1]->objects.size()),outside[0],outside[1]);
}
// Keep just the nearest landings lit. Anchor lamps to the building even
// when the active sector changes halfway through the shaft.
static ref_light stairLamps[4];
static void stairLight(CRender& r){
    const auto& s=atlas->shaft;
    if(!s.flights)return;
    const auto& eye=Device.vCameraPosition;
    const float dy=(s.top-s.bottom)/s.flights;
    const int first=int(floorf((s.top-eye.y+2.25f)/dy))-1;
    for(int i=0;i<4;i++){
        auto& lamp=stairLamps[i];
        const int k=first+i;
        const bool nearDoor=_abs(eye.x-s.x)<8&&eye.z>s.z-7&&eye.z<s.z+s.depth+3;
        if(!nearDoor||k<0||k>int(s.flights)){
            if(lamp)lamp->set_active(false);
            continue;
        }
        if(!lamp){
            lamp=r.light_create();
            lamp->set_type(IRender_Light::POINT);lamp->set_shadow(false);lamp->set_range(5.7f);
        }
        Fvector anchor{s.x,s.top+2.25f-dy*k,s.z+(k%2?s.depth-1.f:1.f)};
        lamp->set_position(anchor);
        if(k%4==0)lamp->set_color(1.75f,1.05f,.56f);else lamp->set_color(.62f,.93f,.99f);
        lamp->set_active(true);
    }
}
static float nativeRadius(){return indirect?nearRange:193.f;}
static void activate(Grove::Entry& item,Grove& cell){
    if(item.plant)return;
    auto* v=item.source;
    if(v->Type==MT_TREE_PM){
        auto* plant=xr_new<Planted<FTreeVisual_PM>>();plant->place(v,item.shift);item.plant=plant;
    }else{
        auto* plant=xr_new<Planted<FTreeVisual_ST>>();plant->place(v,item.shift);item.plant=plant;
    }
    ++cell.live;++foliageStats.live;++foliageStats.built;
    foliageStats.peak=std::max(foliageStats.peak,foliageStats.live);
}
static void pageGroves(){
    if(groves.empty()||foliageStats.stamp==Device.dwFrame)return;
    foliageStats.stamp=Device.dwFrame;
    const auto pressure=stream?stream->monitor.policy.level:0;
    nearRange=92.f;
    const auto eye=Device.vCameraPosition;
    Fvector ahead=eye;
    if(stream){
        const auto& m=stream->motion;
        ahead.x+=m.vx*m.lead();ahead.z+=m.vz*m.lead();
    }
    const bool outdoor=!sheltered();
    const float radius=nativeRadius();
    const float margin=pressure?6.f:15.f;
    const float radius2=(radius+margin)*(radius+margin);
    static GammaStreaming::ViewCache cone;
    updateCone(cone);
    unsigned warm=pressure?16:36,retire=pressure?132:72;
    for(auto& cell:groves){
        auto distance=[&](const Fvector& p){
            const auto& b=cell.bounds;
            float dx=p.x-std::clamp(p.x,b.min.x,b.max.x),dz=p.z-std::clamp(p.z,b.min.z,b.max.z);
            return dx*dx+dz*dz;
        };
        Fvector c;float rad;cell.bounds.getsphere(c,rad);
        const bool facing=cone.warm(c.x-eye.x,c.y-eye.y,c.z-eye.z,rad);
        if(outdoor&&((facing&&distance(eye)<=radius2)||distance(ahead)<=48.f*48.f)){
            cell.last=Device.dwFrame;
            if(!warm||cell.live==cell.items.size())continue;
            for(auto& item:cell.items){
                if(item.plant||(indirect&&!item.shrub))continue;
                const float reach=(item.shrub?90.f:radius)*item.range+margin;
                if(std::min(eye.distance_to_sqr(item.root),ahead.distance_to_sqr(item.root))>reach*reach)continue;
                activate(item,cell);
                if(!--warm)break;
            }
        }else if(cell.live&&retire&&Device.dwFrame-cell.last>(pressure?15u:66u)){
            for(auto& item:cell.items)if(item.plant){
                item.plant->Release();xr_delete(item.plant);
                --cell.live;--foliageStats.live;++foliageStats.retired;
                if(!--retire)break;
            }
        }
    }
}
void selectDetails(CRender& r){
    if(!atlas||!r.Details)return;
    stairLight(r);
    const unsigned zone=cameraZone();
    if(stream)stream->update(*atlas,zone);
    if(meshes)meshes->update(zone);
    if(shadows)shadows->update(zone);
    pageGroves();
    const unsigned next=foliage[zone]?zone:0;
    if(next==detailZone)return;
    r.Details->WaitAsync();r.Details=foliage[next];detailZone=next;
    Msg("* Gamma atlas: details %s",next==0?"Zaton":next==1?"Jupiter":atlas->zones[next].name);
}
void unloadDetails(CRender& r){
    for(auto& lamp:stairLamps)if(lamp){lamp->set_active(false);lamp.destroy();}
    if(foliage[0]){
        if(r.Details)r.Details->WaitAsync();
        r.Details=foliage[0];foliage[0]=nullptr;
        for(auto*& item:foliage)if(item){
            item->WaitAsync();item->Unload();xr_delete(item);
        }
    }
    detailZone=0;visited=0;
}
bool sunRegion(unsigned sector){
    if(!atlas)return true;
    const auto& zone=atlas->zones[cameraZone()];
    return sector>=zone.sectorBase&&sector<zone.sectorBase+zone.sectors;
}
void visible(CRender& r){
    if(!atlas||!r.pLastSector)return;
    const unsigned region=cameraZone();
    if(!(visited&(1u<<region))){
        unsigned id=r.translateSector(r.pLastSector);
        if(sunRegion(id)){
            visited|=1u<<region;
            Msg("* Gamma atlas: camera %u sector %u",region,id);
        }
    }
    if(region>=GammaAtlas::Underpass||r.pLastSector!=r.Sectors[outside[region]])return;
    if(!groves.empty()){
        const auto& eye=Device.vCameraPosition;
        const float radius=nativeRadius();
        r.set_Frustum(&r.ViewBase);
        for(auto& cell:groves){
            const auto& b=cell.bounds;
            float dx=eye.x-std::clamp(eye.x,b.min.x,b.max.x);
            float dz=eye.z-std::clamp(eye.z,b.min.z,b.max.z);
            u32 mask=r.ViewBase.getMask();
            if(dx*dx+dz*dz>radius*radius||!r.ViewBase.testAABB(&b.min.x,mask))continue;
            cell.last=Device.dwFrame;
            for(auto& item:cell.items){
                if(indirect&&!item.shrub)continue;
                const float dist=eye.distance_to_sqr(item.root);
                const float limit=item.shrub?90.f*item.range:radius*item.range;
                if(dist>limit*limit)continue;
                if(!item.plant){activate(item,cell);++foliageStats.demand;}
                u32 plantMask=mask;
                if(!plantMask||r.ViewBase.testAABB(&item.plant->vis.box.min.x,plantMask))r.add_Geometry(item.plant);
            }
        }
    }
    for(unsigned i=0;i<atlas->count&&i<GammaAtlas::Underpass;++i){
        if(i==region)continue;
        auto* neighbour=static_cast<CSector*>(r.Sectors[outside[i]])->root();
        u32 mask=r.ViewBase.getMask();
        if(neighbour&&r.ViewBase.testAABB(&neighbour->vis.box.min.x,mask)){
            r.set_Frustum(&r.ViewBase);r.add_Geometry(neighbour);
        }
    }
}
}
float GammaDetailShift(CDetailManager* current,LPCSTR& level){
    using namespace GammaAtlasR4;
    if(atlas)for(unsigned i=1;i<atlas->count;++i)if(current==foliage[i]){
        level=atlas->zones[i].name;
        return atlas->zones[i].offset.z;
    }
    return 0;
}

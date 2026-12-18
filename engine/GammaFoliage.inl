namespace GammaAtlasR4 {
static CDetailManager* foliage[GammaAtlas::capacity]{};
static unsigned outside[GammaAtlas::capacity]{};
static unsigned visited=0,detailZone=0;
static unsigned cameraZone(){
    return atlas?atlas->region(Device.vCameraPosition):0;
}
// Instance native vegetation only while the source level resources exist.
// Materials, index buffers, tree wind and slide windows stay shared with R4.
template<class Base> struct Planted final : Base {
    void place(dxRender_Visual* resource,Fvector foot){
        this->Copy(resource);
        auto& vis=this->vis;
        Fvector center;center.lerp(vis.box.min,vis.box.max,.5f);
        Fvector shift;shift.sub(foot,center);
        shift.y=foot.y-vis.box.min.y-.18f;
        this->xform.c.add(shift);
        vis.box.min.add(shift);vis.box.max.add(shift);vis.sphere.P.add(shift);
    }
};
static void plantTrail(){
    if(!atlas||!canopy.empty()||atlas->count<5)return;
    auto* strip=GammaSpatial::part(g_pGameLevel->ObjectSpace.GetStaticModel(),5);
    if(!strip)return;
    std::vector<dxRender_Visual*> trees,bushes;
    for(auto* v:resident[1]->visuals){
        if(v->Type!=MT_TREE_PM&&v->Type!=MT_TREE_ST)continue;
        const auto& box=v->vis.box;
        float h=box.max.y-box.min.y;
        if(h>6&&h<21)trees.push_back(v);
        else if(h>1&&h<3.6f)bushes.push_back(v);
    }
    if(trees.empty())return;
    const auto* pts=strip->model.get_verts();
    const int rows=int(strip->model.get_verts_count()/65);
    unsigned seed=949;
    auto roll=[&](){seed=seed*1664525+1013904223;return seed>>8;};
    for(int r=2;r<rows-1;r+=2){
        for(int sign:{-1,1})for(int bank=0;bank<3;++bank){
            const int idx=r*65+32+sign*(2+bank*9+int(roll()%9));
            Fvector p;p.lerp(pts[idx],pts[idx+65],float(roll()%100)/100.f);
            if(_abs(p.x-pts[r*65+32].x)<5)continue;
            const bool fen=sinf(p.z*.027f+p.x*.053f)>.33f;
            if(fen&&roll()%4)continue;
            auto& pool=!bushes.empty()&&(fen||roll()%3==0)?bushes:trees;
            auto* v=pool[roll()%pool.size()];
            // A compound bush may have its pivot well outside its canopy.
            // Keep its entire footprint clear of the bending walking corridor.
            const auto& box=v->vis.box;
            const float rx=.5f*(box.max.x-box.min.x),rz=.5f*(box.max.z-box.min.z);
            bool clear=true;
            const int span=int(ceilf(rz))+1;
            for(int j=std::max(0,r-span);j<=std::min(rows-1,r+span);++j)
                if(_abs(pts[j*65+32].x-p.x)<rx+2.6f){clear=false;break;}
            if(!clear)continue;
            if(v->Type==MT_TREE_PM){
                auto* plant=xr_new<Planted<FTreeVisual_PM>>();plant->place(v,p);canopy.push_back(plant);
            }else{
                auto* plant=xr_new<Planted<FTreeVisual_ST>>();plant->place(v,p);canopy.push_back(plant);
            }
        }
    }
    Msg("* Gamma trail: %u native vegetation instances",unsigned(canopy.size()));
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
void selectDetails(CRender& r){
    if(!atlas||!r.Details)return;
    stairLight(r);
    const unsigned zone=cameraZone();
    if(stream)stream->update(*atlas,zone);
    if(meshes)meshes->update(zone);
    if(shadows)shadows->update(zone);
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
    if(!canopy.empty()&&Device.vCameraPosition.z<-1350&&Device.vCameraPosition.z>-3150){
        r.set_Frustum(&r.ViewBase);
        for(auto* plant:canopy){
            const auto& bounds=plant->vis.box;
            u32 mask=r.ViewBase.getMask();
            if(r.ViewBase.testAABB(&bounds.min.x,mask))r.add_Geometry(plant);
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

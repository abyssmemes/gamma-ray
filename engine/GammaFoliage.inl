namespace GammaAtlasR4 {
static CDetailManager* other=nullptr;
static bool south=false;
static float detailShift=0;
static float boundary=0;
static unsigned outside[2]{};
static unsigned visited=0;

void mountDetails(CRender& r){
    if(!active)return;
    const auto* w=GammaAtlas::current(g_pGameLevel->ObjectSpace.GetStaticModel());
    if(!w)return;
    boundary=(w->zaton.min.z+w->jupiter.max.z)*.5f;
    detailShift=w->offset.z;
    for(unsigned region=0;region<2;region++){
        float maximum=-1;
        for(unsigned i=region?active:0;i<(region?r.Sectors.size():active);i++){
            float size=static_cast<CSector*>(r.Sectors[i])->root()->vis.box.getvolume();
            if(size>maximum){maximum=size;outside[region]=i;}
        }
    }
    if(!FS.exist("$game_levels$","jupiter\\level.details"))return;
    other=xr_new<CDetailManager>();
    other->Load();
    Msg("* Gamma atlas: foliage %u %u exterior %u %u",unsigned(r.Details->objects.size()),unsigned(other->objects.size()),outside[0],outside[1]);
}
void selectDetails(CRender& r){
    if(!other||!r.Details)return;
    const bool next=Device.vCameraPosition.z<boundary;
    if(next==south)return;
    r.Details->WaitAsync();
    std::swap(r.Details,other);
    south=next;
    Msg("* Gamma atlas: details %s",south?"Jupiter":"Zaton");
}
void unloadDetails(CRender& r){
    if(other){
        r.Details->WaitAsync();other->WaitAsync();
        other->Unload();xr_delete(other);
    }
    south=false;visited=0;
}
bool sunRegion(unsigned sector){
    return !active||(sector>=active)==(Device.vCameraPosition.z<boundary);
}
void visible(CRender& r){
    if(!active||!r.pLastSector)return;
    const unsigned region=Device.vCameraPosition.z<boundary;
    if(!(visited&(1u<<region))){
        unsigned id=r.translateSector(r.pLastSector);
        if((id>=active)==bool(region)){
            visited|=1u<<region;
            Msg("* Gamma atlas: camera %u sector %u",region,id);
        }
    }
    // Outdoor roots are neighbours, even though neither source has a portal
    // to the other. Keep indoor visibility on the original portal traversal.
    if(r.pLastSector!=r.Sectors[outside[region]])return;
    auto* neighbour=static_cast<CSector*>(r.Sectors[outside[1-region]])->root();
    u32 mask=r.ViewBase.getMask();
    if(r.ViewBase.testAABB(&neighbour->vis.box.min.x,mask)){
        r.set_Frustum(&r.ViewBase);
        r.add_Geometry(neighbour);
    }
}
}
float GammaDetailShift(CDetailManager* current){
    return current==GammaAtlasR4::other?GammaAtlasR4::detailShift:0;
}

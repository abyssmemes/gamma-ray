#include "../../xrCDB/GammaSpatial.h"
#include "../../xrEngine/IGame_Level.h"

namespace GammaPortals {
// Preserve R4's sector ownership. Both endpoints reference the same CPortal;
// CRender::level_Unload destroys sectors and portals through their virtual bases.
struct Sector : CSector {
    void connect(CPortal* portal){m_portals.push_back(portal);}
};
struct Interior : Sector {
    // GRP2 surfaces are submitted by GammaDraw. Existing sun and visibility
    // passes still need a valid hierarchy and a local bounding volume.
    FHierrarhyVisual hierarchy;
    explicit Interior(const GammaSpatial::Room& r){
        r_marker=0xffffffff;
        hierarchy.Type=MT_HIERRARHY;
        hierarchy.bDontDelete=TRUE;
        auto& vis=hierarchy.vis;
        vis.box.invalidate();
        for(int i=0;i<2;i++){
            Fvector points[4];r.opening(i,points);
            for(auto& p:points)vis.box.modify(p);
        }
        vis.box.getsphere(vis.sphere.P,vis.sphere.R);
        m_root=&hierarchy;
    }
};
static void install(CRender& render,CDB::Collector& collector,CDB::MODEL* model){
    const auto* r=GammaSpatial::room(model);
    if(!r||r->outside>=int(render.Sectors.size())||render.Sectors.size()>=65535)return;
    auto* outside=static_cast<Sector*>(render.Sectors[r->outside]);
    auto* inside=xr_new<Interior>(*r);
    GammaSpatial::bindRoom(model,int(render.Sectors.size()),int(render.Portals.size()));
    render.Sectors.push_back(inside);
    for(int i=0;i<4;i++){
        Fvector v[4];r->opening(i,v);
        auto* p=xr_new<CPortal>();
        p->Setup(v,4,inside,outside);
        p->bDualRender=FALSE;
        const auto number=render.Portals.size();
        render.Portals.push_back(p);
        inside->connect(p);
        outside->connect(p);
        collector.add_face_D(v[0],v[1],v[2],number);
        collector.add_face_D(v[0],v[2],v[3],number);
    }
    Msg("* Gamma room: outdoor %d, gallery %d, portals %d..%d",
        r->outside,r->inside,r->firstPortal,r->firstPortal+3);
}

void observe(CRender& render){
    if(!g_pGameLevel)return;
    auto* r=GammaSpatial::room(g_pGameLevel->ObjectSpace.GetStaticModel());
    if(!r||r->inside<0)return;
    auto* inside=static_cast<CSector*>(render.Sectors[r->inside]);
    auto* outside=static_cast<CSector*>(render.Sectors[r->outside]);
    unsigned bits=(render.pLastSector==inside?4u:render.pLastSector==outside?8u:0u);
    if(outside->r_marker==PortalTraverser.i_marker)bits|=1;
    if(inside->r_marker==PortalTraverser.i_marker)bits|=2;
    for(int i=0;i<4;i++){
        auto* portal=static_cast<CPortal*>(render.Portals[r->firstPortal+i]);
        if(portal->marker==PortalTraverser.i_marker)bits|=16u<<i;
    }
    GammaSpatial::recordView(bits);
}
}

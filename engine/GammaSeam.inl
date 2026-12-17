#include "../xrCDB/GammaSpatial.h"
#include "../xrCDB/frustum.h"
#include "../xrSound/GammaOcclusion.h"
#include "GammaTerrainWalk.inl"

namespace GammaSeam {
// Exercise the same xrSound routine used for emitters, with no audio device.
static bool testSoundPath(CDB::COLLIDER& query,CDB::MODEL* model,const GammaSpatial::Room& r){
    using GammaAudio::Hit;
    Fvector cache[3]{};
    auto cast=[&](const Fvector& origin,const Fvector& direction,float length){
        return GammaAudio::obstruction(query,model,origin,direction,length,cache);
    };
    auto source=r.world(.15f,r.floorY+1.4f,(r.start+r.end)*.5f);
    const Fvector up{0,1,0};
    if(cast(source,up,3)!=Hit::Geometry || cast(source,up,3)!=Hit::Cached ||
       cast(source,up,.5f)!=Hit::Clear)return false;
    for(float sign:{-1.f,1.f}){
        const Fvector across{r.dz*sign,0,-r.dx*sign};
        auto origin=r.world(0,(r.floorY+r.sill)*.5f,(r.windowStart+r.windowEnd)*.5f);
        const float range=r.width+1.f;
        if(cast(origin,across,range)!=Hit::Geometry || cast(origin,across,range)!=Hit::Cached)return false;
        origin.y=(r.sill+r.lintel)*.5f;
        if(cast(origin,across,range)!=Hit::Clear)return false;
    }
    return true;
}
static bool enabled(){static const bool s=strstr(Core.Params,"-gamma_seam")!=nullptr;return s;}
struct Walk {
    CObject* actor=nullptr;
    IGame_Level* level=nullptr;
    FILE* trace=nullptr;
    bool done=false,lower=false,capture=false,captured=false;
    int side=0,ticks=0,packageFaces=0;
    ~Walk(){if(trace)fclose(trace);}
    void stop(const char* reason){
        if(reason)Msg("! Gamma seam: %s",reason);
        if(trace){fclose(trace);trace=nullptr;}
        done=true;
    }
    void update(CObject* player,bool smoke){
        if(done)return;
        auto& space=g_pGameLevel->ObjectSpace;
        auto* base=space.GetStaticModel();
        const auto* first=GammaSpatial::part(base,0);
        if(!first){stop("missing packages");return;}
        const auto* room=GammaSpatial::room(base);
        if(!room||room->inside<0){stop("missing gallery sector");return;}
        if(!actor){
            if(!GammaSpatial::independentStorage(base)){stop("invalid package ownership");return;}
            for(int i=0;i<3;i++){
                const auto* part=GammaSpatial::part(base,i);
                packageFaces+=part->model.get_tris_count();
                auto zero=GammaSpatial::resolve(base,part->base);
                auto other=GammaSpatial::resolve(base,GammaSpatial::part(base,(i+1)%3)->base);
                if(zero.local!=0 || other.local!=0 || zero.sharesMesh(other) ||
                   !zero.sharesMesh(GammaSpatial::resolve(base,part->base+1))){
                    stop("ambiguous local face");return;
                }
            }
            lower=strstr(Core.Params,"-gamma_lower")!=nullptr;
            side=strstr(Core.Params,"-gamma_left")?DIK_A:strstr(Core.Params,"-gamma_right")?DIK_D:0;
            trace=_fsopen("gamma-seam.csv","w",_SH_DENYWR);
            if(!trace){stop("trace creation failed");return;}
            fprintf(trace,"tick,actor,x,y,z,s,lateral,cameraY,package,surface,ceiling,boxMask,visible,sector,draws,occlusion,cameraS,cameraU,cameraSector,exterior,interior,view,probes,terrainFaces,packageFaces,floorId,localFace,contacts,cached\n");
            actor=player;level=g_pGameLevel;
            Fmatrix pose=player->XFORM();
            pose.c.set(255.703f,lower?20.63f:24.28f,549.f);
            player->ForceTransform(pose);
            return;
        }
        if(player!=actor||level!=g_pGameLevel){stop("player or world replaced");return;}
        ++ticks;
        const auto& p=actor->Position();
        const float s=room->along(p),u=room->lateral(p);
        const auto& camera=Device.vCameraPosition;
        const float cameraS=room->along(camera),cameraU=room->lateral(camera);
        auto* detected=Render->detectSector(camera);
        int cameraSector=detected==Render->getSector(room->inside)?room->inside:
            detected==Render->getSector(room->outside)?room->outside:-1;
        const unsigned view=GammaSpatial::lastView();
        capture=smoke && !captured && (lower?cameraS>6.f:ticks>=85);
        auto package=[&](int face){return GammaSpatial::resolve(base,face).package;};
        Fvector origin=p;origin.y+=1.2f;
        collide::rq_result hit{};
        int which=-1,sector=-1,floorId=-1,localFace=-1;
        float y=-100,ceiling=-100;
        if(space.RayPick(origin,Fvector{0,-1,0},3,collide::rqtStatic,hit,nullptr)){
            auto ref=GammaSpatial::resolve(base,hit.element);
            if(!ref.model){stop("unresolved floor");return;}
            y=origin.y-hit.range;which=ref.package;
            floorId=hit.element;localFace=ref.local;
            sector=ref.triangle()->sector;
        }
        if(space.RayPick(origin,Fvector{0,1,0},5,collide::rqtStatic,hit,nullptr)&&package(hit.element)>=0)
            ceiling=origin.y+hit.range;
        CDB::COLLIDER query;
        auto mask=[&](){
            int result=0;
            for(auto* r=query.r_begin();r!=query.r_end();++r){
                int part=package(r->id);
                if(part>=0)result|=1<<part;
            }
            return result;
        };
        query.box_options(CDB::OPT_FULL_TEST);
        query.box_query(base,p,Fvector{.46f,.45f,.46f});
        int box=mask(),visible=0,occlusion=-1;
        if(smoke && ticks%20==1){
            CFrustum f;f.CreateFromMatrix(Device.mFullTransform,FRUSTUM_P_ALL);
            for(int i=0;i<3;++i){
                query.frustum_query(&GammaSpatial::part(base,i)->model,f);
                if(query.r_count())visible|=1<<i;
            }
            // Check local face vertices against the collider result above this actor.
            Fvector listener{p.x,22.f,p.z};
            query.ray_options(CDB::OPT_ONLYNEAREST);
            query.ray_query(base,listener,Fvector{0,1,0},3.f);
            if(query.r_count() && package(query.r_begin()->id)>=0){
                auto* r=query.r_begin();
                auto ref=GammaSpatial::resolve(base,r->id);
                const auto& tri=*ref.triangle();
                bool matched=fabs(r->range-(room->ceiling-listener.y))<.002f;
                for(int k=0;k<3;k++)matched&=r->verts[k].similar(ref.vertices()[tri.verts[k]]);
                query.ray_query(base,listener,Fvector{-.28f,0,-.96f},.8f);
                occlusion=matched&&!query.r_count()&&testSoundPath(query,base,*room)?1:0;
            }else occlusion=0;
        }
        const unsigned support=GammaSpatial::supportMask();
        fprintf(trace,"%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%.4f,%.4f,%d,%d,%d,%u,%d,%.5f,%.5f,%d,%d,%d,%u,%u,%d,%d,%d,%d,%u,%u\n",
            Device.dwFrame,unsigned(actor->ID()),p.x,p.y,p.z,s,u,camera.y,which,y,ceiling,box,visible,sector,GammaSpatial::draws(),occlusion,
            cameraS,cameraU,cameraSector,room->outside,room->inside,view,room->probes,
            base->get_tris_count(),packageFaces,floorId,localFace,support&7u,(support>>3)&7u);
        if(ticks%60==0)fflush(trace);
        if(!smoke){
            char text[192];
            sprintf_s(text,"GAMMA-RAY   /   SEAM 02\nSpan %d / 3    %s    %.2f m\nFloor %.2f    Sector %d    Box %d\nCamera %d    Portals %X",
                which+1,cameraSector==room->inside?"Gallery":p.y>23.8f?"Deck":"Outside",s,y,sector,box,cameraSector,view>>4);
            auto* d=ImGui::GetForegroundDrawList();
            d->AddRectFilled(ImVec2(20,20),ImVec2(341,98),IM_COL32(14,31,34,226),6);
            d->AddText(ImVec2(34,33),IM_COL32(255,189,114,255),text);
            return;
        }
        if(ticks<=20)return;
        if(s>=11.f||ticks>=2300||p.y<19.f){
            level->IR_OnKeyboardRelease(DIK_W);
            if(side)level->IR_OnKeyboardRelease(side);
            stop(nullptr);return;
        }
        if(ticks==21)level->IR_OnKeyboardPress(DIK_W);
        level->IR_OnKeyboardHold(DIK_W);
        if(side){
            if(s>=3.f&&s<5.f){
                if(!strafing)level->IR_OnKeyboardPress(side);
                level->IR_OnKeyboardHold(side);strafing=true;
            }else if(strafing){level->IR_OnKeyboardRelease(side);strafing=false;}
        }
    }
    bool strafing=false;
};
static Walk& walk(){static Walk w;return w;}
}
void GammaCaptureSeam(){
    GammaZoneTour::capture();
    if(GammaPassWalk::enabled()&&GammaPassWalk::walk().capture&&strstr(Core.Params,"-gamma_capture")){
        GammaPassWalk::walk().capture=false;
        Render->Screenshot(IRender_interface::SM_NORMAL,"yanov");
    }
    if(GammaAtlasWalk::enabled()&&GammaAtlasWalk::tour().capture&&strstr(Core.Params,"-gamma_capture")){
        GammaAtlasWalk::tour().capture=false;
        Render->Screenshot(IRender_interface::SM_NORMAL,"atlas");
    }
    if(GammaTerrain::enabled()&&GammaTerrain::walk().capture&&strstr(Core.Params,"-gamma_capture")){
        GammaTerrain::walk().capture=false;
        ++GammaTerrain::walk().shots;
        Render->Screenshot(IRender_interface::SM_NORMAL,"terrain");
    }
    if(GammaSeam::enabled()&&GammaSeam::walk().capture&&strstr(Core.Params,"-gamma_capture")){
        GammaSeam::walk().captured=true;
        Render->Screenshot(IRender_interface::SM_NORMAL,"bridge");
    }
}

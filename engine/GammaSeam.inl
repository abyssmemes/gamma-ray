#include "../xrCDB/GammaSpatial.h"
#include "../xrCDB/frustum.h"

namespace GammaSeam {
static bool enabled(){static const bool s=strstr(Core.Params,"-gamma_seam")!=nullptr;return s;}
struct Walk {
    CObject* actor=nullptr;
    IGame_Level* level=nullptr;
    FILE* trace=nullptr;
    bool done=false,lower=false;
    int side=0,ticks=0;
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
        if(!actor){
            lower=strstr(Core.Params,"-gamma_lower")!=nullptr;
            side=strstr(Core.Params,"-gamma_left")?DIK_A:strstr(Core.Params,"-gamma_right")?DIK_D:0;
            trace=_fsopen("gamma-seam.csv","w",_SH_DENYWR);
            if(!trace){stop("trace creation failed");return;}
            fprintf(trace,"tick,actor,x,y,z,s,lateral,cameraY,package,surface,ceiling,boxMask,visible,sector,draws,occlusion\n");
            actor=player;level=g_pGameLevel;
            Fmatrix pose=player->XFORM();
            pose.c.set(255.703f,lower?20.63f:24.28f,549.f);
            player->ForceTransform(pose);
            return;
        }
        if(player!=actor||level!=g_pGameLevel){stop("player or world replaced");return;}
        ++ticks;
        const auto& p=actor->Position();
        float s=-.28f*(p.x-255.703f)-.96f*(p.z-549.f);
        float u=-.96f*(p.x-255.703f)+.28f*(p.z-549.f);
        auto package=[&](int face){
            for(int i=2;i>=0;--i)if(face>=GammaSpatial::part(base,i)->base)return i;
            return -1;
        };
        Fvector origin=p;origin.y+=1.2f;
        collide::rq_result hit{};
        int which=-1,sector=-1;
        float y=-100,ceiling=-100;
        if(space.RayPick(origin,Fvector{0,-1,0},3,collide::rqtStatic,hit,nullptr)){
            y=origin.y-hit.range;which=package(hit.element);
            sector=space.GetStaticTris()[hit.element].sector;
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
            if(sector<0||Render->detectSector(Device.vCameraPosition)!=Render->getSector(sector))sector=-1;
            // Same nearest-face query and triangle lookup as the sound occlusion cache.
            // Path between floors must be blocked. A short horizontal ray must be clear.
            Fvector listener{p.x,22.f,p.z};
            query.ray_options(CDB::OPT_ONLYNEAREST);
            query.ray_query(base,listener,Fvector{0,1,0},3.f);
            if(query.r_count() && package(query.r_begin()->id)>=0){
                auto* r=query.r_begin();
                const auto& tri=base->get_tris()[r->id];
                bool matched=fabs(r->range-1.82f)<.002f;
                for(int k=0;k<3;k++)matched&=r->verts[k].similar(base->get_verts()[tri.verts[k]]);
                query.ray_query(base,listener,Fvector{-.28f,0,-.96f},.8f);
                occlusion=matched&&!query.r_count()?1:0;
            }else occlusion=0;
        }
        fprintf(trace,"%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%.4f,%.4f,%d,%d,%d,%u,%d\n",
            Device.dwFrame,unsigned(actor->ID()),p.x,p.y,p.z,s,u,Device.vCameraPosition.y,which,y,ceiling,box,visible,sector,GammaSpatial::draws(),occlusion);
        if(ticks%60==0)fflush(trace);
        if(!smoke){
            char text[192];
            sprintf_s(text,"GAMMA-RAY   /   SEAM 02\nSpan %d / 3    %s    %.2f m\nFloor %.2f    Sector %d    Box %d",
                which+1,p.y>23.8f?"Deck":"Below",s,y,sector,box);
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
    if(GammaSeam::enabled()&&GammaSeam::walk().ticks==85&&strstr(Core.Params,"-gamma_capture"))
        Render->Screenshot(IRender_interface::SM_NORMAL,"bridge");
}

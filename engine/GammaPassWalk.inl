#include "../xrCDB/GammaPass.h"
#include "GameMtlLib.h"
#include "GammaNavigation.inl"
#include "GammaJourney.inl"
#include "GammaCourier.inl"
namespace GammaPassWalk {
static bool enabled(){static const bool on=!!strstr(Core.Params,"-gamma_yanov");return on;}
struct Walk {
    FILE* trace=nullptr;
    GammaNavigation::Route navigation;
    bool navCheck=false;
    GammaJourney::State courier;
    GammaJourney::Events events;
    GammaCourier::Presence presence;
    bool bodyCheck=false;
    unsigned lastTick=0;
    bool track=false,keyDown=false;
    CObject* actor=nullptr;
    IGame_Level* level=nullptr;
    int ticks=0,last=0,shots=0;
    float best=0;
    bool done=false,moving=false,capture=false,returning=false;
    ~Walk(){if(trace)fclose(trace);}
    void stop(const char* status){
        if(moving&&level==g_pGameLevel)level->IR_OnKeyboardRelease(DIK_W);
        if(trace){fclose(trace);trace=nullptr;}
        Msg("* Gamma pass: %s frame %d progress %.2f",status,ticks,best);
        done=true;
    }
    void update(CObject* player,bool smoke){
        if(done)return;
        auto& space=g_pGameLevel->ObjectSpace;
        auto* base=space.GetStaticModel();
        const auto* path=GammaPass::road(base);
        if(!path){stop("no road");return;}
        if(!actor){
            actor=player;level=g_pGameLevel;
            navCheck=smoke&&strstr(Core.Params,"-gamma_nav");
            bodyCheck=smoke&&strstr(Core.Params,"-gamma_body");
            if(navCheck||bodyCheck||!smoke){
                const bool ready=GammaNavigation::build(base,*path,navigation);
                lastTick=Device.dwTimeGlobal;
                if(!navCheck&&ready){
                    // Leave the shared starting cell free for the player.
                    for(unsigned i=0;i<60;i++)GammaJourney::step(navigation,courier,player->Position(),events);
                }
                if(bodyCheck){
                    if(!ready||!GammaCourier::corridor(base,navigation))stop("corridor failed");
                    lastTick=Device.dwTimeGlobal;
                    return;
                }
                if(navCheck){
                    bool resume=!!strstr(Core.Params,"-gamma_resume_journey");
                    if(!ready||!(resume?GammaJourney::resume:GammaJourney::test)(navigation,player->Position()))stop("navigation failed");
                    return;
                }
            }
            if(smoke){
                trace=_fsopen("gamma-pass.csv","w",_SH_DENYWR);
                if(!trace){stop("no trace");return;}
                fprintf(trace,"frame,ms,actor,x,y,z,camX,camY,camZ,dirX,dirZ,owner,face,ground,material,sector,box,contacts,cached,draws\n");
            }
        }
        if(level!=g_pGameLevel||actor!=player){stop("world changed");return;}
        ++ticks;
        if(navCheck){if(ticks>=150)stop("navigation ready");return;}
        Fvector p=player->Position();
        if(bodyCheck){
            unsigned elapsed=Device.dwTimeGlobal-lastTick;
            if(!courier.nearby){
                for(int i=0;i<80&&!courier.nearby;i++)presence.advance(base,navigation,courier,events,p);
                lastTick=Device.dwTimeGlobal;
            }else while(elapsed>=GammaJourney::tickMs&&courier.nearby){
                presence.advance(base,navigation,courier,events,p);
                lastTick+=GammaJourney::tickMs;
                elapsed-=GammaJourney::tickMs;
            }
            presence.show(navigation,courier,float((Device.dwTimeGlobal-lastTick)%GammaJourney::tickMs)/GammaJourney::tickMs);
            if(presence.body){
                Fvector delta;delta.sub(presence.feet,p);
                const auto& dir=Device.vCameraDirection;
                float angle=atan2f(dir.z*delta.x-dir.x*delta.z,dir.x*delta.x+dir.z*delta.z);
                int turn=int(std::clamp(angle*155.f,-85.f,85.f));
                if(turn)level->IR_OnMouseMove(turn,0);
                if(ticks==65||(!shots&&courier.delivered()&&delta.magnitude()<4)){capture=true;if(courier.delivered())shots++;}
            }
            if(ticks>=6000||presence.failed||presence.blocked>=20){
                bool complete=!presence.failed&&events.delivered==1&&events.departures==1&&events.nearby==1&&
                    presence.body&&presence.feet.distance_to(p)<1.15f;
                presence.hide();
                Msg("* Gamma courier: id %u tick %u created %u retired %u deliveries %u",courier.id,courier.tick,
                    presence.created,presence.retired,events.delivered);
                stop(complete?"body ready":"body failed");
            }
            return;
        }
        float s=-p.z;
        const auto& dir=Device.vCameraDirection;
        const auto& cam=Device.vCameraPosition;
        if(returning?s<best-.25f:s>best+.25f){last=ticks;best=s;}
        auto ahead=path->sample(s+(returning?-3.f:3.f));
        float dx=ahead.x-p.x,dz=-ahead.s-p.z;
        float angle=atan2f(dir.z*dx-dir.x*dz,dir.x*dx+dir.z*dz);
        if(!smoke){
            auto* d=ImGui::GetForegroundDrawList();
            auto size=ImGui::GetIO().DisplaySize;
            if(!navigation.nodes.empty()){
                const bool held=!!pInput->iGetAsyncKeyState(DIK_HOME);
                if(held&&!keyDown)track=!track;
                keyDown=held;
                while(Device.dwTimeGlobal-lastTick>=GammaJourney::tickMs){
                    lastTick+=GammaJourney::tickMs;
                    presence.advance(base,navigation,courier,events,p);
                }
                presence.show(navigation,courier,float(Device.dwTimeGlobal-lastTick)/GammaJourney::tickMs);
                if(track){
                    Fvector target=GammaJourney::position(navigation,courier);
                    char status[170];
                    sprintf_s(status,"COURIER   /   NAV TEST     %.0f m     %s     %s",target.distance_to(p),
                        courier.nearby?"NEAR":"FAR",courier.delivered()?"DELIVERED":"EN ROUTE");
                    d->AddText(ImVec2(size.x*.5f-150,77),IM_COL32(255,224,150,255),status);
                    Fvector4 v;target.y+=1.6f;Device.mFullTransform.transform(v,target);
                    if(v.w>.05f&&v.z>0&&v.z<v.w)
                        d->AddCircle(ImVec2((1+v.x/v.w)*size.x*.5f,(1-v.y/v.w)*size.y*.5f),8,IM_COL32(255,212,116,240),16,2);
                }
            }
            float x=size.x*.5f;
            const char* label=s<444?"ZATON":s<618?"NORTH RIDGE":s<888?"SOUTH SLOPE":s<1048?"RAIL CROSSING":"YANOV";
            char text[140];
            float dist=std::hypot(p.x+30,p.z+1060);
            sprintf_s(text," %s    /    YANOV   %.0f m",label,dist);
            d->AddRectFilled(ImVec2(x-152,18),ImVec2(x+152,64),IM_COL32(17,23,23,210),5);
            d->AddText(ImVec2(x-143,33),IM_COL32(230,222,193,255),text);
            const float a=sinf(angle),b=-cosf(angle);
            ImVec2 head(x+125,41);
            d->AddTriangleFilled(ImVec2(head.x+12*a,head.y+12*b),ImVec2(head.x-7*a+7*b,head.y-7*b-7*a),
                ImVec2(head.x-7*a-7*b,head.y-7*b+7*a),IM_COL32(241,187,91,255));
            return;
        }
        int owner=-9,face=-1,material=-1,sector=-1,box=0;
        float floor=-100;
        Fvector from=p;from.y+=.24f;
        // The nearest pick can be a leaf. Support excludes the same passable
        // materials that the character controller walks through.
        CDB::COLLIDER down;down.ray_options(0);
        down.ray_query(base,from,Fvector{0,-1,0},3);
        float distance=3;
        for(auto* it=down.r_begin();it!=down.r_end();++it){
            if(it->range>=distance||GMLib.GetMaterialByIdx(u16(it->material))->Flags.test(SGameMtl::flPassable))continue;
            auto ref=GammaSpatial::resolve(base,it->id);
            if(ref.model){
                distance=it->range;
                owner=ref.package;face=ref.local;material=int(ref.triangle()->material);
                sector=int(ref.triangle()->sector);floor=from.y-distance;
            }
        }
        CDB::COLLIDER q;q.box_options(CDB::OPT_FULL_TEST);
        q.box_query(base,p,Fvector{.55f,.75f,.55f});
        for(auto* it=q.r_begin();it!=q.r_end();++it){
            int i=GammaSpatial::resolve(base,it->id).package;
            box|=1<<(i+1);
        }
        auto mask=GammaSpatial::supportMask();
        fprintf(trace,"%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%.4f,%d,%d,%d,%u,%u,%u\n",
            Device.dwFrame,Device.dwTimeGlobal,unsigned(player->ID()),p.x,p.y,p.z,cam.x,cam.y,cam.z,dir.x,dir.z,
            owner,face,floor,material,sector,box,mask&7u,(mask>>3)&7u,GammaSpatial::draws());
        if(ticks%30==0)fflush(trace);
        static const float stations[]={350,480,586,684,790,909,1049};
        if(shots<7&&s>=stations[shots]){capture=true;++shots;}
        if(!returning&&s>=1059.6f){
            if(!strstr(Core.Params,"-gamma_reverse")){stop("arrived");return;}
            Msg("* Gamma pass: turn at Yanov");
            if(moving)level->IR_OnKeyboardRelease(DIK_W);
            moving=false;returning=true;last=ticks;best=s;return;
        }
        if(returning&&s<=348.5f){stop("returned");return;}
        if(ticks-last>190||ticks>=17000||p.y<-8){capture=true;stop("stalled");return;}
        int turn=int(std::clamp(angle*155.f,-85.f,85.f));
        if(turn)level->IR_OnMouseMove(turn,0);
        if(ticks<=30||_abs(angle)>.95f){
            if(moving)level->IR_OnKeyboardRelease(DIK_W);
            moving=false;return;
        }
        if(!moving)level->IR_OnKeyboardPress(DIK_W);
        moving=true;level->IR_OnKeyboardHold(DIK_W);
    }
};
static Walk& walk(){static Walk w;return w;}
}
void GammaReleaseCourier(IGame_Level* owner){
    auto& w=GammaPassWalk::walk();
    if(w.level!=owner)return;
    w.presence.hide();
    if(w.trace)fclose(w.trace);
    w=GammaPassWalk::Walk{};
}

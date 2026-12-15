#include "../xrCDB/GammaLand.h"

namespace GammaTerrain {
static bool enabled(){static const bool on=strstr(Core.Params,"-gamma_land")!=nullptr;return on;}
static int probeEdges(CDB::MODEL* base){
    CDB::COLLIDER ray;ray.ray_options(CDB::OPT_ONLYNEAREST);
    int probes=0;
    for(int i=0;i<2;++i){
        const auto& a=GammaSpatial::part(base,i)->model;
        const auto& b=GammaSpatial::part(base,i+1)->model;
        const float boundary=i?464.f:480.f;
        for(int col=0;col<128;++col){
            const float x=216.25f+.5f*col;
            float reference=0;
            for(int side=0;side<2;side++){
                const auto* m=side?&b:&a;
                for(int k=0;k<2;k++){
                    float z=boundary+(side?-.01f:.01f)*k;
                    ray.ray_query(m,Fvector{x,50,z},Fvector{0,-1,0},75);
                    if(!ray.r_count())return -1;
                    const float y=50-ray.r_begin()->range;
                    if(!side&&!k)reference=y;
                    if(_abs(y-reference)>(k?.025f:.0002f))return -1;
                    ++probes;
                }
            }
        }
    }
    return probes;
}
struct Walk {
    FILE* trace=nullptr;
    CObject* actor=nullptr;
    IGame_Level* level=nullptr;
    int ticks=0,side=0,strafe=0,probes=0,shots=0;
    bool done=false,reverse=false,capture=false;
    ~Walk(){if(trace)fclose(trace);}
    void stop(const char* why){
        if(why)Msg("! Gamma terrain: %s",why);
        if(trace){fclose(trace);trace=nullptr;}
        done=true;
    }
    void update(CObject* player,bool smoke){
        if(done)return;
        auto& space=g_pGameLevel->ObjectSpace;
        auto* base=space.GetStaticModel();
        if(!actor){
            if(!GammaLand::shading(base,0)||!GammaSpatial::independentStorage(base)){
                stop("missing terrain or invalid face references");return;
            }
            probes=probeEdges(base);
            if(probes!=1024){stop("open terrain edge");return;}
            actor=player;level=g_pGameLevel;
            reverse=!!strstr(Core.Params,"-gamma_reverse");
            side=strstr(Core.Params,"-gamma_left")?DIK_A:strstr(Core.Params,"-gamma_right")?DIK_D:0;
            Fmatrix pose=actor->XFORM();
            const float z=reverse?450.f:494.f;
            const float x=255.7f+.341f*(z-494.f);
            CDB::COLLIDER ray;ray.ray_options(CDB::OPT_ONLYNEAREST);
            ray.ray_query(&GammaSpatial::part(base,reverse?2:0)->model,Fvector{x,45,z},Fvector{0,-1,0},60);
            if(!ray.r_count()){stop("spawn lacks terrain");return;}
            pose.c.set(x,45-ray.r_begin()->range+.08f,z);
            trace=_fsopen("gamma-land.csv","w",_SH_DENYWR);
            if(!trace){stop("trace creation failed");return;}
            fprintf(trace,"tick,actor,x,y,z,cameraY,package,localFace,surface,box,sector,contacts,cached,draws,probes\n");
            actor->ForceTransform(pose);
            return;
        }
        if(level!=g_pGameLevel||actor!=player){stop("changed world or actor");return;}
        ++ticks;
        const auto& p=player->Position();
        int part=-1,local=-1,sector=-1,box=0;
        float floorY=-100;
        collide::rq_result hit{};
        Fvector from=p;from.y+=1.1f;
        if(space.RayPick(from,Fvector{0,-1,0},3.f,collide::rqtStatic,hit,nullptr)){
            const auto ref=GammaSpatial::resolve(base,hit.element);
            if(ref.model){
                part=ref.package;local=ref.local;floorY=from.y-hit.range;
                sector=int(ref.triangle()->sector);
                if(smoke&&Render->detectSector(Device.vCameraPosition)!=Render->getSector(sector))sector=-1;
            }
        }
        CDB::COLLIDER q;q.box_options(CDB::OPT_FULL_TEST);
        q.box_query(base,p,Fvector{.48f,.6f,.48f});
        for(auto* it=q.r_begin();it!=q.r_end();++it){
            const int i=GammaSpatial::resolve(base,it->id).package;
            if(i>=0)box|=1<<i;
        }
        const auto support=GammaSpatial::supportMask();
        fprintf(trace,"%u,%u,%.5f,%.5f,%.5f,%.5f,%d,%d,%.5f,%d,%d,%u,%u,%u,%d\n",
            Device.dwFrame,unsigned(actor->ID()),p.x,p.y,p.z,Device.vCameraPosition.y,part,local,
            floorY,box,sector,support&7u,(support>>3)&7u,GammaSpatial::draws(),probes);
        if(ticks%60==0)fflush(trace);
        if(!smoke){
            auto* d=ImGui::GetForegroundDrawList();
            char label[196];
            sprintf_s(label,"GAMMA-RAY   /   WATERSHED\n%s    X %.1f    Z %.1f\nHeight %.2f m    Face %d    Box %d",
                part==0?"Pine ridge":part==1?"Saddle":part==2?"Reed basin":"Zaton",p.x,p.z,floorY,local,box);
            d->AddRectFilled(ImVec2(20,20),ImVec2(351,94),IM_COL32(14,31,34,225),6);
            d->AddText(ImVec2(34,33),IM_COL32(245,211,146,255),label);
            return;
        }
        const float travel=reverse?p.z-450.f:494.f-p.z;
        capture=(shots==0&&ticks>=65)||(shots==1&&travel>=22.f);
        if(ticks<=20)return;
        const int key=reverse?DIK_S:DIK_W;
        if(travel>=44.f||ticks>13000||p.y<9.f){
            level->IR_OnKeyboardRelease(key);
            if(strafe)level->IR_OnKeyboardRelease(strafe);
            stop(nullptr);return;
        }
        if(ticks==21)level->IR_OnKeyboardPress(key);
        level->IR_OnKeyboardHold(key);
        int next=0;
        if(side&&travel>=12.f&&travel<16.f)next=side;
        if(side&&travel>=28.f&&travel<32.f)next=side==DIK_A?DIK_D:DIK_A;
        if(next!=strafe){
            if(strafe)level->IR_OnKeyboardRelease(strafe);
            strafe=next;
            if(strafe)level->IR_OnKeyboardPress(strafe);
        }
        if(strafe)level->IR_OnKeyboardHold(strafe);
    }
};
static Walk& walk(){static Walk w;return w;}
}

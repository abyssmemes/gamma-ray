#include "../xrCDB/GammaAtlas.h"
namespace GammaAtlasWalk {
static bool enabled(){static const bool on=!!strstr(Core.Params,"-gamma_atlas");return on;}
struct Tour {
    IGame_Level* level=nullptr;
    CObject* actor=nullptr;
    Fmatrix home;
    int ticks=0,site=0;
    bool done=false,capture=false;
    unsigned keys=0,started=0,phase=0;
    bool moving=false,shot=false,markers=false;
    FILE* trace=nullptr;
    ~Tour(){if(trace)fclose(trace);}
    void stop(const char* why){
        if(why)Msg("! Gamma atlas: %s",why);
        if(trace){fclose(trace);trace=nullptr;}
        done=true;
    }
    static bool surface(CDB::MODEL* base,float x,float z,Fvector& out,int& sector){
        CDB::COLLIDER ray;
        ray.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
        ray.ray_query(base,Fvector{x,125,z},Fvector{0,-1,0},175);
        if(!ray.r_count())return false;
        const auto& h=*ray.r_begin();
        auto ref=GammaSpatial::resolve(base,h.id);
        if(!ref.model||ref.package!=0)return false;
        auto* t=ref.triangle();
        Fvector n;n.mknormal(ref.vertices()[t->verts[0]],ref.vertices()[t->verts[1]],ref.vertices()[t->verts[2]]);
        if(n.y<.92f||h.material==20||h.material==58||h.material==22)return false;
        sector=int(h.sector);
        out.set(x,125-h.range,z);
        return out.y>0;
    }
    void move(CDB::MODEL* base,const GammaAtlas::World& w,int target){
        Fmatrix pose=home;
        if(target){
            const Fvector sites[]={{0,0,0},{-30,0,220},{340,0,-280}};
            auto q=w.global(sites[target]);
            int sector=-1;
            bool ok=false;
            for(int j=0;j<16&&!ok;j++)for(int i=0;i<16&&!ok;i++){
                Fvector p;
                if(!surface(base,q.x+i+.17f,q.z+j+.29f,p,sector))continue;
                Fvector edge;
                int id;
                ok=true;
                for(float d:{-.65f,.65f})for(float e:{-.65f,.65f})
                    if(!surface(base,p.x+d,p.z+e,edge,id)||_abs(edge.y-p.y)>.25f||id!=sector)ok=false;
                if(ok){pose.c=p;pose.c.y+=.09f;}
            }
            if(!ok){stop("no landing");return;}
        }
        actor->ForceTransform(pose);
        site=target;
        Msg("* Gamma atlas: site %d at %.3f %.3f %.3f",site,pose.c.x,pose.c.y,pose.c.z);
    }
    void update(CObject* player,bool smoke){
        if(done)return;
        auto& space=g_pGameLevel->ObjectSpace;
        auto* base=space.GetStaticModel();
        const auto* w=GammaAtlas::current(base);
        if(!w){stop("no mounted region");return;}
        if(!actor){
            if(smoke&&!GammaSpatial::independentStorage(base)){stop("invalid face refs");return;}
            level=g_pGameLevel;actor=player;home=player->XFORM();
            if(smoke){
                started=Device.dwTimeGlobal;
                trace=_fsopen("gamma-atlas.csv","w",_SH_DENYWR);
                if(!trace){stop("no trace");return;}
                fprintf(trace,"tick,actor,site,x,y,z,localZ,cameraY,package,face,ground,sector,box,contacts,cached,nearby,ms\n");
            }
        }
        if(level!=g_pGameLevel||player!=actor){stop("actor changed");return;}
        ++ticks;
        if(smoke){
            const unsigned elapsed=Device.dwTimeGlobal-started;
            if(!shot&&phase<3&&elapsed>=1000){shot=true;capture=true;}
            const bool walk=phase==1&&elapsed>=500&&elapsed<1950;
            if(walk&&!moving)level->IR_OnKeyboardPress(DIK_W);
            if(walk)level->IR_OnKeyboardHold(DIK_W);
            if(!walk&&moving)level->IR_OnKeyboardRelease(DIK_W);
            moving=walk;
            if(elapsed>=(phase==1?2400u:1500u)){
                if(++phase>3){stop(nullptr);return;}
                move(base,*w,phase==3?0:phase);
                started=Device.dwTimeGlobal;shot=false;
            }
        }else{
            unsigned held=(pInput->iGetAsyncKeyState(DIK_F6)?1:0)|(pInput->iGetAsyncKeyState(DIK_F7)?2:0)|
                (pInput->iGetAsyncKeyState(DIK_F8)?4:0)|(pInput->iGetAsyncKeyState(DIK_HOME)?8:0);
            const auto press=held&~keys;keys=held;
            if(press&8)markers=!markers;
            if(press&7)move(base,*w,press&1?1:press&2?2:0);
        }
        if(done)return;
        const auto& p=player->Position();
        Fvector origin=p;origin.y+=1;
        collide::rq_result hit{};
        int package=-9,face=-1,sector=-1,box=0;
        float floor=-100;
        if(space.RayPick(origin,Fvector{0,-1,0},3,collide::rqtStatic,hit,nullptr)){
            auto ref=GammaSpatial::resolve(base,hit.element);
            if(ref.model){
                package=ref.package;face=ref.local;floor=origin.y-hit.range;
                sector=int(ref.triangle()->sector);
            }
        }
        Fvector local=site?w->local(p):p;
        unsigned count=0,nearby=0,visible=0;
        const auto* entries=GammaAtlas::objects(base,count);
        for(unsigned i=0;i<count;i++){
            const auto& item=entries[i];
            if(item.id==unsigned(player->ID())||item.south!=bool(site)||item.position.distance_to_sqr(p)>10000)continue;
            ++nearby;
            if(!markers||visible>=24)continue;
            Fvector4 clip;Device.mFullTransform.transform(clip,item.position);
            if(clip.w<=.05f||clip.z<0||clip.z>clip.w||_abs(clip.x)>clip.w||_abs(clip.y)>clip.w)continue;
            auto size=ImGui::GetIO().DisplaySize;
            ImVec2 xy((1+clip.x/clip.w)*size.x*.5f,(1-clip.y/clip.w)*size.y*.5f);
            char label[112];
            sprintf_s(label,"%s #%u %s",item.online?"LIVE":"OFFLINE",item.id,item.section);
            auto* draw=ImGui::GetForegroundDrawList();
            draw->AddRectFilled(xy,ImVec2(xy.x+ImGui::CalcTextSize(label).x+8,xy.y+19),IM_COL32(10,18,21,195),3);
            draw->AddText(ImVec2(xy.x+4,xy.y+2),item.online?IM_COL32(140,240,190,255):IM_COL32(235,200,150,255),label);
            ++visible;
        }
        if(trace){
            CDB::COLLIDER q;
            q.box_options(CDB::OPT_FULL_TEST);
            q.box_query(base,p,Fvector{.5f,.6f,.5f});
            for(auto* it=q.r_begin();it!=q.r_end();++it)
                box|=GammaSpatial::resolve(base,it->id).package<0?1:2;
            const unsigned mask=GammaSpatial::supportMask();
            fprintf(trace,"%u,%u,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%.4f,%d,%d,%u,%u,%u,%u\n",
                Device.dwFrame,unsigned(player->ID()),site,p.x,p.y,p.z,local.z,Device.vCameraPosition.y,
                package,face,floor,sector,box,mask&7u,(mask>>3)&7u,nearby,Device.dwTimeGlobal-started);
            if(ticks%10==0)fflush(trace);
        }else{
            char text[256];
            sprintf_s(text,"GAMMA-RAY   /   %s     SECTOR %d\nWorld  %7.1f  %7.1f  %7.1f     Local Z  %.1f\nHome  A-Life  %u within 100 m     %s\nF6  Jupiter I     F7  Jupiter II     F8  Zaton",
                site?"JUPITER":"ZATON",sector,p.x,p.y,p.z,local.z,nearby,markers?"Labels on":"Labels off");
            auto* d=ImGui::GetForegroundDrawList();
            d->AddRectFilled(ImVec2(20,20),ImVec2(428,113),IM_COL32(14,31,34,225),6);
            d->AddText(ImVec2(34,33),IM_COL32(245,211,146,255),text);
        }
    }
};
static Tour& tour(){static Tour instance;return instance;}
}

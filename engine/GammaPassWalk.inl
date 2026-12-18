#include "../xrCDB/GammaPass.h"
#include "../xrCDB/GammaContact.h"
#include "GameMtlLib.h"
#include "GammaNavigation.inl"
#include "GammaRouteGuide.inl"
#include "GammaJourney.inl"
#include "GammaCourier.inl"
#include "GammaSave.h"
#include "XR_IOConsole.h"
#include <sstream>
namespace GammaSave {
static unsigned serial=0;
static bool restore(const GammaNavigation::Route&,GammaJourney::State&);
}
#include "GammaDistrict.h"
#include "GammaPatrolRules.h"
#include <fstream>
namespace GammaSave { static bool restoreDistrict(GammaDistrict::Population&); }
#include "GammaResidents.inl"
namespace GammaPassWalk {
#include "GammaContactCheck.inl"
#include "GammaGateCheck.inl"
static bool enabled(){static const bool on=!!strstr(Core.Params,"-gamma_yanov");return on;}
struct Walk {
    FILE* trace=nullptr;
    GammaNavigation::Route navigation;
    bool navCheck=false;
    GammaJourney::State courier;
    GammaDistrict::Population population;
    GammaRules::Program rules;
    bool rulesProbe=false,loggedRules=false;
    unsigned hitsInside=0,hitsOutside=0;
    // Sample the patrol and resident phases only in the explicit editor probe.
    // Write after the sample window so logging and JPEG encoding stay outside it.
    struct PatrolTime { unsigned frame; LONGLONG movement,residents; };
    std::array<PatrolTime,80> patrolTimes{};
    unsigned patrolSamples=0;
    void advancePatrol(unsigned dt,unsigned zone){
        if(!rules.count&&!rulesProbe){population.advance(dt,zone,courier.closed);return;}
        GammaDistrict::Population::Rates rates{};
        const bool sample=rulesProbe&&!loggedRules&&dt;
        std::array<Fvector,GammaDistrict::Population::people> positions;
        decltype(population.phase) before;
        if(sample)before=population.phase;
        for(unsigned i=0;i<population.people;++i){
            const auto p=navigation.point(.001f*population.position(i).at);
            rates[i]=rules.speed(p.x,p.y,p.z);
            if(sample)positions[i]=p;
        }
        population.advance(dt,zone,courier.closed,&rates);
        if(!sample)return;
        // Sample the same update as the live population, including the gate clamp.
        for(unsigned i=0;i<population.people;++i){
            const auto& p=positions[i];
            const auto delta=(population.phase[i]+uint64_t(population.span)*2000-before[i])%(uint64_t(population.span)*2000);
            if(rates[i]!=100)++hitsInside;else ++hitsOutside;
            Msg("* Gamma rule step: %u %.6f %.6f %.6f %u %u %llu",i,p.x,p.y,p.z,rates[i],dt,delta);
        }
        loggedRules=true;
    }
    unsigned lastPopulation=0;
    bool patrols=false;
    GammaJourney::Events events;
    GammaCourier::Presence presence;
    ContactCheck check;
    GateCheck gate;
    GammaContact::Hits hits;
    CDB::MODEL* collision=nullptr;
    bool bodyCheck=false;
    bool residentCheck=false;
    bool worldCheck=false,resuming=false,station=false,sessionReady=false;
    bool rejected=false;
    unsigned session=0,writes=0;
    int requested=0;
    unsigned lastTick=0;
    bool track=false,keyDown=false;
    CObject* actor=nullptr;
    IGame_Level* level=nullptr;
    int ticks=0,last=0,shots=0;
    float best=0;
    bool done=false,moving=false,capture=false,returning=false;
    ~Walk(){if(trace)fclose(trace);}
    void syncContacts(){
        if(!collision)return;
        GammaContact::Frame frame;
        if(!done&&!rejected){
            if(presence.body)frame.add(courier.id,presence.body->renderable.xform.c);
            for(const auto& pair:GammaResidents::scene().active){
                if(pair.second.body)frame.add(pair.first,pair.second.feet);
            }
        }
        hits=GammaContact::publish(collision,frame);
    }
    void reset(){
        GammaNavSession::world().close();
        if(collision)GammaContact::clear(collision);
        presence.hide();
        if(trace)fclose(trace);
        *this=Walk{};
    }
    void stop(const char* status){
        check.release(level);
        if(moving&&level==g_pGameLevel)level->IR_OnKeyboardRelease(DIK_W);
        if(trace){fclose(trace);trace=nullptr;}
        Msg("* Gamma pass: %s frame %d progress %.2f",status,ticks,best);
        done=true;
    }
    void update(CObject* player,bool smoke){
        if(actor&&session!=GammaSave::serial)reset();
        if(rejected){
            if(smoke){
                if(++ticks==60)Console->Execute("save gamma_rejected_check");
                if(ticks==160)stop("restore rejected");
            }else{
                ImGui::GetForegroundDrawList()->AddText(ImVec2(24,110),IM_COL32(255,170,110,255),
                    "YANOV / Incompatible route or checkpoint. Saving disabled. Start a new session.");
            }
            return;
        }
        if(done)return;
        auto& space=g_pGameLevel->ObjectSpace;
        auto* base=space.GetStaticModel();
        const auto* path=GammaPass::road(base);
        if(!path){stop("no road");return;}
        if(!strstr(Core.Params,"-gamma_population"))GammaResidents::scene().step(base,player->Position());
        if(!actor){
            actor=player;level=g_pGameLevel;
            collision=base;
            session=GammaSave::serial;
            navCheck=smoke&&strstr(Core.Params,"-gamma_nav");
            bodyCheck=smoke&&strstr(Core.Params,"-gamma_body");
            residentCheck=smoke&&strstr(Core.Params,"-gamma_world_residents");
            check.enabled=smoke&&strstr(Core.Params,"-gamma_world_contact");
            station=check.enabled||residentCheck||(smoke&&strstr(Core.Params,"-gamma_world_return"));
            resuming=station||(smoke&&(strstr(Core.Params,"-gamma_world_resume")||strstr(Core.Params,"-gamma_stale_save")));
            worldCheck=resuming||(smoke&&strstr(Core.Params,"-gamma_world_save"));
            gate.enabled=smoke&&strstr(Core.Params,"-gamma_gate_");
            gate.resume=gate.enabled&&strstr(Core.Params,"-gamma_gate_resume");
            if(navCheck||bodyCheck||worldCheck||gate.enabled||!smoke||strstr(Core.Params,"-gamma_population")){
                const bool ready=GammaNavigation::build(base,*path,navigation);
                lastTick=Device.dwTimeGlobal;
                if(!ready){rejected=!smoke;stop("navigation failed");return;}
                if(ready&&GammaSave::loading()){
                    if(!GammaSave::restore(navigation,courier)){
                        rejected=!smoke||strstr(Core.Params,"-gamma_stale_save");
                        if(!rejected)stop("restore failed");
                        return;
                    }
                }else if(!navCheck&&ready){
                    // Leave the shared starting cell free for the player.
                    for(unsigned i=0;i<60;i++)GammaJourney::step(navigation,courier,player->Position(),events);
                }
                patrols=strstr(Core.Params,"-gamma_population")!=nullptr;
                if(ready&&patrols){
                    const auto gateMm=[&](int i){return unsigned(std::round(navigation.distance[navigation.gates[i]]*1000));};
                    unsigned revision=GammaJourney::revision(navigation);
                    if(strstr(Core.Params,"-gamma_godot_rules")){
                        std::ifstream file("gamma-patrol.grbp");
                        if(!rules.read(file)){rejected=true;stop("invalid Godot patrol rules");return;}
                        rulesProbe=smoke&&strstr(Core.Params,"-gamma_godot_check");
                        if(rules.count)revision^=rules.revision;
                        Msg("* Gamma Godot: %u patrol rules, revision %u",rules.count,rules.revision);
                    }
                    if(!population.begin(revision,GammaJourney::length(navigation),gateMm(0),gateMm(1))||
                       (GammaSave::loading()&&!GammaSave::restoreDistrict(population))){
                        rejected=true;stop("district restore failed");return;
                    }
                    lastPopulation=Device.dwTimeGlobal;
                    Msg("* Gamma population: route ready, %u nodes",unsigned(navigation.nodes.size()));
                }
                sessionReady=ready&&!navCheck&&!bodyCheck;
                if(resuming&&(!GammaSave::loading()||courier.delivered()!=station)){
                    stop("missing save");return;
                }
                if(check.enabled){
                    trace=_fsopen("gamma-contact.csv","w",_SH_DENYWR);
                    if(!trace){stop("no contact trace");return;}
                    fprintf(trace,"frame,target,x,y,z,nx,ny,nz,range,angle,key,contact,joints,depth\n");
                    return;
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
                if(gate.resume&&strstr(Core.Params,"-gamma_replay_world")){
                    gate.replay=true;
                    gate.revision=GammaJourney::revision(navigation);
                    Msg("* Gamma replay: revision %u",gate.revision);
                    trace=_fsopen("gamma-replay-route.csv","w",_SH_DENYWR);
                    if(!trace){stop("no replay trace");return;}
                    fputs("frame,attempt,tick,waited,closed,changes,travel,near,task,crossed,delivered,far,returned,x,y,z,checksum\n",trace);
                    return;
                }
                trace=_fsopen("gamma-pass.csv","w",_SH_DENYWR);
                if(!trace){stop("no trace");return;}
                fprintf(trace,"frame,ms,actor,x,y,z,camX,camY,camZ,dirX,dirZ,owner,face,ground,material,sector,box,contacts,cached,draws\n");
            }
        }
        if(level!=g_pGameLevel||actor!=player){stop("world changed");return;}
        ++ticks;
        if(navCheck){
            if(GammaNavSession::World::cycles()){
                auto& pool=GammaNavSession::world();
                if(ticks==140&&!pool.arm()){stop("pool probe failed");return;}
                if(ticks>=150&&!pool.entered()){
                    if(ticks>=300)stop("pool probe timed out");
                    return;
                }
            }
            if(ticks>=150)stop("navigation ready");
            return;
        }
        Fvector p=player->Position();
        if(patrols&&sessionReady){
            auto& residents=GammaResidents::scene();
            unsigned zone=0;
            for(unsigned index:navigation.gates)if(p.z<=navigation.nodes[index].pos.z)++zone;
            const bool measure=rulesProbe&&ticks>=25&&ticks<105&&patrolSamples<patrolTimes.size();
            LARGE_INTEGER t0{},t1{},t2{};
            if(measure)QueryPerformanceCounter(&t0);
            advancePatrol(Device.dwTimeGlobal-lastPopulation,zone);
            if(measure)QueryPerformanceCounter(&t1);
            lastPopulation=Device.dwTimeGlobal;
            residents.patrol(population,navigation,p);
            residents.step(base,p);
            if(rulesProbe){
                if(measure){
                    QueryPerformanceCounter(&t2);
                    patrolTimes[patrolSamples++]={Device.dwFrame,t1.QuadPart-t0.QuadPart,t2.QuadPart-t1.QuadPart};
                }
                if(ticks==105&&strstr(Core.Params,"-gamma_capture"))capture=true;
                if(ticks>=120){
                    LARGE_INTEGER hz{};
                    QueryPerformanceFrequency(&hz);
                    Msg("* Gamma patrol timer: %lld",hz.QuadPart);
                    for(unsigned i=0;i<patrolSamples;++i){
                        const auto& sample=patrolTimes[i];
                        Msg("* Gamma patrol timing: %u %lld %lld",sample.frame,sample.movement,sample.residents);
                    }
                    Msg("* Gamma Godot: %u modified, %u unchanged",hitsInside,hitsOutside);
                    stop("Godot patrol probe finished");
                }
                return;
            }
        }
        if(gate.enabled&&gate.update(*this,base,p))return;
        if(check.enabled){
            const auto* status=check.step(level,base,p,ticks,hits,trace,capture);
            if(status)stop(status);
            return;
        }
        if(residentCheck){
            const auto* item=GammaResidents::scene().visible(base,Device.vCameraPosition);
            if(item){
                const auto& dir=Device.vCameraDirection;
                Fvector delta;delta.sub(item->feet,p);
                const float angle=atan2f(dir.z*delta.x-dir.x*delta.z,dir.x*delta.x+dir.z*delta.z);
                int turn=int(std::clamp(angle*155.f,-85.f,85.f));
                if(turn)level->IR_OnMouseMove(turn,0);
                if(ticks>=140&&!shots&&_abs(angle)<.04f&&item->body->draws){
                    Msg("* Gamma pass: visible resident %llu distance %.2f draws %u",
                        item->source.id,delta.magnitude(),item->body->draws);
                    capture=true;shots=ticks;
                }
            }
            if(shots&&ticks-shots>15)stop("residents ready");
            else if(ticks>=400)stop("residents failed");
            return;
        }
        if(worldCheck){
            const auto distance=GammaJourney::length(navigation);
            if(resuming&&ticks<=160){
                for(int i=0;i<100&&courier.travelMm<2*GammaJourney::length(navigation);i++)
                    GammaJourney::step(navigation,courier,p,events);
                if(ticks==160){
                    Msg("* Gamma save: resumed tick %u deliveries %u actor %.3f %.3f %.3f",
                        courier.tick,events.delivered,p.x,p.y,p.z);
                    if(events.delivered!=unsigned(!station)||courier.travelMm!=2*distance){stop("resume failed");return;}
                    returning=station;last=ticks;best=-p.z;
                }
                return;
            }
            if(requested){
                if(ticks==requested+30){
                    writes=0;
                    Console->Execute(resuming?"save gamma_station_check":"save gamma_pass_check");
                }
                if(ticks>=requested+60&&writes)stop(resuming?"station saved":"world saved");
                else if(ticks>=requested+300)stop("save failed");
                return;
            }
            if(!station&&-p.z>=(resuming?1059.6f:620.f)){
                if(moving)level->IR_OnKeyboardRelease(DIK_W);
                moving=false;requested=ticks;
                return;
            }
            if(!resuming){
                // Freeze the accelerated simulation one step before delivery.
                for(int i=0;i<8&&courier.travelMm+GammaJourney::stepMm<distance;i++)
                    GammaJourney::step(navigation,courier,p,events);
            }else if(station){
                presence.advance(base,navigation,courier,events,p);
                presence.show(navigation,courier,1.f);
            }
        }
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
                        courier.nearby?"NEAR":"FAR",GammaJourney::waiting(navigation,courier)?
                        (GammaJourney::waiting(navigation,courier)==1?"WAIT NORTH":"WAIT SOUTH"):
                        (courier.delivered()?"DELIVERED":"EN ROUTE"));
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
            const char* destination="YANOV";
            Fvector target{};
            const bool guided=GammaNavigation::guide().target(base,p,target,label,destination,dist);
            if(guided){
                dx=target.x-p.x;dz=target.z-p.z;
                angle=atan2f(dir.z*dx-dir.x*dz,dir.x*dx+dir.z*dz);
            }
            if(guided&&dist<=0.f)sprintf_s(text," %s",label);
            else sprintf_s(text," %s    /    %s   %.0f m",label,destination,dist);
            d->AddRectFilled(ImVec2(x-152,18),ImVec2(x+152,64),IM_COL32(17,23,23,210),5);
            d->AddText(ImVec2(x-143,33),IM_COL32(230,222,193,255),text);
            if(guided&&dist<=0.f)return;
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
        if(returning&&s<=348.5f){
            if(station){
                Msg("* Gamma save: home id %u deliveries %u bodies %u draws %u",courier.id,events.delivered,
                    presence.created,presence.body?presence.body->draws:0);
                if(!presence.body||!presence.body->draws||events.delivered){stop("home failed");return;}
            }
            stop("returned");return;
        }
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
// net_Stop removes live objects. Stop outstanding navigation jobs before
// that starts. Walk::reset remains the idempotent destructor fallback.
namespace GammaZoneTour {static void closeTransit();}
void GammaCloseNavigation(IGame_Level* owner){
    GammaZoneTour::closeTransit();
    if(GammaPassWalk::walk().level==owner){
        GammaNavigation::guide().reset();
        GammaNavSession::world().close();
    }
}
void GammaReleaseCourier(IGame_Level* owner){
    if(GammaResidents::scene().level==owner)GammaResidents::scene().clear();
    auto& w=GammaPassWalk::walk();
    if(w.level!=owner)return;
    w.reset();
}
#include "GammaSave.inl"
#include "GammaAccess.inl"

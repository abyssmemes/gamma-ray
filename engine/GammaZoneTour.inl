// Diagnostic camera cuts only. Do not use these placements for travel.
#include "Environment.h"
#include "GammaTransit.inl"
#include "GammaDoorSurvey.inl"
namespace GammaZoneTour {
static bool enabled(){return strstr(Core.Params,"-gamma_zone_tour")!=nullptr;}
static bool done=false;
static int shot=-1;
static unsigned filmLength=0;
static Fvector stagedEye{},stagedRay{};
static unsigned stagedFrame=~0u;
static void applyView(){
    if(stagedFrame!=Device.dwFrame||Render->currentViewPort!=MAIN_VIEWPORT)return;
    Device.vCameraPosition=stagedEye;Device.vCameraDirection=stagedRay;
    Device.vCameraTop.set(0,1,0);
    Device.vCameraRight.crossproduct(Device.vCameraTop,Device.vCameraDirection).normalize();
    Device.vCameraTop.crossproduct(Device.vCameraDirection,Device.vCameraRight);
    Device.mView.build_camera_dir(Device.vCameraPosition,Device.vCameraDirection,Device.vCameraTop);
    Device.mFullTransform.mul(Device.mProject,Device.mView);
}
static void walk(CObject* actor){
    static unsigned tick=0,stall=0;
    static int progress=-1;
    static bool moving=false;
    static int captures=0;
    const bool record=strstr(Core.Params,"-gamma_trail_film")!=nullptr;
    auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    const auto* strip=GammaSpatial::part(base,5);
    R_ASSERT(strip);
    const auto* v=strip->model.get_verts();
    const int rows=strip->model.get_verts_count()/GammaBiome::columns-1;
    auto point=[&](int r){return v[std::clamp(r,0,rows)*GammaBiome::columns+GammaBiome::mid];};
    static FILE* log=nullptr;
    if(!tick++){
        log=_fsopen("gamma-crossing.csv","w",_SH_DENYWR);
        R_ASSERT(log);
        fprintf(log,"tick,actor,row,total,x,y,z,lateral,dy,package,material\n");
        if(!strstr(Core.Params,"-gamma_through")){
            auto pose=actor->XFORM();pose.c=point(0);pose.c.y+=.13f;
            actor->ForceTransform(pose);
        }
        CDB::COLLIDER clearance;clearance.ray_options(0);
        unsigned blocked=0;
        for(int i=0;i<rows;++i)for(float h:{.35f,1.0f,1.62f}){
            auto a=point(i);a.y+=h;
            Fvector d;d.sub(point(i+1),point(i));
            const float distance=d.magnitude();d.div(distance);
            clearance.ray_query(base,a,d,distance);
            for(auto* hit=clearance.r_begin();hit!=clearance.r_end();++hit){
                if(GMLib.GetMaterialByIdx(u16(hit->material))->Flags.test(SGameMtl::flPassable))continue;
                if(blocked++<40)Msg("* Gamma obstruction: row %d height %.2f material %d",i,h,int(hit->material));
            }
        }
        Msg("* Gamma crossing: blocked probes %u",blocked);
        if(record){
            Console->Execute("hud_weapon off");Console->Execute("hud_draw off");
            Console->Execute("hud_info off");
        }
        Device.time_factor(record?2.f:3.f);
        return;
    }
    const auto p=actor->Position();
    const int row=std::clamp(int(std::round((point(0).z-p.z)*rows/(point(0).z-point(rows).z))),0,rows);
    if(row>progress){progress=row;stall=0;}
    auto target=point(row+3);
    if(row+3>=rows)target.z-=5;
    const auto& d=Device.vCameraDirection;
    const float dx=target.x-p.x,dz=target.z-p.z;
    float angle=atan2f(d.z*dx-d.x*dz,d.x*dx+d.z*dz);
    Fvector q=p;q.y+=.32f;
    CDB::COLLIDER ray;ray.ray_options(CDB::OPT_ONLYNEAREST);
    ray.ray_query(base,q,Fvector{0,-1,0},2);
    int mat=-1,owner=-99;
    if(ray.r_count()){
        mat=ray.r_begin()->material;owner=GammaSpatial::resolve(base,ray.r_begin()->id).package;
    }
    fprintf(log,"%u,%u,%d,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d\n",tick,unsigned(actor->ID()),row,rows,p.x,p.y,p.z,p.x-point(row).x,p.y-point(row).y,owner,mat);
    if(tick%30==0)fflush(log);
    // Sample at uniform travel distances so slow disk writes cannot
    // speed the film up. Use only native frames, with no skipped waypoints.
    if(record&&tick>=40&&captures<1950&&point(0).z-p.z>=captures*.5f)shot=1000+captures++;
    if((row==rows&&p.z<point(rows).z-1.5f&&owner==2)||++stall>210||tick>22000){
        if(moving)g_pGameLevel->IR_OnKeyboardRelease(DIK_W);
        if(record||filmLength)Msg("* Gamma crossing: movie %d frames",record?captures:int(filmLength));
        Msg("* Gamma crossing: walk %d/%d frames %u at %.2f %.2f %.2f",row,rows,tick,p.x,p.y,p.z);
        Device.time_factor(1.f);fclose(log);done=true;return;
    }
    int turn=int(std::clamp(angle*155.f,-85.f,85.f));
    if(turn)g_pGameLevel->IR_OnMouseMove(turn,0);
    if(tick<40||_abs(angle)>.95f){
        if(moving)g_pGameLevel->IR_OnKeyboardRelease(DIK_W);
        moving=false;return;
    }
    if(!moving)g_pGameLevel->IR_OnKeyboardPress(DIK_W);
    moving=true;g_pGameLevel->IR_OnKeyboardHold(DIK_W);
}
#include "GammaStairWalk.inl"
static void surveyGroves(CObject* actor){
    struct View {int row;float yaw,lift,pitch;};
    // Negative rows address the Zaton asphalt by distance south.
    static const View views[]={{-527,0,1.65f,-.09f},{-640,.09f,5,-.16f},
        {175,0,1.6f,-.09f},{268,-.65f,3,-.16f},{398,.53f,2,-.16f},
        {461,0,1.6f,-.08f},{499,-.28f,56,-.34f},{629,0,6,-.14f},
        {680,0,38,-.23f},{759,0,1.6f,-.05f},{920,0,1.6f,-.05f},{948,0,1.6f,-.06f}};
    static int tick=0;
    const bool drive=strstr(Core.Params,"-gamma_grove_drive")!=nullptr;
    const int id=drive?6:tick/85,frame=drive?tick:tick%85;
    if(drive&&tick>=322){done=true;return;}
    if(id>=int(std::size(views))){done=true;return;}
    if(!tick){Console->Execute("hud_weapon off");Console->Execute("hud_draw off");Console->Execute("hud_info off");}
    auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    auto scene=views[id];
    const float t=std::clamp((frame-82)/239.f,0.f,1.f);
    if(drive){
        // Start exactly on survey 8406 and descend across the old LOD boundary.
        float s=t*t*(3.f-2.f*t);
        scene.lift-=52.f*s;scene.pitch+=.255f*s;scene.yaw+=.28f*s;
    }
    if(drive&&strstr(Core.Params,"-gamma_grove_turn")){
        // Full turn in one frame, hold long enough to retire distant cells,
        // return and compare the first presented view with the settled one.
        scene.lift=14.f;scene.pitch=-.15f;
        scene.yaw=frame>=122&&frame<252?PI:0.f;
    }
    if(!tick&&strstr(Core.Params,"-gamma_grove_day")){
        auto& env=g_pGamePersistent->Environment();
        const u64 now=g_pGameLevel->GetEnvironmentGameTime();
        const u64 hour=3600000;
        g_pGameLevel->SetEnvironmentGameTimeFactor(now/(24*hour)*(24*hour)+17*hour,0.f);
        env.SetGameTime(17.f*3600.f,0.f);
        for(const auto& item:env.WeatherCycles)Msg("* Gamma grove sky: %s",item.first.c_str());
        for(const auto& item:env.WeatherCycles)if(strstr(item.first.c_str(),"clear")){
            env.SetWeather(item.first,true);break;
        }
    }
    if(frame==81){
        auto& env=g_pGamePersistent->Environment();
        Msg("* Gamma grove pose: %d rain %.3f range %.1f cycle %s",id,env.CurrentEnv->rain_density,env.CurrentEnv->far_plane,env.GetWeather().c_str());
    }
    Fvector point;
    if(scene.row<0){
        const auto knot=GammaPass::road(base)->sample(float(-scene.row));
        point.set(knot.x,knot.y,float(scene.row));
    }else{
        const auto& mesh=GammaSpatial::part(base,5)->model;
        const int index=std::min(scene.row,mesh.get_verts_count()/GammaBiome::columns-1);
        point=mesh.get_verts()[index*GammaBiome::columns+GammaBiome::mid];
        if(drive){
            const auto end=mesh.get_verts()[(index+58)*GammaBiome::columns+GammaBiome::mid];
            Fvector start=point;
            point.lerp(start,end,strstr(Core.Params,"-gamma_grove_turn")?.45f:t);
        }
    }
    if(!frame){
        auto pose=actor->XFORM();pose.c=point;pose.c.y+=.10f;actor->ForceTransform(pose);
    }
    Device.vCameraPosition=point;Device.vCameraPosition.y+=scene.lift;
    Device.vCameraDirection.set(sinf(scene.yaw),scene.pitch,-cosf(scene.yaw)).normalize();
    stagedEye=Device.vCameraPosition;
    stagedRay=Device.vCameraDirection;
    stagedFrame=Device.dwFrame;
    if(drive&&frame>=82)shot=8500+frame-82;
    else if(frame==82)shot=8400+id;
    ++tick;
}
static void step(CObject* actor){
    if(done)return;
    if(strstr(Core.Params,"-gamma_grove_survey")){surveyGroves(actor);return;}
    if(strstr(Core.Params,"-gamma_stair_check")){stairs(actor);return;}
    if(strstr(Core.Params,"-gamma_door_survey")){
        static unsigned samples=0;
        if(++samples==1)GammaDoorSurvey::run();
        done=samples>=130;return;
    }
    if(strstr(Core.Params,"-gamma_through_movie")){
        auto& frames=filmLength;
        static Fvector previous=actor->Position();
        static float length=0;
        const auto p=actor->Position();
        if(!frames){
            Console->Execute("hud_weapon off");Console->Execute("hud_draw off");Console->Execute("hud_info off");
        }
        length+=previous.distance_to(p);previous=p;
        if(length>=frames*.56f&&frames<9000)shot=1000+frames++;
    }
    if(strstr(Core.Params,"-gamma_through")){
        static bool arrived=false;
        if(!arrived){
            const bool middleOnly=strstr(Core.Params,"-gamma_jupiter_check")!=nullptr;
            if(!activeTransit)activeTransit=std::make_unique<Transit>();
            const auto status=activeTransit->step(actor,middleOnly);
            if(!status)return;
            activeTransit->stop(status==1?"arrived":"failed");
            closeTransit();
            if(status<0||middleOnly){done=true;return;}
            arrived=true;
        }
    }
    if(strstr(Core.Params,"-gamma_trail_check")){walk(actor);return;}
    static unsigned tick=0;
    static CObject* original=actor;
    const bool film=strstr(Core.Params,"-gamma_movie")!=nullptr;
    const bool timing=strstr(Core.Params,"-gamma_zone_timing")!=nullptr;
    const unsigned warm=timing?90:55,duration=timing?240:film?72:1,period=warm+duration+1;
    const unsigned id=tick/period,frame=tick%period;
    if(id>GammaAtlas::capacity){done=true;return;}
    auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    const auto* atlas=GammaAtlas::current(base);
    R_ASSERT2(atlas&&atlas->count==GammaAtlas::capacity&&actor==original,"Invalid survey session");
    if(timing){
        // Measure between consecutive main-loop samples. Include pacing,
        // rendering, presentation and the wait for the second thread.
        static FILE* csv=nullptr;
        static LARGE_INTEGER frequency{},previous{};
        if(!tick){
            csv=_fsopen("gamma-timing.csv","w",_SH_DENYWR);
            R_ASSERT(csv&&QueryPerformanceFrequency(&frequency));
            fprintf(csv,"zone,frame,width,height,us,vram_bytes,budget_bytes\n");
        }
        static unsigned long long used=0,budget=0;
        if(frame==warm-1&&!GammaVideoMemory(used,budget))used=budget=0;
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        static unsigned long long beforeCPU=0;
        static LARGE_INTEGER beforeTime{};
        if(frame==warm||frame==warm+duration){
            FILETIME created{},exit{},kernel{},user{};
            if(GetProcessTimes(GetCurrentProcess(),&created,&exit,&kernel,&user)){
                auto stamp=[](const FILETIME& t){return (u64(t.dwHighDateTime)<<32)|t.dwLowDateTime;};
                const u64 cpu=stamp(kernel)+stamp(user);
                if(frame==warm){beforeCPU=cpu;beforeTime=now;}
                else if(beforeCPU&&now.QuadPart>beforeTime.QuadPart){
                    SYSTEM_INFO system{};GetSystemInfo(&system);
                    const double busy=double(cpu-beforeCPU)*1.e-4;
                    const double elapsed=1000.0*(now.QuadPart-beforeTime.QuadPart)/frequency.QuadPart;
                    Msg("* Gamma CPU zone %u: %.3f ms per frame %.3f percent %u threads",id,
                        busy/duration,100.0*busy/elapsed/system.dwNumberOfProcessors,unsigned(system.dwNumberOfProcessors));
                }
            }
        }
        if(frame>warm)fprintf(csv,"%u,%u,%u,%u,%lld,%llu,%llu\n",id,frame-warm,Device.dwWidth,Device.dwHeight,
            (now.QuadPart-previous.QuadPart)*1000000/frequency.QuadPart,used,budget);
        previous=now;
        if(id==GammaAtlas::capacity&&frame==period-1){fclose(csv);csv=nullptr;}
    }
    const bool trail=id==GammaAtlas::capacity;
    const auto& zone=atlas->zones[trail?1:id];
    static Fvector feet;
    static float heading=0;
    static ref_light lamp;
    if(!tick){
        Console->Execute("hud_weapon off");
        Console->Execute("hud_draw off");
        Console->Execute("hud_info off");
    }
    if(!frame){
        const Fvector local[]={{-113,19.72f,-349},{-30,12,220},{100.986f,-.479f,271.949f},
                               {-46.909f,8.008f,452.835f},{-90.962f,-15.919f,91.508f}};
        if(trail){
            const auto* part=GammaSpatial::part(base,5);
            R_ASSERT(part);
            const auto& mesh=part->model;
            feet=mesh.get_verts()[(mesh.get_verts_count()/GammaBiome::columns/2-20)*GammaBiome::columns+GammaBiome::mid];
            heading=PI;
            auto pose=actor->XFORM();pose.c=feet;pose.c.y+=.09f;
            actor->ForceTransform(pose);
        }else{
        Fvector anchor=zone.global(local[id]);
        auto* space=id?&GammaSpatial::part(base,zone.package)->model:base;
        CDB::COLLIDER ray;ray.ray_options(CDB::OPT_CULL);
        float best=FLT_MAX;
        for(int j=-7;j<=7;++j)for(int k=-7;k<=7;++k){
            Fvector p{anchor.x+j*.45f,anchor.y+(id==1?48.f:1.5f),anchor.z+k*.45f};
            ray.ray_query(space,p,Fvector{0,-1,0},id==1?96.f:5.f);
            for(auto* it=ray.r_begin();it!=ray.r_end();++it){
                const auto& tri=space->get_tris()[it->id];
                const auto* v=space->get_verts();
                Fvector n;n.mknormal(v[tri.verts[0]],v[tri.verts[1]],v[tri.verts[2]]);
                if(n.y<.88f||it->material==20||it->material==58||it->material==22)continue;
                Fvector candidate=p;candidate.y-=it->range;
                float score=anchor.distance_to_sqr(candidate);
                if(score<best){feet=candidate;best=score;}
            }
        }
        R_ASSERT2(best<FLT_MAX,"No survey landing");
        if(id==4&&best>.7f){
            // Avoid shooting inside the lift. Choose a flat landing with
            // enough clearance in several directions on the adjacent floor.
            float widest=0;
            for(int j=-8;j<=8;j++)for(int k=-8;k<=8;k++){
                Fvector sample=anchor;sample.x+=j*1.65f;sample.z+=k*1.65f;sample.y+=1;
                ray.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
                ray.ray_query(space,sample,Fvector{0,-1,0},23);
                if(!ray.r_count())continue;
                sample.y-=ray.r_begin()->range;
                const auto& face=space->get_tris()[ray.r_begin()->id];
                const auto* pts=space->get_verts();
                Fvector normal;normal.mknormal(pts[face.verts[0]],pts[face.verts[1]],pts[face.verts[2]]);
                if(normal.y<.98f)continue;
                Fvector eye=sample;eye.y+=1.55f;
                ray.ray_options(CDB::OPT_ONLYNEAREST);
                ray.ray_query(space,eye,Fvector{0,1,0},6);
                if(!ray.r_count()||ray.r_begin()->range<.65f)continue;
                float score=0;
                for(int side=0;side<12;++side){
                    const float angle=side*PI_MUL_2/12;
                    ray.ray_query(space,eye,Fvector{sinf(angle),0,cosf(angle)},16);
                    const float span=ray.r_count()?ray.r_begin()->range:16;
                    if(span<1.6f){score=0;break;}
                    score+=std::min(9.f,span);
                }
                if(score>widest){widest=score;feet=sample;}
            }
        }
        if(id>=3){
            Fvector eye=feet;eye.y+=1.6f;
            float most=-1;
            for(int turn=0;turn<48;++turn){
                float score=0,a=turn*PI_MUL_2/48;
                for(float side:{-.4f,-.2f,0.f,.2f,.4f}){
                    ray.ray_options(CDB::OPT_ONLYNEAREST);
                    ray.ray_query(space,eye,Fvector{sinf(a+side),0,cosf(a+side)},24);
                    float range=ray.r_count()?ray.r_begin()->range:24;
                    score+=std::min(15.f,range)*(side==0?2.f:1.f);
                }
                if(score>most){most=score;heading=a;}
            }
            if(lamp){lamp->set_active(false);lamp.destroy();}
            if(!lamp){
                lamp=Render->light_create();
                lamp->set_type(IRender_Light::POINT);
                lamp->set_shadow(true);
                lamp->set_volumetric(true);
                lamp->set_volumetric_quality(.5f);
                lamp->set_volumetric_intensity(.18f);
                lamp->set_range(16.f);
                lamp->set_color(3.2f,3.25f,3.5f);
            }
            eye.y+=.12f;
            if(id==4){eye.x+=1.1f*sinf(heading);eye.z+=1.1f*cosf(heading);}
            lamp->set_position(eye);lamp->set_active(true);
        }
        auto pose=actor->XFORM();pose.c=feet;pose.c.y+=.09f;
        actor->ForceTransform(pose);
        }
    }
    const float yaw[]={-2.64f,2.6f,-.7f,3.13f,1.2f};
    const float t=film||timing?std::clamp((float(frame)-warm)/(duration-1),0.f,1.f):.5f;
    const float a=(id>=3?heading:yaw[id])+.85f*(t-.5f);
    Device.vCameraPosition=feet;Device.vCameraPosition.y+=1.6f;
    Device.vCameraDirection.set(sinf(a),-.065f,cosf(a)).normalize();
    stagedEye=Device.vCameraPosition;
    stagedRay=Device.vCameraDirection;
    stagedFrame=Device.dwFrame;
    if(frame==warm){
        const auto& p=actor->Position();
        CDB::COLLIDER ray;ray.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
        Fvector start=p;start.y+=.6f;
        ray.ray_query(base,start,Fvector{0,-1,0},2.f);
        const int owner=ray.r_count()?GammaSpatial::resolve(base,ray.r_begin()->id).package:-99;
        Msg("* Gamma tour: %s actor %u zone %u package %d expected %d at %.3f %.3f %.3f error %.3f",trail?"causeway":zone.name,
            unsigned(actor->ID()),trail?5:atlas->region(p),owner,trail?5:zone.package,p.x,p.y,p.z,p.distance_to(feet));
    }
    if(frame>=warm&&frame<warm+duration&&strstr(Core.Params,"-gamma_capture"))shot=int(id*duration+frame-warm);
    if(id==4&&frame==period-1&&lamp){lamp->set_active(false);lamp.destroy();}
    ++tick;
}
static void capture(){
    if(shot<0)return;
    char name[32];sprintf_s(name,"gr-zone-%04d.jpg",shot);shot=-1;
    Render->Screenshot(IRender_interface::SM_NORMAL,name);
}
}

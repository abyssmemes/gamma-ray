#include "../Include/xrRender/Kinematics.h"
#include "../Include/xrRender/KinematicsAnimated.h"
namespace GammaCourier {
using GammaNavigation::Route;
using GammaJourney::State;

struct Body final : ISpatial, IRenderable {
    IKinematicsAnimated* motion=nullptr;
    IKinematics* skeleton=nullptr;
    unsigned draws=0,poses=0,animated=0;
    u16 foot=u16(-1);
    Fvector previousFoot{};
    bool registered=false,walking=false;
    MotionID walk,idle;
    Fvector direction{0,0,-1};
    Body():ISpatial(g_SpatialSpace){spatial.type|=STYPE_RENDERABLE;}
    ~Body() override {if(registered)spatial_unregister();}
    IRenderable* dcast_Renderable()override{return this;}
    BOOL renderable_ShadowGenerate()override{return TRUE;}
    BOOL renderable_ShadowReceive()override{return TRUE;}
    void renderable_Render()override{
        ::Render->set_Transform(&renderable.xform);
        ::Render->add_Visual(renderable.visual);
        ++draws;
    }
    bool open(const char* name=nullptr){
        const bool resident=name!=nullptr;
        if(!name)name="actors\\stalker_neutral\\stalker_neutral_4";
        string_path path;
        if(!FS.exist(path,"$game_meshes$",name,".ogf")){
            Msg("! Gamma body: missing model %s",name);return false;
        }
        renderable.visual=::Render->model_Create(name);
        if(!renderable.visual)return false;
        motion=renderable.visual->dcast_PKinematicsAnimated();
        skeleton=renderable.visual->dcast_PKinematics();
        if(!motion||!skeleton)return false;
        walk=motion->ID_Cycle_Safe("norm_walk_fwd_0");
        idle=motion->ID_Cycle_Safe("norm_idle_0");
        MotionID head=motion->ID_Cycle_Safe("head_idle_0");
        MotionID torso=motion->ID_Cycle_Safe(resident?"norm_torso_0_idle_0":"norm_torso_0_walk_0");
        if(!torso.valid())torso=motion->ID_Cycle_Safe("norm_torso_0_idle_0");
        if(!torso.valid())torso=motion->ID_Cycle_Safe("norm_torso_0_aim_0");
        if(!resident)Msg("* Gamma courier: cycles %d %d %d %d",int(walk.valid()),int(idle.valid()),int(head.valid()),int(torso.valid()));
        if(!walk.valid()||!idle.valid()||!head.valid()||!torso.valid())return false;
        foot=skeleton->LL_BoneID("bip01_l_foot");
        motion->PlayCycle(idle,FALSE);
        motion->PlayCycle(torso,FALSE);
        motion->PlayCycle(head,FALSE);
        return true;
    }
    void pose(Fvector feet,Fvector facing,bool moving){
        if(moving!=walking){
            motion->PlayCycle(moving?walk:idle,TRUE);
            walking=moving;
        }
        facing.y=0;
        if(facing.square_magnitude()>.001f)direction=facing.normalize();
        auto& m=renderable.xform;
        m.k=direction;m.j.set(0,1,0);m.i.crossproduct(m.j,m.k);m.c=feet;
        spatial.sphere.P=feet;spatial.sphere.P.y+=.95f;spatial.sphere.R=1.35f;
        if(!registered){spatial_register();registered=true;}
        else spatial_move();
        motion->UpdateTracks();
        skeleton->CalculateBones_Invalidate();skeleton->CalculateBones(TRUE);
        if(foot<skeleton->LL_BoneCount()){
            auto pos=skeleton->LL_GetTransform(foot).c;
            if(poses&&walking&&previousFoot.distance_to_sqr(pos)>.000001f)++animated;
            previousFoot=pos;
        }
        ++poses;
    }
};
struct Presence {
    Body* body=nullptr;
    unsigned created=0,retired=0,blocked=0;
    bool failed=false,moving=false,placed=false;
    Fvector feet{},previous{};
    void hide(){
        placed=false;
        if(!body)return;
        Msg("* Gamma courier: retire poses %u animation %u draws %u",body->poses,body->animated,body->draws);
        xr_delete(body);++retired;
    }
    // The controller owns the next logical step only after its swept volume
    // and the supporting surface have been accepted by the active ObjectSpace.
    static bool supported(CDB::MODEL* base,Fvector& target,const Fvector* start){
        const float y=target.y;
        if(!GammaNavigation::support(base,target)||_abs(target.y-y)>.45f)return false;
        if(start&&(_abs(target.y-start->y)>.32f||!GammaNavigation::clear(base,*start,target)))return false;
        Fbox swept;
        swept.set(target,target);
        if(start)swept.modify(*start);
        swept.min.x-=.20f;swept.max.x+=.20f;swept.min.z-=.20f;swept.max.z+=.20f;
        swept.min.y+=.32f;swept.max.y+=1.75f;
        Fvector centre,radius;
        swept.getcenter(centre);swept.getradius(radius);
        CDB::COLLIDER box;box.box_options(CDB::OPT_FULL_TEST);
        box.box_query(base,centre,radius);
        for(auto* it=box.r_begin();it!=box.r_end();++it)
            if(GammaNavigation::solid(u16(it->material)))return false;
        return true;
    }
    bool advance(CDB::MODEL* base,const Route& path,State& current,GammaJourney::Events& events,const Fvector& player){
        State next=current;
        auto pending=events;
        GammaJourney::step(path,next,player,pending);
        moving=false;
        if(next.nearby){
            auto target=GammaJourney::position(path,next);
            if(target.distance_to_sqr(player)<1.f||!supported(base,target,placed?&feet:nullptr)){
                if(!blocked)Msg("* Gamma courier: waiting at %u (%.2f %.2f %.2f)",current.tick,target.x,target.y,target.z);
                previous=feet;++blocked;return false;
            }
            moving=next.tick!=current.tick;
            previous=placed?feet:target;
            feet=target;placed=true;
        }else hide();
        blocked=0;
        current=next;events=pending;
        return true;
    }
    void show(const Route& path,const State& s,float fraction){
        if(failed||!s.nearby||!placed)return;
        if(!body){
            body=xr_new<Body>();
            if(!body->open()){
                Msg("! Gamma courier: could not create animated body");
                xr_delete(body);failed=true;return;
            }
            ++created;
        }
        float distance=.001f*s.travelMm;
        bool out=distance<path.length();
        if(!out)distance=2*path.length()-distance;
        Fvector dir;dir.sub(path.point(distance+(out?.8f:-.8f)),feet);
        Fvector displayed;displayed.lerp(previous,feet,fraction);
        body->pose(displayed,dir,moving);
    }
};
// Probe the same controller across the entire path, including the part
// normally traversed without a body while the player stays at the start.
static bool corridor(CDB::MODEL* base,const Route& path){
    State state;
    GammaJourney::Events events;
    Presence probe;
    while(state.travelMm<2*GammaJourney::length(path)){
        auto observer=GammaJourney::position(path,state);
        if(!state.delivered()&&state.travelMm+GammaJourney::stepMm>=GammaJourney::length(path)){
            const unsigned tick=state.tick;
            if(probe.advance(base,path,state,events,observer)||state.tick!=tick||state.delivered()||events.delivered)return false;
            Msg("* Gamma courier: task held %u",tick);
        }
        observer.x+=3.f;
        if(!probe.advance(base,path,state,events,observer)||!state.nearby)return false;
    }
    auto observer=probe.feet;
    observer.x+=100.f;
    if(!probe.advance(base,path,state,events,observer)||state.nearby||probe.placed)return false;
    observer.x-=97.f;
    if(!probe.advance(base,path,state,events,observer)||!state.nearby||!probe.placed)return false;
    Msg("* Gamma courier: corridor %u steps deliveries %u",state.tick,events.delivered);
    return events.delivered==1&&events.departures==1&&events.nearby==1;
}
}

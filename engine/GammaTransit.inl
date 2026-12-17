namespace GammaZoneTour {
struct Transit {
    GammaNavigation::Plan plan;
    FILE* trace=nullptr;
    CObject* actor=nullptr;
    bool moving=false;
    unsigned tick=0,cursor=0,last=0;
    ~Transit(){if(trace)fclose(trace);}
    void stop(const char* name){
        if(moving)g_pGameLevel->IR_OnKeyboardRelease(DIK_W);
        moving=false;
        if(trace){fclose(trace);trace=nullptr;}
        Msg("* Gamma transit: %s node %u of %u ticks %u",name,cursor,unsigned(plan.search.path.size()),tick);
    }
    // Return 1 at the approach, -1 on failed navigation, otherwise 0.
    int step(CObject* player,bool middleOnly){
        auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
        auto& search=plan.search;
        if(!actor){
            actor=player;
            if(!plan.begin(base))return -1;
            trace=_fsopen("gamma-transit.csv","w",_SH_DENYWR);
            if(!trace)return -1;
            fputs("tick,actor,node,total,x,y,z,target_x,target_y,target_z,package\n",trace);
            if(middleOnly){
                auto pose=actor->XFORM();pose.c=search.start;pose.c.y+=.12f;
                actor->ForceTransform(pose);
            }
        }
        if(actor!=player)return -1;
        if(!middleOnly){
            auto& pass=GammaPassWalk::walk();
            if(!pass.done){
                pass.update(player,true);pass.syncContacts();return 0;
            }
            if(player->Position().z>-1059.5f)return -1;
        }
        if(plan.poll()!=1)return plan.status;
        ++tick;
        const auto& path=search.path;
        const auto p=player->Position();
        const unsigned end=unsigned(path.size()-1);
        float nearest=FLT_MAX;
        unsigned here=cursor;
        for(unsigned j=cursor;j<=std::min(end,cursor+9);++j){
            float dist=p.distance_to_sqr(path[j]);
            if(dist<nearest){nearest=dist;here=j;}
        }
        if(here>cursor){cursor=here;last=tick;}
        unsigned goal=std::min(end,cursor+1);
        while(goal<end&&goal<cursor+5&&p.distance_to_sqr(path[goal])<2.25f)++goal;
        Fvector target=path[goal];
        CDB::COLLIDER ray;ray.ray_options(CDB::OPT_ONLYNEAREST|CDB::OPT_CULL);
        Fvector feet=p;feet.y+=.48f;
        ray.ray_query(base,feet,Fvector{0,-1,0},2.5f);
        int owner=ray.r_count()?GammaSpatial::resolve(base,ray.r_begin()->id).package:-99;
        fprintf(trace,"%u,%u,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%d\n",tick,unsigned(actor->ID()),cursor,end,p.x,p.y,p.z,target.x,target.y,target.z,owner);
        if(!(tick%30))fflush(trace);
        if(p.distance_to_sqr(search.finish)<.7f&&cursor+2>=end)return 1;
        if(tick-last>140||nearest>36.f||tick>13500)return -1;
        const auto& d=Device.vCameraDirection;
        float dx=target.x-p.x,dz=target.z-p.z;
        float angle=atan2f(d.z*dx-d.x*dz,d.x*dx+d.z*dz);
        int turn=int(std::clamp(angle*155.f,-85.f,85.f));
        if(turn)g_pGameLevel->IR_OnMouseMove(turn,0);
        if(tick<=12||_abs(angle)>.9f){
            if(moving)g_pGameLevel->IR_OnKeyboardRelease(DIK_W);
            moving=false;
        }else{
            if(!moving)g_pGameLevel->IR_OnKeyboardPress(DIK_W);
            moving=true;g_pGameLevel->IR_OnKeyboardHold(DIK_W);
        }
        return 0;
    }
};
static std::unique_ptr<Transit> activeTransit;
static void closeTransit(){activeTransit.reset();}
}

// One placement in the upper lobby. From there the actor uses only W and mouse input.
static void stairs(CObject* actor){
    static std::vector<Fvector> path;
    static unsigned tick=0,stall=0,goal=1;
    static FILE* log=nullptr;
    static bool moving=false;
    auto* base=g_pGameLevel->ObjectSpace.GetStaticModel();
    const auto* atlas=GammaAtlas::current(base);
    R_ASSERT(atlas&&atlas->shaft.flights);
    const auto& s=atlas->shaft;
    if(!tick++){
        log=_fsopen("gamma-stair-walk.csv","w",_SH_DENYWR);
        R_ASSERT(log);
        fprintf(log,"tick,actor,goal,total,x,y,z,package,region\n");
        auto add=[&](float x,float y,float z){path.push_back({s.x+x,y,s.z+z});};
        add(0,s.top,-2);
        add(0,s.top,1.25f);
        for(unsigned i=0;i<s.flights;++i){
            const float x=(i%2?1:-1)*s.half*.5f;
            const float z=i%2?s.depth-1.33f:1.33f;
            const float dy=(s.bottom-s.top)/s.flights;
            add(x,s.top+i*dy,z);add(x,s.top+(i+1)*dy,s.depth-z);
        }
        add(0,s.bottom,1.25f);add(0,s.bottom,-2);
        for(int i=int(path.size())-2;i>=0;--i){auto p=path[i];path.push_back(p);}
        auto pose=actor->XFORM();pose.c=path.front();pose.c.y+=.12f;actor->ForceTransform(pose);
        Device.time_factor(2.f);
        Console->Execute("hud_weapon off");Console->Execute("hud_draw off");Console->Execute("hud_info off");
        return;
    }
    const auto p=actor->Position();
    Fvector rayOrigin=p;rayOrigin.y+=.35f;
    CDB::COLLIDER ray;ray.ray_options(CDB::OPT_ONLYNEAREST);
    ray.ray_query(base,rayOrigin,Fvector{0,-1,0},1.2f);
    const int owner=ray.r_count()?GammaSpatial::resolve(base,ray.r_begin()->id).package:-99;
    fprintf(log,"%u,%u,%u,%u,%.4f,%.4f,%.4f,%d,%u\n",tick,unsigned(actor->ID()),goal,unsigned(path.size()-1),
        p.x,p.y,p.z,owner,atlas->region(p));
    if(tick%30==0)fflush(log);
    if(tick==50||tick==160||tick==420||tick==1500)shot=8000+int(tick/10);
    static bool lower=false;
    if(!lower&&owner==4){shot=8250;lower=true;}
    if(p.distance_to_sqr(path[goal])<.34f*.34f){
        ++goal;stall=0;
    }
    if(goal==path.size()||++stall>400||tick>=22000){
        if(moving)g_pGameLevel->IR_OnKeyboardRelease(DIK_W);
        Msg("* Gamma stair: reached %u/%u in %u frames",goal-1,unsigned(path.size()-1),tick);
        Device.time_factor(1.f);fclose(log);done=true;return;
    }
    const auto& d=Device.vCameraDirection;
    const float dx=path[goal].x-p.x,dz=path[goal].z-p.z;
    const float angle=atan2f(d.z*dx-d.x*dz,d.x*dx+d.z*dz);
    const int turn=int(std::clamp(angle*155.f,-125.f,125.f));
    if(turn)g_pGameLevel->IR_OnMouseMove(turn,0);
    if(tick<40||_abs(angle)>.64f){
        if(moving)g_pGameLevel->IR_OnKeyboardRelease(DIK_W);
        moving=false;return;
    }
    if(!moving)g_pGameLevel->IR_OnKeyboardPress(DIK_W);
    moving=true;g_pGameLevel->IR_OnKeyboardHold(DIK_W);
}

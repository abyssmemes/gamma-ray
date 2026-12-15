// Station checkpoint diagnostic. Input goes through the normal key and
// camera handlers. Neither actor nor resident is repositioned by the test.
struct ContactCheck {
    bool enabled=false,forward=false,back=false,used=false;
    u64 target=0;
    unsigned hold=0,retreat=0;
    void release(IGame_Level* level){
        if(level==g_pGameLevel&&level){
            if(forward)level->IR_OnKeyboardRelease(DIK_W);
            if(back)level->IR_OnKeyboardRelease(DIK_S);
        }
        forward=back=false;
    }
    const char* step(IGame_Level* level,CDB::MODEL* base,const Fvector& p,int ticks,
                     const GammaContact::Hits& hits,FILE* trace,bool& capture){
        if(ticks>650)return "contact timeout";
        auto& scene=GammaResidents::scene();
        if(!target){
            if(ticks<35)return nullptr;
            const auto* selected=scene.visible(base,Device.vCameraPosition);
            if(!selected)return nullptr;
            target=selected->source.id;
            Msg("* Gamma contact: target %llu",target);
        }
        const auto it=scene.active.find(target);
        if(it==scene.active.end()||!it->second.body)return "contact target lost";
        const auto& feet=it->second.feet;
        Fvector delta;delta.sub(feet,p);
        const auto& dir=Device.vCameraDirection;
        float angle=atan2f(dir.z*delta.x-dir.x*delta.z,dir.x*delta.x+dir.z*delta.z);
        const float range=std::hypot(delta.x,delta.z);
        fprintf(trace,"%d,%llu,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%llu,%u,%.5f\n",
            ticks,target,p.x,p.y,p.z,feet.x,feet.y,feet.z,range,angle,back?2u:(forward?1u:0u),
            hits.id,hits.count,hits.deepest);
        if(ticks%30==0)fflush(trace);
        if(range<.35f)return "contact penetration";
        if(hits.id==target&&hits.count&&forward)++hold;
        if(hold>=12&&!used){
            level->IR_OnKeyboardPress(DIK_F);
            level->IR_OnKeyboardRelease(DIK_F);
            used=true;
        }
        if(hold>=25){
            if(!back){
                release(level);
                capture=true;
                level->IR_OnKeyboardPress(DIK_S);back=true;
            }
            level->IR_OnKeyboardHold(DIK_S);
            if(++retreat>=55)return range>2.f?"contact ready":"contact blocked";
            return nullptr;
        }
        // Maintain a radial approach. A fixed view naturally slides past
        // the cylinder once the first contact deflects the actor.
        const int turn=int(std::clamp(angle*(hold?275.f:155.f),-85.f,85.f));
        if(turn)level->IR_OnMouseMove(turn,0);
        if(forward&&_abs(angle)>.55f){level->IR_OnKeyboardRelease(DIK_W);forward=false;}
        if(!forward&&_abs(angle)<.025f){level->IR_OnKeyboardPress(DIK_W);forward=true;}
        if(forward)level->IR_OnKeyboardHold(DIK_W);
        return nullptr;
    }
};

struct GateCheck {
    bool enabled=false,resume=false;
    bool replay=false;
    unsigned revision=0,attempt=0;
    unsigned held=0,requested=0;
    bool announced=false;
    template<class Walk>
    bool update(Walk& w,CDB::MODEL* base,const Fvector& p){
        const auto& r=w.navigation;
        auto& s=w.courier;
        auto& e=w.events;
        if(w.ticks>1700){w.stop("access timeout");return true;}
        if(requested){
            if(unsigned(w.ticks)==requested+30){
                if(!w.presence.body||s.closed!=3||GammaJourney::waiting(r,s)!=1||e.crossed||s.delivered()){
                    w.stop("access save failed");return true;
                }
                Msg("* Gamma access: checkpoint tick %u waited %u mask %u actor %.3f %.3f %.3f",
                    s.tick,s.waited,s.closed,p.x,p.y,p.z);
                w.writes=0;
                Console->Execute("save gamma_gate_check");
            }
            if(unsigned(w.ticks)>=requested+60&&w.writes)w.stop("access saved");
            return true;
        }
        if(resume&&!announced){
            if(!GammaSave::loading()||s.changes!=2||s.closed!=3||!s.waited||
               !s.nearby||s.delivered()||GammaJourney::waiting(r,s)!=1){
                w.stop("access restore failed");return true;
            }
            Msg("* Gamma access: restored tick %u waited %u mask %u actor %.3f %.3f %.3f",
                s.tick,s.waited,s.closed,p.x,p.y,p.z);
            announced=true;
        }
        if(!s.changes)return true;
        for(unsigned n=0;n<(resume?80u:8u);++n){
            const unsigned gate=GammaJourney::crossing(r,s);
            const unsigned before=s.tick,count=e.crossed,deliveries=e.delivered;
            if(!w.presence.advance(base,r,s,e,p)){
                w.stop("access movement blocked");return true;
            }
            if(replay){
                auto xyz=GammaJourney::position(r,s);
                const auto mm=[](float v){return int(std::round(v*1000.f));};
                if(fprintf(w.trace,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%d,%d,%d,%u\n",
                    unsigned(w.ticks),++attempt,s.tick,s.waited,s.closed,s.changes,s.travelMm,s.nearby,
                    s.task.completedAt,e.crossed,e.delivered,e.departures,e.nearby,
                    mm(xyz.x),mm(xyz.y),mm(xyz.z),GammaJourney::checksum(s,revision))<0){
                    w.stop("replay write failed");return true;
                }
            }
            if(gate&s.closed){
                if(s.tick!=before||e.crossed!=count||e.delivered!=deliveries){
                    w.stop("access leaked");return true;
                }
                if(!held)Msg("* Gamma access: hold link %u tick %u near %u delivered %u waited %u",
                    gate,s.tick,s.nearby,s.task.completedAt,s.waited);
                ++held;
                break;
            }
            if(e.crossed!=count){
                Msg("* Gamma access: cross %u link %u tick %u held %u waited %u delivered %u",
                    e.crossed,gate,s.tick,held,s.waited,s.task.completedAt);
                if(held<20||!gate||s.tick!=before+1){w.stop("access crossed early");return true;}
                held=0;
                if(e.crossed==4)break;
            }
        }
        w.presence.show(r,s,1.f);
        if(resume){
            if(e.crossed==4){
                Msg("* Gamma access: final tick %u changes %u delivered %u far %u near %u",
                    s.tick,s.changes,e.delivered,e.departures,e.nearby);
                w.stop(s.changes==8&&!s.closed&&e.delivered==1&&e.departures==1&&e.nearby==1&&
                    w.presence.body&&!w.presence.failed?"access ready":"access failed");
            }
            return true;
        }
        if(-p.z>=420.f){
            if(w.moving)w.level->IR_OnKeyboardRelease(DIK_W);
            w.moving=false;
            if(held>=20&&s.nearby)requested=w.ticks;
            return true;
        }
        return false;
    }
};

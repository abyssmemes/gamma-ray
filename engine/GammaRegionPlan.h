#pragma once
#include <algorithm>
#include <cmath>

namespace GammaStreaming {
// Predict only from physical motion. A mouse turn must not expel the
// geometry underfoot. Reversing direction discards the old velocity.
struct Motion {
    double x=0,z=0;
    float vx=0,vz=0;
    bool started=false;
    void step(double px,double pz,float dt){
        float dx=float(px-x),dz=float(pz-z);
        x=px;z=pz;
        if(!started||dt<=0||dt>.2f||dx*dx+dz*dz>10000*dt*dt){
            started=true;vx=vz=0;return;
        }
        if(vx*dx+vz*dz<0)vx=vz=0;
        float blend=1-std::exp(-9*dt);
        vx+=(dx/dt-vx)*blend;
        vz+=(dz/dt-vz)*blend;
    }
    float lead()const{return std::min(2.f,24.f/std::max(.001f,std::hypot(vx,vz)));}
};
struct Portal {
    enum State {Empty,Loading,Ready,Retiring};
    State state=Empty;
    float outside=0;
    // Use distance along the dogleg rather than through the walls.
    static float distance(double x,double z,bool below){
        return float(std::abs(x-3.4)+std::abs(z-6)+(below?std::max(0.,x-7.46):0.));
    }
    State plan(float distance,float closing,float dt,unsigned pressure,bool entered){
        if(entered){state=Ready;outside=0;}
        const float prefetchDistance=7.f+std::clamp(closing*2.25f,0.f,9.f);
        const float dropDistance=pressure==2?11.f:pressure==1?14.f:18.f;
        if(distance<=prefetchDistance){
            if(state!=Ready)state=Loading;
            outside=0;
        }else if(distance>=dropDistance){
            outside+=dt;
            if(outside>(pressure?.25f:1.2f)&&state!=Empty)state=Retiring;
        }else outside=0;
        return state;
    }
};
}

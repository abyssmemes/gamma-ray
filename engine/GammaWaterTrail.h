#pragma once
#include <algorithm>
#include <cmath>

namespace GammaContact {
// Use the same gait for material sounds and displaced dust. Movement of the
// camera when leaning or crouching does not change the contact coordinates.
struct Gait {
    float travel=0,x=0,z=0;
    bool ready=false,airborne=false;
    enum Event { None,Stride,Landing };
    Event advance(float px,float pz,bool jumping,float crouch,float dt){
        float dx=px-x,dz=pz-z;
        const float moved=std::sqrt(dx*dx+dz*dz);
        bool cut=!ready||dt<0||dt>.25f||moved>.45f;
        bool landing=airborne&&!jumping&&!cut;
        ready=true;x=px;z=pz;airborne=jumping;
        if(cut||jumping||landing){travel=0;return landing?Landing:None;}
        if(dt==0||moved==0)return None;
        travel+=moved;
        float fast=std::clamp((moved/dt-1.6f)*.55f,0.f,1.f);
        float stride=.70f+.27f*fast-.19f*crouch;
        if(travel<stride)return None;
        travel-=stride;
        return Stride;
    }
    static float dust(Event e,float wet,float rain,float crouch){
        const float dry=std::clamp(1-1.7f*wet-2.f*rain,0.f,1.f);
        return (e==Landing?.16f:e==Stride?.045f:0.f)*dry*dry*(1-.72f*crouch);
    }
};
struct Stamp {float x=0,z=0,time=0,strength=0;};
struct Trail {
    static constexpr unsigned capacity=8;
    Stamp rings[capacity]{};
    unsigned cursor=0;
    float last=-1,x=0,y=0,z=0,travel=0,end=-1;
    bool wet=false;
    // The caller supplies the height of the supporting surface BEFORE the
    // renderer clamps the walking camera to water level.
    enum Event { None, Entry, Step, Exit };
    Event advance(float now,float px,float py,float pz,float ground,bool enabled){
        const float dx=px-x,dz=pz-z,dt=now-last;
        const float distance=std::sqrt(dx*dx+dz*dz);
        const bool cut=!enabled||last<0||dt<0||dt>.25f||distance>1.5f;
        const bool water=enabled&&ground<-.015f&&py<=(wet?.035f:.008f);
        if(cut){
            *this=Trail{};
            if(enabled){last=now;x=px;y=py;z=pz;wet=water;}
            return None;
        }
        if(dt==0)return None;
        const bool leaving=wet&&!water;
        travel+=distance;
        Event event=leaving?Exit:water&&!wet?Entry:water&&travel>=.46f?Step:None;
        if(event!=None){
            float speed=std::min(5.f,(distance+std::abs(y-py))/std::max(.001f,dt));
            float power=(event==Step?.70f:event==Entry?1.f:.46f)*(.94f+.37f*speed);
            rings[cursor]={leaving?x:px,leaving?z:pz,now,power};
            cursor=(cursor+1)%capacity;
            end=now+.84f;
            travel=event==Step?std::fmod(travel,.46f):0;
        }
        x=px;y=py;z=pz;last=now;wet=water;
        return event;
    }
};
}

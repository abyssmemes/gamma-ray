#pragma once
#include <cmath>
#include <algorithm>
namespace GammaStreaming {
// A sphere which intersects a corner of the actual view may never be cold.
// Bound the frustum by its diagonal cone, then widen it during turns.
// Keep the immediate surroundings resident even when looking straight up.
struct ViewCache {
    float x=0,y=0,z=0,cosEdge=0,sinEdge=0,reach=0;
    void set(float dx,float dy,float dz,float mx,float my,float farPlane,float dt){
        const float difference=std::sqrt((dx-x)*(dx-x)+(dy-y)*(dy-y)+(dz-z)*(dz-z));
        const float sweep=reach>0?std::min(.48f,difference*.17f/std::max(.002f,dt)):0;
        x=dx;y=dy;z=dz;
        const float diagonal=std::hypot(1.f/std::max(.01f,mx),1.f/std::max(.01f,my));
        const float angle=std::min(2.4f,std::atan(diagonal)+.38f+sweep);
        reach=farPlane*std::hypot(1.f,diagonal)+36.f;
        cosEdge=std::cos(angle);sinEdge=std::sin(angle);
    }
    bool warm(float dx,float dy,float dz,float r)const{
        const float d2=dx*dx+dy*dy+dz*dz;
        if(d2<=(64+r)*(64+r))return true;
        if(d2>(reach+r)*(reach+r))return false;
        // cos(theta + asin(r / distance)) without per-cell trigonometry.
        const float along=dx*x+dy*y+dz*z;
        return along>=cosEdge*std::sqrt(d2-r*r)-sinEdge*r;
    }
    static bool retain(bool wanted,float& grace,float dt,bool pressure){
        if(wanted)grace=pressure?.28f:.85f;
        else grace=std::max(0.f,grace-std::max(0.f,dt));
        return wanted||grace>0;
    }
};
}

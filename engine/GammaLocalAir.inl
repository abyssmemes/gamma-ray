// World-space local media for bounded interiors and short outdoor effects.
// The owning scene supplies the bounds. No dependency on a specific game.
struct LocalAir {
    enum Kind { Dust, Sand, Smoke };
    struct Puff { Vec p,v;float r,mass,age;Kind kind; };
    static constexpr unsigned capacity=12;
    Puff clouds[capacity]{};
    Vec lo{-10000,-10000,-10000},hi{10000,10000,10000};
    float last=-1;
    void spawn(Vec p,Kind kind,float amount){
        if(!(amount>0)||p.x<=lo.x||p.x>=hi.x||p.y<=lo.y||p.y>=hi.y||p.z<=lo.z||p.z>=hi.z)return;
        Puff* slot=clouds;
        for(auto& c:clouds){
            // Repeated emissions thicken a plume instead of spawning an
            // unbounded number of overlapping volumes.
            Vec d=p+c.p*(-1);
            if(c.mass>0&&c.kind==kind&&d.dot(d)<.11f){
                c.mass=std::min(3.f,c.mass+amount);
                c.age*=.75f;
                return;
            }
            if(c.mass<slot->mass)slot=&c;
        }
        *slot={p,{0,kind==Smoke?.22f:.43f,0},kind==Smoke?.42f:.33f,std::min(amount,3.f),0,kind};
    }
    void impulse(Vec origin,float force){
        for(auto& c:clouds)if(c.mass>0){
            Vec d=c.p+origin*(-1);
            float dist=std::sqrt(d.dot(d));
            if(dist>=4)continue;
            float weight=1-dist/4;
            c.v=c.v+d*(std::min(force,20.f)*.20f*weight*weight/std::max(.15f,dist));
            c.r=std::min(2.2f,c.r+.12f*weight);
        }
    }
    void step(float time,Vec wind,float rain){
        if(time<last)for(auto& c:clouds)c={};
        float dt=last<0?0:std::min(.1f,time-last);last=time;
        if(dt<=0)return;
        for(auto& c:clouds)if(c.mass>0){
            const bool smoke=c.kind==Smoke,sand=c.kind==Sand;
            c.age+=dt;
            Vec target=wind*(smoke?.19f:.33f);
            target.y+=smoke?.15f:sand?-.29f:-.07f;
            target.x+=.09f*std::sin(2*c.age+c.p.z);
            target.z+=.07f*std::cos(1.7f*c.age+c.p.x);
            c.v=c.v+(target+c.v*(-1))*(1-std::exp(-dt*(sand?3.8f:1.5f)));
            c.p=c.p+c.v*dt;
            c.p.x=std::clamp(c.p.x,lo.x,hi.x);
            c.p.y=std::clamp(c.p.y,lo.y,hi.y);
            c.p.z=std::clamp(c.p.z,lo.z,hi.z);
            c.r=std::min(2.2f,c.r+dt*(smoke?.17f:.26f));
            c.mass*=std::exp(-dt*((smoke?.16f:sand?1.5f:.85f)+rain*1.8f));
            if(c.mass<.006f)c={};
        }
    }
    template<class Data> void publish(Data& d,const View& view,bool enabled)const{
        d.airMin={lo.x,lo.y,lo.z,0};
        d.airMax={hi.x,hi.y,hi.z,0};
        if(!enabled)return;
        for(const auto& c:clouds)if(c.mass>0){
            Vec delta=c.p+Vec{-view.camX,-view.alt,-view.camZ};
            if(delta.dot(delta)>48*48)continue;
            const unsigned i=unsigned(d.airMin.w++);
            d.airShape[i]={c.p.x,c.p.y,c.p.z,c.r};
            d.airMedium[i]={c.mass/(.12f+c.r*c.r*c.r),float(c.kind),c.age,0};
        }
    }
};
static int airEvent=-1;
static bool airClear=false;

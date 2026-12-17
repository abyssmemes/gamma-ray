// World-space local media for bounded interiors and short outdoor effects.
// The owning scene supplies the bounds. No dependency on a specific game.
struct LocalAir {
    enum Kind { Dust, Sand, Smoke };
    struct Puff { Vec p,v;float r,mass,age;Kind kind;unsigned room=0; };
    // Room zero retains the original caller-supplied bounds. Contact between
    // rooms is explicit, so adjacent walls do not admit arbitrary flow.
    static constexpr unsigned maxRooms=airRoomCapacity,maxPortals=12;
    struct Room {Vec lo,hi;};
    struct Portal {
        unsigned a,b,axis;
        Vec start,end;
        float open,speed;
    };
    Room rooms[maxRooms]{};
    // Static room metadata belongs to the host's layout revision.
    bool sheltered[maxRooms]{};
    // Optical walls are independent of wind/rain shelter. A roof is not
    // necessarily an enclosed room. The layout owner opts in per room.
    bool opaqueWalls[maxRooms]{};
    bool exposed(Vec point)const{
        for(unsigned i=0;i<count;i++)if(contains(bounds(i),point))return !sheltered[i];
        return false;
    }
    Portal doors[maxPortals]{};
    unsigned count=1,doorCount=0,exterior=~0u;
    unsigned roomAt(Vec point)const{
        unsigned id=0;
        while(id<count&&!contains(bounds(id),point))++id;
        return id;
    }
    Room bounds(unsigned index)const{return index?rooms[index]:Room{lo,hi};}
    static float coord(Vec v,unsigned k){return k==0?v.x:k==1?v.y:v.z;}
    static bool contains(Room r,Vec p){
        return p.x>r.lo.x&&p.y>r.lo.y&&p.z>r.lo.z&&p.x<r.hi.x&&p.y<r.hi.y&&p.z<r.hi.z;
    }
    unsigned addRoom(Vec low,Vec high){
        check(count<maxRooms&&low.x<high.x&&low.y<high.y&&low.z<high.z,"air room bounds");
        for(unsigned i=0;i<count;i++){
            auto b=bounds(i);
            check(low.x>=b.hi.x||low.y>=b.hi.y||low.z>=b.hi.z||
                high.x<=b.lo.x||high.y<=b.lo.y||high.z<=b.lo.z,"overlapping air rooms");
        }
        rooms[count]={low,high};
        return count++;
    }
    // Positive speed carries smoke from the lower to the higher coordinate.
    unsigned connect(unsigned a,unsigned b,unsigned axis,Vec start,Vec end,float open,float speed,bool enclosed=true){
        check(doorCount<maxPortals&&a<count&&b<count&&axis<3&&a!=b&&
            open>=0&&open<=1&&std::isfinite(speed),"air portal");
        auto left=bounds(a),right=bounds(b);
        for(unsigned k=0;k<3;k++){
            float s=coord(start,k),e=coord(end,k);
            if(k==axis)check(s==e&&s==coord(left.hi,k)&&s==coord(right.lo,k),"air wall plane");
            else check(s<e&&s>=std::max(coord(left.lo,k),coord(right.lo,k))&&
                e<=std::min(coord(left.hi,k),coord(right.hi,k)),"air opening bounds");
        }
        // A shared doorway normally links two enclosed rooms. Hosts
        // modelling a wind corridor can opt out of optical boundaries.
        if(enclosed)opaqueWalls[a]=opaqueWalls[b]=true;
        doors[doorCount]={a,b,axis,start,end,open,speed};
        return doorCount++;
    }
    static constexpr unsigned capacity=12;
    Puff clouds[capacity]{};
    Vec lo{-10000,-10000,-10000},hi{10000,10000,10000};
    float last=-1;
    void spawn(Vec p,Kind kind,float amount){
        if(!(amount>0))return;
        unsigned id=0;
        while(id<count&&!contains(bounds(id),p))++id;
        if(id==count)return;
        Puff* slot=clouds;
        for(auto& c:clouds){
            // Repeated emissions thicken a plume instead of spawning an
            // unbounded number of overlapping volumes.
            Vec d=p+c.p*(-1);
            if(c.mass>0&&c.room==id&&c.kind==kind&&d.dot(d)<.11f){
                c.mass=std::min(3.f,c.mass+amount);
                c.age*=.75f;
                return;
            }
            if(c.mass<slot->mass)slot=&c;
        }
        *slot={p,{0,kind==Smoke?.22f:.43f,0},kind==Smoke?.42f:.33f,std::min(amount,3.f),0,kind,id};
    }
    void impulse(Vec origin,float force){
        const unsigned room=roomAt(origin);
        for(auto& c:clouds)if(c.mass>0){
            if(c.room!=room)continue;
            Vec d=c.p+origin*(-1);
            float dist=std::sqrt(d.dot(d));
            if(dist>=4)continue;
            float weight=1-dist/4;
            c.v=c.v+d*(std::min(force,20.f)*.20f*weight*weight/std::max(.15f,dist));
            c.r=std::min(2.2f,c.r+.12f*weight);
        }
    }
    // Advect the portion of a plume intersecting an open rectangle. Debit
    // only mass accepted by the target. Never evict another puff to transfer.
    void exchange(float dt){
        if(dt<=0||!doorCount)return;
        float remaining[capacity]{};
        for(unsigned i=0;i<capacity;i++)remaining[i]=clouds[i].mass;
        for(unsigned j=0;j<doorCount;j++){
            const Portal& door=doors[j];
            if(!(door.open>0))continue;
            for(unsigned i=0;i<capacity;i++){
                auto& src=clouds[i];
                if(src.kind!=Smoke||remaining[i]<=0||(src.room!=door.a&&src.room!=door.b))continue;
                float sign=src.room==door.a?1.f:-1.f;
                float flow=(door.speed+coord(src.v,door.axis))*sign;
                if(flow<=0)continue;
                Vec point{std::clamp(src.p.x,door.start.x,door.end.x),
                    std::clamp(src.p.y,door.start.y,door.end.y),std::clamp(src.p.z,door.start.z,door.end.z)};
                Vec delta=src.p+point*(-1);
                float overlap=1-delta.dot(delta)/(src.r*src.r);
                if(overlap<=0)continue;
                unsigned id=src.room==door.a?door.b:door.a;
                Vec axis{float(door.axis==0),float(door.axis==1),float(door.axis==2)};
                auto room=bounds(id);
                float inset=std::min(.075f,.5f*coord(room.hi+room.lo*(-1),door.axis));
                Vec p=point+axis*(sign*inset);
                Puff* dest=nullptr;
                for(auto& c:clouds){
                    if(!c.mass&&!dest)dest=&c;
                    Vec diff=c.p+p*(-1);
                    if(c.mass&&c.room==id&&c.kind==Smoke&&diff.dot(diff)<.16f){dest=&c;break;}
                }
                if(!dest)continue;
                float rate=std::clamp(door.open,0.f,1.f)*overlap*flow/src.r;
                float sent=std::min(3.f-dest->mass,remaining[i]*(1-std::exp(-rate*dt)));
                if(!(sent>0))continue;
                if(!dest->mass)*dest={p,axis*(sign*std::min(2.f,flow)),std::min(.42f,src.r),0,src.age,Smoke,id};
                dest->mass+=sent;src.mass-=sent;remaining[i]-=sent;
            }
        }
    }
    #include "GammaAirEvents.inl"
    void step(float time,Vec wind,float rain){
        if(time<last){for(auto& c:clouds)c={};gustTick=-1;}
        float dt=last<0?0:std::min(.1f,time-last);last=time;
        if(dt<=0)return;
        for(auto& c:clouds)if(c.mass>0){
            const bool smoke=c.kind==Smoke,sand=c.kind==Sand;
            c.age+=dt;
            Vec target=sheltered[c.room]?Vec{}:wind*(smoke?.19f:.33f);
            target.y+=smoke?.15f:sand?-.29f:-.07f;
            target.x+=.09f*std::sin(2*c.age+c.p.z);
            target.z+=.07f*std::cos(1.7f*c.age+c.p.x);
            c.v=c.v+(target+c.v*(-1))*(1-std::exp(-dt*(sand?3.8f:1.5f)));
            const Vec next=c.p+c.v*dt;
            if(c.room!=exterior||roomAt(next)==exterior)c.p=next;
            else c.v={};
            const auto box=bounds(c.room);
            c.p.x=std::clamp(c.p.x,box.lo.x,box.hi.x);
            c.p.y=std::clamp(c.p.y,box.lo.y,box.hi.y);
            c.p.z=std::clamp(c.p.z,box.lo.z,box.hi.z);
            c.r=std::min(2.2f,c.r+dt*(smoke?.17f:.26f));
            c.mass*=std::exp(-dt*((smoke?.16f:sand?1.5f:.85f)+(sheltered[c.room]?0.f:rain*1.8f)));
            if(c.mass<((smoke&&doorCount)?.0001f:.006f))c={};
        }
        exchange(dt);
    }
    float visibleRadius(const Puff& c)const{
        // Trim an outdoor sphere to the nearest authored wall. The
        // interior uses exact ray/box clipping in the combine shader.
        float radius=c.r;
        if(c.room==exterior)for(unsigned j=0;j<exterior;j++){
            const auto r=bounds(j);
            Vec delta{std::clamp(c.p.x,r.lo.x,r.hi.x)-c.p.x,
                std::clamp(c.p.y,r.lo.y,r.hi.y)-c.p.y,std::clamp(c.p.z,r.lo.z,r.hi.z)-c.p.z};
            radius=std::min(radius,std::sqrt(delta.dot(delta)));
        }
        return radius;
    }
    template<class Data> void publish(Data& d,const View& view,bool enabled)const{
        d.airMin={lo.x,lo.y,lo.z,0};
        d.airMax={hi.x,hi.y,hi.z,float(count)};
        unsigned mask=0;
        for(unsigned i=0;i<count;i++)if(opaqueWalls[i])mask|=1u<<i;
        d.airWalls={float(mask),float(doorCount),0,0};
        if(mask)for(unsigned i=0;i<doorCount;i++){
            const auto& p=doors[i];
            // Portals lie on a shared plane. Encode the pair in one byte.
            d.doorStart[i]={p.start.x,p.start.y,p.start.z,float(p.a+16*p.b)};
            d.doorEnd[i]={p.end.x,p.end.y,p.end.z,p.open};
        }
        for(unsigned i=0;i<count;i++){
            auto b=bounds(i);
            d.roomMin[i]={b.lo.x,b.lo.y,b.lo.z,0};
            d.roomMax[i]={b.hi.x,b.hi.y,b.hi.z,0};
        }
        if(!enabled)return;
        for(const auto& c:clouds)if(c.mass>0){
            Vec delta=c.p+Vec{-view.camX,-view.alt,-view.camZ};
            if(delta.dot(delta)>48*48)continue;
            float radius=visibleRadius(c);
            if(radius<.001f)continue;
            const unsigned i=unsigned(d.airMin.w++);
            d.airShape[i]={c.p.x,c.p.y,c.p.z,radius};
            d.airMedium[i]={c.mass/(.12f+c.r*c.r*c.r),float(c.kind),c.age,float(c.room)};
        }
    }
};
static int airEvent=-1;
static bool airClear=false;

#include "GammaResidents.h"
#include <map>
#include <set>

namespace GammaResidents {
constexpr unsigned capacity=16;
constexpr float enter=75.f,leave=96.f;
struct Near {
    Record source;
    Fvector feet,offset;
    GammaCourier::Body* body=nullptr;
    bool retained=false;
};
struct Scene {
    IGame_Level* level=nullptr;
    IsOffline isOffline=nullptr;
    std::vector<Record> records;
    std::map<u64,Near> active;
    std::set<u64> missing;
    unsigned epoch=0,peak=0,created=0,removed=0,changes=0,submissions=0;
    bool dirty=false,logged=false;
    float separation=FLT_MAX,largestStep=0;
    unsigned spread=0;
    const Near* visible(CDB::MODEL* base,const Fvector& camera)const{
        float best=FLT_MAX;
        const Near* closest=nullptr;
        for(const auto& pair:active){
            const auto& item=pair.second;
            if(!item.body)continue;
            Fvector eye=item.feet;eye.y+=1.45f;
            Fvector delta;delta.sub(eye,camera);
            const float distance=delta.magnitude();
            if(distance<.5f||distance>=best||_abs(delta.y)>distance*.3f)continue;
            CDB::COLLIDER ray;ray.ray_options(0);
            ray.ray_query(base,camera,delta.div(distance),distance);
            bool blocked=false;
            for(auto* it=ray.r_begin();it!=ray.r_end();++it){
                if(GammaNavigation::solid(u16(it->material))){blocked=true;break;}
            }
            if(!blocked){best=distance;closest=&item;}
        }
        return closest;
    }
    static float planar(const Fvector& a,const Fvector& b){
        const float x=a.x-b.x,z=a.z-b.z;
        return x*x+z*z;
    }
    bool available(const Fvector& point,u64 except)const{
        for(const auto& pair:active){
            if(pair.first==except)continue;
            const auto& other=pair.second.feet;
            if(_abs(point.y-other.y)<1.8f&&planar(point,other)<.85f*.85f)return false;
        }
        return true;
    }
    // Squad members often share a single offline graph vertex. Only offset
    // their visible poses, retaining the server's exact anchor for the save.
    bool place(CDB::MODEL* base,const Record& row,const Fvector& player,Near& item){
        for(int i=0;i<=24;i++){
            const float angle=(i-1)*PI_MUL_2/(i<=8?8.f:16.f);
            const float distance=i==0?0.f:(i<=8?1.10f:1.90f);
            Fvector offset{cosf(angle)*distance,0,sinf(angle)*distance};
            Fvector feet;feet.add(row.position,offset);
            if(feet.distance_to_sqr(player)<1.f||!available(feet,0))continue;
            if(!GammaCourier::Presence::supported(base,feet,nullptr)||!available(feet,0))continue;
            if(i&&!GammaNavigation::clear(base,row.position,feet))continue;
            item=Near{row,feet,offset,nullptr,true};
            if(i)++spread;
            return true;
        }
        return false;
    }
    void retire(Near& item){
        if(!item.body)return;
        submissions+=item.body->draws;
        Msg("* Gamma residents: leave %llu poses %u draws %u",item.source.id,item.body->poses,item.body->draws);
        xr_delete(item.body);
        ++removed;
    }
    void clear(){
        for(auto& pair:active)retire(pair.second);
        if(logged)Msg("* Gamma residents: spread %u separation %.3f step %.3f",spread,
            separation==FLT_MAX?0.f:sqrtf(separation),largestStep);
        if(logged)Msg("* Gamma residents: peak %u created %u retired %u moved %u draws %u",
            peak,created,removed,changes,submissions);
        active.clear();missing.clear();records.clear();
        peak=created=removed=changes=submissions=0;
        spread=0;separation=FLT_MAX;largestStep=0;
        level=nullptr;isOffline=nullptr;logged=dirty=false;
    }
    static bool authored(const Record& r){
        return r.slot==0xffff&&r.id>=GammaDistrict::Population::first&&
            r.id<GammaDistrict::Population::first+GammaDistrict::Population::people;
    }
    unsigned long long patrolTick=~0ull;
    void patrol(const GammaDistrict::Population& population,const GammaNavigation::Route& route,const Fvector& observer){
        if(!dirty&&patrolTick==population.elapsed/200)return;
        patrolTick=population.elapsed/200;
        records.erase(std::remove_if(records.begin(),records.end(),authored),records.end());
        for(unsigned i=0;i<population.people;++i){
            auto p=population.position(i);
            Fvector target=route.point(.001f*p.at);
            if(observer.distance_to_sqr(target)>(leave+1)*(leave+1))continue;
            const auto dir=route.point(.001f*p.at+(p.reverse?-.25f:.25f));
            Record row{population.first+i,target,-atan2f(dir.x-target.x,dir.z-target.z),0xffff,{}};
            strcpy_s(row.model,"actors\\stalker_neutral\\stalker_neutral_4");
            records.push_back(row);
        }
        dirty=true;
    }
    void step(CDB::MODEL* base,const Fvector& player){
        if(level!=g_pGameLevel||!isOffline)return;
        if(epoch!=GammaSave::serial){clear();return;}
        if(dirty){
            dirty=false;
            for(auto& pair:active)pair.second.retained=false;
            std::sort(records.begin(),records.end(),[&](const Record& a,const Record& b){
                float da=player.distance_to_sqr(a.position),db=player.distance_to_sqr(b.position);
                return da==db?a.id<b.id:da<db;
            });
            if(!logged){
                Msg("* Gamma residents: offline %u",unsigned(records.size()));
                logged=true;
            }
            for(const auto& r:records){
                if(player.distance_to_sqr(r.position)>leave*leave)break;
                auto it=active.find(r.id);
                if(it==active.end())continue;
                auto& item=it->second;
                if(item.source.slot!=r.slot||strcmp(item.source.model,r.model))continue;
                item.source=r;item.retained=true;
            }
            for(auto it=active.begin();it!=active.end();){
                if(it->second.retained){++it;continue;}
                retire(it->second);it=active.erase(it);
            }
            for(const auto& r:records){
                if(player.distance_to_sqr(r.position)>enter*enter)break;
                if(active.count(r.id)||missing.count(r.id)||(!authored(r)&&level->Objects.net_Find(r.slot)))continue;
                auto victim=active.end();
                if(active.size()>=capacity){
                    float limit=player.distance_to(r.position)+8.f;
                    for(auto it=active.begin();it!=active.end();++it){
                        const float distance=player.distance_to(it->second.source.position);
                        if(distance>limit){limit=distance;victim=it;}
                    }
                    if(victim==active.end())break;
                }
                Near item{};
                if(!place(base,r,player,item))continue;
                if(victim!=active.end()){retire(victim->second);active.erase(victim);}
                active.emplace(r.id,item);
            }
        }
        bool opened=false;
        for(auto it=active.begin();it!=active.end();){
            auto& item=it->second;
            const auto& row=item.source;
            if((!authored(row)&&(!isOffline(row)||level->Objects.net_Find(row.slot)))||player.distance_to_sqr(row.position)>leave*leave){
                retire(item);it=active.erase(it);continue;
            }
            if(!item.body){
                if(opened){++it;continue;}
                opened=true;
                item.body=xr_new<GammaCourier::Body>();
                if(!item.body->open(row.model)){
                    Msg("! Gamma residents: incompatible model %s",row.model);
                    xr_delete(item.body);missing.insert(row.id);it=active.erase(it);continue;
                }
                Msg("* Gamma residents: enter %llu slot %u distance %.2f feet %.2f %.2f %.2f",
                    row.id,unsigned(row.slot),player.distance_to(item.feet),item.feet.x,item.feet.y,item.feet.z);
                ++created;peak=std::max(peak,created-removed);
            }
            Fvector facing;facing.setHP(-row.yaw,0);
            Fvector delta;delta.sub(row.position,item.feet);delta.add(item.offset);delta.y=0;
            bool moving=false;
            if(delta.square_magnitude()>.0025f){
                const float stride=std::min(.10f,Device.fTimeDelta*1.6f);
                const float scale=std::min(1.f,stride/delta.magnitude());
                for(float angle:{0.f,.65f,-.65f,1.22f,-1.22f}){
                    Fvector dir{delta.x*cosf(angle)-delta.z*sinf(angle),0,
                                delta.x*sinf(angle)+delta.z*cosf(angle)};
                    Fvector target;target.mad(item.feet,dir,scale);
                    if(stride<=0||!available(target,row.id)||target.distance_to_sqr(player)<1.f)continue;
                    if(!GammaCourier::Presence::supported(base,target,&item.feet)||!available(target,row.id))continue;
                    largestStep=std::max(largestStep,sqrtf(planar(item.feet,target)));
                    item.feet=target;facing=dir;moving=true;++changes;
                    break;
                }
            }
            item.body->pose(item.feet,facing,moving);
            ++it;
        }
        for(auto a=active.begin();a!=active.end();++a){
            for(auto b=active.begin();b!=a;++b){
                if(_abs(a->second.feet.y-b->second.feet.y)<1.8f)
                    separation=std::min(separation,planar(a->second.feet,b->second.feet));
            }
        }
    }
};
static Scene& scene(){static Scene state;return state;}
void publish(IGame_Level* level,const Record* data,u32 count,IsOffline isOffline){
    auto& state=scene();
    if(state.level!=level||state.epoch!=GammaSave::serial){
        state.clear();state.level=level;state.epoch=GammaSave::serial;
    }
    state.isOffline=isOffline;
    state.records.clear();
    if(count)state.records.assign(data,data+count);
    state.dirty=true;
}
}

#pragma once
#include <array>
#include <cstdint>
#include <cmath>
#include <string>
#include <istream>
#include <algorithm>

// GRBP1 is a bounded data format. World units in the file are millimetres.
// One instruction per connected graph. No script VM or Godot dependency.
namespace GammaRules {
struct Box {
    std::array<int,3> lower{},upper{};
    unsigned percent=100;
    bool contains(const std::array<int,3>& p)const{
        for(unsigned i=0;i<3;i++)if(p[i]<lower[i]||p[i]>=upper[i])return false;
        return true;
    }
};
struct Program {
    static constexpr unsigned limit=64;
    std::array<Box,limit> boxes{};
    unsigned count=0;
    uint32_t revision=2166136261u;
    bool read(std::istream& in){
        Program next;
        std::string tag,previous;
        if(!(in>>tag>>next.count)||tag!="GRBP1"||next.count>limit)return false;
        auto mix=[&](uint32_t v){next.revision=(next.revision^v)*16777619u;};
        for(unsigned n=0;n<next.count;++n){
            auto& b=next.boxes[n];
            std::string id;
            if(!(in>>tag>>id)||tag!="patrol_speed"||id.empty()||id.size()>32||id<=previous||
               id[0]<'a'||id[0]>'z'||id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos)return false;
            previous=id;
            for(auto c:id)mix(c);
            for(auto& v:b.lower){if(!(in>>v)||v< -50000000||v>50000000)return false;mix(v);}
            for(auto& v:b.upper){if(!(in>>v)||v< -50000000||v>50000000)return false;mix(v);}
            for(int i=0;i<3;i++)if(b.lower[i]>=b.upper[i])return false;
            if(!(in>>b.percent)||b.percent<10||b.percent>250)return false;
            mix(b.percent);
        }
        if(!(in>>tag)||tag!="end"||(in>>tag)||!in.eof())return false;
        *this=next;return true;
    }
    struct Match { unsigned percent=100,ordinal=0; };
    Match sample(float x,float y,float z)const{
        if(!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(z)||
           std::abs(x)>50001.f||std::abs(y)>50001.f||std::abs(z)>50001.f)return {};
        const std::array<int,3> p={int(std::round(double(x)*1000)),int(std::round(double(y)*1000)),int(std::round(double(z)*1000))};
        Match best;
        for(unsigned i=0;i<count;++i){
            if((!best.ordinal||boxes[i].percent<best.percent)&&boxes[i].contains(p))
                best={boxes[i].percent,i+1};
        }
        return best;
    }
    unsigned speed(float x,float y,float z)const{
        return sample(x,y,z).percent;
    }
};
}

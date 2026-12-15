#pragma once
#include "GammaAtlas.h"
#include "GammaCut.h"
namespace GammaPass {
constexpr float rect[]={-132,-64,-888,-444};
constexpr int width=63,depth=439,gridFaces=(width-1)*(depth-1)*2;
struct Knot {float s,x,y;};
struct Road {
    Knot knots[128]{};
    int count=0;
    Knot sample(float s)const{
        if(s<=knots[0].s)return knots[0];
        if(s>=knots[count-1].s)return knots[count-1];
        int i=0;
        while(s>knots[i+1].s)++i;
        const auto& a=knots[i];const auto& b=knots[i+1];
        const auto& p=knots[std::max(0,i-1)];const auto& n=knots[std::min(count-1,i+2)];
        const float span=b.s-a.s,t=(s-a.s)/span,k=t*t*(3-2*t);
        auto cubic=[&](float Knot::*field){
            float da=(b.*field-p.*field)/(b.s-p.s),db=(n.*field-a.*field)/(n.s-a.s);
            return (1-k)*(a.*field)+k*(b.*field)+span*t*(1-t)*((1-t)*da-t*db);
        };
        return {s,cubic(&Knot::x),cubic(&Knot::y)};
    }
};
XRCDB_API const Road* road(const CDB::MODEL* owner);
struct Edges {
    std::vector<Fvector> side[4];
    void collect(const GammaCut::Polygon& p){
        for(int s=0;s<4;s++)for(int k=0;k<p.n;k++)
            if(GammaCut::axis(p.v[k],s)==rect[s])side[s].push_back(p.v[k]);
    }
    // Connect every cut vertex to the inner regular grid. The two outer
    // polylines span the space between the original maps.
    bool stitch(const Fvector* grid,std::vector<Fvector>& out){
        for(int s=0;s<4;s++){
            auto& line=side[s];
            auto at=[s](const Fvector& v){return GammaCut::along(v,s);};
            std::sort(line.begin(),line.end(),[&](auto a,auto b){return at(a)<at(b);});
            line.erase(std::unique(line.begin(),line.end(),[&](auto a,auto b){return at(a)==at(b);}),line.end());
            int lo=s<2?2:0;
            if(line.size()<2||at(line.front())!=rect[lo]||at(line.back())!=rect[lo+1]){
                Msg("! Gamma pass: side %d has %d points",s,int(line.size()));return false;
            }
            auto inner=[&](int k){return s<2?grid[(depth-1-k)*width+s*(width-1)]:
                grid[(s==2?(depth-1)*width:0)+k];};
            const int end=(s<2?depth:width)-1;
            int i=0;size_t j=0;
            while(i<end||j+1<line.size()){
                auto a=inner(i),b=line[j];
                const bool next=j+1==line.size()||(i<end&&
                    (i+1)*(rect[lo+1]-rect[lo])<(at(line[j+1])-rect[lo])*end);
                auto c=next?inner(++i):line[++j];
                if((b.z-a.z)*(c.x-a.x)<(b.x-a.x)*(c.z-a.z))std::swap(a,b);
                out.insert(out.end(),{a,b,c});
            }
        }
        return true;
    }
};
}

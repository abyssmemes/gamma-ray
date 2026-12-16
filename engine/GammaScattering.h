#pragma once
#include <algorithm>
#include <cmath>

// Isotropic slab illuminated by a collimated beam. All quantities are
// fractions of the incident flux through a unit horizontal area.
namespace GammaAtmosphere {
struct Flux {
    double direct=0,single=0,up=0,down=0,absorbed=0,remaining=0;
    double total()const{return direct+single+up+down+absorbed+remaining;}
};
template<int layers=48,int angles=12>
Flux solve(double tau,double mu,double albedo=.90,int orders=32){
    Flux f{};
    f.direct=1;
    if(tau<=0)return f;
    const double dz=tau/layers;
    const double sunStep=std::exp(-dz/std::max(.001,mu));
    double source[layers]{},trans[angles]{},escape[angles]{};
    for(auto& v:source){
        v=f.direct*(1-sunStep);
        f.direct*=sunStep;
    }
    for(int a=0;a<angles;a++){
        const double depth=dz*angles/(a+.5);
        trans[a]=std::exp(-depth);
        escape[a]=(1-trans[a])/depth;
    }
    for(int order=1;order<=orders;order++){
        double next[layers]{};
        for(auto& v:source){
            f.absorbed+=v*(1-albedo);
            v*=albedo/(2*angles);
        }
        for(int a=0;a<angles;a++){
            for(int sign:{-1,1}){
                double incident=0;
                for(int j=0;j<layers;j++){
                    const int k=sign<0?layers-1-j:j;
                    // Integrate emissions uniformly across each layer.
                    next[k]+=incident*(1-trans[a])+source[k]*(1-escape[a]);
                    incident=incident*trans[a]+source[k]*escape[a];
                }
                if(order==1)f.single+=incident;
                else if(sign<0)f.up+=incident;
                else f.down+=incident;
            }
        }
        std::copy_n(next,layers,source);
    }
    for(double v:source)f.remaining+=v;
    return f;
}
struct Table {
    static constexpr unsigned width=64,height=16;
    struct Entry { float up,down; };
    Entry values[height][width]{};
    Table(){
        for(unsigned y=0;y<height;y++)for(unsigned x=0;x<width;x++){
            const double u=double(x)/(width-1);
            auto flux=solve(8*u*u,std::max(.04,double(y)/(height-1)));
            values[y][x]={float(flux.up),float(flux.down)};
        }
    }
};
}

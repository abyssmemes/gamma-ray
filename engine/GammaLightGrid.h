#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <istream>
#include <locale>
#include <sstream>
#include <string>

// Additional point lights for a scene. Four shadow-casting GRW lights remain
// independent. World cells are shared by eye, reflected view and GI probes.
namespace GammaLighting {
struct Point {
    float x,y,z,radius;
    float red,green,blue,power;
};
struct Mask {
    std::uint32_t bits[2]{};
    bool has(unsigned id)const{return (bits[id/32]&(1u<<(id%32)))!=0;}
};
struct Grid {
    static constexpr unsigned capacity=64;
    static constexpr int nx=16,ny=8,nz=16;
    static constexpr float cell=8;
    float x=0,y=0,z=0;
    unsigned count=0;
    Point points[capacity]{};
    Mask cells[nx*ny*nz]{};

    static int index(float x,float base,int extent){
        return int(std::clamp(std::floor((x-base)/cell),0.f,float(extent-1)));
    }
    static int address(int i,int j,int k){return (k*ny+j)*nx+i;}
    const Mask& at(float px,float py,float pz)const{
        return cells[address(index(px,x,nx),index(py,y,ny),index(pz,z,nz))];
    }
    bool add(Point p){
        auto in=[](float f,float low,float high){return f>=low&&f<=high;};
        if(count==capacity||!in(p.x,-1000000,1000000)||!in(p.y,-1000000,1000000)||
           !in(p.z,-1000000,1000000)||!in(p.radius,.05f,2048)||
           !in(p.red,0,1)||!in(p.green,0,1)||!in(p.blue,0,1)||!in(p.power,0,4096))return false;
        points[count++]=p;
        return true;
    }
    bool read(std::istream& file){
        Grid next;
        std::string line;
        while(std::getline(file,line)){
            if(line.size()>512)return false;
            line.resize(std::min(line.size(),line.find('#')));
            std::istringstream row(line);
            row.imbue(std::locale::classic());
            row>>std::ws;
            if(row.eof())continue;
            Point p{};
            if(!(row>>p.x>>p.y>>p.z>>p.radius>>p.red>>p.green>>p.blue>>p.power)||!next.add(p))return false;
            row>>std::ws;
            if(!row.eof())return false;
        }
        if(!file.eof()||file.bad())return false;
        *this=next;
        return true;
    }
    // Edge clusters extend to infinity. Even outside the near grid, the
    // shader sees a conservative candidate set, never an empty cut-off.
    bool rebuild(float px,float py,float pz,bool force=false){
        float a=(std::floor(px/cell)-nx/2)*cell;
        float b=(std::floor(py/cell)-ny/2)*cell;
        float c=(std::floor(pz/cell)-nz/2)*cell;
        if(!force&&x==a&&y==b&&z==c)return false;
        x=a;y=b;z=c;
        std::fill_n(cells,nx*ny*nz,Mask{});
        for(unsigned id=0;id<count;id++){
            const auto& p=points[id];
            const float r=p.radius+.002f;
            if(!p.power)continue;
            for(int k=index(p.z-r,z,nz);k<=index(p.z+r,z,nz);k++)
              for(int j=index(p.y-r,y,ny);j<=index(p.y+r,y,ny);j++)
                for(int i=index(p.x-r,x,nx);i<=index(p.x+r,x,nx);i++)
                    cells[address(i,j,k)].bits[id/32]|=1u<<(id%32);
        }
        return true;
    }
};
static_assert(sizeof(Point)==32&&sizeof(Mask)==8&&sizeof(Grid)==18448,"DX11 b7 packing");
}

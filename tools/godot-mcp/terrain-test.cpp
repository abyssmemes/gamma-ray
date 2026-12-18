#include "GammaHeightFile.h"
#include "GammaGroundPages.h"
#include "GammaPatrolRules.h"
#include <fstream>
#include <chrono>
#include <iostream>
using namespace GammaHorizon;
static void check(bool ok){if(!ok)throw std::runtime_error("Terrain bridge mismatch");}
int wmain(int argc,wchar_t** args){
    check(argc==2);
    GammaMemory::Ledger ledger({1024*1024,0});
    GammaMemory::Owner owner(ledger,0);
    HeightFile terrain;
    terrain.open(args[1],owner);
    check(terrain.hasPaint()&&terrain.layers()==2);
    HeightFile::Layer pixels;
    check(terrain.readLayer(0,pixels)>0&&(pixels[0]&0xffffff)==0x44759e);
    Page left,right,coarse,empty;
    terrain.fill({-64,-128,64},left);
    terrain.fill({0,-128,64},right);
    terrain.fill({0,-128,128},coarse);
    terrain.fill({1024,1024,64},empty);
    for(int z=0;z<side;z++){
        auto a=left.points[z*side+32],b=right.points[z*side];
        const auto paint=left.paint[z*side+32];
        check(paint.layers==right.paint[z*side].layers&&paint.tint==right.paint[z*side].tint);
        check((paint.layers>>22)==1&&((paint.layers>>14)&255)==128);
        check(a.height==b.height&&a.dx==b.dx&&a.dz==b.dz);
        check(a.height==4-z/32.f&&a.dx==1/32.f&&a.dz==-1/64.f);
        if(!(z&1))check(coarse.points[z/2*side].height==a.height);
        check(empty.points[z].height==0);
    }
    check(terrain.requests==4&&terrain.reads==3);
    GroundPages<HeightFile> ground;
    ground.open();
    for(double x:{-155.,-64.,-1.,0.,1.,65.,150.,-100.}){
        float y=0;
        for(int i=0;i<1000&&!ground.lookup(x,-80,y);i++){
            ground.update(terrain,x,-80);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        check(ground.lookup(x,-80,y)&&y==3.25+x/32);
    }
    ground.close();
    GammaRules::Program program;
    std::ifstream blueprint((std::wstring(args[1])+L".grbp").c_str());
    check(program.read(blueprint));
    for(float x:{-256.f,-.001f,0.f,.001f,64.f})
        check(program.speed(x,0,-64)==(x<0?47:100));
    std::cout<<"Native GRBP1 patrol OK\n";
    terrain.retire(owner);
    check(owner.snapshot().empty());
    std::cout<<"Seam, gradients, LOD, empty tiles, asynchronous ground and index release OK\n";
}

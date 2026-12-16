#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <cassert>
#include <cstdio>
#include "GammaVideo.h"
#include "GammaWaterTrail.h"
#include "GammaPause.inl"
int main(int argc,char** argv){
 using namespace GammaVideo;
 Menu m;
 m.open({});
 assert(m.hit(99,320)==0&&m.hit(99,394)==1&&m.hit(99,477)==2);
 m.pointer(100,398,true,false);
 assert(m.page==Menu::Options);
 for(int i=0;i<Count;i++){
  int saved=m.draft.v[i];m.draft.set(i,-2);m.draft.set(i,maxima[i]+1);assert(m.draft.v[i]==saved);
  for(int k=0;k<=maxima[i];k++){m.draft.set(i,k);assert(!m.value(i).empty());}
 }
 m.key(VK_ESCAPE);assert(m.page==Menu::Pause&&!m.commit);
 m.key(VK_RETURN);
 assert(m.page==Menu::Options&&m.draft.v[Volume]==7);
 m.pointer(600,200,true,false);assert(m.draft.height()==1440);
 m.pointer(199,638,true,false);assert(m.draft.v[Effects]==1);
 m.pointer(1040,638,true,false);assert(m.commit);
 if(argc>1){
 m.draw(1280,720);
 BITMAPFILEHEADER file{};BITMAPINFOHEADER info{};info.biSize=sizeof(info);info.biWidth=1280;info.biHeight=-720;info.biPlanes=1;info.biBitCount=32;
 file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(info);file.bfSize=file.bfOffBits+1280*720*4;
 auto output=fopen(argv[1],"wb");assert(output);fwrite(&file,sizeof file,1,output);fwrite(&info,sizeof info,1,output);
 for(auto c:m.pixels){unsigned b=(c&0xff00)|((c&255)<<16)|((c>>16)&255);fwrite(&b,4,1,output);}fclose(output);
 }
 Scale scale;
 for(unsigned i=0;i<500;i++)scale.observe(22,144);
 assert(scale.percent==70&&scale.rows(1440)==1008&&scale.rows(720)>=540);
 for(unsigned i=0;i<1200;i++)scale.observe(5,144);
 assert(scale.percent==100&&scale.rows(810)==810);
 for(unsigned height:heights){
   for(unsigned p=70;p<=100;p+=5){
     scale.percent=p;
     auto rows=scale.rows(height);
     assert(rows%18==0&&rows<=height&&rows>=540);
   }
 }
 m.preview(900);
 m.tick(1900);assert(m.seconds==14&&!m.rollback);
 m.key(VK_RETURN);assert(m.commit);
 m.tick(15900);assert(m.rollback&&!m.commit);
 m.preview(20000);m.pointer(400,420,true,false);assert(m.rollback);
 m.preview(21000);m.key(VK_ESCAPE);assert(m.rollback);
 m.preview(22000);m.pointer(150,420,true,false);assert(m.commit&&!m.rollback);
 m.release();m.open({});m.selected=2;m.key(VK_RETURN);assert(m.finish);
 m.release();m.open({});m.key(VK_ESCAPE);assert(m.restore&&!m.finish);
 using Wake=GammaContact::Trail;
 for(float hz:{30.f,60.f,144.f}){
   Wake wake;
   unsigned steps=0;
   for(int i=0;i<=int(hz*2);++i){
     float t=i/hz;
     auto e=wake.advance(t,t,0,0,(t<.25f||t>=1.75f)?.2f:-.5f,true);
     if(e==Wake::Step)++steps;
     if(t==.0f)assert(e==Wake::None);
   }
   assert(steps==3&&wake.cursor==5&&!wake.wet);
   assert(wake.advance(2.01f,50,0,0,-1,true)==Wake::None&&wake.cursor==0);
   assert(wake.advance(2.02f,50,.2f,0,-1,true)==Wake::Exit);
   assert(wake.advance(2.03f,50,.2f,0,-1,true)==Wake::None);
 }
 using Gait=GammaContact::Gait;
 for(float hz:{30.f,60.f,144.f}){
   Gait gait;
   int steps=0;
   for(int n=0;n<=int(hz*3);n++)
      if(gait.advance(n/hz,0,false,0,1/hz)==Gait::Stride)steps++;
   assert(steps==4);
   assert(gait.advance(3,0,true,0,.02f)==Gait::None);
   assert(gait.advance(3,0,false,0,.02f)==Gait::Landing);
   assert(gait.advance(3,0,false,0,.02f)==Gait::None);
   assert(gait.advance(30,0,false,0,.02f)==Gait::None);
 }
 assert(Gait::dust(Gait::Landing,.7f,0,0)==0&&Gait::dust(Gait::Stride,0,1,0)==0);
 assert(Gait::dust(Gait::Landing,0,0,0)>Gait::dust(Gait::Stride,0,0,0));
 puts("Menu, rollback, GPU timing, gait and water contact policy OK");
}

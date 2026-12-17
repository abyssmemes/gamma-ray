#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <cassert>
#include <cstdio>
#include "GammaVideo.h"
#include "GammaHeadroom.h"
#include "GammaScattering.h"
#include "GammaWaterTrail.h"
#include "GammaPause.inl"
int main(int argc,char** argv){
 using namespace GammaVideo;
 assert(fitWindow(720,2500,1350)==80);
 assert(fitWindow(1440,1904,1000)==111);
 assert(fitWindow(1080,1366,740)==82);
 GammaHeadroom h;
 constexpr auto mb=GammaHeadroom::MiB;
 h.sample(1024*mb,970*mb,1600*mb,1600*mb);
 assert(h.level==2&&h.uploadBytes()==mb/2&&h.textureBytes()==32*mb);
 for(int i=0;i<8;++i)h.sample(1024*mb,120*mb,1900*mb,1800*mb);
 assert(!h.level);
 h.sample(0,0,1800*mb,430*mb);assert(h.level==2);
 Menu m;
 for(int rt=0;rt<=1;rt++){
  Settings s;s.rows(1440);s.v[Volume]=4;s.v[Dynamic]=NvidiaDLSS;s.v[Autofocus]=0;s.v[Shadows]=rt?2:1;
  for(int tier=1;tier<=4;++tier){
   s.preset(tier);
   assert(s.profile()==tier&&s.height()==1440&&s.v[Volume]==4&&!s.v[Autofocus]);
   assert(s.provider()==NvidiaDLSS&&s.rayFlags()==(rt?7:0));
   assert(!rt||s.v[Reflections]==2);
  }
 }
 m.open({});m.key(VK_DOWN);m.key(VK_RETURN);
 const int py=177+(Menu::Profile-Menu::Rows)*Menu::Pitch+15;
 m.pointer(1168,py,true,false);
 assert(m.selected==Menu::Profile&&m.draft.profile()==Settings::Low);
 m.key(VK_LEFT);
 assert(m.draft.profile()==Settings::Ultra);
 m.key(VK_RIGHT);m.key(VK_RIGHT);assert(m.draft.profile()==Settings::Medium);
 m.open({});
 assert(m.hit(99,320)==0&&m.hit(99,394)==1&&m.hit(99,477)==2);
 m.pointer(100,398,true,false);
 assert(m.page==Menu::Options);
 for(int i=0;i<Count;i++){
  int saved=m.draft.v[i];m.draft.set(i,-2);m.draft.set(i,maxima[i]+1);assert(m.draft.v[i]==saved);
  for(int k=0;k<=maxima[i];k++){m.draft.set(i,k);assert(!m.value(i).empty());}
 }
 m.draft=Settings{};m.draft.change(Shadows,1);
 assert(m.draft.v[Shadows]==2&&wcsstr(m.scaleHint(),L"DX12"));
 Settings active=m.draft;
 active.syncLamp(true);m.open(active);assert(m.current.v[Shadows]==2);
 m.pointer(100,398,true,false);m.draft.change(Volume,-1);assert(m.draft.v[Shadows]==2);
 active.syncLamp(false);assert(active.v[Shadows]==0);
 active.syncLamp(true);assert(active.v[Shadows]==1);
 m.rayFailed=true;assert(wcsstr(m.scaleHint(),L"DXR"));
 m.rayFailed=false;m.rayReady=true;assert(!*m.scaleHint());
 m.draft.maximum();assert(m.draft.v[Shadows]==1);
 m.draft=Settings{};m.draft.v[Taa]=0;
 assert(m.draft.v[Dynamic]==NativeSize);
 m.draft.change(Dynamic,1);assert(m.draft.v[Dynamic]==AdaptiveSize);
 m.draft.change(Dynamic,1);assert(m.draft.provider()==IntelXeSS);
 assert(m.value(Dynamic)==L"Intel XeSS"&&wcsstr(m.scaleHint(),L"DX12"));
 m.dx12=true;assert(wcsstr(m.scaleHint(),L"TAA"));
 m.unavailable=true;assert(wcsstr(m.scaleHint(),L"недоступен"));
 m.unavailable=false;m.draft.change(Taa,1);
 assert(!m.draft.provider()&&m.draft.v[Dynamic]==NativeSize);
 m.draft.change(Dynamic,-1);assert(m.draft.provider()==AmdFSR&&m.value(Dynamic)==L"AMD FSR");
 m.draft.change(Dynamic,-1);assert(m.draft.provider()==NvidiaDLSS&&m.value(Dynamic)==L"NVIDIA DLSS");
 m.draft.v[Taa]=0;m.draft.normalizeScale();assert(m.draft.v[Dynamic]==NativeSize);
 m.draft.change(Dynamic,-1);m.draft.maximum();assert(!m.draft.provider()&&m.draft.v[Taa]);
 assert(!m.draft.rayFlags());
 m.pointer(1168,177+Menu::Pitch*(RayReflection-Menu::Rows)+17,true,false);
 assert(m.draft.rayFlags()==7&&m.draft.v[Shadows]==2);
 for(int key=RayReflection;key<=RayFog;key++){
  const int y=177+Menu::Pitch*(key-Menu::Rows)+17;
  assert(m.hit(1168,y)==key);
  m.pointer(1168,y,true,false);assert(!m.draft.v[key]);
  m.pointer(1168,y,true,false);assert(m.draft.rayFlags()==7);
  m.draft.change(key,1);assert(m.draft.rayFlags()==(7u^(1u<<(key-RayReflection))));
  m.draft.change(key,1);
 }
 m.pointer(1168,177+Menu::Pitch*(MultipleScatter-Menu::Rows)+17,true,false);assert(!m.draft.v[MultipleScatter]);
 m.pointer(122,642,true,false);assert(m.draft.v[MultipleScatter]);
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
 assert(Scale::minimum(1440,false)==70&&Scale::minimum(1080,true)==70);
 auto low=scale;
 for(unsigned i=0;i<250;i++)low.observe(22,144,Scale::minimum(1440,true));
 assert(low.percent==60&&low.rows(1440)==864);
 for(unsigned i=0;i<1400;i++)low.observe(5,144,Scale::minimum(1440,true));
 assert(low.percent==100);
 for(unsigned i=0;i<1200;i++)scale.observe(5,144);
 assert(scale.percent==100&&scale.rows(810)==810);
 for(unsigned height:heights){
   for(unsigned p=60;p<=100;p+=5){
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
 using namespace GammaAtmosphere;
 Table lut;
 double maxError=0,remaining=0,tableError=0;
 for(double angle:{.04,.18,.47,.95,1.})for(double tau:{0.,.02,.15,.7,1.,2.,4.,8.}){
    auto flux=solve(tau,angle);
    assert(std::abs(flux.total()-1)<1e-12);
    assert(std::abs(flux.direct-std::exp(-tau/angle))<1e-12);
    auto full=solve<96,24>(tau,angle,.90,48);
    assert(std::abs(full.total()-1)<1e-12);
    assert(flux.up>=0&&flux.down>=0);
    assert(!tau?flux.up+flux.down==0:flux.up+flux.down>0);
    auto black=solve(tau,angle,0);
    assert(black.single==0&&black.up==0&&black.down==0);
    auto first=solve(tau,angle,.90,1);
    assert(first.up==0&&first.down==0);
    maxError=std::max({maxError,std::abs(flux.up-full.up),std::abs(flux.down-full.down)});
    remaining=std::max(remaining,flux.remaining);
    double x=std::sqrt(tau/8)*(Table::width-1),y=angle*(Table::height-1);
    int i=std::min(int(x),int(Table::width)-2),j=std::min(int(y),int(Table::height)-2);
    double up=0,down=0;
    for(int a=0;a<2;a++)for(int b=0;b<2;b++){
        const auto& entry=lut.values[j+b][i+a];
        double weight=(a?x-i:1-x+i)*(b?y-j:1-y+j);
        up+=entry.up*weight;down+=entry.down*weight;
    }
    tableError=std::max({tableError,std::abs(up-full.up),std::abs(down-full.down)});
 }
 printf("Slab max absolute flux error %.7f, max residual %.7f\n",maxError,remaining);
 printf("Bilinear LUT max absolute error %.7f\n",tableError);
 assert(maxError<.015&&tableError<.02&&remaining<.007);
 puts("Menu, rollback, GPU timing, gait and water contact policy OK");
}

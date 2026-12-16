#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <stdexcept>
#include <cassert>
#include <cstdio>
#include "GammaVideo.h"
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
 m.key(VK_ESCAPE);m.selected=2;m.key(VK_RETURN);assert(m.finish);
 m.release();m.open({});m.key(VK_ESCAPE);assert(m.restore&&!m.finish);
 puts("Menu and GPU timing policy OK");
}

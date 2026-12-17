#pragma once
#include <algorithm>
#include <cmath>

// Stable settings indices shared by the pause screen, config and headless tests.
namespace GammaVideo {
enum Option { Resolution,Fullscreen,Limit,Vsync,Dynamic,Effects,Reflections,Clouds,
              Shadows,Contacts,Taa,Autofocus,Volume,MultipleScatter,RayReflection,RayGI,RayFog,Count };
enum ScaleMode { NativeSize, AdaptiveSize, IntelXeSS, NvidiaDLSS, AmdFSR };
inline const wchar_t* scaleName(int mode){
    switch(mode){
        case IntelXeSS:return L"Intel XeSS";
        case AmdFSR:return L"AMD FSR";
        case NvidiaDLSS:return L"NVIDIA DLSS";
        case AdaptiveSize:return L"Авто (DRS)";
        default:return L"Исходное";
    }
}
inline constexpr unsigned heights[]={720,810,900,1080,1440};
inline constexpr unsigned caps[]={30,60,75,90,100,120,144};
inline constexpr int maxima[]={4,1,6,1,4,3,2,1,2,1,1,1,10,1,1,1,1};
inline constexpr const wchar_t* keys[]={L"Resolution",L"Fullscreen",L"Limit",L"Vsync",L"Dynamic",
    L"Effects",L"Reflections",L"Clouds",L"Shadows",L"Contacts",L"TAA",L"Autofocus",L"Volume",L"MultipleScatter",
    L"RayReflection",L"RayGI",L"RayFog"};
// Client size in 16:9 units. Reserve the caption, frame and taskbar.
inline int fitWindow(int wantedHeight,int freeWidth,int freeHeight){
    return std::max(1,std::min({wantedHeight/9,freeWidth/16,freeHeight/9}));
}
struct Settings {
    int v[Count]={3,0,6,1,0,1,2,1,1,1,1,1,7,1,1,1,1};
    unsigned rayFlags()const{return v[Shadows]==2?unsigned(v[RayReflection]|(v[RayGI]<<1)|(v[RayFog]<<2)):0;}
    void set(int key,int value){
        if(key>=0&&key<Count&&value>=0&&value<=maxima[key])v[key]=value;
    }
    void rows(unsigned n){
        for(int i=0;i<=maxima[Resolution];++i)if(heights[i]==n)v[Resolution]=i;
    }
    unsigned height()const{return heights[v[Resolution]];}
    unsigned cap()const{return caps[v[Limit]];}
    void syncLamp(bool enabled){
        v[Shadows]=enabled?std::max(1,v[Shadows]):0;
    }
    void normalizeScale(){
        if(!v[Taa]&&v[Dynamic]>=IntelXeSS)v[Dynamic]=NativeSize;
    }
    int provider()const{return v[Dynamic]>=IntelXeSS&&v[Taa]?v[Dynamic]:NativeSize;}
    void change(int key,int direction){
        if(key==Volume)v[key]=std::clamp(v[key]+direction,0,maxima[key]);
        else v[key]=(v[key]+direction+maxima[key]+1)%(maxima[key]+1);
        if(key==Dynamic&&v[Dynamic]>=IntelXeSS)v[Taa]=1;
        if(key>=RayReflection&&key<=RayFog&&v[key]){
            v[Shadows]=2;
            if(key==RayReflection)v[Reflections]=2;
        }
        normalizeScale();
    }
    // A preset describes the raster workload. Keep the display, the player's
    // focus preference, reconstruction and RT choices independent.
    enum Profile {Custom,Low,Medium,High,Ultra};
    void preset(int tier){
        if(tier<Low||tier>Ultra)return;
        v[Effects]=tier==Low?3:tier==Medium?2:1;
        v[Clouds]=tier>=High;
        v[Contacts]=tier>=Medium;
        v[MultipleScatter]=tier==Ultra;
        v[Taa]=1;
        if(v[Shadows]!=2)v[Shadows]=tier>=Medium;
        v[Reflections]=(tier>=High||rayFlags()&1)?2:tier==Medium?1:0;
    }
    int profile()const{
        for(int tier=Low;tier<=Ultra;++tier){
            auto candidate=*this;
            candidate.preset(tier);
            if(std::equal(v,v+Count,candidate.v))return tier;
        }
        return Custom;
    }
    void maximum(){
        v[Effects]=1;v[Dynamic]=0;v[Reflections]=2;
        v[Clouds]=v[Shadows]=v[Contacts]=v[Taa]=v[Autofocus]=v[MultipleScatter]=1;
    }
};

// Adapt only to fresh GPU timestamps. A slow recovery and deadband prevent
// repeated temporal resets. Steps preserve exact 16:9 and even dimensions.
struct Scale {
    unsigned percent=100,slow=0,fast=0,skip=0;
    float average=0;
    unsigned rows(unsigned output)const{
        return percent==100?output:std::max(540u,(output*percent/100+9)/18*18);
    }
    // Only the explicit low preset on a QHD display may trade the last
    // two scale steps for headroom. Other presets keep the 70% floor.
    static unsigned minimum(unsigned output,bool low){
        return low&&output>=1440?60u:70u;
    }
    bool observe(float ms,unsigned cap,unsigned floor=70){
        if(!std::isfinite(ms)||ms<=0||ms>200||!cap)return false;
        if(skip){--skip;return false;}
        const float target=1000.f/std::min(cap,110u);
        average=average>0?.87f*average+.13f*ms:ms;
        slow=average>target*1.07f?slow+1:0;
        fast=average<target*.79f?fast+1:0;
        unsigned before=percent;
        if(slow>=24&&percent>floor)percent-=5;
        if(fast>=110&&percent<100)percent+=5;
        if(before==percent)return false;
        slow=fast=0;average=0;skip=24;
        return true;
    }
};
}

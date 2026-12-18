// Same parameter order and ranges in the SDK and runtime.
struct WeatherProfile {
#define FIELD(key,lo,hi,a,b,c,d,e) key,
    enum {
#include "GammaWeather.inc"
        Count
    };
#undef FIELD
    static constexpr int schema[Count][7]={
#define FIELD(key,lo,hi,a,b,c,d,e) {lo,hi,a,b,c,d,e},
#include "GammaWeather.inc"
#undef FIELD
    };
    int values[Count]{};
    void preset(int n){for(int i=0;i<Count;++i)values[i]=schema[i][2+n];}
    bool read(const wchar_t* path){
        FILE* f=nullptr;
        if(_wfopen_s(&f,path,L"rb"))return false;
        int header=0,data[Count]{};
        bool ok=fread(&header,sizeof header,1,f)==1&&(header==0x31575247||header==0x32575247||header==0x33575247);
        const int count=header==0x31575247?SkyX:header==0x32575247?StartHour:Count;
        for(int i=count;i<Count;++i)data[i]=schema[i][2];
        ok=ok&&fread(data,sizeof(int),count,f)==size_t(count)&&fgetc(f)==EOF&&!ferror(f);
        fclose(f);
        if(!ok)return false;
        for(int i=0;i<count;++i)if(data[i]<schema[i][0]||data[i]>schema[i][1])return false;
        if(count==SkyX){
            // GRW1 used the shaft origin for both lights. Seed independent
            // controls on import, preserving the authored placement.
            std::copy_n(data+BeamX,3,data+SkyX);
            data[SkyRadius]=data[BeamLength]*3;
            data[SkyRed]=88;data[SkyGreen]=100;data[SkyBlue]=84;
            data[SkyPower]=std::min(100,data[BeamPower]);
        }
        std::copy_n(data,Count,values);
        return true;
    }
};

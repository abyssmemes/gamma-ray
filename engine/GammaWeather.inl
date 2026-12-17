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
static int weatherChoice=0;
static bool airBurst=false,autoExposure=false,showMist=true,showMirror=true;
static bool hybridReflection=true,walkAutoFocus=false,multipleScattering=true;
static bool useTAA=true,showPlantMotion=false;
static UINT historyRevision=0;
static int contactView=0; // lit, previous filter, visibility, bounced light
#include "GammaClouds.inl"
#include "GammaScatterVolume.inl"
static constexpr unsigned airRoomCapacity=9; // eight authored rooms and exterior
#include "GammaLocalAir.inl"
#include "GammaAirProfile.inl"
struct Weather:WeatherProfile {
    CloudLayer clouds;
    ScatterVolume scatter;
    LocalAir localAir;
    float wetStamp=-1;
    Vec wetOrigin{};
    static constexpr UINT wetBytes=128*128*4;
    ComPtr<ID3D11ShaderResourceView> wetRead;
    ComPtr<ID3D11UnorderedAccessView> wetWrite;
    ComPtr<ID3D11ComputeShader> wetStep;
#ifdef GAMMA_MARSH_DEMO
    bool isolateAir=false;
    UINT compareDusk=0;
#else
    static constexpr bool isolateAir=false;
    static constexpr UINT compareDusk=0;
#endif
    bool temporalRequested=false,temporalActive=false,historyValid=false,reedsDemo=false,deckDemo=false;
    UINT sampleIndex=0,historyStamp=0;
    float lastFlash=0,lastExposure=0;
    UINT lastLod=0;
    View historyView{},mirrorView{};
    UINT effectLevel=0,mirrorBuilds=0,mirrorAge=0,mirrorVersion=0,mirrorLod=0;
    UINT64 mirrorTextures=0;
    bool mirrorValid=false;
    float mirrorBlink=0;
    bool cacheMirror=GetEnvironmentVariableW(L"GAMMA_FRESH_MIRROR",nullptr,0)==0;
    bool trackPlants=true,previousGrassEnabled=false;
    ComPtr<ID3D11RenderTargetView> surfaceTarget,contactTarget,priorSurface;
    ComPtr<ID3D11ShaderResourceView> priorSurfaceRead;
    bool hadSurface=false;
    ComPtr<ID3D11ShaderResourceView> surfaceRead,contactRead;
    ComPtr<ID3D11PixelShader> contacts;
    const bool halfContacts=GetEnvironmentVariableW(L"GAMMA_FULL_GTAO",nullptr,0)==0;
    ComPtr<ID3D11RenderTargetView> previousContact;
    ComPtr<ID3D11ShaderResourceView> previousContactRead;
    UINT contactBytes()const{return width*height*(halfContacts?6:8);}
    ComPtr<ID3D11RenderTargetView> motionTarget;
    ComPtr<ID3D11ShaderResourceView> motionRead,oldGrassRead;
    ComPtr<ID3D11Buffer> oldGrass;
    ComPtr<ID3D11Resource> resolved;
    ComPtr<ID3D11Texture2D> history;
    ComPtr<ID3D11ShaderResourceView> historyRead,priorAirRead;
    ComPtr<ID3D11RenderTargetView> priorAir;
    UINT airScale=0,airReuses=0;
    ComPtr<ID3D11PixelShader> temporal;
    struct Row {float x,y,z,w;};
    Row previousWind{};
    struct Data {Row sunDir,solar,grade,fog,tint,wind,rates,climate,clock,pulse,cover,band,water,beam,shaft;
        Row crowns[8],grassGrid,grassBody,grassTravel,skyWindow,skyTint;
        Row skyScale,cycle,lampPos[4],lampRGB[4];float localShadow[4];Row marsh,optics;
        Row airMin,airMax,airShape[LocalAir::capacity],airMedium[LocalAir::capacity],wetWindow,simulation,broadLight,broadEye;
        Row roomMin[LocalAir::maxRooms],roomMax[LocalAir::maxRooms],reflectionControl;
        GammaContact::Stamp footsteps[GammaContact::Trail::capacity];
        Row cubeCentre[8],cubeHalf[8],scattering;
        Row airWalls,doorStart[LocalAir::maxPortals],doorEnd[LocalAir::maxPortals],previousBody,nearEye,nearLight,arcSource;} data{};
    ComPtr<ID3D11ShaderResourceView> scatteringTable;
    void initScattering(ID3D11Device* dev){
        using Table=GammaAtmosphere::Table;
        static const Table table;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=Table::width;d.Height=Table::height;
        d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R32G32_FLOAT;d.Usage=D3D11_USAGE_IMMUTABLE;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA src{table.values,sizeof(table.values[0]),0};
        ComPtr<ID3D11Texture2D> lut;
        dx(dev->CreateTexture2D(&d,&src,&lut));
        dx(dev->CreateShaderResourceView(lut.Get(),nullptr,&scatteringTable));
    }
    ComPtr<ID3D11ShaderResourceView> reflectionBoxes;
    static constexpr UINT cubeBytes=6*4*(1024+256+64+16+4+1);
    void readCubes(ID3D11Device* dev,ID3D11DeviceContext* ctx,const wchar_t* scene,UINT hash){
        auto path=std::filesystem::path(scene);path+=L".grs";
        if(!std::filesystem::exists(path))return;
        std::ifstream file(path,std::ios::binary);
        UINT header[4]{};
        check(file.read(reinterpret_cast<char*>(header),16)&&header[0]==0x31535247&&
            header[1]==hash&&header[2]&&header[2]<=8&&header[3]==32,"invalid GRS1 reflection file");
        const UINT count=header[2];
        for(UINT i=0;i<count;++i){
            float p[6]{};
            check(bool(file.read(reinterpret_cast<char*>(p),24)),"short GRS1 box");
            for(int k=0;k<3;k++)check(std::abs(p[k])<=20000&&p[k+3]>=.5f&&p[k+3]<=64,"GRS1 bounds");
            data.cubeCentre[i]={p[0],p[1],p[2],float(count)};
            data.cubeHalf[i]={p[3],p[4],p[5],0};
        }
        GammaMemory::Amount bytes{0,count*cubeBytes};
        check(owner.ensure(bytes),"reflection cube budget");
        D3D11_TEXTURE2D_DESC d{};
        d.Width=d.Height=32;d.ArraySize=6*count;d.MipLevels=6;d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        d.MiscFlags=D3D11_RESOURCE_MISC_TEXTURECUBE|D3D11_RESOURCE_MISC_GENERATE_MIPS;
        ComPtr<ID3D11Texture2D> texture;
        dx(dev->CreateTexture2D(&d,nullptr,&texture));
        char face[32*32*4];
        for(UINT j=0;j<6*count;++j){
            check(bool(file.read(face,sizeof face)),"short GRS1 face");
            ctx->UpdateSubresource(texture.Get(),D3D11CalcSubresource(0,j,6),nullptr,face,128,0);
        }
        check(file.peek()==EOF&&!file.bad(),"GRS1 trailing bytes");
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};
        s.Format=d.Format;s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
        s.TextureCubeArray.MipLevels=6;s.TextureCubeArray.NumCubes=count;
        dx(dev->CreateShaderResourceView(texture.Get(),&s,&reflectionBoxes));
        ctx->GenerateMips(reflectionBoxes.Get());
        check(owner.commit(bytes),"reflection cube allocation");
    }
    GammaContact::Trail trail;
    GammaContact::Gait gait;
    GammaLighting::Grid lights;
    ComPtr<ID3D11Buffer> lightBuffer;
    bool lightUpload=true;
    std::filesystem::path lightPath;
    FILETIME lightStamp{};
    DWORD lightSize=0;
    float lightPoll=-1;
    bool lightPresent=false;
    bool refreshLights(float now){
        if(lightPath.empty()||(now>=lightPoll&&now-lightPoll<.5f))return true;
        lightPoll=now;
        WIN32_FILE_ATTRIBUTE_DATA attributes{};
        if(!GetFileAttributesExW(lightPath.c_str(),GetFileExInfoStandard,&attributes)){
            if(GetLastError()!=ERROR_FILE_NOT_FOUND)return false;
            if(lightPresent){lights={};lightUpload=true;lightPresent=false;}
            return true;
        }
        if(attributes.nFileSizeHigh||attributes.nFileSizeLow>1024*1024)return false;
        if(lightPresent&&lightSize==attributes.nFileSizeLow&&
            !CompareFileTime(&lightStamp,&attributes.ftLastWriteTime))return true;
        std::ifstream input(lightPath);
        // Grid::read commits only after parsing the complete list.
        if(!input||!lights.read(input))return false;
        lightStamp=attributes.ftLastWriteTime;lightSize=attributes.nFileSizeLow;
        lightUpload=lightPresent=true;
        return true;
    }
    void readAir(const wchar_t* scene){
        auto file=std::filesystem::path(scene);
        file+=L".air";
        if(!std::filesystem::exists(file))return;
        std::ifstream input(file,std::ios::binary|std::ios::ate);
        auto size=input.tellg();
        check(size>=0&&size<=65536,"invalid .grm.air size");
        std::string text(size_t(size),'\0');
        input.seekg(0);
        check(bool(input.read(text.data(),text.size())),"cannot read .grm.air");
        localAir=AirLayout::parse(text).air;
    }
    void readLights(const wchar_t* scene){
        lightPath=std::filesystem::path(scene);lightPath+=L".lights";
        lightPoll=-1;lightPresent=false;lights={};lightUpload=true;
        check(refreshLights(0),"invalid .grm.lights (expected up to 64 rows of x y z radius r g b power)");
    }
    void updateLights(ID3D11DeviceContext* ctx,const View& v){
        refreshLights(v.time);
        if((lightUpload||lights.count)&&lights.rebuild(v.camX,v.alt,v.camZ,lightUpload)){
            // Publish an empty grid too, so deleting the last light takes effect.
            ctx->UpdateSubresource(lightBuffer.Get(),0,nullptr,&lights,0,0);
            lightUpload=false;
        }
    }
    bool airDemo=false,dayDemo=false,lanternDemo=false,mistDemo=false,waterDemo=false,neonTake=false;
    float hour=0;
    // The simulation may restore an absolute hour and phase before drawing.
    // A negative phase releases ownership to the local demonstration clock.
    double simulationSeconds=-1;
    float simulationHour=0;
    void setWorldClock(double seconds,float localHour){
        check(std::isfinite(seconds)&&std::isfinite(localHour),"weather clock");
        simulationSeconds=seconds;
        simulationHour=std::fmod(std::fmod(localHour,24.f)+24.f,24.f);
    }
    static constexpr UINT grassSide=64,grassStride=48,grassBytes=grassSide*grassSide*grassStride;
    bool contactDemo=false;
    float grassTime=-1;
    Row previousGrass{};
    std::wstring path;
    FILETIME stamp{};
    int chosen=-1;
    bool reset=true,measure=false,metered=false;
    float lastTime=-1,lastPoll=-1;
    UINT drawW=0,drawH=0,displayW=0,displayH=0;
    bool resizeView(UINT rows){
        if(drawH==rows)return false;
        check(rows&&rows<=height&&rows*16/9<=width,"internal resolution exceeds capacity");
        drawH=rows;drawW=rows*16/9;
        historyValid=mirrorValid=false;
        airScale=mirrorAge=0;
        return true;
    }
    UINT width=0,height=0,slots=0,scale=3,revision=0;
    static constexpr UINT capacity=32768;
    static constexpr UINT rippleSide=1024,hitCount=capacity/16*11;
    static constexpr UINT rippleBytes=rippleSide*rippleSide*4+hitCount*16;
    Forest::Storage hits;
    ComPtr<ID3D11ShaderResourceView> rippleField;
    ComPtr<ID3D11RenderTargetView> rippleTarget;
    ComPtr<ID3D11BlendState> addSlopes;
    ComPtr<ID3D11VertexShader> ringVS,footVS;
    ComPtr<ID3D11PixelShader> ringPS;
    float lastRain=-10;
    GammaMemory::Owner owner;
    explicit Weather(GammaMemory::Ledger& ledger):owner(ledger,6){}
    ComPtr<ID3D11Buffer> constants,particles,tiles,grass;
    ComPtr<ID3D11ShaderResourceView> grassRead;
    ComPtr<ID3D11UnorderedAccessView> grassWrite;
    ComPtr<ID3D11RenderTargetView> raw,air,finalView,reflection,lit,lensScratch;
    ComPtr<ID3D11ShaderResourceView> lensRead;
    ComPtr<ID3D11ShaderResourceView> source,volume,depth,roof,points,patches,mirror,mirrorZ,radiance;
    ComPtr<ID3D11UnorderedAccessView> edit,eyeWrite;
    ComPtr<ID3D11ShaderResourceView> eyeRead;
    ComPtr<ID3D11Texture2D> eye;
    ComPtr<ID3D11DepthStencilView> roofDepth,mirrorDepth;
    ComPtr<ID3D11SamplerState> filter;
    bool tubeGlare=false;
    ComPtr<ID3D11BlendState> blend,addGlare;
    ComPtr<ID3D11PixelShader> extractGlare,spreadGlareX,spreadGlareY,resolveGlare;
    ComPtr<ID3D11PixelShader> smoothAir,integrate,compose,speck,develop,upscaleInputs,lensPrefilter,lens;
    bool focused=false,tracking=false;
    ComPtr<ID3D11ComputeShader> focusMeter;
    ComPtr<ID3D11Texture2D> lensState;
    ComPtr<ID3D11UnorderedAccessView> lensWrite;
    ComPtr<ID3D11ShaderResourceView> lensStateRead;
    ComPtr<ID3D11VertexShader> cast,render;
    ComPtr<ID3D11ComputeShader> advance,adapt,bend;
    ComPtr<ID3D11Query> timing[6],grassEnd,movementEnd,rippleEnd,lampStart,lampEnd,mirrorStart,mirrorEnd,volumeEnd,temporalStart,disjoint;
    ComPtr<ID3D11ShaderResourceView> lut;
    UINT lutSize=0;
    float lutStrength=0,lutPoll=-1;
    FILETIME lutStamp{};
    void clearLut(){
        if(lutSize){
            lut.Reset();
            check(owner.release({0,lutSize*lutSize*lutSize*8}),"LUT release");
        }
        lutSize=0;lutStrength=0;lutStamp={};
    }
    bool uploadLut(ID3D11Device* dev,UINT n,UINT strength,unsigned short* pixels){
        if(n<2||n>65||strength>100||!pixels)return false;
        UINT bytes=n*n*n*8;
        if(!owner.ensure({0,bytes}))return false;
        D3D11_TEXTURE3D_DESC d{};
        d.Width=d.Height=d.Depth=n;d.MipLevels=1;
        // Store signed offsets from the analytical identity. Hardware
        // trilinear weight precision must not shift a neutral grade.
        for(UINT i=0;i<n*n*n;i++){
            UINT entry=i;
            for(UINT k=0;k<3;k++,entry/=n){
                float base=std::round((entry%n)*65535.f/(n-1));
                const float delta=(float(pixels[i*4+k])-base)*(32767.f/65535.f);
                pixels[i*4+k]=static_cast<unsigned short>(static_cast<short>(std::round(delta)));
            }
        }
        d.Format=DXGI_FORMAT_R16G16B16A16_SNORM;
        d.Usage=D3D11_USAGE_IMMUTABLE;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA src{pixels,n*8,n*n*8};
        ComPtr<ID3D11Texture3D> volumeLut;
        ComPtr<ID3D11ShaderResourceView> view;
        if(FAILED(dev->CreateTexture3D(&d,&src,&volumeLut))||
           FAILED(dev->CreateShaderResourceView(volumeLut.Get(),nullptr,&view))){
            owner.cancel();return false;
        }
        check(owner.commit({0,bytes}),"LUT allocation");
        clearLut();
        lut=view;lutSize=n;lutStrength=strength*.01f;
        return true;
    }
    void refreshLut(ID3D11DeviceContext* ctx,float time){
        if(path.empty()||(time>=lutPoll&&time-lutPoll<.5f))return;
        lutPoll=time;
        auto name=path.substr(0,path.find_last_of(L'.'))+L".grl";
        WIN32_FILE_ATTRIBUTE_DATA info{};
        if(!GetFileAttributesExW(name.c_str(),GetFileExInfoStandard,&info)){
            if(GetLastError()==ERROR_FILE_NOT_FOUND)clearLut();
            return;
        }
        if(lut&&CompareFileTime(&info.ftLastWriteTime,&lutStamp)==0)return;
        FILE* f=nullptr;
        if(_wfopen_s(&f,name.c_str(),L"rb"))return;
        std::unique_ptr<FILE,decltype(&fclose)> file(f,&fclose);
        UINT header[3]{};
        if(fread(header,sizeof header,1,f)!=1||header[0]!=0x314c5247||header[1]<2||
           header[1]>65||header[2]>100)return;
        const UINT n=header[1],bytes=n*n*n*8;
        if(info.nFileSizeHigh||info.nFileSizeLow!=12+bytes||!owner.ensure({bytes,0}))return;
        std::vector<unsigned short> pixels(bytes/2);
        const bool valid=fread(pixels.data(),1,bytes,f)==bytes&&fgetc(f)==EOF&&!ferror(f);
        ComPtr<ID3D11Device> dev;ctx->GetDevice(&dev);
        if(valid&&uploadLut(dev.Get(),n,header[2],pixels.data()))lutStamp=info.ftLastWriteTime;
        owner.cancel();
    }
    ~Weather(){
        releaseUpscale();
        scatteringTable.Reset();lut.Reset();reflectionBoxes.Reset();lightBuffer.Reset();
        scatter={};clouds={};wetRead.Reset();wetWrite.Reset();
        resolved.Reset();historyRead.Reset();history.Reset();priorAir.Reset();priorAirRead.Reset();airScale=0;priorSurface.Reset();priorSurfaceRead.Reset();
        previousContact.Reset();previousContactRead.Reset();
        surfaceTarget.Reset();surfaceRead.Reset();contactTarget.Reset();contactRead.Reset();
        motionTarget.Reset();motionRead.Reset();oldGrassRead.Reset();oldGrass.Reset();
        hits={};rippleField.Reset();rippleTarget.Reset();
        particles.Reset();tiles.Reset();constants.Reset();raw.Reset();air.Reset();source.Reset();
        volume.Reset();roof.Reset();roofDepth.Reset();points.Reset();patches.Reset();edit.Reset();
        lensScratch.Reset();lensRead.Reset();reflection.Reset();mirror.Reset();mirrorZ.Reset();mirrorDepth.Reset();lit.Reset();radiance.Reset();
        lensStateRead.Reset();lensWrite.Reset();lensState.Reset();
        eyeWrite.Reset();eyeRead.Reset();eye.Reset();
        grassRead.Reset();grassWrite.Reset();grass.Reset();
        owner.cancel();auto used=owner.snapshot();if(!used.empty())owner.release(used.live);
    }
    void refresh(float time){
        bool changed=chosen!=weatherChoice;
        FILETIME modified{};
        if(weatherChoice==0&&!path.empty()&&(changed||time-lastPoll>.45f)){
            lastPoll=time;
            WIN32_FILE_ATTRIBUTE_DATA info{};
            if(GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&info)){
                modified=info.ftLastWriteTime;
                changed|=CompareFileTime(&stamp,&modified)!=0;
            }
        }
        if(!changed)return;
        if(!weatherChoice&&!path.empty()){
            if(!read(path.c_str())){
                check(chosen>=0,"Invalid GRW environment");return;
            }
            stamp=modified;
        }else preset(std::max(0,weatherChoice-1));
        chosen=weatherChoice;reset=true;historyValid=false;
    }
    void impulse(Vec world,float strength){
        data.pulse={world.x,world.y,world.z,std::clamp(strength,0.f,40.f)};
    }
    // An absolute world clock shared by every render pass. Neither changing
    // chunks nor taking several samples of the same frame advances this clock.
    void worldLight(float time){
        auto f=[&](int i){return values[i]*.01f;};
        auto ramp=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
        const float preview=std::clamp((time-6.f)/7.958333f,0.f,1.f);
        const bool dynamic=simulationSeconds>=0||tour.enabled||lanternDemo||dayDemo||values[DayMinutes]>0;
        const float elapsed=dayDemo?16.f*preview:values[DayMinutes]>0?time*.4f/values[DayMinutes]:0.f;
        hour=lanternDemo?16.7f+3.2f*preview:std::fmod(values[StartHour]+elapsed,24.f);
        if(simulationSeconds<0&&tour.enabled){
            tour.tick(time);
            hour=tour.hour;
        }
        if(simulationSeconds>=0)hour=simulationHour;
        const float period=float(values[FrontSeconds]);
        float phase=dayDemo?preview:period>0?std::fmod(time/period,1.f):0.f;
        if(simulationSeconds>=0)phase=period>0?float(std::fmod(simulationSeconds,double(period))/period):0;
        float front=ramp((phase-.10f)/.17f)*ramp((.54f-phase)/.20f);
        float rain=ramp((phase-.17f)/.13f)*ramp((.49f-phase)/.11f);
        float wet=ramp((phase-.17f)/.18f)*ramp((.95f-phase)/.48f);
        if(simulationSeconds<0&&(tour.showcase||tour.holdSun))front=rain=wet=0; // take or daylight bookmark
        if(simulationSeconds<0&&tour.enabled){
            front*=tour.mix[0];rain*=tour.mix[0];wet*=tour.mix[0];
        }
        data.climate.z+=(f(CloudPeak)-data.climate.z)*front;
        data.rates.x+=(f(RainPeak)-data.rates.x)*rain;
        data.climate.y+=(1-data.climate.y)*wet*f(RainPeak);
        data.climate.x*=1-rain;
        data.rates.w*=1-.88f*rain;
        data.fog.y*=1+.6f*front;
        data.water.w*=1+.55f*rain;
        data.wind.z*=1+.45f*front;
        data.wind.w*=1+.25f*front;
        data.skyScale={1,1,1,0};
        float dusk=0,day=1;
        if(dynamic){
            constexpr float rad=.01745329252f;
            const float orbit=(hour-6)*15*rad;
            const float elevation=std::sin(orbit);
            const bool moon=elevation<0;
            // One shadow caster. Fade it fully out at the handoff so the
            // opposite direction cannot produce a one-frame shadow flip.
            // Align the late afternoon sun with the Marsh horizon opening at 17:12.
            // Ease into it after noon, retaining the morning and midnight poses.
            float az=values[Azimuth]*rad+orbit+(moon?180*rad:0);
            if(tour.enabled){
                const float turn=std::remainder(float(values[BandYaw]-values[Azimuth]-168),360.f);
                az+=std::clamp(turn,-36.f,36.f)*rad*ramp((hour-12)/5.2f)*ramp((23-hour)/5);
            }
            const float alt=std::abs(elevation)*values[Elevation]*rad;
            day=ramp((elevation+.18f)/.41f);
            dusk=1-ramp(std::abs(elevation-.04f)/.40f);
            const float strength=moon?f(MoonPower):f(Intensity);
            data.sunDir={std::sin(az)*std::cos(alt),std::sin(alt),std::cos(az)*std::cos(alt),
                strength*ramp(std::abs(elevation)/.26f)};
            if(moon)data.solar={.48f,.67f,1.f,data.solar.w};
            else {data.solar.x*=1+.27f*dusk;data.solar.y*=1-.44f*dusk;data.solar.z*=1-.76f*dusk;}
            const float sky=(f(NightSky)+(1-f(NightSky))*day)*(1-.30f*front);
            data.solar.w*=sky;
            data.skyScale={sky*(.46f+.54f*day+.78f*dusk),sky*(.67f+.33f*day-.12f*dusk),
                sky*(1.10f-.10f*day-.20f*dusk),moon?1.f:0.f};
        }
        static_assert(Count-LampX==4*8,"lamp table");
        std::fill_n(data.localShadow,4,0.f);
        int active=0;
        for(int j=0;j<4;++j){
            const int base=8*j;
            float power=f(LampPower+base);
            if(power<0)power*=(day-1);
            if(power<=0)continue;
            data.lampPos[active]={values[LampX+base]*.1f,values[LampY+base]*.1f,
                values[LampZ+base]*.1f,values[LampRange+base]*.1f};
            data.lampRGB[active++]={f(LampR+base),f(LampG+base),f(LampB+base),power};
        }
        data.cycle={day,dusk,float(active),f(Bounce)};
    }
    void prepare(const View& v){
        refresh(v.time);
        auto f=[&](int i){return float(values[i])*.01f;};
        auto rad=[&](int i){return values[i]*.01745329252f;};
        const float angle=rad(Azimuth),e=rad(Elevation),w=rad(Heading);
        data.sunDir={std::sin(angle)*std::cos(e),std::sin(e),std::cos(angle)*std::cos(e),f(Intensity)};
        data.solar={f(Red),f(Green),f(Blue),f(Ambient)};
        data.grade={std::exp2(f(Exposure)),f(Contrast),f(Saturation),f(Bloom)};
        data.fog={f(Haze)*.00115f,f(Mist)*.00255f,float(values[SeaLevel]),float(values[Falloff])};
        data.tint={f(FogRed),f(FogGreen),f(FogBlue),f(Shafts)};
        data.band={f(BandR),f(BandG),f(BandB),rad(BandYaw)};
        data.water={f(BandLight),f(CloudShade),f(Bank),f(Ripples)};
        data.beam={values[BeamX]*.1f,values[BeamY]*.1f,values[BeamZ]*.1f,f(BeamWidth)};
        data.shaft={values[BeamLength]*.1f,f(BeamPower),0,0};
        data.skyWindow={values[SkyX]*.1f,values[SkyY]*.1f,values[SkyZ]*.1f,values[SkyRadius]*.1f};
        data.skyTint={f(SkyRed),f(SkyGreen),f(SkyBlue),f(SkyPower)};
        data.wind={std::sin(w)*f(Speed)*10,std::cos(w)*f(Speed)*10,f(Gusts),f(Turbulence)};
        data.rates={f(Rain),f(Drizzle),f(Leaves),f(Dust)};
        data.climate={f(Pollen),f(Wet),f(Cloud),float(values[Quality])};
        worldLight(v.time);
        data.simulation={float(simulationSeconds),data.climate.w>=3?float(effectLevel):0.f,0,0};
        data.optics={0,0,data.climate.y*.28f,0};
        if(simulationSeconds<0&&tour.enabled)tour.apply(data);
        if(tour.enabled&&(tour.showcase||tour.lampFocus||tour.focusMix>0)){
            const Vec lamp{values[LampX]*.1f-v.camX,values[LampY]*.1f-v.alt,values[LampZ]*.1f-v.camZ};
            const float plane=lamp.dot(v.forward);
            auto ease=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3-2*x);};
            if(!underground&&tour.showcase&&tour.showTime>=115&&tour.showTime<=150){
                // Pull focus from the far bank onto the lamp in dioptres.
                const float s=tour.showTime;
                const float amount=ease((s-119)/4.5f)*(1-ease((s-140)/5));
                data.optics.x=1/((1-amount)/10+amount/std::max(.3f,plane));
                data.optics.y=ease((s-115)/5)*(1-ease((s-141)/7))*(3+23*amount);
            }else if(!tour.showcase){
                tour.focusMix+=((tour.lampFocus?1.f:0.f)-tour.focusMix)*(1-std::exp(-6*std::clamp(v.time-lastTime,0.f,.05f)));
                if(tour.focusMix<.002f)tour.focusMix=0;
                data.optics.x=std::max(.3f,plane);
                data.optics.y=22*tour.focusMix*ease((plane-.15f)/.45f);
            }
        }
        if(walkAutoFocus&&tour.enabled&&!tour.showcase&&!tour.lampFocus&&tour.focusMix==0)
            // Negative selects live depth. Its magnitude sets the lens drive speed.
            data.optics.y=neonTake?-.35f:-1.f;
        if(!showMist)data.fog.x=data.fog.y=0;
        int q=values[Quality];
        slots=q?4096u<<q:0;
        if(!(values[Rain]+values[Drizzle]+values[Leaves]+values[Dust]+values[Pollen])&&
            !((values[FrontSeconds]||dayDemo)&&values[RainPeak]))slots=0;
        scale=q==3?(drawH>1080?3:2)+(effectLevel==2?1:0):q==2?3:5;
        auto snap=[](float x){return std::round(x*.25f)*4;};
        data.clock={std::clamp(v.time-lastTime,0.f,.05f),reset?1.f:0.f,0,float(scale)};
        data.cover={snap(v.camX),snap(v.alt),snap(v.camZ),32};
        if(underground){
            vault.advance(v.time,tour.showTime,tour.showcase);
            const auto wire=VaultEvents::arc;
            data.arcSource={wire.x-74,wire.y,wire.z-780,vault.arcAge};
            // At the entrance keep the overhead tube if the muzzle needs
            // the fourth slot. Inside the bay that tube is out of range.
            if(vault.arcPower>.008f&&!isolateAir&&(vault.flash<=.025f||v.camZ> -770.8f)){
                const int slot=vault.flash>.025f?0:3;
                data.lampPos[slot]={data.arcSource.x,data.arcSource.y,data.arcSource.z,3.85f};
                data.lampRGB[slot]={.53f,.77f,1,7.6f*vault.arcPower};
                data.cycle.z=4;
            }
            Vec muzzle=Vec{v.camX,v.alt-.14f,v.camZ}+v.forward*.83f+v.right*.14f;
            if(vault.flash>.025f){
                data.lampPos[3]={muzzle.x,muzzle.y,muzzle.z,5.2f};
                data.lampRGB[3]={1,.54f,.19f,7.f*vault.flash};
                data.cycle.z=4;
            }
            if(vault.shot){
                impulse(muzzle,18);
                localAir.spawn(muzzle+v.forward*.16f,LocalAir::Smoke,.47f);
            }
            if(vault.surge>.65f&&v.time-vault.lastDust>1.6f){
                vault.lastDust=v.time;
                Vec source{-73.86f,.24f,-757.66f};
                localAir.spawn(source,LocalAir::Sand,1.05f);
                localAir.impulse(source+Vec{.23f,-.17f,0},6.4f);
            }
        }
        if(Passage::enabled){
            auto p=Passage::local(v.camX,v.camZ,underground);
            float shelter=std::clamp(float((p.z-3.32)/1.68),0.f,1.f);
            if(!underground){
                data.rates.x*=1-shelter;data.rates.y*=1-shelter;
                if(p.z>3.65)slots=0;
                const auto lamp=Passage::world({0,2.82},false);
                int slot=std::min(3,int(data.cycle.z));
                data.lampPos[slot]={float(lamp.x),2.86f,float(lamp.z),4.f};
                data.lampRGB[slot]={1,.49f,.145f,3.2f};data.cycle.z=float(slot+1);
            }
            // Match the two views in the windowless overlap. Leave the
            // exterior clock running, even under the roof.
            float mix=underground?std::clamp(float((11-p.z)/3),0.f,1.f):shelter;
            if(mix>0){
                auto blend=[&](Row& a,Row b){
                    a.x+=(b.x-a.x)*mix;a.y+=(b.y-a.y)*mix;
                    a.z+=(b.z-a.z)*mix;a.w+=(b.w-a.w)*mix;
                };
                data.sunDir.w*=1-mix;
                blend(data.skyScale,{.026f,.032f,.034f,0});
                blend(data.solar,{.33f,.48f,.51f,.094f});
                blend(data.cycle,{0,0,3,.73f});
                blend(data.fog,{.002f,.001f,0,6});
                blend(data.grade,{1.12f,1.1f,.88f,.39f});
                blend(data.tint,{.16f,.21f,.25f,0});
                data.climate.y+=(.52f-data.climate.y)*mix;
                data.skyTint.w*=1-mix;data.shaft.y*=1-mix;
                for(int i=0;i<3;i++){
                    const auto l=Passage::world({1.53+1.87*i,6},underground);
                    data.lampPos[i]={float(l.x),underground?6.04f:2.60f,float(l.z),3.4f};
                    data.lampRGB[i]={1,.48f,.16f,1.9f*mix};
                }
                data.cycle.z=3;
            }
        }
        if(airBurst){
            impulse(Vec{v.camX,v.alt,v.camZ}+v.forward*2.8f,15*f(Impulse));
            airBurst=false;
        }
        if(airClear){for(auto& c:localAir.clouds)c={};localAir.gustTick=-1;wetStamp=-1;airClear=false;}
        localAir.step(v.time,{data.wind.x,0,data.wind.y},data.rates.x);
        if(data.pulse.w>0)localAir.emit({LocalAir::Cause::Pressure,
            {data.pulse.x,data.pulse.y,data.pulse.z},LocalAir::Dust,data.pulse.w});
        if(airEvent>=0){
            Vec p=Vec{v.camX,v.alt,v.camZ}+v.forward*2.f;
            if(airEvent!=LocalAir::Smoke)p.y=std::max(.15f,v.alt-1.42f);
            localAir.emit({LocalAir::Cause::Emission,p,LocalAir::Kind(airEvent),
                airEvent==LocalAir::Smoke?.32f:.18f});
            airEvent=-1;
        }
        localAir.publish(data,v,showMist&&data.climate.w>=2);
        lastTime=v.time;
    }
    template<class Compile>void init(ID3D11Device* dev,ID3D11Texture2D* z,ID3D11RenderTargetView* out,Compile compile){
        clouds.init(dev,compile,measure);
        finalView=out;
        D3D11_TEXTURE2D_DESC d{};z->GetDesc(&d);width=drawW=displayW=d.Width;height=drawH=displayH=d.Height;
        // Full-res RGBA16F scene, R11G11B10F composite. Half-res fog,
        // reflection (coverage in alpha) and reflected depth.
        const GammaMemory::Amount bytes{0,width*height*(8+4)+(width/2)*(height/2)*(8+8+4)+
            512*512*4+capacity*32+grassBytes+wetBytes+rippleBytes+ScatterVolume::bytes+sizeof(GammaAtmosphere::Table)+sizeof(GammaLighting::Grid)+sizeof(Data)+sizeof(Patch)*maxTiles+sizeof(float)+sizeof(Row)};
        check(owner.ensure(bytes),"weather budget");
        initScattering(dev);
        scatter.init(dev,compile);
        auto colour=[&](DXGI_FORMAT fmt,UINT w,UINT h,ID3D11RenderTargetView** rt,ID3D11ShaderResourceView** srv){
            d.Width=w;d.Height=h;d.Format=fmt;
            d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> texture;
            dx(dev->CreateTexture2D(&d,nullptr,&texture));
            dx(dev->CreateRenderTargetView(texture.Get(),nullptr,rt));
            dx(dev->CreateShaderResourceView(texture.Get(),nullptr,srv));
        };
        hits.init(dev,16,hitCount,false,true);
        colour(DXGI_FORMAT_R16G16B16A16_FLOAT,width,height,&raw,&source);
        raw->GetResource(&resolved);
        colour(DXGI_FORMAT_R11G11B10_FLOAT,width,height,&lit,&radiance);
        colour(DXGI_FORMAT_R16G16B16A16_FLOAT,width/2,height/2,&air,&volume);
        colour(DXGI_FORMAT_R16G16B16A16_FLOAT,width/2,height/2,&reflection,&mirror);
        d.Format=DXGI_FORMAT_R32_TYPELESS;d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_DEPTH_STENCIL;
        ComPtr<ID3D11Texture2D> reflectedZ;
        dx(dev->CreateTexture2D(&d,nullptr,&reflectedZ));
        d.Width=d.Height=512;
        ComPtr<ID3D11Texture2D> cover;
        dx(dev->CreateTexture2D(&d,nullptr,&cover));
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};
        s.Format=DXGI_FORMAT_R32_FLOAT;s.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
        dx(dev->CreateShaderResourceView(z,&s,&depth));
        dx(dev->CreateShaderResourceView(cover.Get(),&s,&roof));
        D3D11_DEPTH_STENCIL_VIEW_DESC t{};t.Format=DXGI_FORMAT_D32_FLOAT;t.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
        dx(dev->CreateDepthStencilView(cover.Get(),&t,&roofDepth));
        dx(dev->CreateDepthStencilView(reflectedZ.Get(),&t,&mirrorDepth));
        dx(dev->CreateShaderResourceView(reflectedZ.Get(),&s,&mirrorZ));
        D3D11_BUFFER_DESC b{};b.ByteWidth=sizeof(Data);b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        dx(dev->CreateBuffer(&b,nullptr,&constants));
        b.ByteWidth=sizeof(GammaLighting::Grid);
        D3D11_SUBRESOURCE_DATA initialLights{&lights,0,0};
        dx(dev->CreateBuffer(&b,&initialLights,&lightBuffer));
        b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        b.ByteWidth=capacity*32;b.StructureByteStride=32;b.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        dx(dev->CreateBuffer(&b,nullptr,&particles));
        s={};s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;s.Buffer.NumElements=capacity;
        dx(dev->CreateShaderResourceView(particles.Get(),&s,&points));
        D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=capacity;
        dx(dev->CreateUnorderedAccessView(particles.Get(),&u,&edit));
        initMeter(dev);
        initLens(dev);
        b.ByteWidth=sizeof(Patch)*maxTiles;b.StructureByteStride=sizeof(Patch);b.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        dx(dev->CreateBuffer(&b,nullptr,&tiles));s.Buffer.NumElements=maxTiles;
        dx(dev->CreateShaderResourceView(tiles.Get(),&s,&patches));
        D3D11_SAMPLER_DESC sm{};sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;sm.MaxLOD=D3D11_FLOAT32_MAX;
        sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;sm.ComparisonFunc=D3D11_COMPARISON_NEVER;
        dx(dev->CreateSamplerState(&sm,&filter));
        D3D11_BLEND_DESC a{};auto& r=a.RenderTarget[0];
        r.BlendEnable=TRUE;r.SrcBlend=D3D11_BLEND_SRC_ALPHA;r.DestBlend=D3D11_BLEND_INV_SRC_ALPHA;
        r.BlendOp=r.BlendOpAlpha=D3D11_BLEND_OP_ADD;r.SrcBlendAlpha=D3D11_BLEND_ONE;r.DestBlendAlpha=D3D11_BLEND_ZERO;
        r.RenderTargetWriteMask=7;
        dx(dev->CreateBlendState(&a,&blend));
        auto ps=[&](const char* entry,ID3D11PixelShader** result){
            auto code=compile(entry,"ps_5_0");
            dx(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,result));
        };
        ps("smoothAirPS",&smoothAir);
        ps("airPS",&integrate);ps("composePS",&compose);ps("speckPS",&speck);
        ps("contactPS",&contacts);
        {
            ps("extractGlarePS",&extractGlare);ps("spreadGlareXPS",&spreadGlareX);
            ps("spreadGlareYPS",&spreadGlareY);ps("resolveGlarePS",&resolveGlare);
            D3D11_BLEND_DESC desc{};
            auto& target=desc.RenderTarget[0];
            target.BlendEnable=TRUE;target.SrcBlend=target.DestBlend=D3D11_BLEND_ONE;
            target.BlendOp=target.BlendOpAlpha=D3D11_BLEND_OP_ADD;
            target.SrcBlendAlpha=D3D11_BLEND_ONE;target.DestBlendAlpha=D3D11_BLEND_ZERO;
            target.RenderTargetWriteMask=7;
            dx(dev->CreateBlendState(&desc,&addGlare));
        }
        ps("lensPrefilterPS",&lensPrefilter);ps("lensPS",&lens);
        ps("upscalePS",&upscaleInputs);
        ps("developPS",&develop);ps("temporalPS",&temporal);
        auto code=compile("roofVS","vs_5_0");
        dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&cast));
        code=compile("speckVS","vs_5_0");
        dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&render));
        code=compile("moveAir","cs_5_0");
        dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&advance));
        code=compile("autofocusCS","cs_5_0");
        dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&focusMeter));
        code=compile("adaptCS","cs_5_0");
        dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&adapt));
        code=compile("wetCS","cs_5_0");
        dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&wetStep));
        D3D11_TEXTURE2D_DESC moisture{};
        moisture.Width=moisture.Height=128;moisture.MipLevels=moisture.ArraySize=moisture.SampleDesc.Count=1;
        moisture.Format=DXGI_FORMAT_R32_UINT;
        moisture.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> film;
        dx(dev->CreateTexture2D(&moisture,nullptr,&film));
        dx(dev->CreateShaderResourceView(film.Get(),nullptr,&wetRead));
        dx(dev->CreateUnorderedAccessView(film.Get(),nullptr,&wetWrite));
        initContacts(dev,compile);
        if(measure){
            D3D11_QUERY_DESC query{D3D11_QUERY_TIMESTAMP_DISJOINT,0};
            dx(dev->CreateQuery(&query,&disjoint));
            query.Query=D3D11_QUERY_TIMESTAMP;
            for(auto& item:timing)dx(dev->CreateQuery(&query,&item));
            dx(dev->CreateQuery(&query,&grassEnd));
            dx(dev->CreateQuery(&query,&lampStart));
            dx(dev->CreateQuery(&query,&lampEnd));
            dx(dev->CreateQuery(&query,&mirrorStart));
            dx(dev->CreateQuery(&query,&mirrorEnd));
            dx(dev->CreateQuery(&query,&movementEnd));
            dx(dev->CreateQuery(&query,&rippleEnd));
            dx(dev->CreateQuery(&query,&volumeEnd));
            dx(dev->CreateQuery(&query,&temporalStart));
        }
        check(owner.commit(bytes),"weather allocation");
    }
    void bind(ID3D11DeviceContext* ctx){
        ctx->UpdateSubresource(constants.Get(),0,nullptr,&data,0,0);
        ctx->VSSetConstantBuffers(3,1,constants.GetAddressOf());
        ctx->PSSetConstantBuffers(3,1,constants.GetAddressOf());
        ctx->CSSetConstantBuffers(3,1,constants.GetAddressOf());
        ctx->PSSetShaderResources(42,1,reflectionBoxes.GetAddressOf());
        ctx->PSSetShaderResources(43,1,scatteringTable.GetAddressOf());
        ctx->PSSetConstantBuffers(7,1,lightBuffer.GetAddressOf());
        ctx->CSSetConstantBuffers(7,1,lightBuffer.GetAddressOf());
    }
    void viewport(ID3D11DeviceContext* ctx,UINT w,UINT h){
        D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};
        ctx->RSSetViewports(1,&vp);
    }
    // Refresh with the shelter map, not per particle or per frame. The light
    // list includes trees just outside the view that can shed leaves into it.
    void collectCrowns(const StaticScene& scene){
        for(auto& c:data.crowns)c={};
        if(scene.regions.empty()||!(values[Leaves]+values[Pollen]))return;
        float score[8]{};
        for(auto* mesh:scene.selection){
            const auto span=scene.sets[mesh->index.key].pass[StaticScene::Light];
            if(!span.count)continue;
            bool canopy=false;
            for(UINT j=0;j<mesh->runCount&&!canopy;++j)
                canopy=(scene.textures.all[mesh->runs[j].material].d.flags&256)!=0;
            if(!canopy)continue;
            for(UINT i=0;i<span.count;i++){
                const auto& a=scene.records[span.first+i];
                Vec delta=a.center+Vec{-data.cover.x,-data.cover.y,-data.cover.z};
                const float dist2=delta.dot(delta);
                if(dist2>32*32)continue;
                const float radius=std::clamp(2.5f+std::max(a.radius.x,a.radius.z),3.f,8.f);
                const float rank=radius/(4+dist2);
                unsigned k=0;
                for(unsigned j=1;j<8;j++)if(score[j]<score[k])k=j;
                if(rank<=score[k])continue;
                score[k]=rank;
                data.crowns[k]={a.center.x,a.center.y,a.center.z,radius};
            }
        }
    }
    template<class Compile>void initContacts(ID3D11Device* dev,Compile compile){
        D3D11_BUFFER_DESC b{};
        b.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        b.MiscFlags=D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};s.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
        D3D11_UNORDERED_ACCESS_VIEW_DESC u{};u.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
        b.ByteWidth=grassBytes;b.StructureByteStride=grassStride;
        u.Buffer.NumElements=s.Buffer.NumElements=grassSide*grassSide;
        dx(dev->CreateBuffer(&b,nullptr,&grass));
        dx(dev->CreateUnorderedAccessView(grass.Get(),&u,&grassWrite));
        dx(dev->CreateShaderResourceView(grass.Get(),&s,&grassRead));
        auto code=compile("grassCS","cs_5_0");
        dx(dev->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&bend));
        D3D11_TEXTURE2D_DESC d{};
        d.Width=d.Height=rippleSide;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R16G16_FLOAT;
        d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> field;
        dx(dev->CreateTexture2D(&d,nullptr,&field));
        dx(dev->CreateRenderTargetView(field.Get(),nullptr,&rippleTarget));
        dx(dev->CreateShaderResourceView(field.Get(),nullptr,&rippleField));
        D3D11_BLEND_DESC a{};auto& r=a.RenderTarget[0];
        r.BlendEnable=TRUE;r.SrcBlend=r.DestBlend=D3D11_BLEND_ONE;
        r.BlendOp=r.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        r.SrcBlendAlpha=D3D11_BLEND_ONE;r.DestBlendAlpha=D3D11_BLEND_ZERO;
        r.RenderTargetWriteMask=3;
        dx(dev->CreateBlendState(&a,&addSlopes));
        code=compile("ringPS","ps_5_0");
        dx(dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ringPS));
        code=compile("ringVS","vs_5_0");
        dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ringVS));
        code=compile("footVS","vs_5_0");
        dx(dev->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&footVS));
    }
    void updateGrass(ID3D11DeviceContext* ctx,const View& v,ID3D11Buffer* view,bool enabled,bool walk,const Vec* feet=nullptr,float crouch=0){
        if(!enabled||data.climate.w<2){
            data.grassGrid={};grassTime=-1;
            return;
        }
        Row centre{std::floor(v.camX*4),std::floor(v.camZ*4),v.alt,0};
        bool fresh=grassTime<0||v.time<grassTime||v.time-grassTime>.5f||std::abs(v.alt-previousGrass.z)>1.1f;
        if(!fresh&&grassTime==v.time&&centre.x==previousGrass.x&&centre.y==previousGrass.y){
            // finish() already copied the spring history on the preceding
            // frame. A paused frame has no remaining body displacement.
            data.previousBody={data.grassBody.x,data.grassBody.y,data.grassBody.z,data.grassTravel.z};
            data.grassTravel.x=data.grassTravel.y=0;
            return;
        }
        data.grassGrid={previousGrass.x,previousGrass.y,fresh?1.f:0.f,1};
        auto oldBody=data.grassBody;
        data.grassBody={v.camX,v.alt-1.78f,v.camZ,walk?.86f:0.f};
        if(feet)data.grassBody={feet->x,feet->y,feet->z,walk?.86f:0.f};
        if(contactDemo){
            // A silent offscreen take with a reproducible crossing at t=9 s.
            Vec p=Vec{v.camX,0,v.camZ}+v.forward*2.1f+v.right*((v.time-9)*1.45f);
            data.grassBody={p.x,v.alt-1.78f,p.z,.86f};
        }
        float dx=data.grassBody.x-oldBody.x,dz=data.grassBody.z-oldBody.z;
        data.previousBody={oldBody.x,oldBody.y,oldBody.z,data.grassTravel.z};
        data.grassTravel={0,0,std::clamp(crouch,0.f,1.f),0};
        if(fresh)data.previousBody={data.grassBody.x,data.grassBody.y,data.grassBody.z,data.grassTravel.z};
        if(!fresh&&oldBody.w>0&&data.grassBody.w>0&&dx*dx+dz*dz<1.5f*1.5f)
            data.grassTravel={dx,dz,data.grassTravel.z,0};
        bind(ctx);
        ctx->CSSetConstantBuffers(0,1,&view);
        ctx->CSSetShader(bend.Get(),nullptr,0);
        ctx->CSSetUnorderedAccessViews(0,1,grassWrite.GetAddressOf(),nullptr);
        ctx->Dispatch(grassSide/8,grassSide/8,1);
        ID3D11UnorderedAccessView* clear=nullptr;
        ctx->CSSetUnorderedAccessViews(0,1,&clear,nullptr);
        ctx->CSSetShader(nullptr,nullptr,0);
        previousGrass=centre;grassTime=v.time;
    }
    bool contactDebug()const{return data.shaft.z>=2;}
    void contactResources(ID3D11DeviceContext* ctx,const View& v){
        const GammaMemory::Amount cost{0,contactBytes()};
        const bool available=data.climate.w>=3&&v.viewport[2]<=0&&v.debug==0;
        if(surfaceTarget&&(!available||contactView==1)){
            surfaceRead.Reset();surfaceTarget.Reset();contactRead.Reset();contactTarget.Reset();
            previousContact.Reset();previousContactRead.Reset();
            check(owner.release(cost),"contact memory release");
        }
        if(!available||contactView==1)return;
        if(!surfaceTarget){
            if(!owner.ensure(cost))return;
            ComPtr<ID3D11Device> device;ctx->GetDevice(&device);
            D3D11_TEXTURE2D_DESC d{};
            d.Width=width;d.Height=height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R32_UINT;
            d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
            ComPtr<ID3D11Texture2D> tex;
            dx(device->CreateTexture2D(&d,nullptr,&tex));
            dx(device->CreateRenderTargetView(tex.Get(),nullptr,&surfaceTarget));
            dx(device->CreateShaderResourceView(tex.Get(),nullptr,&surfaceRead));
            d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
            if(halfContacts){d.Width/=2;d.Height/=2;}
            tex.Reset();
            dx(device->CreateTexture2D(&d,nullptr,&tex));
            dx(device->CreateRenderTargetView(tex.Get(),nullptr,&contactTarget));
            dx(device->CreateShaderResourceView(tex.Get(),nullptr,&contactRead));
            if(halfContacts){
                tex.Reset();dx(device->CreateTexture2D(&d,nullptr,&tex));
                dx(device->CreateRenderTargetView(tex.Get(),nullptr,&previousContact));
                dx(device->CreateShaderResourceView(tex.Get(),nullptr,&previousContactRead));
            }
            check(owner.commit(cost),"contact allocation");
        }
        data.shaft.z=float(contactView);data.shaft.w=halfContacts?2.f:1.f;
    }
    void waterHistory(ID3D11DeviceContext* ctx,const View& v){
        ID3D11ShaderResourceView* empty=nullptr;
        ctx->PSSetShaderResources(34,1,&empty);
        const bool enabled=data.climate.w>=3;
        const float elapsed=v.time-wetStamp;
        bool reuse=wetStamp>=0&&elapsed>=0&&elapsed<=.5f;
        data.wetWindow={wetOrigin.x,wetOrigin.z,std::clamp(elapsed,0.f,.5f),reuse?1.f:0.f};
        bind(ctx);
        if(!enabled){wetStamp=-1;return;}
        if(!reuse||elapsed>0||wetOrigin.x!=2*data.cover.x||wetOrigin.z!=2*data.cover.z){
            ctx->CSSetShader(wetStep.Get(),nullptr,0);
            ctx->CSSetShaderResources(14,1,roof.GetAddressOf());
            ctx->CSSetUnorderedAccessViews(0,1,wetWrite.GetAddressOf(),nullptr);
            ctx->Dispatch(16,16,1);
            ID3D11UnorderedAccessView* none=nullptr;
            ctx->CSSetUnorderedAccessViews(0,1,&none,nullptr);
            ctx->CSSetShaderResources(14,1,&empty);ctx->CSSetShader(nullptr,nullptr,0);
            wetStamp=v.time;wetOrigin={data.cover.x*2,0,data.cover.z*2};
        }
        ctx->PSSetShaderResources(34,1,wetRead.GetAddressOf());
    }
    void begin(ID3D11DeviceContext* ctx,const View& v,ID3D11Buffer* view,bool walk,Stream& stream,StaticScene& scene,
               ID3D11ShaderResourceView* heights,UINT indices,UINT version,const Vec* feet=nullptr,float rise=0,float crouch=0){
        const auto old=data.cover;
        prepare(v);
        refreshLut(ctx,v.time);
        updateLights(ctx,v);
        // Keep the warm afterglow on the solar side when the shadow
        // caster switches to the moon. The water glint itself sets at dusk.
        const float altitude=data.sunDir.y*(data.skyScale.w>0?-1.f:1.f);
        auto smooth=[](float t){t=std::clamp(t,0.f,1.f);return t*t*(3-2*t);};
        float twilight=tour.enabled?smooth((.42f-altitude)/.30f)*smooth((altitude+.18f)/.16f):0;
        twilight*=std::clamp(values[Intensity]/84.f,0.f,1.5f);
        data.reflectionControl={showMirror&&hybridReflection&&data.climate.w>=3?1.f:0.f,
            float(compareDusk),twilight,twilight*smooth(altitude/.065f)};
        // vaultAir and the indoor mirror path integrate local lamps directly.
        const bool scatterNear=!underground&&multipleScattering&&data.climate.w>=3&&effectLevel<2&&
            data.fog.x+data.fog.y>0&&v.viewport[2]!=9;
        data.scattering={multipleScattering&&data.climate.w>=2?1.f:0.f,
            scatterNear?(effectLevel==0?3.f:1.f):0.f,0,0};
        data.simulation.z=float(lutSize);data.simulation.w=lutStrength;
        const Vec foot=feet?*feet:Vec{v.camX,v.alt-1.78f,v.camZ};
        float ground=0;
        bool supported=walk&&data.climate.w>=2&&stream.groundHeight(foot.x,foot.z,ground);
        const bool deck=underground?(foot.z< -771||foot.z> -760||foot.x>=-72.9f):tour.enabled&&MarshTour::onDeck(foot.x,foot.z);
        if(underground){ground=deck?.12f:-.21f;supported=data.climate.w>=2;}
        trail.advance(v.time,foot.x,foot.y,foot.z,deck?0.f:ground,supported);
        if(feet&&walk){
            using Gait=GammaContact::Gait;
            const auto step=gait.advance(foot.x,foot.z,rise>0,crouch,data.clock.x);
            if(underground&&step!=Gait::None&&deck&&showMist){
                localAir.emit({LocalAir::Cause::Contact,foot+Vec{0,.145f,0},LocalAir::Dust,
                    Gait::dust(step,0,0,crouch)*1.65f});
            }else if(step!=Gait::None&&supported&&showMist&&!deck&&!trail.wet){
                localAir.emit({LocalAir::Cause::Contact,foot+Vec{0,.09f,0},LocalAir::looseSurface(ground),
                    Gait::dust(step,0,0,crouch)},data.climate.y,data.rates.x+data.rates.y);
            }
        }else gait={};
        if(showMist&&data.climate.w>=2){
            if(walk&&supported&&!deck)
                localAir.gust(v.time,foot,{data.wind.x,0,data.wind.y},data.wind.z,data.climate.y,
                    data.rates.x+data.rates.y,[&](float x,float z,float& y){return stream.groundHeight(x,z,y);});
            localAir.publish(data,v,true);
        }
        memcpy(data.footsteps,trail.rings,sizeof trail.rings);
        if(underground&&data.climate.w>=2&&!isolateAir){
            // Fill expired slots in the GPU copy. Real steps always have
            // priority and the gait state never receives artificial impacts.
            for(const auto& leak:VaultEvents::leaks){
                if(v.time<leak.delay)continue;
                float age=std::fmod(v.time-leak.delay,leak.period);
                if(age>=.84f)continue;
                for(auto& mark:data.footsteps){
                    if(mark.strength>0&&v.time-mark.time<.84f)continue;
                    mark={leak.x-74,leak.z-780,v.time-age,leak.strength};
                    trail.end=std::max(trail.end,mark.time+.84f);
                    break;
                }
            }
        }
        contactResources(ctx,v);
        if(measure){ctx->Begin(disjoint.Get());ctx->End(timing[0].Get());}
        tubeGlare=scene.drawsTubes();
        updateGrass(ctx,v,view,scene.textures.grass||scene.textures.wind,walk,feet,crouch);
        if(data.grassGrid.w)ctx->VSSetShaderResources(18,1,grassRead.GetAddressOf());
        if(measure)ctx->End(grassEnd.Get());
        if(std::abs(old.x-data.cover.x)>32||std::abs(old.z-data.cover.z)>32||std::abs(old.y-data.cover.y)>32){
            reset=true;data.clock.y=1;
        }
        if((slots||data.climate.w>=2)&&(reset||revision!=version||old.x!=data.cover.x||old.y!=data.cover.y||old.z!=data.cover.z)){
            revision=version;
            collectCrowns(scene);
            data.clock.z=1;bind(ctx);
            ctx->OMSetRenderTargets(0,nullptr,roofDepth.Get());
            ctx->ClearDepthStencilView(roofDepth.Get(),D3D11_CLEAR_DEPTH,0,0);
            viewport(ctx,512,512);
            Patch batch[maxTiles];UINT count=0;
            for(const auto& obj:stream.draw){
                const auto& t=obj.tile;
                float x=t.x-data.cover.x,z=t.z-data.cover.z;
                if(x>32||z>32||x+t.size< -32||z+t.size< -32)continue;
                batch[count++]={float(t.x-v.camX),float(t.z-v.camZ),float(t.size),obj.slot|(obj.mask<<16)};
            }
            if(count){
                D3D11_BOX box{0,0,0,count*UINT(sizeof(Patch)),1,1};
                ctx->UpdateSubresource(tiles.Get(),0,&box,batch,0,0);
                ID3D11ShaderResourceView* in[]={heights,patches.Get()};
                ctx->VSSetShaderResources(0,2,in);
                ctx->VSSetShader(cast.Get(),nullptr,0);ctx->PSSetShader(nullptr,nullptr,0);
                ctx->DrawIndexedInstanced(indices,count,0,0,0);
                ID3D11ShaderResourceView* none[3]{};ctx->VSSetShaderResources(0,2,none);
            }
            scene.draw(ctx,v,true);
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
            data.clock.z=0;
        }
        data.optics.w=clouds.prepare(ctx,owner,CloudLayer::enabled&&data.climate.w>=3&&v.alt<800)?1.f:0.f;
        waterHistory(ctx,v);
        clouds.update(ctx,view,data.optics.w>0);
        ctx->PSSetSamplers(2,1,filter.GetAddressOf());
        ctx->PSSetShaderResources(14,1,roof.GetAddressOf());
        if(measure)ctx->End(timing[1].Get());
    }
    void reflectScene(ID3D11DeviceContext* ctx,StaticScene& scene,View v,ID3D11Buffer* constantsView,ID3D11DepthStencilState* readonlyZ,ID3D11DepthStencilState* normalZ){
        if(data.climate.w<3){mirrorValid=false;return;}
        const bool enabled=showMirror&&v.alt>0&&v.alt<=32&&!v.debug&&v.viewport[2]<=0&&!scene.regions.empty();
        const Vec step{v.camX-mirrorView.camX,v.alt-mirrorView.alt,v.camZ-mirrorView.camZ};
        // Only the full-resolution receiver is jittered. The cached
        // half-size raster keeps a fixed phase when the camera stops.
        View planar=v.mirrorFrustum();
        auto bindMirror=[&](Vec offset){
            v.mirrorRight=mirrorView.right;v.mirrorTx=mirrorView.tx;
            v.mirrorUp=mirrorView.up;v.mirrorTy=mirrorView.ty;
            v.mirrorForward=mirrorView.forward;v.mirrorJx=mirrorView.jitter[0];
            v.mirrorStep=offset;v.mirrorJy=mirrorView.jitter[1];
            ctx->UpdateSubresource(constantsView,0,nullptr,&v,0,0);
        };
        // The indoor mirror contains subpixel emissive tubes. Hold its
        // unjittered raster only while the camera and lamp state are fixed.
        const Vec turn=v.forward+mirrorView.forward*(-1),roll=v.up+mirrorView.up*(-1);
        const bool steady=!underground||(step.dot(step)<1e-10f&&
            turn.dot(turn)<1e-10f&&roll.dot(roll)<1e-10f&&
            planar.tx==mirrorView.tx&&planar.ty==mirrorView.ty&&data.marsh.z==mirrorBlink);
        const bool reuseLonger=!underground&&effectLevel>=1;
        if(steady&&enabled&&cacheMirror&&mirrorValid&&temporalActive&&v.jitter[3]>0&&
            mirrorAge<(reuseLonger?4u:2u)&&v.time>=mirrorView.time&&v.time-mirrorView.time<=(reuseLonger?.069f:.035f)&&
            v.forward.dot(mirrorView.forward)>(reuseLonger?.99975f:.99992f)&&v.up.dot(mirrorView.up)>.99992f&&step.dot(step)<.05f*.05f&&
            std::abs(planar.tx-mirrorView.tx)<.005f*planar.tx&&std::abs(planar.ty-mirrorView.ty)<.005f*planar.ty&&
            data.clock.y==0&&data.pulse.w==0&&
            revision==mirrorVersion&&scene.modelSwitches==mirrorLod&&scene.textures.revision.appearance==mirrorTextures){
            ++mirrorAge;
            bindMirror(step);
            return;
        }
        mirrorValid=false;
        viewport(ctx,drawW/2,drawH/2);
        ctx->OMSetRenderTargets(1,reflection.GetAddressOf(),mirrorDepth.Get());
        const float transparent[4]{};
        ctx->ClearRenderTargetView(reflection.Get(),transparent);
        ctx->ClearDepthStencilView(mirrorDepth.Get(),D3D11_CLEAR_DEPTH,0,0);
        if(!enabled)return;
        mirrorValid=true;mirrorAge=0;mirrorView=planar;mirrorBlink=data.marsh.z;++mirrorBuilds;
        mirrorVersion=revision;mirrorLod=scene.modelSwitches;mirrorTextures=scene.textures.revision.appearance;
        // Reuse the conservative caster list. Mirror vertices around y=0 in VS
        // so the original sun shadow coordinates remain valid.
        planar.viewport[3]=1;
        ctx->UpdateSubresource(constantsView,0,nullptr,&planar,0,0);
        if(readonlyZ){
            ctx->OMSetRenderTargets(0,nullptr,mirrorDepth.Get());
            scene.drawGroups(ctx,StaticScene::Light,false,true,nullptr,true);
            ctx->OMSetRenderTargets(1,reflection.GetAddressOf(),mirrorDepth.Get());
            ctx->OMSetDepthStencilState(readonlyZ,0);
        }
        scene.drawGroups(ctx,StaticScene::Light,false,true);
        if(readonlyZ)ctx->OMSetDepthStencilState(normalZ,0);
        bindMirror({});
    }
    UINT motionBytes()const{return width*height*4+grassBytes;}
    void motionResources(ID3D11DeviceContext* ctx,bool enable){
        const GammaMemory::Amount cost{0,motionBytes()};
        if(motionTarget&&!enable){
            motionTarget.Reset();motionRead.Reset();oldGrassRead.Reset();oldGrass.Reset();
            check(owner.release(cost),"plant motion memory release");
        }
        if(!enable||motionTarget||!owner.ensure(cost))return;
        ComPtr<ID3D11Device> device;ctx->GetDevice(&device);
        D3D11_TEXTURE2D_DESC d{};
        d.Width=width;d.Height=height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R32_UINT;d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
        ComPtr<ID3D11Texture2D> vectors;
        dx(device->CreateTexture2D(&d,nullptr,&vectors));
        dx(device->CreateRenderTargetView(vectors.Get(),nullptr,&motionTarget));
        dx(device->CreateShaderResourceView(vectors.Get(),nullptr,&motionRead));
        D3D11_BUFFER_DESC b{};grass->GetDesc(&b);b.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        dx(device->CreateBuffer(&b,nullptr,&oldGrass));
        D3D11_SHADER_RESOURCE_VIEW_DESC s{};grassRead->GetDesc(&s);
        dx(device->CreateShaderResourceView(oldGrass.Get(),&s,&oldGrassRead));
        check(owner.commit(cost),"plant motion allocation");
        previousGrassEnabled=false;
    }
    UINT historyBytes()const{return width*height*12+(width/2)*(height/2)*8;}
    void temporalView(View& v,ID3D11DeviceContext* ctx,ID3D11Buffer* view,bool vegetation,UINT lod){
        const GammaMemory::Amount cost{0,historyBytes()};
        const bool requested=temporalRequested&&useTAA&&data.climate.w>=3;
        if(history&&!requested){
            historyRead.Reset();history.Reset();priorSurfaceRead.Reset();priorSurface.Reset();
            priorAir.Reset();priorAirRead.Reset();airScale=0;
            check(owner.release(cost),"temporal memory release");
        }
        if(!requested||!trackPlants||!vegetation)motionResources(ctx,false);
        temporalActive=requested&&v.debug==0&&v.viewport[2]==0&&!contactDebug();
        if(!temporalActive){historyValid=false;return;}
        if(!history){
            if(!owner.ensure(cost)){temporalActive=historyValid=false;return;}
            ComPtr<ID3D11Device> device;ctx->GetDevice(&device);
            D3D11_TEXTURE2D_DESC d{};
            d.Width=width;d.Height=height;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
            dx(device->CreateTexture2D(&d,nullptr,&history));
            dx(device->CreateShaderResourceView(history.Get(),nullptr,&historyRead));
            d.BindFlags|=D3D11_BIND_RENDER_TARGET;d.Format=DXGI_FORMAT_R32_UINT;
            ComPtr<ID3D11Texture2D> previous;
            dx(device->CreateTexture2D(&d,nullptr,&previous));
            dx(device->CreateRenderTargetView(previous.Get(),nullptr,&priorSurface));
            dx(device->CreateShaderResourceView(previous.Get(),nullptr,&priorSurfaceRead));
            d.Width=width/2;d.Height=height/2;
            d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
            ComPtr<ID3D11Texture2D> mist;
            dx(device->CreateTexture2D(&d,nullptr,&mist));
            dx(device->CreateRenderTargetView(mist.Get(),nullptr,&priorAir));
            dx(device->CreateShaderResourceView(mist.Get(),nullptr,&priorAirRead));
            check(owner.commit(cost),"temporal memory allocation");
        }
        if(trackPlants&&vegetation)motionResources(ctx,true);
        const View& prev=historyView;
        v.eyeStep={v.camX-prev.camX,v.alt-prev.alt,v.camZ-prev.camZ};
        const bool continuous=historyValid&&hadSurface==(surfaceRead!=nullptr)&&historyStamp==historyRevision&&lod==lastLod&&
            data.grade.x>=lastExposure*.5f&&data.grade.x<=lastExposure*2.f&&
            v.time>=prev.time&&v.time-prev.time<.18f&&std::abs(v.tx-prev.tx)<.035f*v.tx&&std::abs(v.ty-prev.ty)<.035f*v.ty&&
            v.forward.dot(prev.forward)>.96f&&v.eyeStep.dot(v.eyeStep)<4.f&&
            std::abs(data.marsh.y-lastFlash)<.08f;
        // Centred eight-sample sequence. Seed cuts on an unshifted frame.
        if(!continuous)sampleIndex=0;
        else{
            constexpr float pattern[8][2]={{1,-3},{-3,5},{5,1},{-7,-5},{-1,3},{3,-7},{-5,-1},{7,7}};
            const auto& p=pattern[sampleIndex++%8];
            v.jitter[0]=p[0]/(8*float(drawW));v.jitter[1]=p[1]/(8*float(drawH));
            v.oldRight=prev.right;v.oldUp=prev.up;v.oldForward=prev.forward;
            v.oldTx=prev.tx;v.oldTy=prev.ty;
            v.oldTime=prev.time;
            memcpy(v.oldWind,&previousWind,sizeof v.oldWind);
            v.plantMotion=motionTarget&&(!data.grassGrid.w||previousGrassEnabled)?(showPlantMotion?2.f:1.f):0.f;
            v.jitter[3]=std::clamp(1.f-1.f/(1.f+std::min(sampleIndex,8u)),.5f,.88f);
        }
        previousWind=data.wind;
        // Mark temporal fog before particle simulation consumes the pulse.
        // 0 = spatial, 1 = TAA, 2 = TAA with a compatible mist history.
        const bool reusable=continuous&&airScale==scale&&data.clock.y==0&&
            data.airMin.w==0&&data.pulse.w==0;
        v.jitter[2]=reusable?2.f:1.f;
        lastExposure=data.grade.x;lastLod=lod;
        hadSurface=surfaceRead!=nullptr;historyStamp=historyRevision;historyValid=true;lastFlash=data.marsh.y;historyView=v;
        ctx->UpdateSubresource(view,0,nullptr,&v,0,0);
    }
    void glare(ID3D11DeviceContext* ctx){
        // Geometry colour is dead after composition. The lens scratch is
        // free between the fog pass and DOF. Neither overlaps motion history.
        if(!extractGlare||!lensScratch||data.grade.w<=0)return;
        auto pass=[&](ID3D11PixelShader* shader,ID3D11ShaderResourceView* input,ID3D11RenderTargetView* output){
            ctx->OMSetRenderTargets(1,&output,nullptr);
            ctx->PSSetShaderResources(11,1,&input);
            ctx->PSSetShader(shader,nullptr,0);
            ctx->Draw(3,0);
            ID3D11ShaderResourceView* empty=nullptr;
            ctx->PSSetShaderResources(11,1,&empty);
        };
        viewport(ctx,(drawW+3)/4,(drawH+3)/4);
        pass(extractGlare.Get(),radiance.Get(),lensScratch.Get());
        pass(spreadGlareX.Get(),lensRead.Get(),raw.Get());
        pass(spreadGlareY.Get(),source.Get(),lensScratch.Get());
        viewport(ctx,drawW,drawH);
        ctx->OMSetBlendState(addGlare.Get(),nullptr,UINT_MAX);
        pass(resolveGlare.Get(),lensRead.Get(),lit.Get());
        ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
    }
    void resolveTemporal(ID3D11DeviceContext* ctx){
        // The original geometry colour is dead after composition. Reuse its
        // FP16 target, then preserve only the pre-particle image for next frame.
        ctx->OMSetRenderTargets(1,raw.GetAddressOf(),nullptr);
        ctx->PSSetShaderResources(11,1,radiance.GetAddressOf());
        ctx->PSSetShaderResources(25,1,historyRead.GetAddressOf());
        ctx->PSSetShaderResources(27,1,motionRead.GetAddressOf());
        ctx->PSSetShaderResources(28,1,surfaceRead.GetAddressOf());
        ctx->PSSetShaderResources(36,1,priorSurfaceRead.GetAddressOf());
        ctx->PSSetShader(temporal.Get(),nullptr,0);ctx->Draw(3,0);
        ID3D11ShaderResourceView* empty=nullptr;
        ctx->PSSetShaderResources(25,1,&empty);
        ctx->PSSetShaderResources(27,1,&empty);
        ctx->PSSetShaderResources(11,1,&empty);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->PSSetShaderResources(28,1,&empty);
        ctx->PSSetShaderResources(36,1,&empty);
        // Reuse last frame's surface target for the next opaque pass.
        if(surfaceRead){surfaceRead.Swap(priorSurfaceRead);surfaceTarget.Swap(priorSurface);}
        ctx->CopyResource(history.Get(),resolved.Get());
        ctx->OMSetRenderTargets(1,raw.GetAddressOf(),nullptr);
    }
    void ensureScratch(ID3D11DeviceContext* ctx){
        // Half-grid contacts free exactly enough memory for a separate
        // lens target. With a tight budget, retain the old aliasing path.
        if(!lensScratch&&halfContacts){
            GammaMemory::Amount cost{0,width*height*2};
            if(owner.ensure(cost)){
                ComPtr<ID3D11Device> device;ctx->GetDevice(&device);
                D3D11_TEXTURE2D_DESC d{};
                d.Width=width/2;d.Height=height/2;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
                d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;
                d.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
                ComPtr<ID3D11Texture2D> scratch;
                dx(device->CreateTexture2D(&d,nullptr,&scratch));
                dx(device->CreateRenderTargetView(scratch.Get(),nullptr,&lensScratch));
                dx(device->CreateShaderResourceView(scratch.Get(),nullptr,&lensRead));
                check(owner.commit(cost),"lens scratch memory");
            }
        }
    }
    void initLens(ID3D11Device* dev){
        // Four R32F texels avoid typed vector UAV loads on baseline DX11.
        D3D11_TEXTURE2D_DESC d{};
        d.Width=4;d.Height=d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;d.Format=DXGI_FORMAT_R32_FLOAT;
        dx(dev->CreateTexture2D(&d,nullptr,&lensState));
        dx(dev->CreateUnorderedAccessView(lensState.Get(),nullptr,&lensWrite));
        dx(dev->CreateShaderResourceView(lensState.Get(),nullptr,&lensStateRead));
    }
    void trackSubject(ID3D11DeviceContext* ctx,ID3D11Buffer* view){
        if(!tracking||data.clock.y>0){
            const float zero[4]{};
            ctx->ClearUnorderedAccessViewFloat(lensWrite.Get(),zero);
        }
        ctx->CSSetConstantBuffers(0,1,&view);
        ctx->CSSetConstantBuffers(3,1,constants.GetAddressOf());
        ctx->CSSetShaderResources(2,1,depth.GetAddressOf());
        ctx->CSSetUnorderedAccessViews(6,1,lensWrite.GetAddressOf(),nullptr);
        ctx->CSSetShader(focusMeter.Get(),nullptr,0);
        ctx->Dispatch(1,1,1);
        ID3D11UnorderedAccessView* empty=nullptr;
        ID3D11ShaderResourceView* clear=nullptr;
        ctx->CSSetUnorderedAccessViews(6,1,&empty,nullptr);
        ctx->CSSetShaderResources(2,1,&clear);
        ctx->CSSetShader(nullptr,nullptr,0);
        ctx->PSSetShaderResources(41,1,lensStateRead.GetAddressOf());
        ctx->VSSetShaderResources(41,1,lensStateRead.GetAddressOf());
    }
    std::unique_ptr<Gamma12::Upscale> upscale;
    GammaMemory::Ledger upscaleBudget{{0,384ull<<20}};
    GammaMemory::Owner upscaleOwner{upscaleBudget,1};
    bool upscaleFrame=false,upscaleFailed=false;
    void releaseUpscale(){
        if(!upscale)return;
        const auto bytes=upscale->bytes;
        upscale.reset();
        check(upscaleOwner.release({0,bytes}),"upscale release");
        upscaleFrame=historyValid=false;
    }
    void configureUpscale(Gamma12::Backend& backend,ID3D11Device* dev,int mode=GammaVideo::IntelXeSS){
        if(upscale||upscaleFailed)return;
        try{
            auto next=Gamma12::Upscale::open(backend,displayW,displayH,mode);
            next->bytes+=UINT64(width)*height;
            const GammaMemory::Amount cost{0,next->bytes};
            check(upscaleOwner.ensure(cost),"upscale memory limit");
            next->allocate(dev,width,height);
            check(upscaleOwner.commit(cost),"upscale allocation");
            upscale=std::move(next);
            historyValid=false;
        }catch(const std::exception& e){
            upscaleOwner.cancel();upscaleFailed=true;
            OutputDebugStringA(e.what());
        }
    }
    ID3D11ShaderResourceView* const* previousDepth()const{
        return (upscaleFrame?upscale->previous:historyRead).GetAddressOf();
    }
    bool nativeTaa()const{return temporalActive&&!upscaleFrame;}
    bool reconstruct(ID3D11DeviceContext* ctx,ID3D11VertexShader* sky,ID3D11ShaderResourceView* image){
        ID3D11RenderTargetView* targets[]={upscale->inputs[0].Get(),upscale->inputs[1].Get(),upscale->inputs[2].Get(),upscale->inputs[3].Get()};
        ctx->OMSetRenderTargets(4,targets,nullptr);
        viewport(ctx,drawW,drawH);
        ctx->VSSetShader(sky,nullptr,0);
        ctx->PSSetShaderResources(2,1,depth.GetAddressOf());
        ctx->PSSetShaderResources(11,1,&image);
        ctx->PSSetShaderResources(27,1,motionRead.GetAddressOf());
        ctx->PSSetShaderResources(44,1,upscale->transparency.GetAddressOf());
        ctx->PSSetShader(upscaleInputs.Get(),nullptr,0);
        ctx->Draw(3,0);
        ID3D11ShaderResourceView* clear=nullptr;
        for(UINT i:{2u,11u,27u,44u})ctx->PSSetShaderResources(i,1,&clear);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        const auto& j=outputView.jitter;
        if(outputView.ty>0)upscale->fov=2*std::atan(outputView.ty);
        return upscale->execute(j[0],j[1],!temporalActive||j[3]==0);
    }
    ID3D11ShaderResourceView* rateSurface()const{
        // Only a populated current MRT is swapped into priorSurfaceRead.
        // TAA can own the latter even while contacts are disabled.
        if(!surfaceRead)return nullptr;
        return (temporalActive?priorSurfaceRead:surfaceRead).Get();
    }
    void focusScene(ID3D11DeviceContext* ctx){
        if(cacheMirror)ensureScratch(ctx);
        if(!lensScratch)mirrorValid=false;
        viewport(ctx,drawW/2,drawH/2);
        ctx->OMSetRenderTargets(1,(lensScratch?lensScratch:reflection).GetAddressOf(),nullptr);
        ctx->PSSetShaderResources(11,1,(nativeTaa()?source:radiance).GetAddressOf());
        ctx->PSSetShader(lensPrefilter.Get(),nullptr,0);ctx->Draw(3,0);
        viewport(ctx,drawW,drawH);
        ctx->OMSetRenderTargets(1,(nativeTaa()?lit:raw).GetAddressOf(),nullptr);
        if(output12&&nativeTaa()&&output12->canShadeLens(outputView,drawW,drawH)&&
            motionRead&&rateSurface()&&outputView.plantMotion>0){
            ID3D11ShaderResourceView* none=nullptr;
            ctx->PSSetShaderResources(11,1,&none);
            ctx->PSSetShaderResources(2,1,&none);
            ctx->PSSetShaderResources(41,1,&none);
            ctx->VSSetShaderResources(41,1,&none);
            output12->draw(drawW,drawH,outputView,data,lit.Get(),source.Get(),depth.Get(),
                motionRead.Get(),rateSurface(),nullptr,nullptr,
                (lensRead?lensRead:mirror).Get(),tracking?lensStateRead.Get():nullptr);
            // The particle pass blends into the focused colour.
            ctx->OMSetRenderTargets(1,lit.GetAddressOf(),nullptr);
            ctx->PSSetShaderResources(2,1,depth.GetAddressOf());
            if(tracking){
                ctx->PSSetShaderResources(41,1,lensStateRead.GetAddressOf());
                ctx->VSSetShaderResources(41,1,lensStateRead.GetAddressOf());
            }
            return;
        }
        ctx->PSSetShaderResources(13,1,(lensRead?lensRead:mirror).GetAddressOf());
        ctx->PSSetShader(lens.Get(),nullptr,0);ctx->Draw(3,0);
        ID3D11ShaderResourceView* clear=nullptr;
        ctx->PSSetShaderResources(13,1,&clear);
        ctx->PSSetShaderResources(11,1,&clear);
    }
    void initMeter(ID3D11Device* dev){
        const float neutral=0;
        // One shared R32F texel keeps exposure history across output paths.
        D3D11_SUBRESOURCE_DATA initial{&neutral,sizeof(float),0};
        D3D11_TEXTURE2D_DESC meterDesc{};
        meterDesc.Width=meterDesc.Height=meterDesc.MipLevels=meterDesc.ArraySize=meterDesc.SampleDesc.Count=1;
        meterDesc.Format=DXGI_FORMAT_R32_FLOAT;
        meterDesc.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
        dx(dev->CreateTexture2D(&meterDesc,&initial,&eye));
        dx(dev->CreateUnorderedAccessView(eye.Get(),nullptr,&eyeWrite));
        dx(dev->CreateShaderResourceView(eye.Get(),nullptr,&eyeRead));
    }
    void meter(ID3D11DeviceContext* ctx,bool enabled){
        if(!enabled){
            if(metered){
                const float zero[4]{};
                ctx->ClearUnorderedAccessViewFloat(eyeWrite.Get(),zero);
                metered=false;
            }
            return;
        }
        ctx->CSSetShader(adapt.Get(),nullptr,0);
        ctx->CSSetShaderResources(11,1,(nativeTaa()!=focused?source:radiance).GetAddressOf());
        ctx->CSSetUnorderedAccessViews(7,1,eyeWrite.GetAddressOf(),nullptr);
        ctx->Dispatch(1,1,1);
        ID3D11UnorderedAccessView* empty=nullptr;
        ID3D11ShaderResourceView* clear=nullptr;
        ctx->CSSetUnorderedAccessViews(7,1,&empty,nullptr);
        ctx->CSSetShaderResources(11,1,&clear);
        ctx->CSSetShader(nullptr,nullptr,0);
        metered=true;
    }
    std::unique_ptr<Gamma12::Develop> output12;
    View outputView{};
    void output(ID3D11DeviceContext* ctx,ID3D11VertexShader* sky,ID3D11Buffer* view=nullptr){
        if(!upscaleFrame&&output12&&!showPlantMotion&&outputView.viewport[0]>0){
            ctx->OMSetRenderTargets(0,nullptr,nullptr);
            meter(ctx,autoExposure);
            output12->draw(displayW,displayH,outputView,data,finalView.Get(),
                (nativeTaa()!=focused?source:radiance).Get(),depth.Get(),
                temporalActive&&outputView.plantMotion>0?motionRead.Get():nullptr,
                rateSurface(),
                autoExposure?eyeRead.Get():nullptr,lut.Get());
            viewport(ctx,displayW,displayH);
            ctx->OMSetRenderTargets(1,finalView.GetAddressOf(),nullptr);
            return;
        }
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        meter(ctx,autoExposure);
        auto* image=(nativeTaa()!=focused?source:radiance).Get();
        bool full=false;
        if(upscaleFrame&&view){
            full=reconstruct(ctx,sky,image);
            if(full){
                image=upscale->output.Get();
                auto display=outputView;
                display.frame[0]=display.viewport[0]=float(displayW);
                display.frame[1]=display.viewport[1]=float(displayH);
                ctx->UpdateSubresource(view,0,nullptr,&display,0,0);
            }else{
                OutputDebugStringA("Temporal upscaling failed, reverting to native");
                releaseUpscale();upscaleFailed=true;
            }
        }
        ctx->OMSetRenderTargets(1,finalView.GetAddressOf(),nullptr);
        viewport(ctx,displayW,displayH);
        ctx->VSSetShader(sky,nullptr,0);
        ctx->PSSetShaderResources(17,1,eyeRead.GetAddressOf());
        ctx->PSSetShaderResources(38,1,lut.GetAddressOf());
        ctx->PSSetShaderResources(11,1,&image);
        const bool debugMotion=temporalActive&&historyView.plantMotion>1;
        if(debugMotion)ctx->PSSetShaderResources(27,1,motionRead.GetAddressOf());
        ctx->PSSetShader(develop.Get(),nullptr,0);ctx->Draw(3,0);
        ID3D11ShaderResourceView* clear=nullptr;
        if(debugMotion)ctx->PSSetShaderResources(27,1,&clear);
        ctx->PSSetShaderResources(11,1,&clear);
        ctx->PSSetShaderResources(17,1,&clear);
        ctx->PSSetShaderResources(38,1,&clear);
        if(full)ctx->UpdateSubresource(view,0,nullptr,&outputView,0,0);
    }
    void simulateParticles(ID3D11DeviceContext* ctx,ID3D11Buffer* view){
        ID3D11ShaderResourceView* none=nullptr;
        if(reset||data.clock.x>0||data.pulse.w>0){
            ctx->CSSetShader(advance.Get(),nullptr,0);
            ctx->CSSetConstantBuffers(0,1,&view);
            ctx->CSSetShaderResources(14,1,roof.GetAddressOf());
            ID3D11UnorderedAccessView* outputs[]={hits.output.Get(),edit.Get()};
            ctx->CSSetUnorderedAccessViews(5,2,outputs,nullptr);
            ctx->Dispatch(slots/64,1,1);
            ID3D11UnorderedAccessView* clear[2]{};
            ctx->CSSetUnorderedAccessViews(5,2,clear,nullptr);
            ctx->CSSetShaderResources(14,1,&none);ctx->CSSetShader(nullptr,nullptr,0);
            if(reset)lastRain=-10;
            reset=false;data.pulse.w=0;
        }
    }
    void drawRipples(ID3D11DeviceContext* ctx){
        ID3D11ShaderResourceView* none=nullptr;
        if(data.rates.x+data.rates.y>0)lastRain=lastTime;
        if(data.climate.w<2||(lastTime-lastRain>.84f&&lastTime>trail.end))return;
        const float zero[4]{};
        ctx->ClearRenderTargetView(rippleTarget.Get(),zero);
        ctx->OMSetRenderTargets(1,rippleTarget.GetAddressOf(),nullptr);
        viewport(ctx,rippleSide,rippleSide);
        ctx->VSSetShaderResources(21,1,hits.view.GetAddressOf());
        ctx->VSSetShader(ringVS.Get(),nullptr,0);
        ctx->PSSetShader(ringPS.Get(),nullptr,0);
        ctx->OMSetBlendState(addSlopes.Get(),nullptr,UINT_MAX);
        if(lastTime-lastRain<=.84f)ctx->DrawInstanced(6,slots/16*11,0,0);
        if(lastTime<=trail.end){
            ctx->VSSetShader(footVS.Get(),nullptr,0);
            ctx->DrawInstanced(6,GammaContact::Trail::capacity,0,0);
        }
        ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
        ctx->VSSetShaderResources(21,1,&none);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->PSSetShaderResources(22,1,rippleField.GetAddressOf());
    }
    void finish(ID3D11DeviceContext* ctx,ID3D11VertexShader* sky,ID3D11Buffer* view,bool show,bool sunShaftView){
        ID3D11ShaderResourceView* noGrass=nullptr;
        ctx->VSSetShaderResources(18,1,&noGrass);
        ctx->VSSetShaderResources(26,1,&noGrass);
        previousGrassEnabled=temporalActive&&oldGrass&&data.grassGrid.w>0;
        if(previousGrassEnabled)ctx->CopyResource(oldGrass.Get(),grass.Get());
        if(measure)ctx->End(timing[2].Get());
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        const bool transientAir=data.pulse.w>0||data.airMin.w>0;
        if(slots&&show)simulateParticles(ctx,view);
        if(measure)ctx->End(movementEnd.Get());
        if(show&&(slots||lastTime<=trail.end))drawRipples(ctx);
        if(measure)ctx->End(rippleEnd.Get());
        ctx->PSSetSamplers(2,1,filter.GetAddressOf());
        scatter.update(ctx,view,show?UINT(data.scattering.y):0);
        ctx->VSSetShader(sky,nullptr,0);
        ctx->PSSetShaderResources(2,1,depth.GetAddressOf());
        ctx->PSSetSamplers(2,1,filter.GetAddressOf());
        airScale=0;
        if((show||sunShaftView)&&data.climate.w>0){
            viewport(ctx,drawW/scale,drawH/scale);
            // The lens only needs this half-resolution target after TAA.
            if(data.climate.w>=3)ensureScratch(ctx);
            const bool smooth=lensScratch&&data.climate.w>=3;
            ctx->OMSetRenderTargets(1,(smooth?lensScratch:air).GetAddressOf(),nullptr);
            ctx->PSSetShader(integrate.Get(),nullptr,0);ctx->Draw(3,0);
            if(smooth){
                // Ping-pong only the filtered volume. The spatial pass never
                // convolves last frame's light a second time.
                const bool reuse=temporalActive&&historyView.jitter[2]>1;
                if(temporalActive){
                    air.Swap(priorAir);volume.Swap(priorAirRead);
                    if(!transientAir)airScale=scale;
                }
                ctx->OMSetRenderTargets(1,air.GetAddressOf(),nullptr);
                if(reuse){
                    ctx->PSSetShaderResources(40,1,priorAirRead.GetAddressOf());
                    ctx->PSSetShaderResources(25,1,previousDepth());
                    ++airReuses;
                }
                ctx->PSSetShaderResources(12,1,lensRead.GetAddressOf());
                ctx->PSSetShader(smoothAir.Get(),nullptr,0);ctx->Draw(3,0);
                ID3D11ShaderResourceView* empty=nullptr;
                ctx->PSSetShaderResources(12,1,&empty);
                if(reuse){
                    ctx->PSSetShaderResources(40,1,&empty);
                    ctx->PSSetShaderResources(25,1,&empty);
                }
            }
        }
        viewport(ctx,drawW,drawH);
        if(measure)ctx->End(volumeEnd.Get());
        // Diagnostic channels are display values already.
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ID3D11ShaderResourceView* layers[]={source.Get(),volume.Get(),mirror.Get()};
        ctx->PSSetShaderResources(11,3,layers);
        ctx->PSSetShaderResources(24,1,mirrorZ.GetAddressOf());
        ctx->PSSetShaderResources(28,1,surfaceRead.GetAddressOf());
        if(contactTarget){
            if(halfContacts){
                viewport(ctx,drawW/2,drawH/2);
                if(temporalActive){
                    ctx->PSSetShaderResources(25,1,previousDepth());
                    ctx->PSSetShaderResources(27,1,motionRead.GetAddressOf());
                    ctx->PSSetShaderResources(36,1,priorSurfaceRead.GetAddressOf());
                    ctx->PSSetShaderResources(37,1,previousContactRead.GetAddressOf());
                }
            }
            ctx->OMSetRenderTargets(1,contactTarget.GetAddressOf(),nullptr);
            ctx->PSSetShader(contacts.Get(),nullptr,0);ctx->Draw(3,0);
            if(halfContacts){
                viewport(ctx,drawW,drawH);
                ID3D11ShaderResourceView* clear[2]{};
                ctx->PSSetShaderResources(25,1,clear);
                ctx->PSSetShaderResources(27,1,clear);
                ctx->PSSetShaderResources(36,2,clear);
            }
        }
        ctx->OMSetRenderTargets(1,show?lit.GetAddressOf():finalView.GetAddressOf(),nullptr);
        ctx->PSSetShaderResources(29,1,contactRead.GetAddressOf());
        ctx->PSSetShader(compose.Get(),nullptr,0);ctx->Draw(3,0);
        ID3D11ShaderResourceView* none[3]{};
        ctx->PSSetShaderResources(11,3,none);
        ctx->PSSetShaderResources(28,1,none);
        ctx->PSSetShaderResources(29,1,none);
        if(halfContacts&&contactTarget){
            contactTarget.Swap(previousContact);
            contactRead.Swap(previousContactRead);
        }
        ctx->PSSetShaderResources(22,1,none);
        if(measure)ctx->End(temporalStart.Get());
        if(show&&tubeGlare&&outputView.viewport[2]==0&&!contactDebug())glare(ctx);
        if(nativeTaa())resolveTemporal(ctx);
        else if(temporalActive&&surfaceRead){
            // Contacts still need last frame's surface when the temporal SDK owns colour history.
            surfaceRead.Swap(priorSurfaceRead);surfaceTarget.Swap(priorSurface);
        }
        ctx->PSSetShaderResources(24,1,none);
        if(measure)ctx->End(timing[3].Get());
        focused=show&&(data.optics.y>.01f||data.optics.y<0)&&!showPlantMotion;
        bool automatic=focused&&data.optics.y<0;
        if(automatic)trackSubject(ctx,view);
        tracking=automatic;
        if(focused)focusScene(ctx);
        if(upscaleFrame){
            const float clear[4]{};
            ctx->ClearRenderTargetView(upscale->coverage.Get(),clear);
            if(slots&&show&&!isolateAir){
                ID3D11RenderTargetView* targets[]={focused?raw.Get():lit.Get(),upscale->coverage.Get()};
                ctx->OMSetRenderTargets(2,targets,nullptr);
            }
        }
        if(slots&&show&&!isolateAir){
            ID3D11ShaderResourceView* inputs[]={points.Get(),roof.Get()};
            ctx->PSSetShaderResources(12,1,volume.GetAddressOf());
            ctx->VSSetShaderResources(13,2,inputs);
            ctx->VSSetShader(render.Get(),nullptr,0);ctx->PSSetShader(speck.Get(),nullptr,0);
            ctx->OMSetBlendState(blend.Get(),nullptr,UINT_MAX);
            ctx->DrawInstanced(6,slots,0,0);
            ctx->OMSetBlendState(nullptr,nullptr,UINT_MAX);
            ctx->VSSetShaderResources(13,2,none);
            ctx->PSSetShaderResources(12,1,none);
        }
        if(tracking){
            ctx->PSSetShaderResources(41,1,none);
            ctx->VSSetShaderResources(41,1,none);
        }
        ctx->PSSetShaderResources(2,1,none);
        ctx->PSSetShaderResources(14,1,none);
        data.pulse.w=0;
        if(measure)ctx->End(timing[4].Get());
        if(show)output(ctx,sky,view);
        if(measure){ctx->End(timing[5].Get());ctx->End(disjoint.Get());}
    }
};

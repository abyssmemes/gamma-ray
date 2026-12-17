#include "../engine/GammaHorizon.cpp"
#include <cassert>
#include "../engine/GammaAirRuntime.h"
#include "../engine/GammaLightsR4.h"
using namespace GammaHorizon;
using Cause=LocalAir::Cause;
static float mass(const LocalAir& air,LocalAir::Kind kind,int room=-1){
    float sum=0;
    for(const auto& c:air.clouds)if(c.kind==kind&&(room<0||c.room==unsigned(room)))sum+=c.mass;
    return sum;
}
static LocalAir rooms(){
    LocalAir air;
    air.lo={-3,0,-2};air.hi={0,3,2};
    air.addRoom({0,0,-2},{4,3,2});
    air.connect(0,1,0,{0,0,-1},{0,2,1},1,1.5f);
    return air;
}
static void hostTest(){
    const std::string profile=
        "surface ground/sand sand 0.75\r\nsurface metal dust 0\r\n"
        "room -4 0 -4 0 3 4 1\r\nroom 0 0 -4 5 3 4 0\r\n"
        "door 0 1 0 0 0 -1 0 2 1 0.7 2\r\n";
    {
        GammaMemory::Ledger ledger({0,0});
        Weather host(ledger);
        {std::ofstream file("test.grm.air");file<<profile;}
        host.readAir(L"test.grm");
        auto& air=host.localAir;
        assert(air.count==3&&air.exterior==2&&air.doors[0].open==.7f);
        air.spawn({5.1f,1,1},LocalAir::Smoke,1);
        Weather::Data data{};View view{};
        air.publish(data,view,true);
        assert(data.airWalls.x==3&&data.airMedium[0].w==2);
        assert(data.airShape[0].w>.09f&&data.airShape[0].w<.11f);
        {std::ofstream file("test.grm.air");file<<"room 0 0 0 1 1 1 0\ndoor 0 2";}
        bool rejected=false;
        try{host.readAir(L"test.grm");}catch(const std::runtime_error&){rejected=true;}
        assert(rejected&&air.count==3&&air.doorCount==1);
        puts("Horizon .grm.air profile, portal, clipped exterior and rejected partial file OK");
    }
    GammaAirHost::Runtime w;
    assert(w.configure("test",profile));
    auto rev=w.revision;
    assert(w.air.count==3&&w.air.doorCount==1);
    for(auto bad:{"surface ground\\Sand dust 1","door 0 1 1 0 0 -1 0 2 1 1 1","room 0 0 0 4 4 4 1","surface dirt dust NaN"}){
        assert(!w.configure("test",profile+bad));
        assert(w.revision==rev);
    }
    w.update({-1,1,0},{},1,1,.01f);
    assert(!w.contact({-1,0,0},"metal",1));
    assert(!w.contact({1,0,0},"ground\\Sand",1));
    assert(w.contact({-1,0,0},"ground\\Sand",.2f));
    assert(!w.contact({-1,0,0},"concrete",1,true));
    w.update({-1,1,0},{},0,0,.01f);
    assert(w.contact({1,0,0},"concrete",.08f,true));
    for(int i=0;i<3;i++)w.fire({-.38f,1,0},{1,0,0});
    GammaAirApi::Frame data{};
    w.frame(data);
    assert(data.count==3&&data.rooms==3);
    assert(data.media[0].y==1&&data.media[1].y==0&&data.media[2].y==2);
    assert(data.media[2].w==0);
    w.update({-1,1,0},{},0,0,.07f);
    w.frame(data);assert(data.count==4&&data.media[3].w==1);
    assert(w.contact({5.15f,0,0},"concrete",.1f,true));
    w.fire({5.3f,1,0},{-1,0,0});
    w.frame(data);
    assert(data.count==6&&data.media[4].w==2&&data.media[5].w==2);
    assert(data.p[4].w<=.151f&&data.p[5].w<=.301f);
    auto snapshot=w.air.save(rev);
    assert(snapshot.size()<=GammaAirApi::maxWords);
    GammaAirHost::Runtime other;
    other.configure("other",profile);assert(!other.air.restore(snapshot,other.revision,0));
    other.configure("test",profile);assert(other.air.restore(snapshot,other.revision,0));
    assert(other.air.save(rev)==snapshot);
    puts("R4 host: mapped materials, wetness, shelter, impulse, smoke transfer and save revision OK");
}
int wmain()try{
    hostTest();
    {
        using namespace GammaLighting;
        Grid grid;
        const char lamps[]="0 1 1 5 .5 1 1 1\r\n";
        assert(parseR4(grid,lamps,sizeof(lamps)-1)&&grid.count==1);
        const char invalid[]="0 1 1 5 .5 1 1 99999\n";
        assert(!parseR4(grid,invalid,sizeof(invalid)-1)&&grid.count==1);
        for(unsigned i=1;i<64;i++)assert(grid.add({float(i),0,0,4,1,1,1,1}));
        auto start=Selection{}.next(grid,0,0,0);
        assert(start.active.has(63)&&start.shadow.bits[0]==30&&!start.shadow.bits[1]);
        auto moved=start.next(grid,62,0,0);
        assert(moved.shadow.bits[1]&&moved.shadow.has(62)&&!moved.shadow.has(0));
        auto edge=moved.next(grid,218,0,0);
        assert(edge.active.has(63)&&!edge.shadow.has(63)&&!edge.active.has(0));
        assert(!Selection{}.next(grid,218,0,0).active.has(63));
        assert(!edge.next(grid,250,0,0).active.has(63));
        assert(std::abs(encodeChannel(1)-1)<1e-6f&&encodeChannel(0)==0);
        for(float x:{.001f,.18f,4.f,4096.f})
            assert(std::abs(std::pow(encodeChannel(x),2.2f)/x-1)<.00001f);
        puts("R4: light import, shadow priorities, both masks and residency hysteresis OK");
    }
    for(int rate:{30,60,144}){
        LocalAir air;
        int hits=0;
        for(int i=0;i<rate*2;i++){
            float time=float(i)/rate;
            for(int pass=0;pass<2;pass++)
                air.gust(time,{},Vec{8,0,0},1,0,0,[&](float,float,float& y){hits++;y=1;return true;});
        }
        assert(hits==10&&mass(air,LocalAir::Sand)>.7f);
        printf("%d Hz, %d terrain lookups, %.3f sand emitted in two seconds\n",rate,hits,mass(air,LocalAir::Sand));
    }
    LocalAir shore;
    auto test=[&](int i,float height,float wet,float rain){
        shore.gust(float(i),{},Vec{8,0,0},1,wet,rain,[&](float,float,float& y){y=height;return true;});
        assert(mass(shore,LocalAir::Sand)==0);
    };
    test(0,-.1f,0,0);test(1,1,.8f,0);test(2,1,0,1);test(3,4,0,0);
    for(int i=0;i<12;i++)shore.spawn({float(i),1,0},LocalAir::Smoke,.4f);
    assert(!shore.emit({Cause::Gust,{0,1,0},LocalAir::Sand,.2f}));
    assert(mass(shore,LocalAir::Smoke)>4.79f);
    LocalAir sheltered=rooms();
    sheltered.sheltered[0]=true;
    assert(!sheltered.emit({Cause::Gust,{-1,.2f,0},LocalAir::Sand,.3f}));
    assert(sheltered.emit({Cause::Contact,{-1,.2f,0},LocalAir::Dust,.3f},1,1));
    auto calm=sheltered;
    for(float t:{0.f,.08f,.16f}){
        sheltered.step(t,{8,0,0},1);
        calm.step(t,{},0);
    }
    assert(sheltered.save(999)==calm.save(999));
    auto air=rooms();
    LocalAir::Event contact{Cause::Contact,{-1,.15f,0},LocalAir::looseSurface(4),.2f};
    assert(!air.emit(contact,0,.8f));contact.sheltered=true;
    assert(air.emit(contact,0,.8f)&&mass(air,LocalAir::Dust)==.2f);
    contact.medium=LocalAir::looseSurface(1);
    assert(air.emit(contact)&&mass(air,LocalAir::Sand)==.2f);
    for(int i=0;i<4;i++)assert(air.emit({Cause::Emission,{-.1f,1,0},LocalAir::Smoke,.3f}));
    assert(mass(air,LocalAir::Smoke)==1.2f);
    air.exchange(.06f);
    assert(mass(air,LocalAir::Smoke,1)>0&&std::abs(mass(air,LocalAir::Smoke)-1.2f)<.00001f);
    const float before=air.clouds[2].v.x;
    air.emit({Cause::Pressure,{-.7f,1,0},LocalAir::Dust,5});
    assert(air.clouds[2].v.x>before);
    air.doors[0].open=.35f;
    auto snapshot=air.save(998);
    LocalAir fresh=rooms();
    assert(!fresh.restore(snapshot,999,10));
    assert(fresh.restore(snapshot,998,10)&&fresh.save(998)==snapshot);
    assert(fresh.doors[0].open==.35f&&fresh.last==10);
    auto bad=snapshot;bad.pop_back();
    assert(!fresh.restore(bad,998,10));
    bad=snapshot;bad.back()^=1;
    assert(!fresh.restore(bad,998,10));
    bad=snapshot;bad[10]=0x7fc00000u;bad[0]=LocalAir::checksum(bad);
    assert(!fresh.restore(bad,998,10)&&fresh.save(998)==snapshot);
    air.last=10;
    for(int i=1;i<=15;i++){
        air.step(10+i*.04f,{},0);
        fresh.step(10+i*.04f,{},0);
        assert(fresh.save(998)==air.save(998));
    }
    printf("Air state %zu bytes, resume, rejection and media OK\n",snapshot.size()*4);
    return 0;
}catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());return 1;}

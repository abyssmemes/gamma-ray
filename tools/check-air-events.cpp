#include "../engine/GammaHorizon.cpp"
#include <cassert>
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
int wmain()try{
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

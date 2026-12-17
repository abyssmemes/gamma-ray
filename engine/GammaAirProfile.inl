// Include next to LocalAir in both hosts. Parse into a fresh layout before replacing live state.
struct AirLayout {
    struct Surface {std::string name;LocalAir::Kind kind;float gain;};
    std::vector<Surface> materials;
    LocalAir air;
    static std::string key(std::string s){
        for(char& c:s){
            if(c>='A'&&c<='Z')c+=32;
            if(c=='\\')c='/';
        }
        return s;
    }
    static AirLayout parse(const std::string& bytes){
        check(bytes.size()<=65536,"gamma.air size");
        AirLayout next;
        std::istringstream file(bytes);
        bool rooms=false;
        std::string line;
        while(std::getline(file,line)){
            line.resize(std::min(line.size(),line.find('#')));
            std::istringstream input(line);
            input.imbue(std::locale::classic());
            std::string type;
            if(!(input>>type))continue;
            if(type=="surface"){
                std::string name,kind;float gain=0;
                input>>name>>kind>>gain;
                name=key(name);
                check(next.materials.size()<256&&name.size()<=127&&!name.empty()&&
                    (kind=="sand"||kind=="dust")&&gain>=0&&gain<=4,"gamma.air surface");
                for(const auto& m:next.materials)check(name!=m.name,"gamma.air duplicate");
                next.materials.push_back({name,kind=="dust"?LocalAir::Dust:LocalAir::Sand,gain});
            }else if(type=="room"){
                Vec a{},b{};unsigned roof=0;
                input>>a.x>>a.y>>a.z>>b.x>>b.y>>b.z>>roof;
                check(roof<=1&&a.x<b.x&&a.y<b.y&&a.z<b.z&&
                    std::min({a.x,a.y,a.z})>=-10000&&std::max({b.x,b.y,b.z})<=10000,"gamma.air room");
                unsigned id=0;
                if(!rooms){rooms=true;next.air.lo=a;next.air.hi=b;}
                else id=next.air.addRoom(a,b);
                next.air.sheltered[id]=roof!=0;next.air.opaqueWalls[id]=true;
            }else if(type=="door"){
                unsigned a=0,b=0,axis=0;Vec low{},high{};float open=0,speed=0;
                input>>a>>b>>axis>>low.x>>low.y>>low.z>>high.x>>high.y>>high.z>>open>>speed;
                check(std::abs(speed)<=20,"gamma.air flow");
                next.air.connect(a,b,axis,low,high,open,speed);
            }else check(false,"gamma.air directive");
            check(!input.fail(),"gamma.air missing field");
            input>>std::ws;
            check(input.eof(),"gamma.air trailing field");
        }
        if(rooms){
            check(next.air.count<airRoomCapacity,"gamma.air room count");
            next.air.exterior=next.air.count++;
            next.air.rooms[next.air.exterior]={{-10000,-10000,-10000},{10000,10000,10000}};
        }
        return next;
    }
};

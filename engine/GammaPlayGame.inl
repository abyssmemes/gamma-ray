#include "../xrEngine/GammaPlay.h"
#include "alife_object_registry.h"
#include "../xrScripts/luajit/lauxlib.h"
// Safe graph lookup for authored markers. level.vertex_id assumes an in-bounds
// position and can assert before Lua can handle a bad placement.
static int GammaPlayVertex(lua_State* vm){
    Fvector p;
    p.x=float(luaL_checknumber(vm,1));
    p.y=float(luaL_checknumber(vm,2));
    p.z=float(luaL_checknumber(vm,3));
    const auto& graph=ai().level_graph();
    if(!_valid(p)||!graph.valid_vertex_position(p))
        return luaL_error(vm,"Position outside the active level");
    const u32 node=graph.vertex_id(p);
    if(!graph.valid_vertex_id(node))
        return luaL_error(vm,"No navigation cell at this position");
    const float ground=graph.vertex_plane_y(node,p.x,p.z);
    if(p.y<ground-.35f || p.y>ground+3.f)
        return luaL_error(vm,"Position too far from walkable ground");
    lua_pushinteger(vm,node);
    lua_pushnumber(vm,ground);
    return 2;
}

static void GammaPlayCommand(const GammaPlay::Command& request,const CALifeSimulator* sim,lua_State* vm){
    GammaPlay::Reply out{};
    out.token=request.token;
    if(request.lookup>=0){
        auto* o=sim?sim->objects().object((u16)request.lookup,true):nullptr;
        if(o){
            out.id=o->ID;out.parent=o->ID_Parent;out.graph=o->m_tGraphID;out.node=o->m_tNodeID;
            out.online=!!o->m_bOnline;
            out.x=o->o_Position.x;out.y=o->o_Position.y;out.z=-o->o_Position.z;
            strncpy_s(out.text,*o->s_name,_TRUNCATE);
        }else out.status=-1;
    }else if(vm){
        const int top=lua_gettop(vm);
        lua_register(vm,"gre_level_vertex",GammaPlayVertex);
        int rc=luaL_loadbuffer(vm,request.code,strlen(request.code),"@GRE");
        if(!rc)rc=lua_pcall(vm,0,1,0);
        out.status=rc;
        const char* text=lua_tostring(vm,-1);
        if(!text&&lua_isboolean(vm,-1))text=lua_toboolean(vm,-1)?"true":"false";
        if(text)strncpy_s(out.text,text,_TRUNCATE);
        else if(!lua_isnil(vm,-1))out.status=-3;
        lua_settop(vm,top);
    }else out.status=-2;
    GammaPlayActive->reply(GammaPlayActive->self,&out);
}

static void GammaPlayPublish(CLevel& level){
    if(!GammaPlayActive || !level.bReady || !level.game || Device.dwPrecacheFrame)return;
    GammaPlay::Command command{};
    for(unsigned n=0;n<4&&GammaPlayActive->next(GammaPlayActive->self,&command);++n)
        GammaPlayCommand(command,ai().get_alife(),ai().script_engine().lua());
    static GammaPlay::State snapshot{};
    if(snapshot.frame && Device.dwFrame-snapshot.frame<4)return;
    snapshot.frame=Device.dwFrame;
    snapshot.online=level.Objects.o_count();
    auto* life=ai().get_alife();
    snapshot.population=life?unsigned(life->objects().objects().size()):0;
    snapshot.count=0;
    for(u32 i=0;i<snapshot.online&&snapshot.count<GammaPlay::limit;i++){
        auto* o=level.Objects.o_get_by_iterator(i);
        if(!o||o->getDestroy())continue;
        auto& dst=snapshot.objects[snapshot.count++];
        const auto& p=o->Position();
        dst.id=o->ID();dst.x=p.x;dst.y=p.y;dst.z=-p.z;
        const char* name=o->cNameSect().c_str();
        strncpy_s(dst.section,name?name:"",_TRUNCATE);
    }
    // Use the running level VM, including its real game bindings.
    lua_State* L=ai().script_engine().lua();
    snapshot.luaHour=-1;
    if(L){
        const int top=lua_gettop(L);
        lua_getglobal(L,"level");
        if(lua_istable(L,-1)){
            lua_getfield(L,-1,"get_time_hours");
            if(lua_isfunction(L,-1)&&lua_pcall(L,0,1,0)==0&&lua_isnumber(L,-1))
                snapshot.luaHour=lua_tointeger(L,-1);
        }
        lua_settop(L,top);
    }
    auto& weather=g_pGamePersistent->Environment();
    snapshot.hour=weather.GetGameTime()/3600.f;
    if(auto* e=weather.CurrentEnv){
        snapshot.density=e->fog_density;
        memcpy(snapshot.sun,&e->sun_color.x,12);
        memcpy(snapshot.fog,&e->fog_color.x,12);
    }
    GammaPlayActive->publish(GammaPlayActive->self,&snapshot);
}

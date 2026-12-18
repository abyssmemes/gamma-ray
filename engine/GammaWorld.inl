// Loaded by xrEngine/device.cpp. All state changes are on the main thread.
#include "GammaRoad.h"
#include "xr_object.h"
#include "xr_input.h"
#include <share.h>
#include "GammaAtlasWalk.inl"
#include "GammaPassWalk.inl"
#include "GammaZoneTour.inl"
#include "GammaSeam.inl"

namespace GammaWorld {
using GammaRoad::Catalog;
using GammaRoad::Point;

static bool enabled() {
    static const bool road = strstr(Core.Params, "-gamma_road") != nullptr;
    return road;
}
struct Session {
    Catalog map;
    std::vector<int> path;
    FILE* trace = nullptr;
    CObject* actor = nullptr;
    IGame_Level* level = nullptr;
    unsigned elapsed = 0;
    int selected = -1, saved = -1;
    bool initialized=false, failed=false, finished=false, f6=false, f8=false;
    ~Session() { if(trace) fclose(trace); }

    void fail(const char* reason) {
        Msg("! Gamma road: %s",reason);
        failed=true;
    }
    void open(CObject* player,bool smoke) {
        initialized=true;
        level=g_pGameLevel;
        actor=player;
        std::ifstream in(smoke?"gamma-road-test.grc":"gamma-road.grc");
        if(!map.load(in)) { fail("invalid gamma-road.grc"); return; }
        const bool replay=smoke && strstr(Core.Params,"-gamma_replay_pick");
        if(replay || (!smoke && !strstr(Core.Params,"-gamma_catalog_start"))) {
            std::ifstream picked(smoke?"gamma-road-test.start":"gamma-road.start");
            std::string id;
            if(picked>>id) {
                const int index=map.index(id);
                if(index<0 || index==map.finish) { fail("invalid editor start"); return; }
                map.start=saved=index;
            } else if(replay) { fail("missing editor start"); return; }
        }
        selected=map.start;
        path=map.route(selected);
        if(smoke && !replay && !saveSelection("gamma-road-test.start")) {
            fail("could not save test start"); return;
        }
        trace=_fsopen("gamma-road.csv","w",_SH_DENYWR);
        if(!trace) { fail("could not create gamma-road.csv"); return; }
        fprintf(trace,"tick,actor,x,y,z,region,tile,chunkX,chunkZ,start,pathNodes\n");
        const Point pos=map.points[selected].p;
        Fmatrix pose=player->XFORM();
        // Spawning a second time inside the actor's current capsule can move
        // it sideways during CollisionCorrectObjPos. Keep an exact native spawn.
        Fvector destination;
        destination.set(pos.x,pos.y,pos.z);
        if(pose.c.distance_to_sqr(destination)<.05f*.05f) return;
        pose.c.set(pos.x,pos.y,pos.z);
        // Placement happens once. The walk uses the game's normal input and physics.
        player->ForceTransform(pose);
    }
    void selectNext() {
        do { selected=(selected+1)%int(map.points.size()); } while(selected==map.finish);
        path=map.route(selected);
    }
    bool saveSelection(const char* filename) {
        const std::string temp=std::string(filename)+".tmp";
        std::ofstream out(temp);
        out<<map.points[selected].id<<"\n";
        out.close();
        if(!out || !MoveFileExA(temp.c_str(),filename,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
        saved=selected;
        return true;
    }
    void editor() {
        const bool next=!!pInput->iGetAsyncKeyState(DIK_F6);
        const bool save=!!pInput->iGetAsyncKeyState(DIK_F8);
        if(next&&!f6) selectNext();
        if(save&&!f8 && !saveSelection("gamma-road.start")) saved=-2;
        f6=next;
        f8=save;
    }
    void draw(Point here,int r,int t) const {
        ImDrawList* d=ImGui::GetForegroundDrawList();
        const ImVec2 screen=ImGui::GetIO().DisplaySize;
        const ImU32 amber=IM_COL32(255,127,34,255), white=IM_COL32(247,241,228,255);
        const ImU32 muted=IM_COL32(160,180,180,255);
        const float left=screen.x-316.f;
        const auto label=[&](float y,ImU32 color,const char* str) {
            d->AddText(ImVec2(left+16,y),color,str);
        };
        d->AddRectFilled(ImVec2(left,24),ImVec2(left+292,188),IM_COL32(13,20,23,233),6);
        d->AddRectFilled(ImVec2(left,24),ImVec2(left+4,188),amber);
        char line[160];
        label(38,amber,"GAMMA-RAY    /    CROSSING    01");
        sprintf_s(line,"Region  %-11s   Graph  %s",r<0?"outside":map.regions[r].id.c_str(),t<0?"-":map.tiles[t].id.c_str());
        label(62,white,line);
        sprintf_s(line,"X %7.2f   Y %6.2f   Z %7.2f",here.x,here.y,here.z);
        label(80,muted,line);
        const auto& target=map.points[selected];
        sprintf_s(line,"Start   %s   /   %zu nodes",target.name.c_str(),path.size());
        label(106,white,line);
        sprintf_s(line,"%.2f   %.2f   %.2f",target.p.x,target.p.y,target.p.z);
        label(124,muted,line);
        label(158,amber,saved==-2?"Save failed":saved==selected?"Saved for next run   /   F6 next":"F6 next   /   F8 save start");
        // Project the route with the main camera. Only draw fully visible segments.
        bool previousValid=false;
        ImVec2 previous{};
        for(int i:path) {
            const auto& node=map.points[i];
            Fvector v;
            v.set(node.p.x,node.p.y+.12f,node.p.z);
            Fvector4 clip;
            Device.mFullTransform.transform(clip,v);
            if(clip.w<=.05f || clip.z<0 || clip.z>clip.w) { previousValid=false; continue; }
            ImVec2 xy((1+clip.x/clip.w)*screen.x*.5f,(1-clip.y/clip.w)*screen.y*.5f);
            if(previousValid) d->AddLine(previous,xy,amber,2.5f);
            d->AddCircleFilled(xy,5.f,i==selected?white:amber);
            d->AddText(ImVec2(xy.x+8,xy.y-8),white,node.name.c_str());
            previous=xy;
            previousValid=true;
        }
    }
    void update(CObject* player,bool smoke) {
        if(!initialized) { open(player,smoke); return; }
        if(failed || finished) return;
        if(player!=actor || g_pGameLevel!=level) { fail("actor or level changed"); return; }
        const auto& v=player->Position();
        const Point p{v.x,v.y,v.z};
        const int r=Catalog::locate(map.regions,p), t=Catalog::locate(map.tiles,p);
        ++elapsed;
        if(!smoke) editor();
        draw(p,r,t);
        fprintf(trace,"%u,%u,%.5f,%.5f,%.5f,%s,%s,%d,%d,%s,%zu\n",Device.dwFrame,
            unsigned(actor->ID()),p.x,p.y,p.z,r<0?"outside":map.regions[r].id.c_str(),
            t<0?"outside":map.tiles[t].id.c_str(),int(floor(p.x/map.chunk)),int(floor(p.z/map.chunk)),
            map.points[map.start].id.c_str(),path.size());
        if(elapsed%60==0) fflush(trace);
        if(!smoke) return;
        const auto& end=map.points[map.finish].p;
        if(elapsed<=10) return;
        if(p.z<=end.z || elapsed>=2400) {
            level->IR_OnKeyboardRelease(DIK_W);
            finished=true;
            fflush(trace);
        } else {
            if(elapsed==11) level->IR_OnKeyboardPress(DIK_W);
            level->IR_OnKeyboardHold(DIK_W);
        }
    }
};
static Session& session() { static Session s; return s; }
static void onFrame(bool smoke) {
    if(smoke)GammaNavSession::world().onMenu();
    if((!enabled() && !GammaSeam::enabled() && !GammaTerrain::enabled() && !GammaAtlasWalk::enabled()) || !g_pGameLevel || !g_pGameLevel->bReady || Device.dwPrecacheFrame || Device.Paused()) return;
    if(!pApp || pApp->Level_Current>=pApp->Levels.size()) return;
    const char* world=pApp->Levels[pApp->Level_Current].folder;
    if(!world || (_stricmp(world,"zaton\\") && _stricmp(world,"zaton"))) return;
    if(auto* actor=g_pGameLevel->CurrentEntity()){
        if(strstr(Core.Params,"-gamma_unified"))GammaAtlas::streamPhysics(g_pGameLevel->ObjectSpace.GetStaticModel(),
            actor->Position(),Device.fTimeDelta,Device.dwTimeGlobal);
        if(smoke&&GammaZoneTour::enabled())GammaZoneTour::step(actor);
        else if(GammaPassWalk::enabled()){
            auto& pass=GammaPassWalk::walk();
            pass.update(actor,smoke);
            pass.syncContacts();
        }
        else if(GammaAtlasWalk::enabled())GammaAtlasWalk::tour().update(actor,smoke);
        else if(GammaTerrain::enabled()) GammaTerrain::walk().update(actor,smoke);
        else if(GammaSeam::enabled()) GammaSeam::walk().update(actor,smoke);
        else session().update(actor,smoke);
    }
}
static bool shouldStop(unsigned samples) {
    if(GammaZoneTour::enabled())return GammaZoneTour::done||samples>=(strstr(Core.Params,"-gamma_through")?32000u:22500u);
    if(GammaPassWalk::enabled())return GammaPassWalk::walk().done||samples>=17500;
    if(GammaAtlasWalk::enabled())return GammaAtlasWalk::tour().done||samples>=12000;
    if(GammaTerrain::enabled())return GammaTerrain::walk().done||samples>=14000;
    if(GammaSeam::enabled())return GammaSeam::walk().done||samples>=2600;
    return enabled() ? (session().failed || session().finished || samples>=2700) : samples>=120;
}
}

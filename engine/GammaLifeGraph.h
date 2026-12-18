#pragma once
#include "GammaNavigation.h"

// Independent from the Windows-only archive reader. Packed spawn data may
// also come from FileAccess or a project-owned asset provider.
class GammaLifeGraph : public RefCounted {
    GDCLASS(GammaLifeGraph,RefCounted);
    friend class GammaSettings;
    GammaSpawn::Graph graph;
    static Vector3 point(const GammaSpawn::Point& p) { return Vector3(p[0],p[1],-p[2]); }
protected:
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("load_spawn","data"),&GammaLifeGraph::load_spawn);
        ClassDB::bind_method(D_METHOD("navigation_guid","region"),&GammaLifeGraph::navigation_guid);
        ClassDB::bind_method(D_METHOD("get_spawn_guid"),&GammaLifeGraph::get_spawn_guid);
        ClassDB::bind_method(D_METHOD("get_vertex_count"),&GammaLifeGraph::get_vertex_count);
        ClassDB::bind_method(D_METHOD("get_spawn_count"),&GammaLifeGraph::get_spawn_count);
        ClassDB::bind_method(D_METHOD("get_vertex","id"),&GammaLifeGraph::get_vertex);
        ClassDB::bind_method(D_METHOD("get_spawn","id"),&GammaLifeGraph::get_spawn);
        ClassDB::bind_method(D_METHOD("find_spawns","section","region"),&GammaLifeGraph::find_spawns,DEFVAL(String()));
        ClassDB::bind_method(D_METHOD("nearest_vertex","region","local_position"),&GammaLifeGraph::nearest_vertex);
        ClassDB::bind_method(D_METHOD("edge_cost","from","to"),&GammaLifeGraph::edge_cost);
        ClassDB::bind_method(D_METHOD("find_route","from","to","blocked"),&GammaLifeGraph::find_route,DEFVAL(PackedInt32Array()));
    }
public:
    bool load_spawn(const PackedByteArray& bytes){
        return graph.load({bytes.ptr(),size_t(bytes.size())});
    }
    PackedByteArray navigation_guid(const String& region) const {
        PackedByteArray result;
        if(region.is_empty())return result;
        const auto key=region.utf8();
        for(unsigned i=0;i<graph.regions.size();++i){
            if(graph.regions[i]!=key.get_data())continue;
            if(result.resize(16)==OK)std::memcpy(result.ptrw(),graph.region_guids[i].data(),16);
            break;
        }
        return result;
    }
    int get_vertex_count() const {return int(graph.vertices.size());}
    int get_spawn_count() const {return int(graph.spawns.size());}
    String get_spawn_guid() const {
        return graph.spawns.empty()?String():String::hex_encode_buffer(graph.guid.data(),16);
    }
    Dictionary get_vertex(int id) const {
        Dictionary out;
        if(id<0||id>=get_vertex_count())return out;
        const auto& v=graph.vertices[id];
        out["id"]=id;
        out["region"]=String(graph.regions[v.region].c_str());
        out["region_id"]=v.region;
        out["node"]=v.node;
        out["terrain"]=v.terrain;
        out["position"]=point(v.local);
        out["graph_position"]=point(v.global);
        PackedInt32Array targets;
        PackedFloat32Array costs;
        for(unsigned i=v.first;i<v.first+v.count;++i){
            targets.push_back(graph.edges[i].target);
            costs.push_back(graph.edges[i].metres);
        }
        out["targets"]=targets;
        out["costs"]=costs;
        return out;
    }
    Dictionary get_spawn(int id) const {
        Dictionary out;
        if(id<0||id>=get_spawn_count())return out;
        const auto& s=graph.spawns[id];
        out["id"]=id;
        out["section"]=String(s.section.c_str());
        out["name"]=String(s.name.c_str());
        out["position"]=point(s.position);
        out["xr_angles"]=Vector3(s.angles[0],s.angles[1],s.angles[2]);
        out["vertex"]=s.graph;
        out["region"]=String(graph.regions[graph.vertices[s.graph].region].c_str());
        out["node"]=s.node;
        out["distance"]=s.distance;
        out["flags"]=s.flags;
        out["story"]=s.story==UINT32_MAX?int64_t(-1):int64_t(s.story);
        return out;
    }
    PackedInt32Array find_spawns(const String& section,const String& region) const {
        PackedInt32Array found;
        const auto type=section.utf8(),area=region.utf8();
        for(int i=0;i<get_spawn_count();++i){
            const auto& s=graph.spawns[i];
            if(!section.is_empty()&&s.section!=type.get_data())continue;
            if(!region.is_empty()&&graph.regions[graph.vertices[s.graph].region]!=area.get_data())continue;
            found.push_back(i);
        }
        return found;
    }
    int nearest_vertex(const String& region,Vector3 local) const {
        if(!local.is_finite()||region.is_empty())return -1;
        auto name=region.utf8();
        int best=-1;
        double distance=std::numeric_limits<double>::infinity();
        for(int i=0;i<get_vertex_count();++i){
            const auto& v=graph.vertices[i];
            if(graph.regions[v.region]!=name.get_data())continue;
            double d=local.distance_squared_to(point(v.local));
            if(d<distance){best=i;distance=d;}
        }
        return best;
    }
    double edge_cost(int from,int to) const {return graph.cost(from,to);}
    PackedInt32Array find_route(int from,int to,const PackedInt32Array& blocked) const {
        std::vector<bool> mask(graph.vertices.size());
        for(auto id:blocked){
            if(id<0||id>=get_vertex_count())return {};
            mask[id]=true;
        }
        auto path=graph.route(from,to,mask);
        PackedInt32Array result;
        if(!path.empty()&&result.resize(int(path.size()))==OK)
            std::copy(path.begin(),path.end(),result.ptrw());
        return result;
    }
};

class GammaLevelNavigation : public RefCounted {
    GDCLASS(GammaLevelNavigation,RefCounted);
    PackedByteArray data;
    GammaSpawn::Navigation grid;
    static Vector3 point(const GammaSpawn::Point& p){return Vector3(p[0],p[1],-p[2]);}
protected:
    static void _bind_methods(){
        ClassDB::bind_method(D_METHOD("load_cells","bytes","guid"),&GammaLevelNavigation::load_cells);
        ClassDB::bind_method(D_METHOD("get_cell_count"),&GammaLevelNavigation::get_cell_count);
        ClassDB::bind_method(D_METHOD("get_cell_size"),&GammaLevelNavigation::get_cell_size);
        ClassDB::bind_method(D_METHOD("get_cell","id"),&GammaLevelNavigation::get_cell);
        ClassDB::bind_method(D_METHOD("nearest_cell","position","radius","max_height"),&GammaLevelNavigation::nearest_cell,DEFVAL(2),DEFVAL(2.0));
        ClassDB::bind_method(D_METHOD("find_path","start","finish","blocked","budget"),&GammaLevelNavigation::find_path,DEFVAL(PackedInt32Array()),DEFVAL(32768));
        ClassDB::bind_method(D_METHOD("describe_path","cells"),&GammaLevelNavigation::describe_path);
    }
public:
    bool load_cells(const PackedByteArray& bytes,const PackedByteArray& guid){
        if(!data.is_empty()||guid.size()!=16||bytes.size()<56||bytes.size()>193000000)return false;
        // Keep the packed byte buffer alive for the lifetime of the immutable view.
        data=bytes;
        if(grid.load({data.ptr(),size_t(data.size())},guid.ptr()))return true;
        data.clear();
        return false;
    }
    int get_cell_count() const {return int(grid.count);}
    float get_cell_size() const {return grid.step;}
    Dictionary get_cell(int id) const {
        Dictionary out;
        if(unsigned(id)>=grid.count)return out;
        out["position"]=point(grid.center(id));
        out["normal"]=point(grid.normal(id));
        PackedInt32Array links;
        for(unsigned i=0;i<4;++i){
            unsigned to=grid.link(id,i);
            if(to!=GammaSpawn::Navigation::Missing)links.push_back(int(to));
        }
        out["links"]=links;
        return out;
    }
    int nearest_cell(Vector3 p,int radius,double max_height) const {
        return grid.nearest({float(p.x),float(p.y),float(-p.z)},radius,float(max_height));
    }
    Dictionary describe_path(const PackedInt32Array& cells) const {
        if(cells.is_empty()||cells.size()>262144)return {};
        PackedVector3Array positions;
        PackedFloat64Array offsets;
        if(positions.resize(cells.size())!=OK||offsets.resize(cells.size())!=OK)return {};
        auto* pos=positions.ptrw();
        auto* dist=offsets.ptrw();
        for(int i=0;i<cells.size();++i){
            if(unsigned(cells[i])>=grid.count||(i&&!grid.connected(cells[i-1],cells[i])))return {};
            pos[i]=point(grid.center(cells[i]));
            dist[i]=i?dist[i-1]+double(pos[i].distance_to(pos[i-1])):0;
        }
        Dictionary out;
        out["cells"]=cells;
        out["points"]=positions;
        out["offsets"]=offsets;
        out["length"]=dist[cells.size()-1];
        return out;
    }
    Dictionary find_path(int start,int finish,const PackedInt32Array& blocked,int budget) const {
        if(blocked.size()>262144)return {};
        std::unordered_set<unsigned> closed;
        for(int id:blocked){
            if(unsigned(id)>=grid.count)return {};
            closed.insert(unsigned(id));
        }
        unsigned visited=0;
        auto route=grid.route(start,finish,closed,budget,visited);
        if(route.empty())return {};
        PackedInt32Array cells;
        if(cells.resize(int(route.size()))!=OK)return {};
        std::copy(route.begin(),route.end(),cells.ptrw());
        auto result=describe_path(cells);
        if(!result.is_empty())result["visited"]=visited;
        return result;
    }
};

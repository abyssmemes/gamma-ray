#pragma once
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

// Resident outdoor layer, coordinates in metres. GR1 catalogs come from tools/road.mjs.
namespace GammaRoad {
struct Point { float x, y, z; };
struct Rect {
    std::string id;
    float x0,z0,x1,z1;
    bool contains(Point p) const { return x0<=p.x && p.x<x1 && z0<=p.z && p.z<z1; }
};
struct Marker {
    std::string id, name;
    Point p;
    std::vector<int> adjacent;
};
struct Catalog {
    int chunk=0, start=-1, finish=-1;
    std::vector<Rect> regions, tiles;
    std::vector<Marker> points;
    int index(const std::string& id) const {
        for (int i=0;i<int(points.size());++i) if(points[i].id==id) return i;
        return -1;
    }
    static int locate(const std::vector<Rect>& boxes,Point p) {
        int found=-1;
        for(int i=0;i<int(boxes.size());++i) if(boxes[i].contains(p)) {
            if(found!=-1) return -1;
            found=i;
        }
        return found;
    }
    // Shortest path by edge count on the two linked waypoint graphs.
    std::vector<int> route(int from) const {
        if(from<0 || finish<0 || from>=int(points.size())) return {};
        std::vector<int> parent(points.size(),-1), queue{from};
        parent[from]=from;
        for(size_t i=0;i<queue.size();++i) {
            const int at=queue[i];
            for(int next:points[at].adjacent) if(parent[next]==-1) {
                parent[next]=at;
                queue.push_back(next);
            }
        }
        if(parent[finish]<0) return {};
        std::vector<int> path{finish};
        while(path.back()!=from) path.push_back(parent[path.back()]);
        std::reverse(path.begin(),path.end());
        return path;
    }
    bool load(std::istream& in) {
        *this=Catalog{};
        std::string tag,world,level,first,last;
        if(!(in>>tag>>world>>level>>chunk>>first>>last) || tag!="GR1" || world!="crossing"
            || level!="zaton" || chunk<=0 || chunk>1024) return false;
        int links=0, bridges=0;
        while(in>>tag && tag!="end") {
            if(tag=="region" || tag=="tile") {
                Rect r{};
                auto& set=tag=="region"?regions:tiles;
                if(set.size()>=2 || !(in>>r.id>>r.x0>>r.z0>>r.x1>>r.z1) ||
                    r.x0>=r.x1 || r.z0>=r.z1 || (!set.empty() && set.front().id==r.id)) return false;
                set.push_back(r);
            } else if(tag=="node") {
                Marker n{};
                if(points.size()>=64 || !(in>>n.id>>n.name>>n.p.x>>n.p.y>>n.p.z) ||
                    n.id.size()!=36 || n.name.size()>64 || index(n.id)>=0 ||
                    locate(tiles,n.p)<0 || locate(regions,n.p)<0 || !std::isfinite(n.p.y)) return false;
                points.push_back(n);
            } else if(tag=="edge") {
                std::string u,v;
                if(++links>128 || !(in>>u>>v)) return false;
                int a=index(u),b=index(v);
                if(a<0 || b<0 || a==b) return false;
                auto& nearBy=points[a].adjacent;
                if(std::find(nearBy.begin(),nearBy.end(),b)!=nearBy.end()) return false;
                nearBy.push_back(b);
                points[b].adjacent.push_back(a);
                if(locate(tiles,points[a].p)!=locate(tiles,points[b].p)) ++bridges;
            } else return false;
        }
        if(tag!="end" || regions.size()!=2 || tiles.size()!=2 || bridges!=1 || in>>tag) return false;
        start=index(first);
        finish=index(last);
        if(start<0 || finish<0 || start==finish) return false;
        for(int i=0;i<int(points.size());++i) if(route(i).empty()) return false;
        return true;
    }
};
}

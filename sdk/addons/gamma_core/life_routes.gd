extends Node3D
class_name GammaLifeRoutes3D

## Offline graph travel for explicitly selected spawn records. No xrGame session.
## A level anchor is the transform of its geometry in the GRE world.
@export_global_dir var archive_root:String
@export_file("*.spawn") var spawn_file:String
@export var auto_start:=true
@export var region_anchors:Dictionary[String,NodePath]={}
@export_range(0.0,1000.0,0.1) var time_scale:=1.0
@export_range(0.05,5.0,0.05,"suffix:s") var tick_seconds:=0.25
@export var blocked_vertices:=PackedInt32Array()
signal graph_loaded(vertices:int,objects:int)
signal load_failed
signal region_changed(id:int,previous:String,current:String)
signal arrived(id:int,vertex:int)
signal route_blocked(id:int,vertex:int)

var graph:RefCounted
var _active:Dictionary={}
var _elapsed:=0.0
var _advancing:=false

func _ready():
    if auto_start and not reload_graph():load_failed.emit()

func reload_graph() -> bool:
    if not spawn_file.is_empty():
        var file:=FileAccess.open(spawn_file,FileAccess.READ)
        if not file or file.get_length()>(256<<20):return false
        return load_spawn(file.get_buffer(file.get_length()))
    if not archive_root.is_absolute_path() or not ClassDB.class_exists(&"GammaXRayDatabase"):return false
    var db:RefCounted=ClassDB.instantiate(&"GammaXRayDatabase")
    return db.mount(archive_root) and load_database(db)

func load_database(db:RefCounted) -> bool:
    if not db or not db.is_class("GammaXRayDatabase"):return false
    return load_spawn(db.read_file("spawns/all.spawn",256<<20))

func load_spawn(data:PackedByteArray) -> bool:
    if _advancing or not ClassDB.class_exists(&"GammaLifeGraph"):return false
    var next:RefCounted=ClassDB.instantiate(&"GammaLifeGraph")
    if not next.load_spawn(data):return false
    graph=next
    _active.clear()
    _elapsed=0.0
    graph_loaded.emit(graph.get_vertex_count(),graph.get_spawn_count())
    return true

func get_graph() -> RefCounted:
    return graph

func find_spawns(section:String,region:String="") -> PackedInt32Array:
    return graph.find_spawns(section,region) if graph else PackedInt32Array()

func get_vertex(id:int) -> Dictionary:
    return graph.get_vertex(id) if graph else {}

func find_route(start:int,finish:int) -> PackedInt32Array:
    return graph.find_route(start,finish,blocked_vertices) if graph else PackedInt32Array()

func set_anchor(region:String,anchor:Node3D) -> bool:
    if region.is_empty() or not is_inside_tree() or not is_instance_valid(anchor) or not anchor.is_inside_tree() or anchor.get_world_3d()!=get_world_3d():return false
    region_anchors[region]=get_path_to(anchor)
    return true

func _anchor(region:String) -> Node3D:
    if not region_anchors.has(region) or not is_inside_tree():return null
    return get_node_or_null(region_anchors[region]) as Node3D

func nearest(region:String,world_position:Vector3) -> int:
    var node:=_anchor(region)
    if not graph or not node:return -1
    return graph.nearest_vertex(region,node.to_local(world_position))

func spawn_state(id:int) -> Dictionary:
    if not graph:return {}
    var state:Dictionary=graph.get_spawn(id)
    if state.is_empty():return {}
    state.traveling=false
    state.in_transit=false
    if _active.has(id):
        var travel:Dictionary=_active[id]
        var path:PackedInt32Array=travel.path
        var at:int=travel.index
        state.vertex=path[at]
        var current:Dictionary=graph.get_vertex(state.vertex)
        state.region=current.region
        state.node=current.node
        state.position=current.position
        state.traveling=at+1<path.size()
        state.destination=path[-1]
        if state.traveling:
            var next:Dictionary=graph.get_vertex(path[at+1])
            var length:float=graph.edge_cost(state.vertex,path[at+1])
            var fraction:=clampf(travel.distance/length,0.0,1.0) if length>0 else 0.0
            # Disconnected regions have no shared local coordinate system.
            if current.region!=next.region:
                state.in_transit=travel.distance>0
            else:
                state.position=current.position.lerp(next.position,fraction)
    var node:=_anchor(state.region)
    if node and not state.in_transit:
        state.world_position=node.to_global(state.position)
    return state

## Begin at the associated game vertex. Rerouting is allowed at vertices only.
func send_to(id:int,destination:int,speed_mps:float) -> bool:
    if not graph or _advancing or not is_finite(speed_mps) or speed_mps<=0:return false
    if _active.has(id) and _active[id].distance>0:return false
    var current:=spawn_state(id)
    if current.is_empty():return false
    var path:=find_route(current.vertex,destination)
    if path.is_empty():return false
    _active[id]={"path":path,"index":0,"distance":0.0,"speed":speed_mps,"blocked":false}
    if path.size()==1:arrived.emit(id,destination)
    return true

func _physics_process(delta:float):
    if _active.is_empty() or time_scale<=0:return
    _elapsed+=delta*time_scale
    if _elapsed>=tick_seconds:
        var dt:=_elapsed
        _elapsed=0.0
        advance(dt)

## Pass simulation seconds. Set Time Scale to zero for an external clock.
func advance(seconds:float) -> bool:
    if not graph or _advancing or not is_finite(seconds) or seconds<=0:return false
    _advancing=true
    var events:Array=[]
    for id in _active:
        var travel:Dictionary=_active[id]
        var path:PackedInt32Array=travel.path
        var remaining:float=seconds*travel.speed
        while travel.index+1<path.size():
            var a:=path[travel.index]
            var b:=path[travel.index+1]
            if blocked_vertices.has(b):
                if not travel.blocked:events.append([route_blocked,id,b])
                travel.blocked=true
                break
            travel.blocked=false
            var needed:float=graph.edge_cost(a,b)-travel.distance
            if remaining<needed:
                travel.distance+=remaining
                break
            remaining-=needed
            travel.distance=0.0
            travel.index+=1
            var before:String=graph.get_vertex(a).region
            var after:String=graph.get_vertex(b).region
            if before!=after:events.append([region_changed,id,before,after])
            if travel.index+1==path.size():events.append([arrived,id,b])
    _advancing=false
    var source:=graph
    for event in events:
        if graph!=source:break
        if event.size()==3:event[0].emit(event[1],event[2])
        else:event[0].emit(event[1],event[2],event[3])
    return true

func capture_state() -> Dictionary:
    if not graph:return {}
    return {"version":1,"guid":graph.get_spawn_guid(),"elapsed":_elapsed,"agents":_active.duplicate(true),"closed":blocked_vertices.duplicate()}

func restore_state(data:Dictionary) -> bool:
    if _advancing or not graph or data.get("version")!=1 or data.get("guid")!=graph.get_spawn_guid():return false
    if not data.get("agents") is Dictionary or not data.get("closed") is PackedInt32Array:return false
    if not data.get("elapsed") is float or not is_finite(data.elapsed) or data.elapsed<0:return false
    for v in data.closed:
        if v<0 or v>=graph.get_vertex_count():return false
    for id in data.agents:
        if not id is int or id<0 or id>=graph.get_spawn_count():return false
        var t:Variant=data.agents[id]
        if not t is Dictionary or not t.get("index") is int or not t.get("path") is PackedInt32Array or not t.get("blocked") is bool:return false
        if not t.get("distance") is float or not t.get("speed") is float:return false
        if not is_finite(t.distance) or not is_finite(t.speed) or t.speed<=0 or t.distance<0:return false
        var path:PackedInt32Array=t.path
        if t.index<0 or t.index>=path.size() or path.size()>graph.get_vertex_count():return false
        if path[0]<0 or path[0]>=graph.get_vertex_count():return false
        for i in range(1,path.size()):
            if graph.edge_cost(path[i-1],path[i])<0:return false
        if t.distance>0 and (t.index+1>=path.size() or t.distance>=graph.edge_cost(path[t.index],path[t.index+1])):return false
    _active=data.agents.duplicate(true)
    _elapsed=data.elapsed
    blocked_vertices=data.closed.duplicate()
    return true

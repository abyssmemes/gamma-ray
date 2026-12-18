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
@export_group("Local navigation")
@export var navigation_regions:=PackedStringArray()
## Follow loaded GammaRegion3D anchors and defer release while a local path is in use.
@export var stream_navigation:=false
## Requires a CharacterBody3D with its origin at the feet and a walkable collision mask.
@export var follow_floor:=false
@export_range(0.05,1.5,0.01,"suffix:m") var floor_probe:=0.55
@export_range(0.0,0.6,0.01,"suffix:m") var step_height:=0.32
@export_range(128,262144,1) var search_budget:=32768
@export_range(0,32,1) var max_detours:=8
@export_group("Online actors")
@export var actor_scenes:Dictionary[int,PackedScene]={}
@export var observer:Node3D
@export_range(1,500,1,"suffix:m") var actor_radius:=50.0
@export_range(0,100,1,"suffix:m") var actor_retention:=10.0
@export_range(1,64,1) var actor_budget:=2
@export_range(1,256,1) var actor_cap:=32
@export_group("Fallen actors")
## Only residents with an already loaded direct GammaSkeletalModel3D child can fall.
@export_range(0,32,1) var fallen_limit:=6
@export_range(0.1,300.0,0.1,"suffix:s") var fallen_seconds:=20.0
@export_range(1.0,200.0,1.0,"suffix:m") var fallen_radius:=35.0
signal actor_fell(id:int,model:GammaSkeletalModel3D)
signal fall_released(id:int)
signal navigation_ready(region:String,cells:int)
signal navigation_failed(region:String)
signal rerouted(id:int)
signal actor_online(id:int,body:CharacterBody3D)
signal actor_offline(id:int)
signal actor_wounded(id:int,health:float,bleeding:float,bone:String)
signal actor_died(id:int)
signal obstruction_changed(id:int,blocked:bool)
signal graph_loaded(vertices:int,objects:int)
signal load_failed
signal region_changed(id:int,previous:String,current:String)
signal arrived(id:int,vertex:int)
signal route_blocked(id:int,vertex:int)

var graph:RefCounted
var _active:Dictionary={}
var _elapsed:=0.0
var _clock:=0.0
var _advancing:=false
var _world:GammaWorld3D
var _bodies:Dictionary={}
var _fallen:Dictionary={}
var _pending:Dictionary={}
var _dirty:=true
var _worker:=Thread.new()
var _requests:Dictionary={}
var _retiring:Dictionary={}
var _streamed:Dictionary={}
var _ticket:=0
var _loading:=""
var _loading_ticket:=0
var _database:RefCounted
var _settings:GammaSettings
var _grids:Dictionary={}
var _paths:Dictionary={}
var _rerouted:Array[int]=[]

func _ready():
    _world=GammaWorld3D.find_world(self)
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
    return _load(db.read_file("spawns/all.spawn",256<<20),db)

func load_spawn(data:PackedByteArray) -> bool:
    return _load(data,null)

func _load(data:PackedByteArray,db:RefCounted) -> bool:
    if _advancing or not ClassDB.class_exists(&"GammaLifeGraph"):return false
    var next:RefCounted=ClassDB.instantiate(&"GammaLifeGraph")
    if not next.load_spawn(data):return false
    var grids:Dictionary={}
    if db:
        for region in navigation_regions:
            if grids.has(region):continue
            if not region.is_valid_ascii_identifier() or not ClassDB.class_exists(&"GammaLevelNavigation"):return false
            var nav:RefCounted=ClassDB.instantiate(&"GammaLevelNavigation")
            if not nav.load_cells(db.read_file("levels/"+region+"/level.ai",184<<20),next.navigation_guid(region)):return false
            grids[region]=nav
    _advancing=true
    _detach_all()
    _advancing=false
    graph=next
    _requests.clear()
    _retiring.clear()
    _streamed.clear()
    _settings=null
    _database=db
    _paths.clear()
    _grids=grids
    _active.clear()
    _elapsed=0.0
    _clock=0.0
    graph_loaded.emit(graph.get_vertex_count(),graph.get_spawn_count())
    return true

## Share one immutable-by-convention settings tree among world components.
func game_settings() -> GammaSettings:
    if not _settings and _database:
        var config:=GammaSettings.new()
        if not config.load_archive(_database):return null
        _settings=config
    return _settings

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
    state.health=1.0
    state.bleeding=0.0
    state.traveling=false
    state.in_transit=false
    if _active.has(id):
        var travel:Dictionary=_active[id]
        if travel.has("injury"):
            state.health=travel.injury.health
            state.bleeding=travel.injury.bleeding
        var path:PackedInt32Array=travel.path
        var at:int=travel.index
        state.vertex=path[at]
        var current:Dictionary=graph.get_vertex(state.vertex)
        state.region=current.region
        state.node=current.node
        state.position=current.position
        if _grids.has(current.region) and travel.distance==0:
            state.position=_grids[current.region].get_cell(current.node).get("position",current.position)
        state.traveling=at+1<path.size()
        state.destination=path[-1]
        if state.traveling:
            var next:Dictionary=graph.get_vertex(path[at+1])
            var length:float=graph.edge_cost(state.vertex,path[at+1])
            var fraction:=clampf(travel.distance/length,0.0,1.0) if length>0 else 0.0
            # Disconnected regions have no shared local coordinate system.
            if current.region!=next.region:
                state.in_transit=travel.distance>0
            elif travel.has("corridor"):
                var index:=_segment(travel.corridor,travel.distance)
                state.position=_position(travel.corridor,index,travel.distance)
                state.node=travel.corridor.cells[index]
            elif travel.distance>0:
                state.position=current.position.lerp(next.position,fraction)
    var node:=_anchor(state.region)
    if node and not state.in_transit:
        state.world_position=node.to_global(state.position)
        if follow_floor and _grids.has(state.region) and actor_body(id):
            state.world_position=actor_body(id).global_position
            state.position=node.to_local(state.world_position)
    if state.health<=0:state.traveling=false
    return state

## Begin at the associated game vertex. Rerouting is allowed at vertices only.
func send_to(id:int,destination:int,speed_mps:float) -> bool:
    if not graph or _advancing or not is_finite(speed_mps) or speed_mps<=0:return false
    if _active.has(id) and _active[id].distance>0:return false
    var current:=spawn_state(id)
    if current.is_empty() or current.health<=0:return false
    var path:=find_route(current.vertex,destination)
    if path.is_empty():return false
    _dirty=true
    var travel:={"path":path,"index":0,"distance":0.0,"speed":speed_mps,"blocked":false,"obstructed":false,"at_time":_clock}
    if not _prepare_edge(travel):return false
    if _active.has(id) and _active[id].has("injury"):travel.injury=_active[id].injury
    _active[id]=travel
    if path.size()==1:arrived.emit(id,destination)
    return true

func _physics_process(delta:float):
    if stream_navigation or not _streamed.is_empty() or not _retiring.is_empty():_stream()
    if _worker.is_started() or not _requests.is_empty():_pump()
    if not _fallen.is_empty():_update_fallen(delta)
    if _active.is_empty() or time_scale<=0:return
    var frame:=delta*time_scale
    _clock+=frame
    _elapsed+=frame
    if _elapsed>=tick_seconds:
        _elapsed=0.0
        _step(true)
    elif not _bodies.is_empty() or _dirty:
        _step(false)

## Pass simulation seconds. Set Time Scale to zero for an external clock.
func advance(seconds:float) -> bool:
    if not graph or _advancing or not is_finite(seconds) or seconds<=0:return false
    if (not actor_scenes.is_empty() or not _bodies.is_empty()) and not Engine.is_in_physics_frame():return false
    _step(true,seconds)
    return true

func _step(all_agents:bool,manual_seconds:=0.0):
    _advancing=true
    if all_agents or _dirty:
        _dirty=false
        _pending.clear()
        if not actor_scenes.is_empty() or not _bodies.is_empty():_sync_bodies()
    _rerouted.clear()
    var events:Array=[]
    var ids:=_active.keys() if all_agents else _bodies.keys()
    for id in ids:
        var travel:Dictionary=_active[id]
        # Clock per resident avoids replaying the last online frames after
        # demotion or restoring a save partway through an offline tick.
        var seconds:float=manual_seconds
        if manual_seconds==0.0:
            seconds=_clock-travel.at_time
            travel.at_time=_clock
        if travel.has("injury"):
            var wound:Dictionary=travel.injury
            if wound.health<=0:continue
            if wound.bleeding>0:
                wound.health=maxf(0,wound.health-GammaActorCondition.blood_loss(wound.bleeding,seconds,wound.loss,wound.healing))
                wound.bleeding=maxf(0,wound.bleeding-seconds*wound.healing)
                if wound.health<=0:
                    if _bodies.has(id):_fall(id)
                    events.append([actor_died,id])
                    continue
        if _pending.has(id):continue
        var path:PackedInt32Array=travel.path
        var body:=actor_body(id)
        var initial:=body.global_position if body else Vector3.ZERO
        var remaining:float=seconds*travel.speed
        while travel.index+1<path.size():
            var a:=path[travel.index]
            var b:=path[travel.index+1]
            if blocked_vertices.has(b) or not _prepare_edge(travel):
                if not travel.blocked:events.append([route_blocked,id,b])
                travel.blocked=true
                break
            travel.blocked=false
            var fine:=travel.has("corridor")
            var length:float=travel.corridor.length if fine else graph.edge_cost(a,b)
            var needed:float=length-travel.distance
            var stop:=minf(length,travel.distance+remaining)
            if _bodies.has(id):
                var fraction:=1.0 if remaining>=needed else stop/length
                var obstacle:=not _walk_cells(id,travel,stop) if fine else not _sweep(id,a,b,fraction)
                if _rerouted.has(id):
                    travel.obstructed=false
                    break
                if obstacle!=travel.obstructed:
                    travel.obstructed=obstacle
                    events.append([obstruction_changed,id,obstacle])
            if travel.obstructed:break
            if remaining<needed:
                travel.distance=stop
                break
            remaining-=needed
            travel.distance=0.0
            travel.index+=1
            travel.erase("corridor")
            travel.erase("region")
            travel.erase("avoided")
            var before:String=graph.get_vertex(a).region
            var after:String=graph.get_vertex(b).region
            if before!=after:events.append([region_changed,id,before,after])
            if travel.index+1==path.size():events.append([arrived,id,b])
        if body and _bodies.has(id) and seconds>0:
            body.velocity=((body.global_position-initial)/seconds).limit_length(travel.speed)
    _advancing=false
    var source:=graph
    var detours:=_rerouted.duplicate()
    for actor in detours:
        if graph==source:rerouted.emit(actor)
    for event in events:
        if graph!=source:break
        if event.size()==2:event[0].emit(event[1])
        elif event.size()==3:event[0].emit(event[1],event[2])
        else:event[0].emit(event[1],event[2],event[3])

func capture_state() -> Dictionary:
    if not graph:return {}
    var agents:=_active.duplicate(true)
    for t in agents.values():
        if not t.has("corridor"):continue
        t.cells=t.corridor.cells
        t.erase("corridor")
    return {"version":1,"guid":graph.get_spawn_guid(),"elapsed":_elapsed,"clock":_clock,"agents":agents,"closed":blocked_vertices.duplicate()}

func restore_state(data:Dictionary) -> bool:
    if _advancing or not graph or data.get("version")!=1 or data.get("guid")!=graph.get_spawn_guid():return false
    if not data.get("agents") is Dictionary or not data.get("closed") is PackedInt32Array:return false
    if not data.get("elapsed") is float or not is_finite(data.elapsed) or data.elapsed<0:return false
    var clock:Variant=data.get("clock",data.elapsed)
    if not clock is float or not is_finite(clock) or clock<data.elapsed:return false
    for v in data.closed:
        if v<0 or v>=graph.get_vertex_count():return false
    var agents:Dictionary=data.agents.duplicate(true)
    for id in agents:
        if not id is int or id<0 or id>=graph.get_spawn_count():return false
        var t:Variant=agents[id]
        if not t is Dictionary or not t.get("index") is int or not t.get("path") is PackedInt32Array or not t.get("blocked") is bool:return false
        if t.has("injury"):
            if not t.injury is Dictionary:return false
            for field in ["health","bleeding","loss","healing"]:
                var value:Variant=t.injury.get(field)
                if not value is float or not is_finite(value) or value<0:return false
                if field in ["health","bleeding"] and value>1:return false
        var stamp:Variant=t.get("at_time",0.0)
        if not stamp is float or not is_finite(stamp) or stamp<0 or stamp>clock:return false
        if not t.get("obstructed",false) is bool or not t.get("distance") is float or not t.get("speed") is float:return false
        if not is_finite(t.distance) or not is_finite(t.speed) or t.speed<=0 or t.distance<0:return false
        var path:PackedInt32Array=t.path
        if t.index<0 or t.index>=path.size() or path.size()>graph.get_vertex_count():return false
        if path[0]<0 or path[0]>=graph.get_vertex_count():return false
        for i in range(1,path.size()):
            if graph.edge_cost(path[i-1],path[i])<0:return false
        if t.has("corridor"):return false
        if t.has("cells"):
            if t.index+1>=path.size() or not t.cells is PackedInt32Array or t.cells.is_empty():return false
            if not t.get("avoided") is PackedInt32Array or t.avoided.size()>32:return false
            var a:=get_vertex(path[t.index])
            var b:=get_vertex(path[t.index+1])
            if a.region!=b.region or a.region!=t.get("region") or not _grids.has(a.region):return false
            if t.cells[0]!=a.node or t.cells[-1]!=b.node:return false
            var corridor:Dictionary=_grids[a.region].describe_path(t.cells)
            if corridor.is_empty() or (t.distance>0 and t.distance>=corridor.length):return false
            t.corridor=corridor
            t.erase("cells")
        elif t.distance>0 and (t.index+1>=path.size() or t.distance>=graph.edge_cost(path[t.index],path[t.index+1])):return false
    _advancing=true
    _detach_all()
    _advancing=false
    _active=agents
    _clock=clock
    for travel in _active.values():
        if not travel.has("at_time"):travel.at_time=0.0
        if not travel.has("obstructed"):travel.obstructed=false
    _dirty=true
    _elapsed=data.elapsed
    blocked_vertices=data.closed.duplicate()
    return true

## A single active body owns collision response. Only the graph owns elapsed
## route distance. A blocked edge stays suspended through unload and save.
func actor_key(id:int) -> StringName:
    if not graph:return &""
    return StringName("spawn/"+graph.get_spawn_guid()+"/"+str(id))

func actor_body(id:int) -> CharacterBody3D:
    var node:CharacterBody3D=_bodies.get(id)
    if not is_instance_valid(node) or node.is_queued_for_deletion():return null
    return node

func set_actor_scene(id:int,scene:PackedScene) -> bool:
    if _advancing or not graph or id<0 or id>=graph.get_spawn_count():return false
    _dirty=true
    if _bodies.has(id):_retire(id)
    release_fallen(id)
    if scene:actor_scenes[id]=scene
    else:actor_scenes.erase(id)
    return true

func _retire(id:int):
    var body:=actor_body(id)
    _bodies.erase(id)
    if body:
        body.collision_layer=0
        body.collision_mask=0
        if is_instance_valid(_world):_world.release_entity(actor_key(id),body)
        body.queue_free()
    actor_offline.emit(id)

func _detach_all():
    for id in _fallen.keys():release_fallen(id)
    _pending.clear()
    for id in _bodies.keys():_retire(id)

func _exit_tree():
    for entry in _fallen.values():
        if is_instance_valid(entry.model):entry.model.queue_free()
    _fallen.clear()
    _requests.clear()
    _streamed.clear()
    if _worker.is_started():_worker.wait_to_finish()
    _bodies.clear()
    _world=null

func _can_stand(anchor:Node3D,p:Vector3) -> bool:
    if not anchor or not _world.is_space_ready(p):return false
    if anchor is GammaR4Geometry3D and anchor.level_collision:
        var tiles:GammaXRayCollision=anchor.get_level_collision()
        if not tiles or not tiles.covers_point(p):return false
    return true

func _sync_bodies():
    if not is_instance_valid(_world) or not graph:return
    var focus:=observer if is_instance_valid(observer) else _world.get_observer()
    if not focus or not focus.is_inside_tree():
        _detach_all()
        return
    var eye:=focus.global_position
    for id in _bodies.keys():
        var body:=actor_body(id)
        var state:=spawn_state(id)
        if not body or not actor_scenes.has(id) or not _online_allowed(state.region) or not state.has("world_position") or eye.distance_to(state.world_position)>actor_radius+actor_retention or not _can_stand(_anchor(state.region),state.world_position):
            _retire(id)
    var pending:Array=[]
    for id in actor_scenes:
        if _bodies.has(id) or not _active.has(id) or not actor_scenes[id]:continue
        if _active[id].has("injury") and _active[id].injury.health<=0:continue
        if not _prepare_edge(_active[id]):continue
        var state:=spawn_state(id)
        if not state.has("world_position") or not _online_allowed(state.region):continue
        var d:=eye.distance_squared_to(state.world_position)
        if d<=actor_radius*actor_radius:
            _pending[id]=true
            if not _can_stand(_anchor(state.region),state.world_position):continue
            pending.append([d,id,state.world_position])
    pending.sort_custom(func(a,b):return a[0]<b[0] if a[0]!=b[0] else a[1]<b[1])
    for i in mini(actor_budget,pending.size()):
        if _bodies.size()>=actor_cap:break
        var id:int=pending[i][1]
        if _world.get_entity(actor_key(id)):continue
        var instance:=actor_scenes[id].instantiate()
        if not instance is CharacterBody3D:
            if instance:instance.free()
            continue
        var body:=instance as CharacterBody3D
        body.top_level=true
        body.position=pending[i][2]
        body.set_meta(&"gamma_spawn_id",id)
        add_child(body,false,Node.INTERNAL_MODE_BACK)
        if follow_floor and _grids.has(spawn_state(id).region):
            var feet:=_support(body,body.global_position)
            if not feet.is_finite():
                body.queue_free()
                continue
            body.global_position=feet
        if not _world.track_entity(actor_key(id),body):
            body.queue_free()
            continue
        _pending.erase(id)
        _bodies[id]=body
        actor_online.emit(id,body)

func _sweep(id:int,a:int,b:int,fraction:float) -> bool:
    var body:=actor_body(id)
    if not body:return false
    var u:=get_vertex(a)
    var v:=get_vertex(b)
    if u.region!=v.region:
        _retire(id)
        return true
    var root:=_anchor(u.region)
    if not root:return false
    var target:=root.to_global(u.position.lerp(v.position,fraction))
    if not _can_stand(root,target):return false
    var motion:=target-body.global_position
    if motion.length_squared()<1e-12:return true
    if body.test_move(body.global_transform,motion,null,body.safe_margin):return false
    body.global_position=target
    return true

func is_obstructed(id:int) -> bool:
    return _active.has(id) and _active[id].obstructed

func clear_obstruction(id:int) -> bool:
    if _advancing or not is_obstructed(id):return false
    _active[id].obstructed=false
    obstruction_changed.emit(id,false)
    return true

## Explicit residency. Use load_navigation for loose level.ai files or
## mount_navigation for the database used by load_database.
func mount_navigation(region:String) -> bool:
    if not _database or not region.is_valid_ascii_identifier():return false
    if _grids.has(region):return true
    if _requests.has(region):return false
    return load_navigation(region,_database.read_file("levels/"+region+"/level.ai",184<<20))

func load_navigation(region:String,bytes:PackedByteArray) -> bool:
    if _advancing or not graph or _requests.has(region) or _grids.has(region) or not ClassDB.class_exists(&"GammaLevelNavigation"):return false
    var nav:RefCounted=ClassDB.instantiate(&"GammaLevelNavigation")
    if not nav.load_cells(bytes,graph.navigation_guid(region)):return false
    _grids[region]=nav
    _dirty=true
    return true

func release_navigation(region:String) -> bool:
    if _advancing:return false
    if _requests.erase(region):
        _dirty=true
        return true
    if not _grids.has(region):return false
    # A saved corridor must be reproducible from the same level and cells.
    for travel in _active.values():
        if travel.get("region","")==region:return false
    _paths.erase(region)
    _grids.erase(region)
    return true

func navigation(region:String) -> RefCounted:
    return _grids.get(region)

func nearest_cell(region:String,world_position:Vector3,radius:int=2,max_height:float=2.0) -> int:
    var root:=_anchor(region)
    if not root or not _grids.has(region):return -1
    return _grids[region].nearest_cell(root.to_local(world_position),radius,max_height)

func find_cell_path(region:String,start:int,finish:int,blocked:=PackedInt32Array()) -> Dictionary:
    if not _grids.has(region):return {}
    return _grids[region].find_path(start,finish,blocked,search_budget)

func path_cells(id:int) -> PackedInt32Array:
    if not _active.has(id) or not _active[id].has("corridor"):return PackedInt32Array()
    return _active[id].corridor.cells.duplicate()

func _prepare_edge(t:Dictionary) -> bool:
    if t.index+1>=t.path.size() or t.has("corridor"):return true
    var a:=get_vertex(t.path[t.index])
    var b:=get_vertex(t.path[t.index+1])
    if a.region!=b.region or not _grids.has(a.region) or _retiring.has(a.region):return true
    # Share immutable path buffers across residents on the same directed edge.
    if not _paths.has(a.region):_paths[a.region]={}
    var cache:Dictionary=_paths[a.region]
    var key:=Vector3i(a.node,b.node,search_budget)
    if not cache.has(key):
        if cache.size()>=128:cache.erase(cache.keys()[0])
        cache[key]=find_cell_path(a.region,a.node,b.node)
    var corridor:Dictionary=cache[key]
    if corridor.is_empty():return false
    if t.distance>0:
        # Refine an in-flight offline edge before materialising the character.
        var length:float=graph.edge_cost(a.id,b.id)
        if length<=0:return false
        t.distance=clampf(t.distance/length,0.0,1.0)*corridor.length
    t.region=a.region
    t.corridor=corridor
    t.avoided=PackedInt32Array()
    return true

func _segment(corridor:Dictionary,meters:float) -> int:
    var offsets:PackedFloat64Array=corridor.offsets
    return clampi(offsets.bsearch(meters,false)-1,0,offsets.size()-1)

func _position(corridor:Dictionary,segment:int,meters:float) -> Vector3:
    var offsets:PackedFloat64Array=corridor.offsets
    var points:PackedVector3Array=corridor.points
    if segment+1>=points.size():return points[-1]
    var length:=offsets[segment+1]-offsets[segment]
    return points[segment].lerp(points[segment+1],clampf((meters-offsets[segment])/maxf(length,1e-8),0.0,1.0))

# Keep the traversed prefix. If partway across the obstructed link, reverse
# only along an existing reverse link and preserve the exact world position.
func _detour(t:Dictionary,segment:int) -> bool:
    var c:Dictionary=t.corridor
    var cells:PackedInt32Array=c.cells
    if segment+2>=cells.size() or t.avoided.size()>=max_detours:return false
    var denied:PackedInt32Array=t.avoided.duplicate()
    var obstacle:=cells[segment+1]
    if denied.has(obstacle):return false
    denied.append(obstacle)
    var alternate:=find_cell_path(t.region,cells[segment],cells[-1],denied)
    if alternate.is_empty():return false
    var prefix:=cells.slice(0,segment)
    var distance:float=t.distance
    if distance>c.offsets[segment]:
        prefix.append(cells[segment])
        prefix.append(obstacle)
        distance=c.offsets[segment+1]+(c.offsets[segment+1]-distance)
    prefix.append_array(alternate.cells)
    var replacement:Dictionary=_grids[t.region].describe_path(prefix)
    if replacement.is_empty():return false
    t.corridor=replacement
    t.distance=distance
    t.avoided=denied
    return true

# Sweep every crossed segment, never a chord across a turn. The last
# successful substep is committed even if a later one hits an obstacle.
func _walk_cells(id:int,t:Dictionary,end_distance:float) -> bool:
    var body:=actor_body(id)
    var root:=_anchor(t.region)
    if not body or not root:return false
    var c:Dictionary=t.corridor
    var from:=_segment(c,t.distance)
    for i in range(from,c.cells.size()-1):
        var stop:=minf(c.offsets[i+1],end_distance)
        var target:=root.to_global(_position(c,i,stop))
        if not _can_stand(root,target):return false
        if follow_floor:
            target=_support(body,target)
        var clear:=target.is_finite()
        if clear and target.distance_squared_to(body.global_position)>1e-12:
            clear=_sweep_ground(body,target) if follow_floor else not body.test_move(body.global_transform,target-body.global_position,null,body.safe_margin)
        if not clear:
            if _detour(t,i):_rerouted.append(id)
            return false
        body.global_position=target
        t.distance=stop
        if stop>=end_distance:break
    return true

# Probe with the actual character shape. A vertical centre ray alone misses
# contacts on the uphill side of a capsule. The root is at the feet.
func _support(body:CharacterBody3D,point:Vector3) -> Vector3:
    var probe:=body.global_transform
    probe.origin=point+Vector3.UP*floor_probe
    var collision:=KinematicCollision3D.new()
    if not body.test_move(probe,Vector3.DOWN*floor_probe*2.0,collision,body.safe_margin):return Vector3.INF
    if collision.get_normal().y<cos(body.floor_max_angle):return Vector3.INF
    return probe.origin+collision.get_travel()+Vector3.UP*maxf(.002,body.safe_margin)

func _sweep_ground(body:CharacterBody3D,target:Vector3) -> bool:
    var pose:=body.global_transform
    var motion:=target-pose.origin
    if motion.length_squared()<1e-12:return true
    if not body.test_move(pose,motion,null,body.safe_margin):return true
    # An incline or small step may obstruct a straight chord. Trace up,
    # across, then onto the exact support found by the downward probe.
    var lift:=Vector3.UP*step_height
    if step_height<=0 or motion.y>step_height or body.test_move(pose,lift,null,body.safe_margin):return false
    pose.origin+=lift
    var across:=Vector3(motion.x,0,motion.z)
    if body.test_move(pose,across,null,body.safe_margin):return false
    pose.origin+=across
    return not body.test_move(pose,target-pose.origin,null,body.safe_margin)

# One reader per route network bounds in-flight decompression and validation.
# Workers never touch nodes. A ticket invalidates a result after unload/reload.
static func _read_grid(db:RefCounted,nav:RefCounted,key:String,guid:PackedByteArray) -> RefCounted:
    var bytes:PackedByteArray=db.read_file(key,184<<20)
    if nav.load_cells(bytes,guid):return nav
    return null

func request_navigation(region:String) -> bool:
    if not graph or not _database or not region.is_valid_ascii_identifier() or not is_inside_tree():return false
    if not ClassDB.class_exists(&"GammaLevelNavigation") or graph.navigation_guid(region).is_empty():return false
    _retiring.erase(region)
    if _grids.has(region) or _requests.has(region):return true
    _ticket+=1
    _requests[region]=_ticket
    _dirty=true
    return true

func navigation_pending(region:String) -> bool:
    return _requests.has(region)

func _pump():
    if _worker.is_started() and not _worker.is_alive():
        var nav:RefCounted=_worker.wait_to_finish()
        if _requests.get(_loading,-1)==_loading_ticket:
            _requests.erase(_loading)
            if nav:
                _grids[_loading]=nav
                _dirty=true
                navigation_ready.emit(_loading,nav.get_cell_count())
            else:navigation_failed.emit(_loading)
    if _worker.is_started() or _requests.is_empty():return
    _loading=_requests.keys()[0]
    _loading_ticket=_requests[_loading]
    var next:RefCounted=ClassDB.instantiate(&"GammaLevelNavigation")
    var key:="levels/"+_loading+"/level.ai"
    if _worker.start(_read_grid.bind(_database,next,key,graph.navigation_guid(_loading)))!=OK:
        _requests.erase(_loading)
        navigation_failed.emit(_loading)

func _stream():
    # The region node remains present while its packed scene is unloaded.
    var wanted:Dictionary={}
    if stream_navigation and _database:
        for region in region_anchors:
            var anchor:=_anchor(region)
            if not anchor is GammaRegion3D or not anchor.get_content():continue
            wanted[region]=true
            if not _streamed.has(region) and not navigation_regions.has(region):
                request_navigation(region)
    for region in _streamed:
        if wanted.has(region) or navigation_regions.has(region):continue
        _requests.erase(region)
        _retiring[region]=true
        _dirty=true
    _streamed=wanted
    for region in _retiring.keys():
        if not _grids.has(region) or release_navigation(region):
            _retiring.erase(region)

func _online_allowed(region:String) -> bool:
    if _requests.has(region) or _retiring.has(region):return false
    if not stream_navigation:return true
    var anchor:=_anchor(region)
    return not anchor is GammaRegion3D or (anchor.get_content()!=null and _grids.has(region))

## A streamed character can leave the physics scene between hits. Keep
## injuries on its route so demotion, rerouting and saving preserve them.
func gamma_projectile_hit(event:Dictionary) -> float:
    var node:=event.get("collider") as Node
    while node and node.get_parent()!=self:node=node.get_parent()
    if not node:return 0
    var id:=int(node.get_meta(&"gamma_spawn_id",-1))
    if actor_body(id)!=node:return 0
    var bone:=GammaActorCondition.hit_bone(event)
    event.bone=bone
    var velocity:Vector3=event.get("velocity",Vector3.ZERO)
    var impulse:=velocity.normalized()*float(event.get("impulse",0))
    return wound_actor(id,float(event.get("power",0)),bone,impulse)

func wound_actor(id:int,power:float,bone:String="default",impulse:Vector3=Vector3.ZERO) -> float:
    if not impulse.is_finite():return 0
    if _advancing or not _active.has(id) or not is_finite(power) or power<=0:return 0
    var travel:Dictionary=_active[id]
    var stats:=GammaActorCondition.wound_profile(game_settings(),graph.get_spawn(id).section,bone)
    var wound:Dictionary=travel.get("injury",{"health":1.0,"bleeding":0.0,"loss":stats.loss,"healing":stats.healing})
    if wound.health<=0:return 0
    var before:float=wound.health
    var hit:float=power*maxf(0,stats.immunity)
    wound.health=clampf(before-hit*stats.health,0,1)
    wound.bleeding=clampf(wound.bleeding+hit*stats.wound,0,1)
    travel.injury=wound
    if wound.health<=0 and _bodies.has(id):
        _advancing=true
        _fall(id,bone,impulse)
        _advancing=false
    actor_wounded.emit(id,wound.health,wound.bleeding,bone)
    if wound.health<=0:actor_died.emit(id)
    return before-wound.health

## Falls live in the physics space. The route retains health and death when
## the visual leaves residency. Offline deaths allocate no scene nodes.
func fallen_model(id:int) -> GammaSkeletalModel3D:
    if not _fallen.has(id):return null
    var model:GammaSkeletalModel3D=_fallen[id].model
    return model if is_instance_valid(model) and not model.is_queued_for_deletion() else null

func release_fallen(id:int) -> bool:
    if not _fallen.has(id):return false
    var model:=fallen_model(id)
    _fallen.erase(id)
    if model:
        model.set_ragdoll(false)
        model.queue_free()
    fall_released.emit(id)
    return true

func _keep_fall(region:String,point:Vector3) -> bool:
    if not is_instance_valid(_world) or not _online_allowed(region):return false
    var eye:=observer if is_instance_valid(observer) else _world.get_observer()
    if not eye or not eye.is_inside_tree() or eye.global_position.distance_squared_to(point)>fallen_radius*fallen_radius:return false
    return _can_stand(_anchor(region),point)

func _update_fallen(delta:float):
    for id in _fallen.keys():
        if not _fallen.has(id):continue
        var entry:Dictionary=_fallen[id]
        entry.left-=delta
        var model:=fallen_model(id)
        if not model or not model.ragdoll_active() or entry.left<=0 or _fallen.size()>fallen_limit or not _keep_fall(entry.region,model.get_skeleton().global_position):
            release_fallen(id)

func _fall(id:int,bone:String="",impulse:Vector3=Vector3.ZERO):
    var body:=actor_body(id)
    var model:GammaSkeletalModel3D
    var region:String=spawn_state(id).region
    if body and fallen_limit>0 and fallen_seconds>0 and _keep_fall(region,body.global_position):
        for child in body.get_children():
            if child is GammaSkeletalModel3D and child.get_skeleton() and not child.is_queued_for_deletion():
                model=child
                break
    if not model:
        _retire(id)
        return
    var velocity:=body.velocity
    model.reparent(self,true)
    _retire(id)
    if not model.set_ragdoll(true,velocity):
        model.queue_free()
        return
    if not impulse.is_zero_approx() and not model.push_bone(bone,impulse):
        model.push_bone("bip01_pelvis",impulse)
    while _fallen.size()>=maxi(1,fallen_limit):release_fallen(_fallen.keys()[0])
    _fallen[id]={"model":model,"region":region,"left":fallen_seconds}
    actor_fell.emit(id,model)

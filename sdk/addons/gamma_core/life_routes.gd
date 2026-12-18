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
@export_group("Online actors")
@export var actor_scenes:Dictionary[int,PackedScene]={}
@export var observer:Node3D
@export_range(1,500,1,"suffix:m") var actor_radius:=50.0
@export_range(0,100,1,"suffix:m") var actor_retention:=10.0
@export_range(1,64,1) var actor_budget:=2
@export_range(1,256,1) var actor_cap:=32
signal actor_online(id:int,body:CharacterBody3D)
signal actor_offline(id:int)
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
var _pending:Dictionary={}
var _dirty:=true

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
    return load_spawn(db.read_file("spawns/all.spawn",256<<20))

func load_spawn(data:PackedByteArray) -> bool:
    if _advancing or not ClassDB.class_exists(&"GammaLifeGraph"):return false
    var next:RefCounted=ClassDB.instantiate(&"GammaLifeGraph")
    if not next.load_spawn(data):return false
    _advancing=true
    _detach_all()
    _advancing=false
    graph=next
    _active.clear()
    _elapsed=0.0
    _clock=0.0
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
    _dirty=true
    _active[id]={"path":path,"index":0,"distance":0.0,"speed":speed_mps,"blocked":false,"obstructed":false,"at_time":_clock}
    if path.size()==1:arrived.emit(id,destination)
    return true

func _physics_process(delta:float):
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
        if _pending.has(id):continue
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
            var length:float=graph.edge_cost(a,b)
            var needed:float=length-travel.distance
            if _bodies.has(id):
                var fraction:=1.0 if remaining>=needed else float(travel.distance+remaining)/length
                var obstacle:=not _sweep(id,a,b,fraction)
                if obstacle!=travel.obstructed:
                    travel.obstructed=obstacle
                    events.append([obstruction_changed,id,obstacle])
            if travel.obstructed:break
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

func capture_state() -> Dictionary:
    if not graph:return {}
    return {"version":1,"guid":graph.get_spawn_guid(),"elapsed":_elapsed,"clock":_clock,"agents":_active.duplicate(true),"closed":blocked_vertices.duplicate()}

func restore_state(data:Dictionary) -> bool:
    if _advancing or not graph or data.get("version")!=1 or data.get("guid")!=graph.get_spawn_guid():return false
    if not data.get("agents") is Dictionary or not data.get("closed") is PackedInt32Array:return false
    if not data.get("elapsed") is float or not is_finite(data.elapsed) or data.elapsed<0:return false
    var clock:Variant=data.get("clock",data.elapsed)
    if not clock is float or not is_finite(clock) or clock<data.elapsed:return false
    for v in data.closed:
        if v<0 or v>=graph.get_vertex_count():return false
    for id in data.agents:
        if not id is int or id<0 or id>=graph.get_spawn_count():return false
        var t:Variant=data.agents[id]
        if not t is Dictionary or not t.get("index") is int or not t.get("path") is PackedInt32Array or not t.get("blocked") is bool:return false
        var stamp:Variant=t.get("at_time",0.0)
        if not stamp is float or not is_finite(stamp) or stamp<0 or stamp>clock:return false
        if not t.get("obstructed",false) is bool or not t.get("distance") is float or not t.get("speed") is float:return false
        if not is_finite(t.distance) or not is_finite(t.speed) or t.speed<=0 or t.distance<0:return false
        var path:PackedInt32Array=t.path
        if t.index<0 or t.index>=path.size() or path.size()>graph.get_vertex_count():return false
        if path[0]<0 or path[0]>=graph.get_vertex_count():return false
        for i in range(1,path.size()):
            if graph.edge_cost(path[i-1],path[i])<0:return false
        if t.distance>0 and (t.index+1>=path.size() or t.distance>=graph.edge_cost(path[t.index],path[t.index+1])):return false
    _advancing=true
    _detach_all()
    _advancing=false
    _active=data.agents.duplicate(true)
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
    _pending.clear()
    for id in _bodies.keys():_retire(id)

func _exit_tree():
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
        if not body or not actor_scenes.has(id) or not state.has("world_position") or eye.distance_to(state.world_position)>actor_radius+actor_retention or not _can_stand(_anchor(state.region),state.world_position):
            _retire(id)
    var pending:Array=[]
    for id in actor_scenes:
        if _bodies.has(id) or not _active.has(id) or not actor_scenes[id]:continue
        var state:=spawn_state(id)
        if not state.has("world_position"):continue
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

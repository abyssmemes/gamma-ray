extends Node3D
class_name GammaSpawnLayer3D

## Place project scenes for selected A-Life sections. The graph remains available
## without a loaded level. Dynamic poses are stored relative to the level anchor.
@export var routes:GammaLifeRoutes3D
@export var observer:Node3D
@export var scenes:Dictionary[String,PackedScene]={}
@export var regions:PackedStringArray=[]
@export_range(1,500,1,"suffix:m") var radius:=65.0
@export_range(0,100,1,"suffix:m") var retention:=12.0
@export_range(1,64,1) var activation_budget:=4
@export_range(1,4096,1) var max_active:=128
@export_range(0.05,2,0.05,"suffix:s") var interval:=0.2
signal entered(id:int,object:Node3D)
signal left(id:int)
signal consumed(id:int,section:String)

var _world:GammaWorld3D
const CELL:=64.0
var _cells:Dictionary={}
var _positions:Dictionary={}
var _live:Dictionary={}
var _saved:Dictionary={}
var _removed:Dictionary={}
var _dropped:Dictionary={}
var _owners:Dictionary={}
var _time:=0.0
var _busy:=false
var _source:RefCounted

func _ready():
    _world=GammaWorld3D.find_world(self)
    if routes:
        routes.graph_loaded.connect(_loaded)
        if routes.graph:rebuild()

func _exit_tree():
    if is_instance_valid(routes) and routes.graph_loaded.is_connected(_loaded):
        routes.graph_loaded.disconnect(_loaded)
    _live.clear()
    _world=null

func _loaded(_vertices:int,_objects:int):
    rebuild()

func rebuild() -> bool:
    if _busy or not is_instance_valid(_world) or not is_instance_valid(routes) or not routes.graph:return false
    _busy=true
    for id in _live.keys():_release(id,true)
    if _source!=routes.graph:
        _saved.clear()
        _removed.clear()
        _dropped.clear()
        _owners.clear()
    _source=routes.graph
    _reindex()
    _time=interval
    _busy=false
    return true

func _cell(p:Vector3) -> Vector2i:
    return Vector2i(floori(p.x/CELL),floori(p.z/CELL))

func _index(id:int,region:String,p:Vector3):
    if not _cells.has(region):_cells[region]={}
    var grid:Dictionary=_cells[region]
    var cell:=_cell(p)
    if _positions.has(id):
        var old:Vector2i=_positions[id]
        if cell==old:return
        grid[old].erase(id)
        if grid[old].is_empty():grid.erase(old)
    _positions[id]=cell
    if not grid.has(cell):grid[cell]=[]
    grid[cell].append(id)

func _reindex():
    _cells.clear()
    _positions.clear()
    for section in scenes:
        if section.is_empty() or not scenes[section]:continue
        for id in _source.find_spawns(section):
            var record:Dictionary=_source.get_spawn(id)
            if not regions.is_empty() and not regions.has(record.region):continue
            _index(id,record.region,_saved[id].pose.origin if _saved.has(id) else record.position)

func _available(anchor:Node3D,point:Vector3) -> bool:
    if anchor is GammaR4Geometry3D and anchor.level_collision:
        var body:GammaXRayCollision=anchor.get_level_collision()
        if not body or not body.covers_point(point):return false
    return _world.is_space_ready(point)

func entity_key(id:int) -> StringName:
    if not _source:return &""
    return StringName("spawn/"+_source.get_spawn_guid()+"/"+str(id))

func get_object(id:int) -> Node3D:
    var object:Node3D=_live.get(id)
    if not is_instance_valid(object) or object.is_queued_for_deletion():return null
    return object

func _remember(id:int,object:Node3D):
    var entry:Dictionary=_source.get_spawn(id)
    var anchor:=routes._anchor(entry.region)
    if not anchor or not object.is_inside_tree():return
    var local:=anchor.global_transform.affine_inverse()*object.global_transform
    var linear:=Vector3.ZERO
    var angular:=Vector3.ZERO
    if object is RigidBody3D:
        linear=anchor.global_basis.inverse()*object.linear_velocity
        angular=anchor.global_basis.inverse()*object.angular_velocity
    _index(id,entry.region,local.origin)
    _saved[id]={"pose":local,"linear":linear,"angular":angular}

func _release(id:int,keep:bool):
    var object:=get_object(id)
    _live.erase(id)
    if object:
        if keep:_remember(id,object)
        _world.release_entity(entity_key(id),object)
        object.queue_free()
    left.emit(id)

func take_object(id:int,inventory_key:String="") -> Dictionary:
    if _busy or not get_object(id):return {}
    _busy=true
    var record:Dictionary=_source.get_spawn(id)
    if _dropped.has(id):record.item=_dropped[id].duplicate(true)
    _dropped.erase(id)
    if not inventory_key.is_empty():_owners[id]=inventory_key
    _removed[id]=true
    _saved.erase(id)
    _release(id,false)
    _busy=false
    consumed.emit(id,record.section)
    return record

func spawn_guid() -> String:
    return _source.get_spawn_guid() if _source else ""

func is_taken(id:int) -> bool:
    return _removed.has(id)

func item_owner(id:int) -> String:
    return _owners.get(id,"")

func owned_ids(key:String) -> Array:
    var ids:=[]
    for id in _owners:
        if _owners[id]==key:ids.append(id)
    return ids

func change_item_owner(id:int,previous:String,next:String) -> bool:
    if _busy or previous.is_empty() or item_owner(id)!=previous:return false
    if next.is_empty():_owners.erase(id)
    else:_owners[id]=next
    return true

func item_data(id:int,settings:GammaSettings) -> Dictionary:
    if _busy or not settings or not get_object(id):return {}
    if _dropped.has(id):return _dropped[id].duplicate(true)
    return settings.spawn_item(_source,id)

## A returned item keeps its original identity. The scene is streamed by refresh.
func return_item(item:Dictionary,world_position:Vector3,inventory_key:String) -> bool:
    if _busy or not _source or not world_position.is_finite() or not item.get("id") is int:return false
    var id:int=item.id
    if not _removed.has(id) or _live.has(id) or inventory_key.is_empty() or item_owner(id)!=inventory_key:return false
    var original:Dictionary=_source.get_spawn(id)
    if original.is_empty() or original.section!=item.get("section") or not scenes.get(original.section):return false
    var anchor:=routes._anchor(original.region)
    if not anchor or not _available(anchor,world_position):return false
    var local:=anchor.to_local(world_position)
    _saved[id]={"pose":Transform3D(Basis.IDENTITY,local),"linear":Vector3.ZERO,"angular":Vector3.ZERO}
    _dropped[id]=item.duplicate(true)
    _owners.erase(id)
    _removed.erase(id)
    _index(id,original.region,local)
    _time=interval
    return true

func _create(id:int,pose:Transform3D,anchor:Node3D):
    var record:Dictionary=_source.get_spawn(id)
    var scene:PackedScene=scenes.get(record.section)
    if not scene or _world.get_entity(entity_key(id)):return
    var item:=scene.instantiate()
    if not item is Node3D:
        if item:item.free()
        return
    var object:=item as Node3D
    object.top_level=true
    object.transform=pose
    object.set_meta(&"gamma_spawn_id",id)
    if _dropped.has(id):object.set_meta(&"gamma_item",_dropped[id].duplicate(true))
    if _saved.has(id) and object is RigidBody3D:
        object.linear_velocity=anchor.global_basis*_saved[id].linear
        object.angular_velocity=anchor.global_basis*_saved[id].angular
    add_child(object,false,Node.INTERNAL_MODE_BACK)
    if not _world.track_entity(entity_key(id),object):
        object.queue_free()
        return
    _live[id]=object
    entered.emit(id,object)

func refresh() -> bool:
    if _busy or not _source or not is_instance_valid(routes) or not is_instance_valid(_world):return false
    if _source!=routes.graph and not rebuild():return false
    var focus:=observer if is_instance_valid(observer) else _world.get_observer()
    if not focus or not focus.is_inside_tree():return false
    var eye:=focus.global_position
    _busy=true
    for id in _live.keys():
        var object:=get_object(id)
        var anchor:=routes._anchor(_source.get_spawn(id).region)
        if not object or not anchor or object.global_position.distance_to(eye)>radius+retention or not _available(anchor,object.global_position):
            _release(id,true)
    var pending:Array=[]
    for region in _cells:
        var anchor:=routes._anchor(region)
        if not anchor:continue
        var grid:Dictionary=_cells[region]
        var cell:=_cell(anchor.to_local(eye))
        var reach:=ceili(radius/CELL)
        for x in range(cell.x-reach,cell.x+reach+1):
            for z in range(cell.y-reach,cell.y+reach+1):
                var key:=Vector2i(x,z)
                if not grid.has(key):continue
                for id in grid[key]:
                    if _live.has(id) or _removed.has(id):continue
                    var local:Transform3D
                    if _saved.has(id):local=_saved[id].pose
                    else:
                        var record:Dictionary=_source.get_spawn(id)
                        # XR setXYZ is HPB(y,x,z). Reflect both sides of the basis across Z.
                        var a:Vector3=record.xr_angles
                        local=Transform3D(Basis.from_euler(Vector3(a.x,a.y,-a.z),EULER_ORDER_YXZ),record.position)
                    var pose:=anchor.global_transform*local
                    var dist:=eye.distance_squared_to(pose.origin)
                    if dist<=radius*radius and _available(anchor,pose.origin):
                        pending.append([dist,id,pose,anchor])
    pending.sort_custom(func(a,b):return a[0]<b[0] if a[0]!=b[0] else a[1]<b[1])
    for i in mini(activation_budget,pending.size()):
        if _live.size()>=max_active:break
        var entry:Array=pending[i]
        _create(entry[1],entry[2],entry[3])
    _busy=false
    return true

func capture_state() -> Dictionary:
    if not _source or _busy:return {}
    for id in _live:
        var object:=get_object(id)
        if object:_remember(id,object)
    return {"guid":_source.get_spawn_guid(),"saved":_saved.duplicate(true),"removed":_removed.duplicate(),"dropped":_dropped.duplicate(true),"owners":_owners.duplicate()}

func restore_state(data:Dictionary) -> bool:
    if _busy or not _source or data.get("guid")!=_source.get_spawn_guid():return false
    if not data.get("saved") is Dictionary or not data.get("removed") is Dictionary:return false
    var owners:Variant=data.get("owners",{})
    if not owners is Dictionary:return false
    for id in owners:
        if not data.removed.has(id) or not owners[id] is String or owners[id].is_empty():return false
    var dropped:Variant=data.get("dropped",{})
    if not dropped is Dictionary:return false
    for id in dropped:
        if not id is int or not data.saved.has(id) or not dropped[id] is Dictionary:return false
        if dropped[id].get("id")!=id or _source.get_spawn(id).get("section")!=dropped[id].get("section"):return false
    for id in data.removed:
        if not id is int or id<0 or id>=_source.get_spawn_count() or data.removed[id]!=true:return false
    for id in data.saved:
        if not id is int or id<0 or id>=_source.get_spawn_count() or data.removed.has(id):return false
        var entry:Variant=data.saved[id]
        if not entry is Dictionary or not entry.get("pose") is Transform3D or not entry.pose.is_finite():return false
        for key in ["linear","angular"]:
            if not entry.get(key) is Vector3 or not entry[key].is_finite():return false
    _busy=true
    for id in _live.keys():_release(id,false)
    _saved=data.saved.duplicate(true)
    _removed=data.removed.duplicate()
    _dropped=dropped.duplicate(true)
    _owners=owners.duplicate()
    _reindex()
    _busy=false
    _time=interval
    return true

func _physics_process(delta:float):
    _time+=delta
    if _time>=interval:
        _time=0.0
        refresh()

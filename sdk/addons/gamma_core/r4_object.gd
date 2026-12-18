extends Node3D
class_name GammaR4Object

## Track an xrGame network slot for this session. Ids may be reused on respawn.
## The server graph is authoritative when the local object goes offline.
const World = preload("res://addons/gamma_core/r4_world.gd")
@export var world: World
@export_enum("Network ID", "Spawn marker", "Squad commander") var source := 0
@export_range(0,65534) var object_id := 0
@export var marker: GammaR4Spawn
@export var squad: GammaR4Squad
signal target_changed(id: int)
var _expected := ""
@export var follow_position := true
## Optional passive GRE body for Area3D triggers. Reserve a separate layer.
@export_flags_3d_physics var trigger_layer := 0
@export_range(0.05,2.0,0.05,"suffix:m") var trigger_radius := 0.32
@export_range(-2.0,2.0,0.05,"suffix:m") var trigger_height := 0.85
var _sensor: AnimatableBody3D
var _sphere: SphereShape3D
@export_range(0.1,30.0,0.1,"suffix:s") var server_interval := 1.0
signal online_changed(online: bool)
signal server_updated(data: Dictionary)
var online := false
var section := ""
var server := {}
var _elapsed := 0.0
var _token := 0
var _id := -1
var _registry: GammaWorld3D
var _key: StringName

func _ready():
    _registry = GammaWorld3D.find_world(self)
    if not world:
        world = get_parent() as World
    if not world:
        set_process(false)
        push_error("GammaR4Object needs a GammaR4World")
        return
    world.reply.connect(_reply)
    world.stopped.connect(_reset)

func _reset():
    _disable_sensor()
    _unregister()
    _token = 0
    _id = -1
    _elapsed = 0
    section = ""
    server = {}
    if online:
        online = false
        online_changed.emit(false)

func tracked_id() -> int:
    match source:
        0: return object_id if object_id>=0 and object_id<65535 else -1
        1:
            if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==world and marker.spawned_id>0:
                return marker.spawned_id
        2:
            if is_instance_valid(squad) and squad.is_inside_tree() and squad.world==world and squad.squad_id>0 and squad.commander_id>0 and squad.commander_id<65535:
                return squad.commander_id
    return -1

func follow_spawn(value: GammaR4Spawn) -> bool:
    if not is_instance_valid(value) or (world and value.world and world!=value.world):
        return false
    marker = value
    source = 1
    return true

func follow_commander(value: GammaR4Squad) -> bool:
    if not is_instance_valid(value) or (world and value.world and world!=value.world):
        return false
    squad = value
    source = 2
    return true

func _process(delta: float):
    if not is_instance_valid(world) or world.current.is_empty() or world._resuming:
        _disable_sensor()
        _unregister()
        return
    var id := tracked_id()
    var expected := marker.section if source==1 and id>0 else ""
    if _id!=id or _expected!=expected:
        _reset()
        _id = id
        _expected = expected
        target_changed.emit(id)
    if id<0 or id!=tracked_id():
        return
    var data: Dictionary = world.objects.get(id,{})
    var present: bool = not data.is_empty() and (expected.is_empty() or data.section==expected)
    if present:
        section = data.section
        if follow_position:
            global_position = world.to_global(data.position)
    if present and trigger_layer!=0:
        _move_sensor(world.to_global(data.position))
    else:
        _disable_sensor()
    if present and is_instance_valid(_registry) and _key==&"":
        var key := StringName("%s/xr/%d"%[_registry.get_path_to(world),id])
        if _registry.track_entity(key,self):
            _key = key
    elif not present:
        _unregister()
    if online!=present:
        online = present
        _elapsed = 0
        online_changed.emit(online)
    _elapsed -= delta
    if not _token and _elapsed<=0:
        _token = world.query_alife(id)
        _elapsed = server_interval

func _reply(token: int, result: Dictionary):
    if not _token or _token!=token:
        return
    _token = 0
    if _id!=tracked_id() or world._resuming:
        return
    server = result if result.status==0 and (_expected.is_empty() or result.text==_expected) else {}
    if not online:
        section = server.get("text","")
        if follow_position and not server.is_empty():
            global_position = world.to_global(server.position)
    server_updated.emit(server)

func track(id: int) -> bool:
    if id<0 or id>=65535:
        return false
    source = 0
    object_id = id
    return true

func _move_sensor(point: Vector3):
    if not is_instance_valid(_sensor):
        _sensor = AnimatableBody3D.new()
        _sensor.name = "InteractionBody"
        _sensor.sync_to_physics = false
        _sensor.collision_mask = 0
        _sensor.collision_layer = 0
        var shape := CollisionShape3D.new()
        _sphere = SphereShape3D.new()
        shape.shape = _sphere
        _sensor.add_child(shape)
        add_child(_sensor,false,Node.INTERNAL_MODE_BACK)
        _sensor.top_level = true
    if not is_equal_approx(_sphere.radius,trigger_radius):
        _sphere.radius = maxf(0.05,trigger_radius)
    _sensor.global_position = point+Vector3.UP*trigger_height
    _sensor.collision_layer = trigger_layer

func _disable_sensor():
    if is_instance_valid(_sensor):
        _sensor.collision_layer = 0

func _unregister():
    if is_instance_valid(_registry) and _key!=&"":
        _registry.release_entity(_key,self)
    _key = &""

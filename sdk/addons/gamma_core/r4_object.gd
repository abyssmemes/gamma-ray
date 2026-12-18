extends Node3D
class_name GammaR4Object

## Track an xrGame network slot for this session. Ids may be reused on respawn.
## The server graph is authoritative when the local object goes offline.
const World = preload("res://addons/gamma_core/r4_world.gd")
@export var world: World
@export_range(0,65534) var object_id := 0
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

func _ready():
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
    _token = 0
    _id = -1
    _elapsed = 0
    section = ""
    server = {}
    if online:
        online = false
        online_changed.emit(false)

func _process(delta: float):
    if not is_instance_valid(world) or world.current.is_empty() or world._resuming:
        _disable_sensor()
        return
    if _id!=object_id:
        _reset()
        _id = object_id
    var data: Dictionary = world.objects.get(object_id,{})
    var present := not data.is_empty()
    if present:
        section = data.section
        if follow_position:
            global_position = world.to_global(data.position)
    if present and trigger_layer!=0:
        _move_sensor(world.to_global(data.position))
    else:
        _disable_sensor()
    if online!=present:
        online = present
        _elapsed = 0
        online_changed.emit(online)
    _elapsed -= delta
    if not _token and _elapsed<=0:
        _token = world.query_alife(object_id)
        _elapsed = server_interval

func _reply(token: int, result: Dictionary):
    if not _token or _token!=token:
        return
    _token = 0
    if _id!=object_id:
        return
    server = result if result.status==0 else {}
    if not online:
        section = server.get("text","")
        if follow_position and not server.is_empty():
            global_position = world.to_global(server.position)
    server_updated.emit(server)

func track(id: int) -> bool:
    if id<0 or id>=65535:
        return false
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

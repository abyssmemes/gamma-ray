extends Node3D
class_name GammaR4Object

## Track an xrGame network slot for this session. Ids may be reused on respawn.
## The server graph is authoritative when the local object goes offline.
const World = preload("res://addons/gamma_core/r4_world.gd")
@export var world: World
@export_range(0,65534) var object_id := 0
@export var follow_position := true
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
    _token = 0
    _id = -1
    _elapsed = 0
    section = ""
    server = {}
    if online:
        online = false
        online_changed.emit(false)

func _process(delta: float):
    if not is_instance_valid(world) or world.current.is_empty():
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

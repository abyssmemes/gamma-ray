extends Marker3D
class_name GammaR4Spawn

## Places one A-Life object per play session on the active level.
## The marker remains an authoring anchor even if the item is picked up.
const World = preload("res://addons/gamma_core/r4_world.gd")
signal spawned(id: int)
signal activated(id: int)
signal restored(id: int)
signal failed(reason: String)
@export var world: World
@export var section := "bandage"
@export var level_name := "zaton"
@export var auto_spawn := true
@export var snap_to_ground := true
var spawned_id := -1
var _token := 0
var _command := ""

# Only validated identifiers and finite numbers are interpolated into this chunk.
const CREATE := """
local section, target = '%s', '%s'
if level.name() ~= target then error('Wrong active level') end
""" + preload("res://addons/gamma_core/r4_items.gd").VALIDATE + """
if cls ~= 'AI_STL_S' then validate_item() end
local x,y,z = %.8f,%.8f,%.8f
local node,ground = gre_level_vertex(x,y,z)
local graph = cross_table():vertex(node):game_vertex_id()
if not game_graph():valid_vertex_id(graph) then error('No game vertex') end
if %s then y = ground + (cls == "AI_STL_S" and 0.03 or 0.12) end
local item = alife():create(section,vector():set(x,y,z),node,graph)
if not item then error('Item creation failed') end
return item.id
"""

func _ready():
    if not world:
        world = get_parent() as World
    if not world:
        _reject("GammaR4Spawn requires a GammaR4World")
        return
    world._markers.append(weakref(self))
    if auto_spawn:
        if world.current.is_empty():
            world.world_ready.connect(spawn,CONNECT_ONE_SHOT)
        else:
            spawn()

func _reject(reason: String):
    push_warning(reason)
    failed.emit(reason)

func spawn() -> void:
    if _token or not _command.is_empty() or spawned_id >= 0:
        return
    if not is_instance_valid(world) or world.current.is_empty() or world._resuming:
        _reject("R4 world is not ready")
        return
    var p := world.to_local(global_position)
    if not p.is_finite() or not section.is_valid_ascii_identifier() or section.length()>63 or not level_name.is_valid_ascii_identifier() or level_name.length()>63:
        _reject("Invalid position, level or item section")
        return
    _command = CREATE % [section,level_name,p.x,p.y,-p.z,"true" if snap_to_ground else "false"]
    world._queue_placement(self)

func _reply(token: int, result: Dictionary):
    if not _token or token!=_token:
        return
    _token = 0
    _command = ""
    if result.status or not result.text.is_valid_int() or result.text.to_int()<=0 or result.text.to_int()>=65535:
        _reject("R4 spawn failed for %s: %s" % [section,result.text])
        return
    spawned_id = result.text.to_int()
    spawned.emit(spawned_id)
    if not is_instance_valid(world) or not is_inside_tree():
        return
    if world.has_active_object(spawned_id):
        activated.emit(spawned_id)
    else:
        world.object_entered.connect(_entered)

func _entered(id: int, active_section: String):
    if id!=spawned_id:
        return
    world.object_entered.disconnect(_entered)
    if active_section==section:
        activated.emit(id)
    else:
        _reject("A-Life ID reused before activation")

func _rebind(id: int):
    if world.object_entered.is_connected(_entered):
        world.object_entered.disconnect(_entered)
    if world.world_ready.is_connected(spawn):
        world.world_ready.disconnect(spawn)
    spawned_id = id
    restored.emit(id)

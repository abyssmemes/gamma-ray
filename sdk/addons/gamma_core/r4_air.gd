extends Node
class_name GammaR4Air

## One layout per live R4 world. Room bounds are local to GammaR4World.
const Portal = preload("res://addons/gamma_core/air_portal.gd")
@export var world: GammaR4World
@export var rooms: Array[AABB] = []
@export var exposed_rooms := PackedInt32Array()
@export var portals: Array[Portal] = []
signal layout_applied(token: int)
signal air_state(token: int, dust: int, sand: int, smoke: int, volumes: int, portals_count: int, occupied_mask: int)
signal failed(token: int, reason: String)
var _pending := {}
var _axes := PackedInt32Array()

func _ready():
    if not world:
        world = get_parent() as GammaR4World
    if not world or is_instance_valid(world._air):
        _reject("Expected one air controller per world")
        return
    world._air = self
    world.reply.connect(_reply)
    world.stopped.connect(_cancel)
    if not world.current.is_empty() and not rooms.is_empty():
        apply_layout()

func _cancel():
    var old := _pending
    _pending = {}
    _axes.clear()
    for id in old:
        failed.emit(id,"World stopped")

func _exit_tree():
    if is_instance_valid(world) and world._air==self:
        world._air = null
    _cancel()

func _reject(message: String) -> int:
    failed.emit(0,message)
    return 0

func _submit(parameters: String, axes: Variant=null) -> int:
    if not is_instance_valid(world) or world._air!=self or world.current.is_empty():
        return _reject("World unavailable")
    var token := world.execute_lua("return gre_air("+parameters+")")
    if token:
        _pending[token] = axes
        return token
    return _reject("Air command unavailable")

func _reply(token: int, response: Dictionary):
    if not _pending.has(token):
        return
    var layout = _pending[token]
    _pending.erase(token)
    var data := str(response.text).split("|")
    if response.status or data.size()!=6:
        failed.emit(token,str(response.text))
        return
    if layout!=null:
        _axes = layout
        layout_applied.emit(token)
    air_state.emit(token,data[0].to_int(),data[1].to_int(),data[2].to_int(),data[3].to_int(),data[4].to_int(),data[5].to_int())

func _bounds(box: AABB) -> String:
    var p := box.position
    var e := box.end
    return "%.5f %.5f %.5f %.5f %.5f %.5f"%[p.x,p.y,-e.z,e.x,e.y,-p.z]

func apply_layout() -> int:
    if rooms.size()>8 or portals.size()>12:
        return _reject("Layout is too large")
    var text := ""
    var axes := PackedInt32Array()
    for id in exposed_rooms:
        if id<0 or id>=rooms.size():
            return _reject("Invalid outdoor volume")
    for i in rooms.size():
        var box := rooms[i]
        if not box.position.is_finite() or not box.end.is_finite() or not box.has_volume() or box.size!=box.size.abs():
            return _reject("Invalid room")
        text += "room %s %d\n"%[_bounds(box),int(not exposed_rooms.has(i))]
    for door in portals:
        if not door or door.from_room<0 or door.to_room<0 or door.from_room>=rooms.size() or door.to_room>=rooms.size() or door.from_room==door.to_room:
            return _reject("Invalid door references")
        var rect := door.opening
        var size := rect.size
        var axis := size.min_axis_index()
        if not rect.position.is_finite() or not rect.end.is_finite() or size[axis]!=0 or size[(axis+1)%3]<=0 or size[(axis+2)%3]<=0 or not is_finite(door.flow_m_s) or not is_finite(door.openness):
            return _reject("Expected a rectangular opening")
        var a := door.from_room
        var b := door.to_room
        var reverse := (rooms[a].position[axis]>rooms[b].position[axis])!=(axis==2)
        var sign := -1 if reverse else 1
        axes.append(sign)
        text += "door %d %d %d %s %.5f %.5f\n"%[b if reverse else a,a if reverse else b,axis,_bounds(rect),door.openness,door.flow_m_s*sign]
    # The native parser checks for overlaps, shared wall coordinates and finite ranges.
    return _submit("5,[["+text+"]]",axes)

func set_portal(index: int, openness: float, flow_m_s: float) -> int:
    if index<0 or index>=_axes.size() or not is_finite(openness) or not is_finite(flow_m_s) or openness<0 or openness>1 or absf(flow_m_s)>20:
        return _reject("Invalid portal or airflow")
    return _submit("4,%d,%.5f,%.5f"%[index,openness,flow_m_s*_axes[index]])

func request_air() -> int:
    return _submit("6")

func emit_smoke(point: Vector3, mass: float) -> int:
    return _effect(2,point,mass)

func emit_dust(point: Vector3, mass: float) -> int:
    return _effect(0,point,mass)

func emit_sand(point: Vector3, mass: float) -> int:
    return _effect(1,point,mass)

func pressure_wave(point: Vector3, strength: float) -> int:
    return _effect(3,point,strength)

func _effect(kind: int, point: Vector3, amount: float) -> int:
    if not is_instance_valid(world) or not point.is_finite() or not is_finite(amount) or amount<=0 or amount>(12 if kind==3 else 1):
        return _reject("Invalid air event")
    var p := world.to_local(point)
    if not p.is_finite():
        return _reject("Invalid local position")
    return _submit("%d,%.6f,%.6f,%.6f,%.6f"%[kind,p.x,p.y,-p.z,amount])

## Stage a layout in the graph and validate it in the native runtime on apply_layout.
func clear_layout():
    rooms.clear()
    portals.clear()
    exposed_rooms.clear()

func add_room(bounds: AABB, outdoors: bool) -> int:
    if rooms.size()>=8 or not bounds.position.is_finite() or not bounds.end.is_finite() or not bounds.has_volume() or bounds.size!=bounds.size.abs():
        return -1
    for box in rooms:
        if bounds.intersects(box):
            return -1
    var index := rooms.size()
    rooms.append(bounds)
    if outdoors:
        exposed_rooms.append(index)
    return index

func add_portal(from_room: int, to_room: int, opening: AABB, openness: float, flow_m_s: float) -> int:
    if portals.size()>=12 or from_room<0 or from_room>=rooms.size() or to_room<0 or to_room>=rooms.size() or from_room==to_room:
        return -1
    if not is_finite(openness) or openness<0 or openness>1 or not is_finite(flow_m_s) or absf(flow_m_s)>20:
        return -1
    var item := Portal.new()
    item.from_room = from_room
    item.to_room = to_room
    item.opening = opening
    item.openness = openness
    item.flow_m_s = flow_m_s
    portals.append(item)
    return portals.size()-1

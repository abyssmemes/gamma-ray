extends Path3D
class_name GammaDistrictPatrol

## Positions and state belong to GammaDistrict even without a visible actor.
## Attach optional visual proxies only for residents inside the active radius.
const Blueprint = preload("res://addons/gamma_core/patrol_blueprint.gd")
signal resident_entered(id: int, actor: Node3D)
signal resident_left(id: int)
signal gate_changed(index: int, locked: bool)
signal resident_crossed(id: int, previous_region: int, region: int)
signal patrol_restored
signal resident_blocked(id: int, blocked: bool)
var _blocked := {}
var _world: GammaWorld3D
var _last_regions := {}
var _poll := 0.0
var _speed := 1.0

@export var survey: Node3D
@export var target: Node3D
@export var atlas: GammaXRayAtlas
@export var actor_scene: PackedScene
@export var gates_m := Vector2(100,200)
@export_flags("First","Second") var closed := 0
@export_range(1,250,1,"suffix:m") var radius := 32.0
@export_range(0,64,1,"suffix:m") var retention := 8.0
var simulation: RefCounted
var actors := {}
var _remainder := 0.0

func _ready():
    _world = GammaWorld3D.find_world(self)
    if not initialize():
        push_error("Invalid district route, patrol areas, or incompatible engine")
        set_physics_process(false)

func initialize() -> bool:
    if not curve or not ClassDB.class_exists("GammaDistrictSimulation"):
        return false
    var code := "GRBP1 0\nend\n"
    if survey:
        var program := Blueprint.compile(survey,self)
        if not program.ok:
            return false
        code = program.code
    if not global_basis.is_equal_approx(Basis.IDENTITY):
        return false
    var next := ClassDB.instantiate("GammaDistrictSimulation") as RefCounted
    if not next.configure(curve.get_baked_points(),gates_m,code):
        return false
    for id in actors.keys():
        _retire(id)
    simulation = next
    _last_regions.clear()
    _poll = 0
    _remainder = 0.0
    set_physics_process(true)
    return true

func _physics_process(delta: float):
    var focus := target if is_instance_valid(target) else (_world.get_observer() if is_instance_valid(_world) else get_viewport().get_camera_3d())
    var observer := 3
    var local := Vector3.INF
    if is_instance_valid(focus) and focus.is_inside_tree():
        local = to_local(focus.global_position)
        if local.distance_squared_to(curve.get_closest_point(local))<=radius*radius:
            var at := curve.get_closest_offset(local)
            observer = 0 if at<gates_m.x else (1 if at<gates_m.y else 2)
    _remainder += delta*1000*_speed
    var ms := mini(floori(_remainder),1000)
    _remainder -= ms
    if not simulation.advance(ms,observer,closed):
        push_error("Invalid district step")
        set_physics_process(false)
        return
    _poll += delta
    if _poll>=0.1 and not resident_crossed.get_connections().is_empty():
        _poll = 0.0
        var snapshot: Dictionary = simulation.residents()
        for i in snapshot.ids.size():
            var id: int = snapshot.ids[i]
            var region: int = snapshot.regions[i]
            var prev: int = _last_regions.get(id,region)
            _last_regions[id] = region
            if region!=prev:
                resident_crossed.emit(id,prev,region)
    if actor_scene or not actors.is_empty():
        update_actors(local)

func update_actors(local: Vector3):
    var state: Dictionary = simulation.residents()
    for i in state.ids.size():
        var id: int = state.ids[i]
        var p: Vector3 = state.positions[i]
        var actor := actors.get(id) as Node3D
        var limit := radius+(retention if is_instance_valid(actor) else 0.0)
        var visible_here := actor_scene and p.distance_squared_to(local)<=limit*limit
        if visible_here and is_instance_valid(atlas):
            visible_here = atlas.has_collision_window(to_global(p))
        if not visible_here:
            _retire(id)
            continue
        if not is_instance_valid(actor):
            var instance := actor_scene.instantiate()
            if not instance is Node3D:
                if instance:
                    instance.free()
                push_error("District actor must have a Node3D root")
                actor_scene = null
                return
            actor = instance
            actors[id] = actor
            actor.position = p
            add_child(actor,false,Node.INTERNAL_MODE_BACK)
            if actor is CharacterBody3D and not simulation.bind_body(id,actor,self):
                _retire(id)
                push_error("Cannot attach the patrol character to this physics space")
                continue
            if is_instance_valid(_world) and not _world.track_entity(resident_key(id),actor):
                _retire(id)
                push_error("Duplicate patrol entity key")
                continue
            resident_entered.emit(id,actor)
        elif not actor is CharacterBody3D:
            actor.position = p
        var blocked: bool = simulation.is_blocked(id)
        if blocked!=_blocked.get(id,false):
            _blocked[id] = blocked
            resident_blocked.emit(id,blocked)

func resident_key(id: int) -> StringName:
    return StringName("%s/%d"%[_world.get_path_to(self) if is_instance_valid(_world) else NodePath("."),id])

func is_resident_blocked(id: int) -> bool:
    return simulation!=null and simulation.is_blocked(id)

func _retire(id: int):
    var actor := actors.get(id) as Node3D
    if not actors.erase(id):
        return
    simulation.unbind_body(id)
    _blocked.erase(id)
    if is_instance_valid(actor):
        if is_instance_valid(_world):
            _world.release_entity(resident_key(id),actor)
        actor.queue_free()
    resident_left.emit(id)

func set_gate_locked(index: int, locked: bool) -> bool:
    if index<0 or index>1:
        return false
    var bit := 1<<index
    if bool(closed&bit)!=locked:
        closed = closed|bit if locked else closed&~bit
        gate_changed.emit(index,locked)
    return true

func change_patrol_speed(multiplier: float) -> bool:
    if not is_finite(multiplier) or multiplier<0 or multiplier>8:
        return false
    _speed = multiplier
    return true

func follow_observer(observer: Node3D, visible_m: float, keep_m: float) -> bool:
    if not is_finite(visible_m) or visible_m<1 or visible_m>250 or not is_finite(keep_m) or keep_m<0 or keep_m>64:
        return false
    target = observer
    radius = roundi(visible_m)
    retention = roundi(keep_m)
    return true

func resident_ids() -> PackedInt32Array:
    return simulation.residents().ids if simulation else PackedInt32Array()

func resident_position(id: int) -> Vector3:
    if simulation:
        var data: Dictionary = simulation.residents()
        var i: int = data.ids.find(id)
        if i>=0:
            return to_global(data.positions[i])
    return Vector3.INF

func resident_region(id: int) -> int:
    if simulation:
        var data: Dictionary = simulation.residents()
        var i: int = data.ids.find(id)
        if i>=0:
            return data.regions[i]
    return -1

func snapshot_patrol() -> PackedByteArray:
    return simulation.snapshot() if simulation else PackedByteArray()

func restore_patrol(data: PackedByteArray) -> bool:
    if not simulation or not simulation.restore(data):
        return false
    _remainder = 0.0
    _last_regions.clear()
    patrol_restored.emit()
    return true

extends Path3D
class_name GammaDistrictPatrol

## Positions and state belong to GammaDistrict even without a visible actor.
## Attach optional visual proxies only for residents inside the active radius.
const Blueprint = preload("res://addons/gamma_core/patrol_blueprint.gd")
signal resident_entered(id: int, actor: Node3D)
signal resident_left(id: int)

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
    simulation = next
    _remainder = 0.0
    set_physics_process(true)
    return true

func _physics_process(delta: float):
    var focus := target if is_instance_valid(target) else get_viewport().get_camera_3d()
    var observer := 3
    var local := Vector3.INF
    if is_instance_valid(focus) and focus.is_inside_tree():
        local = to_local(focus.global_position)
        if local.distance_squared_to(curve.get_closest_point(local))<=radius*radius:
            var at := curve.get_closest_offset(local)
            observer = 0 if at<gates_m.x else (1 if at<gates_m.y else 2)
    _remainder += delta*1000
    var ms := mini(floori(_remainder),1000)
    _remainder -= ms
    if not simulation.advance(ms,observer,closed):
        push_error("Invalid district step")
        set_physics_process(false)
        return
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
            if actors.erase(id):
                if is_instance_valid(actor):
                    actor.queue_free()
                resident_left.emit(id)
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
            resident_entered.emit(id,actor)
        else:
            actor.position = p

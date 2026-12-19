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
## Only dedicated RigidBody3D layers. Keep them out of the passive sensor layer.
@export_flags_3d_physics var contact_mask := 0
@export_range(0.0,1.0,0.01) var restitution := 0.1
@export_range(0.1,10000.0,0.1) var max_impulse := 200.0
signal contact_impulse(id: int, other: RigidBody3D, impulse: Vector3)
var _query: PhysicsShapeQueryParameters3D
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
    # Keep the passive overlap proxy on its dedicated layer for existing Area3D graphs.
    if present and trigger_layer!=0 and not world.get_body(id):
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

func read_entity(first: int=0) -> GammaGameEntity:
    if not is_instance_valid(world) or _id!=tracked_id() or _id<0:
        return null
    var row:=world.read_entity(_id,first)
    if not row or (not _expected.is_empty() and row.section()!=_expected):
        return null
    return row

func adopt_body(layer: int=1, mask: int=1) -> RigidBody3D:
    var row:=read_entity()
    if not row or not row.has_shell():return null
    var body:=world.adopt_body(_id,layer,mask)
    if body:_disable_sensor()
    return body

func get_body() -> RigidBody3D:
    return world.get_body(_id) if is_instance_valid(world) and _id>=0 and _id==tracked_id() else null

func release_body() -> bool:
    return get_body()!=null and world.release_body(_id)

func adopt_character(layer: int=4, mask: int=7) -> CharacterBody3D:
    if not read_entity():return null
    var body:=world.adopt_character(_id,layer,mask)
    if body:_disable_sensor()
    return body

func adopt_rig(layer: int=4, mask: int=7) -> Node3D:
    if not read_entity():return null
    var holder:=world.adopt_rig(_id,layer,mask)
    if holder:_disable_sensor()
    return holder

func drive_character(velocity: Vector3, jump: bool=false, jump_speed: float=5.0) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.drive_character(_id,velocity,jump,jump_speed)

func rig_joint(index:int) -> Joint3D:
    if not is_instance_valid(world) or _id!=tracked_id():return null
    return world.rig_joint(_id,index)

func drive_joint(index:int, axis:int, speed:float, effort:float) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.drive_joint(_id,index,axis,speed,effort)

func set_character_gravity(enabled:bool) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.set_character_gravity(_id,enabled)

func character_gravity() -> int:
    if not is_instance_valid(world) or _id!=tracked_id():return -1
    return world.character_gravity(_id)

func floor_material() -> int:
    if not is_instance_valid(world) or _id!=tracked_id():return -1
    return world.floor_material(_id)

func sweep_character(destination:Vector3) -> Dictionary:
    if not is_instance_valid(world) or _id!=tracked_id():return {}
    return world.sweep_character(_id,destination)

func apply_character_impulse(impulse:Vector3) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.apply_character_impulse(_id,impulse)

func request_relocation(destination:Vector3) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.request_relocation(_id,destination)

func set_step_height(meters:float) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.set_step_height(_id,meters)

func set_impact_damage(scale:float) -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.set_impact_damage(_id,scale)

func release_motion() -> bool:
    return is_instance_valid(world) and _id==tracked_id() and world.release_motion(_id)

func apply_impulse(impulse: Vector3) -> bool:
    if not online or not is_instance_valid(world) or _id!=tracked_id() or not impulse.is_finite():
        return false
    return not world.physics_body(_id,impulse.limit_length(clampf(max_impulse,0.1,10000))).is_empty()

func _physics_process(_delta: float):
    if not contact_mask or not online or not is_instance_valid(world) or _id!=tracked_id() or world._resuming:
        return
    if world.get_body(_id) or world.get_motion(_id):return
    # Use the current server record instead of the throttled display snapshot.
    var record:=world.alife_record(_id)
    if not record.get("online",false) or record.section!=section:
        return
    if not _query:
        _query=PhysicsShapeQueryParameters3D.new()
        _query.shape=SphereShape3D.new()
    var sphere:=_query.shape as SphereShape3D
    if not is_equal_approx(sphere.radius,trigger_radius):
        sphere.radius=trigger_radius
    _query.transform=Transform3D(Basis.IDENTITY,record.position+Vector3.UP*trigger_height)
    _query.collision_mask=contact_mask
    var hit:=get_world_3d().direct_space_state.get_rest_info(_query)
    if hit.is_empty():return
    var other:=instance_from_id(hit.collider_id) as RigidBody3D
    if not other or other.freeze or other.is_queued_for_deletion():return
    var body:=world.physics_body(_id)
    if body.is_empty() or not is_finite(body.mass) or body.mass<=0.0:return
    var normal: Vector3=hit.normal
    var closing:=normal.dot(other.linear_velocity-body.velocity)
    if closing<=0.01:return
    var strength: float=(1.0+clampf(restitution,0,1))*closing/(1.0/body.mass+1.0/other.mass)
    var impulse:=normal*minf(strength,clampf(max_impulse,0.1,10000))
    if apply_impulse(impulse):
        other.apply_central_impulse(-impulse)
        contact_impulse.emit(_id,other,impulse)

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

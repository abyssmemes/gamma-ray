extends GammaCharacterBody3D
class_name GammaPlayer3D

## Place the origin at the feet. The controller owns one upright capsule.
enum Stance { STANDING, CROUCHED, LOW }
@export var inventory:GammaInventory
@export var actor_condition:GammaActorCondition
@export var camera:Camera3D
## Assign either an existing window or the geometry that creates it during rebuild.
@export var collision_window:GammaXRayCollision
@export var level:GammaR4Geometry3D
@export var section:="actor"
@export_group("Movement")
@export_range(.1,10,.05,"suffix:m/s") var walk_speed:=1.7
@export_range(0,1,.01,"suffix:m") var step_height:=.34
@export var metabolism:=true
@export_group("Impacts")
@export_range(0,1,.01) var damage_scale:=1.0
## Leave empty to use the actor section's immunities.
@export var immunity_section:=""
@export_group("Controls")
@export var local_input:=true
@export var capture_mouse:=false
@export_range(.0001,.02,.0001,"radians_as_degrees") var sensitivity:=.002
@export_flags_3d_physics var interaction_mask:=1
signal player_ready
signal stance_changed(stance:Stance)
signal jumped
signal landed(speed:float)
signal impact(speed:float,health_lost:float,point:Vector3,normal:Vector3)
signal used_object(object:Node,point:Vector3)
signal waiting_for_collision(waiting:bool)

var _world:GammaWorld3D
var _shape:CollisionShape3D
var _capsule:=CapsuleShape3D.new()
var _stance:=Stance.STANDING
var _sizes:Array[Vector2]=[Vector2(.35,1.8),Vector2(.35,1.5),Vector2(.35,1.2)]
var _motion:Dictionary={}
var _rates:Dictionary={}
var _stick:=Vector2.ZERO
var _slow:=false
var _sprint:=false
var _requested:=Stance.STANDING
var _jump:=false
var _use:=false
var _waiting:=false
var _spent:=false
var _exhausted:=false
var _limping:=false
var _sprinting:=false
var _captured:=false
var _focused:=true
var _weight:=0.0
var _weight_ratio:=0.0
var _over_limit:=false
var _walk_limit:=-2.0
var _carry_limit:=-2.0
var _bonus:=0.0

func _ready():
    _world=GammaWorld3D.find_world(self)
    contact_started.connect(_contact)
    if not camera:
        camera=Camera3D.new()
        add_child(camera)
    if inventory:
        inventory.holder=self
        if not actor_condition:actor_condition=inventory.actor_condition
        if not inventory.actor_condition:inventory.actor_condition=actor_condition
        inventory.inventory_ready.connect(load_profile)
        inventory.changed.connect(_weigh)
    if level:
        level.collision_target=self
        if level.get_level_collision():level.get_level_collision().target=self
    if collision_window:collision_window.target=self
    _shape=CollisionShape3D.new()
    _shape.shape=_capsule
    add_child(_shape)
    load_profile()
    _apply_shape(_stance)
    camera.position.y=_capsule.height*_motion.camera_height_factor
    if local_input and capture_mouse and camera.is_current() and Input.mouse_mode!=Input.MOUSE_MODE_CAPTURED:
        Input.mouse_mode=Input.MOUSE_MODE_CAPTURED
        _captured=true
    player_ready.emit()

func _exit_tree():
    if _captured and Input.mouse_mode==Input.MOUSE_MODE_CAPTURED:Input.mouse_mode=Input.MOUSE_MODE_VISIBLE

func load_profile() -> bool:
    var cfg:=inventory.settings() if is_instance_valid(inventory) else null
    var fields:=cfg.get_fields(section) if cfg else {}
    var rates:=cfg.get_fields(str(fields.get("condition_sect","actor_condition"))) if cfg else {}
    _motion={"ph_crash_speed_min":10.0,"ph_crash_speed_max":30.0,"ph_collision_damage_factor":1.0,
        "walk_accel":19.0,"jump_speed":6.0,"walk_back_coef":.5,"run_back_coef":1.8,"walk_strafe_coef":1.0,
        "run_strafe_coef":1.0,"run_coef":2.0,"sprint_koef":2.5,"crouch_coef":.3,"air_control_param":.1,"camera_height_factor":.92}
    if fields.has("ph_mass") and str(fields.ph_mass).is_valid_float():push_mass=float(fields.ph_mass)
    _rates={"bleeding_v":.002,"wound_incarnation_v":.0003,"health_hit_part":1.0,"power_hit_part":.1,"walk_power":.00002,"walk_weight_power":.0002,"jump_power":.01,"jump_weight_power":.05,
        "overweight_walk_k":5.0,"overweight_jump_k":5.0,"accel_k":3.0,"sprint_k":100.0,"stand_power":-.001,
        "cant_walk_power_begin":.01,"cant_walk_power_end":.10,"cant_sprint_power_begin":.10,"cant_sprint_power_end":.30,
        "limping_health_begin":.10,"limping_health_end":.20,"limping_power_begin":.10,"limping_power_end":.20,
        "satiety_v":.0000162,"satiety_power_v":.005,"satiety_critical":.3,"satiety_health_v":.0001}
    for key in _motion:
        var raw:=str(fields.get(key,""))
        if raw.is_valid_float() and is_finite(float(raw)) and float(raw)>=0:_motion[key]=float(raw)
    for key in _rates:
        var raw:=str(rates.get(key,""))
        if raw.is_valid_float() and is_finite(float(raw)):_rates[key]=float(raw)
    for i in 3:
        var values:=str(fields.get("ph_box%d_size"%i,"")).split_floats(",")
        if values.size()!=3:continue
        var radius:=maxf(values[0],values[2])
        if radius>.01 and values[1]>=radius and values[1]<10:_sizes[i]=Vector2(radius,values[1]*2)
    _weigh()
    return not fields.is_empty()

func _weigh():
    if not is_instance_valid(inventory):return
    _walk_limit=inventory.walk_limit
    _carry_limit=inventory.carry_limit
    _bonus=actor_condition.boost_value("boost_max_weight") if actor_condition else 0.0
    _weight=inventory.total_weight()
    _weight_ratio=_weight/maxf(.001,inventory.max_weight())
    _over_limit=_weight>inventory.max_walk_weight()+.000001

func set_locomotion(speed:float,step:float) -> bool:
    if not is_finite(speed) or not is_finite(step):return false
    if (speed!=-1 and (speed<.1 or speed>10)) or (step!=-1 and (step<0 or step>1)):return false
    if speed!=-1:walk_speed=speed
    if step!=-1:step_height=step
    return true

## Camera-relative axes, positive Y moves forward. Jump is a one-tick request.
func drive(axes:Vector2,slow:bool,sprint:bool,stance:Stance,jump:bool) -> bool:
    if not axes.is_finite() or stance<0 or stance>Stance.LOW:return false
    _stick=axes.limit_length()
    _slow=slow
    _sprint=sprint
    _requested=stance
    _jump=_jump or jump
    return true

func look(offset:Vector2):
    if not offset.is_finite() or not camera:return
    rotate_y(-offset.x*sensitivity)
    camera.rotation.x=clampf(camera.rotation.x-offset.y*sensitivity,-1.52,1.52)

func _notification(what:int):
    if what==NOTIFICATION_APPLICATION_FOCUS_OUT:
        _focused=false
        _jump=false
        _use=false
    elif what==NOTIFICATION_APPLICATION_FOCUS_IN:_focused=true

func _unhandled_input(event:InputEvent):
    if not local_input or not _focused or not camera or not camera.is_current():return
    if event is InputEventMouseMotion and Input.mouse_mode==Input.MOUSE_MODE_CAPTURED:look(event.screen_relative)
    if event is InputEventKey and event.pressed and not event.echo:
        if event.physical_keycode==KEY_SPACE:_jump=true
        if event.physical_keycode==KEY_F:_use=true

func _poll():
    if not _focused or not camera.is_current() or get_viewport().gui_get_focus_owner():
        drive(Vector2.ZERO,false,false,Stance.STANDING,false)
        _jump=false
        _use=false
        return
    var axes:=Vector2(int(Input.is_physical_key_pressed(KEY_D))-int(Input.is_physical_key_pressed(KEY_A)),
        int(Input.is_physical_key_pressed(KEY_W))-int(Input.is_physical_key_pressed(KEY_S)))
    var slow:=Input.is_key_pressed(KEY_SHIFT)
    var stance:=Stance.STANDING
    if Input.is_key_pressed(KEY_CTRL):stance=Stance.LOW if slow else Stance.CROUCHED
    drive(axes,slow,Input.is_physical_key_pressed(KEY_X),stance,false)

func get_stance() -> Stance:return _stance
func is_sprinting() -> bool:return _sprinting
func is_waiting() -> bool:return _waiting

func _apply_shape(stance:Stance):
    var size:=_sizes[stance]
    _capsule.radius=size.x
    _capsule.height=size.y
    _shape.position.y=size.y*.5
    if _stance!=stance:
        _stance=stance
        stance_changed.emit(stance)

func _posture():
    var size:=_sizes[_requested]
    if _stance==_requested and is_equal_approx(size.x,_capsule.radius) and is_equal_approx(size.y,_capsule.height):return
    if size.y>_capsule.height or size.x>_capsule.radius:
        var check:=PhysicsShapeQueryParameters3D.new()
        var shape:=CapsuleShape3D.new()
        shape.radius=size.x
        shape.height=size.y-.01
        check.shape=shape
        check.transform=global_transform.translated_local(Vector3.UP*(size.y+.01)*.5)
        check.exclude=[get_rid()]
        check.collision_mask=collision_mask
        if not get_world_3d().direct_space_state.intersect_shape(check,1).is_empty():return
    _apply_shape(_requested)

func request_use():
    _use=true

func _interact():
    var reach:=inventory.reach if inventory else 2.0
    var from:=camera.global_position
    var query:=PhysicsRayQueryParameters3D.create(from,from-camera.global_basis.z*reach,interaction_mask,[get_rid()])
    var hit:=get_world_3d().direct_space_state.intersect_ray(query)
    if hit.is_empty():return
    var object:=hit.collider as Node
    while object and not object.has_meta(&"gamma_spawn_id"):object=object.get_parent()
    if not object:object=hit.collider as Node
    if not object:return
    if inventory and inventory.layer and object.has_meta(&"gamma_spawn_id"):
        var id:=int(object.get_meta(&"gamma_spawn_id"))
        if inventory.layer.get_object(id)==object and inventory.pickup(id):return
    used_object.emit(object,hit.position)

func _limits():
    if not actor_condition:return
    var power:=actor_condition.power
    _spent=power<(_rates.cant_walk_power_end if _spent else _rates.cant_walk_power_begin)
    _exhausted=power<(_rates.cant_sprint_power_end if _exhausted else _rates.cant_sprint_power_begin)
    _limping=power<(_rates.limping_power_end if _limping else _rates.limping_power_begin) or \
        actor_condition.health<(_rates.limping_health_end if _limping else _rates.limping_health_begin)

func _cost(dt:float,walking:bool,running:bool,jumping:bool):
    var load_ratio:=_weight_ratio if inventory else 0.0
    var rate:float=_rates.stand_power
    if walking:
        rate=_rates.walk_power+_rates.walk_weight_power*load_ratio*(_rates.overweight_walk_k if load_ratio>1 else 1.0)
        rate*=_rates.sprint_k if _sprinting else (_rates.accel_k if running else 1.0)
    var cost:=rate*dt
    if jumping:cost+=_rates.jump_power+_rates.jump_weight_power*load_ratio*(_rates.overweight_jump_k if load_ratio>1 else 1.0)
    actor_condition.exert(dt,cost,_rates.satiety_v,_rates.satiety_power_v,_rates.satiety_health_v,_rates.satiety_critical)

func _covered(point:Vector3) -> bool:
    if level:
        var window:=level.get_level_collision()
        if not window or not window.covers_point(point):return false
    elif collision_window and not collision_window.covers_point(point):return false
    return not _world or _world.is_space_ready(point)

func _physics_process(delta:float):
    if local_input:_poll()
    var jump:=_jump
    var use:=_use
    _jump=false
    _use=false
    var waiting:=not _covered(global_position) or not _covered(global_position+velocity*delta)
    if waiting!=_waiting:
        _waiting=waiting
        waiting_for_collision.emit(waiting)
    if waiting:
        _sprinting=false
        return
    if actor_condition and actor_condition.automatic:
        actor_condition.advance_wounds(delta,_rates.bleeding_v,_rates.wound_incarnation_v)
    var alive:=not actor_condition or actor_condition.health>0
    if alive:_posture()
    _limits()
    if inventory and (_walk_limit!=inventory.walk_limit or _carry_limit!=inventory.carry_limit or
            (actor_condition and _bonus!=actor_condition.boost_value("boost_max_weight"))):_weigh()
    var mobile:=alive and not _spent and (not inventory or not _over_limit)
    var standing:=_stance==Stance.STANDING
    var running:=mobile and not _slow and not _limping
    _sprinting=standing and running and _sprint and _stick.y>0 and not _exhausted
    var speed:=walk_speed
    if _stick.y<0:speed*=_motion.run_back_coef if running else _motion.walk_back_coef
    elif running:speed*=_motion.run_coef
    if not standing:speed*=_motion.crouch_coef
    elif _stick.x!=0:speed*=_motion.run_strafe_coef if running else _motion.walk_strafe_coef
    if _sprinting:speed*=_motion.sprint_koef
    var target:=global_basis*Vector3(_stick.x,0,-_stick.y)*speed if mobile else Vector3.ZERO
    var grounded:=is_supported()
    jump=jump and mobile and standing and grounded and not _limping
    var accel:float=_motion.walk_accel*(1.0 if grounded else _motion.air_control_param)
    var origin:=global_position
    if not advance_motion(target,accel,_motion.jump_speed if jump else 0.0,step_height):return
    if not grounded and is_supported():landed.emit(maxf(0,-get_incoming_velocity().y))
    if jump:jumped.emit()
    if alive and metabolism and actor_condition:
        var walking:=grounded and not target.is_zero_approx() and (global_position-origin).slide(Vector3.UP).length_squared()>1e-9
        _cost(delta,walking,running,jump)
    camera.position.y=move_toward(camera.position.y,_capsule.height*_motion.camera_height_factor,delta*4)
    if use and alive:_interact()

func _contact(speed:float,point:Vector3,normal:Vector3):
    impact.emit(speed,apply_impact(speed),point,normal)

## Closing speed along the contact normal, in metres per second.
func apply_impact(speed:float) -> float:
    if not is_finite(speed) or not actor_condition or actor_condition.health<=0 or _motion.is_empty():return 0
    var low:float=_motion.ph_crash_speed_min
    var high:float=_motion.ph_crash_speed_max
    if speed<=low or high<=low or damage_scale<=0:return 0
    var hit:=clampf((speed-low)/(high-low)*damage_scale*_motion.ph_collision_damage_factor,0,1)
    var immunity:=1.0
    if inventory:
        var config:=inventory.settings()
        if config:
            var key:=immunity_section if not immunity_section.is_empty() else config.get_text(section,"immunities_sect")
            if not key.is_empty():
                var factor:=config.get_text(key,"strike_immunity")
                if factor.is_valid_float():immunity=float(factor)
        hit=inventory.absorb_strike(hit)
    return actor_condition.take_strike(hit,immunity,_rates.health_hit_part,_rates.power_hit_part)

func gamma_projectile_hit(event:Dictionary) -> float:
    if not actor_condition:return 0
    return actor_condition.take_round(event,inventory,section,immunity_section)

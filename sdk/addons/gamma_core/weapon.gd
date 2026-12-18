extends Node
class_name GammaWeapon

## Inventory supplies the equipped item and its settings. The world owns
## rounds after launch, including when this node is removed by streaming.
@export var inventory:GammaInventory
@export var shooter:CollisionObject3D
@export var muzzle:Node3D
@export var aim:Node3D
@export_flags_3d_physics var collision_mask:=1
@export_range(0,32) var active_slot:=2
## 0 uses the last fire mode in the weapon section. -1 means automatic.
@export_range(-1,64) var fire_mode:=0
@export_enum("Master","Veteran","Stalker","Novice") var difficulty:=3
@export_range(0,15,.05,"suffix:s") var reload_seconds:=1.6
@export var local_input:=false
@export_range(0,4,.01) var spread_scale:=1.0
@export var random_seed:=0
@export_group("Animation")
@export var model:GammaSkeletalModel3D
@export_range(0,63) var motion_bank:=0
@export var idle_clip:String
@export var shot_clip:String
@export var reload_clip:String
## Commit the transfer on a normalized frame of the reload animation.
## A value below zero uses the ordinary reload timer.
@export_range(-1,1,.01) var reload_fraction:=-1.0
signal weapon_ready
signal discharged(id:int,salvo:int,pellets:int,origin:Vector3)
signal misfired(id:int)
signal empty(id:int)
signal reload_started(id:int)
signal reload_finished(id:int,rounds:int)
signal reload_cancelled(id:int)

var _world:GammaWorld3D
var _rng:=RandomNumberGenerator.new()
var _held:=false
var _first:=false
var _burst:=0
var _cooldown:=0.0
var _reload_id:=-1
var _reload_time:=0.0
var _reload_motion:=&""
var _ammo:=""
var _locked:=-1
var _processing_shot:=false

func _ready():
    _world=GammaWorld3D.find_world(self)
    if not shooter:shooter=get_parent() as CollisionObject3D
    if shooter is GammaPlayer3D:
        if not inventory:inventory=shooter.inventory
        if not aim:
            if shooter.camera:aim=shooter.camera
            else:shooter.player_ready.connect(_use_camera,CONNECT_ONE_SHOT)
    if random_seed!=0:_rng.seed=random_seed
    else:_rng.randomize()
    if model:
        model.model_ready.connect(_model_ready)
        if model.get_player():_model_ready()
    weapon_ready.emit()

func _use_camera():
    if not aim and is_instance_valid(shooter):aim=shooter.get("camera") as Camera3D

func _unhandled_input(event:InputEvent):
    if not local_input or not is_instance_valid(aim) or (aim is Camera3D and not aim.is_current()):return
    if event is InputEventMouseButton and event.button_index==MOUSE_BUTTON_LEFT:
        trigger(event.pressed)
    if event is InputEventKey and event.pressed and not event.echo:
        match event.physical_keycode:
            KEY_R:request_reload()
            KEY_2:configure_weapon(1,0)
            KEY_3:configure_weapon(2,0)
            KEY_V:cycle_mode()

func _notification(what:int):
    if what==NOTIFICATION_APPLICATION_FOCUS_OUT and local_input:
        _held=false
        _burst=0

func equipped_id() -> int:
    return inventory.slot_item(active_slot) if is_instance_valid(inventory) else -1

func _modes(section:String) -> PackedInt32Array:
    var modes:=PackedInt32Array()
    for entry in inventory.settings().get_text(section,"fire_modes").split(",",false):
        var value:=entry.to_int()
        if value==-1 or (value>0 and value<=64):modes.append(value)
    if modes.is_empty():modes.append(1)
    return modes

func configure_weapon(slot:int,mode:int) -> bool:
    if slot==-1:slot=active_slot
    if slot<0 or slot>32 or mode< -1 or mode>64 or _processing_shot:return false
    var id:=inventory.slot_item(slot) if inventory else -1
    if id>=0:
        var item:=inventory.get_item(id)
        if not item.capacity or (mode!=0 and not _modes(item.section).has(mode)):return false
    cancel_reload()
    _held=false
    _burst=0
    active_slot=slot
    fire_mode=mode
    return true

func cycle_mode() -> bool:
    var id:=equipped_id()
    if id<0:return false
    var modes:=_modes(inventory.get_item(id).section)
    var index:=modes.find(fire_mode)
    return configure_weapon(active_slot,modes[(index+1)%modes.size()])

func _usable() -> bool:
    if not is_instance_valid(inventory) or not is_instance_valid(_world):return false
    if not is_instance_valid(shooter) or not shooter.is_inside_tree() or shooter.is_queued_for_deletion():return false
    if inventory.holder and inventory.holder!=shooter:return false
    if inventory.actor_condition and inventory.actor_condition.health<=0:return false
    return not shooter.has_method("is_waiting") or not shooter.call("is_waiting")

func trigger(pressed:bool) -> bool:
    if not pressed:
        _held=false
        if _burst<0:_burst=1 if _first else 0
        return true
    if _processing_shot or _held or _burst or _reload_id>=0 or not _usable():return false
    var id:=equipped_id()
    if id<0:return false
    var item:=inventory.get_item(id)
    if not item.capacity or item.get("jammed",false):return false
    var modes:=_modes(item.section)
    if fire_mode!=0 and not modes.has(fire_mode):return false
    _first=true
    _locked=id
    _held=true
    _burst=modes[-1] if not fire_mode else fire_mode
    return true

func request_reload(ammo_section:String="") -> bool:
    if _processing_shot or _reload_id>=0 or not _usable():return false
    var id:=equipped_id()
    if id<0:return false
    var item:=inventory.get_item(id)
    if not item.capacity:return false
    if not ammo_section.is_empty():
        var kind:int=item.ammo_classes.find(ammo_section)
        if kind<0 or (item.rounds>0 and item.ammo_type!=kind):return false
    if not item.get("jammed",false):
        if item.rounds>=item.capacity:return false
        var section:String=ammo_section if not ammo_section.is_empty() else item.ammo_classes[item.ammo_type]
        if not inventory.has_supply(section):return false
    _held=false
    _burst=0
    _reload_id=id
    _ammo=ammo_section
    _reload_time=reload_seconds
    _reload_motion=&""
    if _motion(reload_clip,false) and reload_fraction>=0:
        _reload_motion=model.get_player().assigned_animation
    reload_started.emit(id)
    return true

func cancel_reload():
    if _reload_id<0:return
    var id:=_reload_id
    _reload_id=-1
    _reload_motion=&""
    _motion(idle_clip,true)
    reload_cancelled.emit(id)

## Animation events and the fallback clock use the same guarded commit.
func finish_reload() -> bool:
    if _reload_id<0:return false
    if not _usable() or equipped_id()!=_reload_id:
        cancel_reload()
        return false
    var id:=_reload_id
    _reload_id=-1
    _reload_motion=&""
    inventory.clear_misfire(id)
    var moved:=inventory.reload_weapon(id,_ammo)
    reload_finished.emit(id,moved)
    return true

func _physics_process(delta:float):
    if local_input and (_held or _burst):
        if not Input.is_mouse_button_pressed(MOUSE_BUTTON_LEFT):trigger(false)
        if (aim is Camera3D and not aim.is_current()) or get_viewport().gui_get_focus_owner():
            _held=false
            _burst=0
    if _reload_id>=0:
        if not _usable() or _reload_id!=equipped_id():cancel_reload()
        elif not _reload_motion.is_empty():
            var player:=model.get_player() if is_instance_valid(model) else null
            if not player or player.assigned_animation!=_reload_motion:cancel_reload()
            elif player.current_animation_position>=player.current_animation_length*reload_fraction:finish_reload()
        else:
            _reload_time-=delta
            if _reload_time<=0:finish_reload()
    if _cooldown>0:_cooldown-=delta
    if not _burst:
        _cooldown=maxf(0,_cooldown)
        return
    if not _usable() or equipped_id()!=_locked or not is_instance_valid(aim) or not aim.is_inside_tree():
        _held=false
        _burst=0
        return
    for i in 8:
        if _cooldown>0 or not _burst:break
        _processing_shot=true
        var fired:=_shoot()
        _processing_shot=false
        if not fired:
            _burst=0
            break
        if _burst>0:_burst-=1

func _misfire_chance(gun:Dictionary,condition:float) -> float:
    var start:=float(gun.get("misfire_start_condition",0))
    var end:=float(gun.get("misfire_end_condition",0))
    if condition>=start:return 0
    var a:=float(gun.get("misfire_start_prob",0))
    var b:=float(gun.get("misfire_end_prob",0))
    return clampf(lerpf(a,b,clampf((start-condition)/maxf(.001,start-end),0,1)),0,.99)

func _shoot() -> bool:
    var id:=equipped_id()
    if id!=_locked or not _usable():return false
    var item:=inventory.get_item(id)
    if not item.rounds:
        empty.emit(id)
        return false
    var settings:=inventory.settings()
    var gun:=settings.get_fields(item.section)
    var section:String=item.ammo_classes[item.ammo_type]
    var ammo:=settings.get_fields(section)
    var manager:=settings.get_fields("bullet_manager")
    var rpm:=float(gun.get("rpm",0))
    var speed:=float(gun.get("bullet_speed",0))
    var pellets:=int(ammo.get("buck_shot",1))
    var powers:=str(gun.get("hit_power","")).split_floats(",",false)
    if not is_finite(rpm) or rpm<=0 or speed<=0 or pellets<1 or pellets>64 or powers.is_empty():return false
    if _rng.randf()<_misfire_chance(gun,item.condition):
        if inventory.mark_misfire(id):misfired.emit(id)
        return false
    var profile:={"weapon":id,"ammo":section,"mask":collision_mask,
        "gravity":float(manager.get("gravity_const",9.81)),
        "minimum":float(manager.get("min_bullet_speed",0)),
        "range":float(gun.get("fire_distance",0))*float(ammo.get("k_dist",1)),
        "drag":float(gun.get("air_resistance_factor",1))*float(ammo.get("k_air_resistance",0)),
        "power":powers[difficulty if difficulty<powers.size() else 0]*float(ammo.get("k_hit",1)),
        "pierce":float(ammo.get("k_ap",0)),
        "impulse":float(gun.get("hit_impulse",0))*float(ammo.get("k_impulse",1))}
    var origin:=muzzle.global_position if is_instance_valid(muzzle) else aim.global_position
    var basis:=aim.global_basis.orthonormalized()
    # Reject a muzzle protruding through cover. The ray starts at the camera
    # so a wall between the two transforms still blocks a shot.
    if is_instance_valid(muzzle) and not origin.is_equal_approx(aim.global_position):
        var check:=PhysicsRayQueryParameters3D.create(aim.global_position,origin,collision_mask,[shooter.get_rid()])
        check.hit_from_inside=true
        if not aim.get_world_3d().direct_space_state.intersect_ray(check).is_empty():origin=aim.global_position
    var cone:=deg_to_rad(float(gun.get("fire_dispersion_base",0))*float(ammo.get("k_disp",1))*spread_scale)
    var velocities:=PackedVector3Array()
    for pellet in pellets:
        var turn:=_rng.randf()*TAU
        var angle:=sqrt(_rng.randf())*cone
        var side:=basis.x*cos(turn)+basis.y*sin(turn)
        velocities.append((side*sin(angle)-basis.z*cos(angle))*speed)
    profile.queue_shot=not _first
    var salvo:=inventory.fire_round(id,_world,shooter,origin,velocities,profile)
    if salvo<=0:return false
    _first=false
    _cooldown+=60.0/rpm
    _motion(shot_clip,false)
    discharged.emit(id,salvo,pellets,origin)
    return true

func _model_ready():
    var player:=model.get_player()
    if not player.animation_finished.is_connected(_finished):player.animation_finished.connect(_finished)
    _motion(idle_clip,true)

func _motion(clip:String,repeat:bool) -> bool:
    if clip.is_empty() or not is_instance_valid(model) or not model.get_player():return false
    return model.select_clip(clip,motion_bank,repeat,true)

func _finished(key:StringName):
    if not is_instance_valid(model) or not model.get_player():return
    if _reload_id>=0 and key==_reload_motion:finish_reload()
    var animation:=model.get_player().get_animation(key)
    if animation and animation.get_meta("gamma_clip","") in [shot_clip.to_lower(),reload_clip.to_lower()]:
        _motion(idle_clip,true)

extends Node
class_name GammaActorCondition

## Normalised actor values. Advance explicitly for server or offline time.
@export var automatic:=true
@export_range(0,1,.001) var health:=1.0
@export_range(0,1,.001) var power:=1.0
@export_range(0,1,.001) var satiety:=1.0
@export_range(0,1,.001) var radiation:=0.0
@export_range(0,1,.001) var bleeding:=0.0
@export_range(0,1,.001) var thirst:=0.0
@export_range(0,1,.001) var psy_health:=1.0
@export_range(0,1,.001) var alcohol:=0.0
signal changed
signal boost_started(key:String,value:float,seconds:float)
signal boost_ended(key:String)
signal weight_bonus_changed(kilograms:float)
signal died

const VALUES:=["health","power","satiety","radiation","bleeding","thirst","psy_health","alcohol"]
const IMMEDIATE:={"eat_health":"health","eat_power":"power","eat_satiety":"satiety","eat_radiation":"radiation",
    "eat_thirst":"thirst","eat_alcohol":"alcohol","eat_psy_health":"psy_health"}
const RATES:={"boost_health_restore":"health","boost_power_restore":"power","boost_radiation_restore":"radiation",
    "boost_bleeding_restore":"bleeding","boost_satiety_restore":"satiety"}
var _boosts:Dictionary={}
var _pending:Dictionary={}
var _updating:=false

func boost_value(key:String) -> float:
    return _boosts[key].value if _boosts.has(key) else 0.0

func seconds_left(key:String) -> float:
    return _boosts[key].seconds if _boosts.has(key) else 0.0

func _add(key:String,value:float):
    set(key,clampf(float(get(key))+value,0,1))

func _apply(effects:Dictionary,fraction:float):
    for key in IMMEDIATE:
        if effects.has(key):_add(IMMEDIATE[key],effects[key]*fraction)
    if effects.has("wounds_heal_perc"):
        _add("bleeding",-clampf(effects.wounds_heal_perc,0,1)*fraction)

func _publish(previous:float,alive:bool):
    var kg:=boost_value("boost_max_weight")
    if previous!=kg:weight_bonus_changed.emit(kg)
    if alive and health<=0:died.emit()
    changed.emit()
    _updating=false

func _numeric(effects:Dictionary) -> bool:
    for key in effects:
        if not key is String or not (effects[key] is float or effects[key] is int) or not is_finite(effects[key]):return false
    return true

func apply_effects(effects:Dictionary) -> bool:
    if _updating or health<=0 or not _pending.is_empty() or not _numeric(effects):return false
    _updating=true
    var previous:=boost_value("boost_max_weight")
    var duration:=float(effects.get("apply_time_sec",0))
    if duration>0:
        _pending={"seconds":duration,"duration":duration,"effects":effects.duplicate()}
    else:_apply(effects,1.0)
    # Reusing a booster replaces the previous effect of the same type.
    var seconds:=float(effects.get("boost_time",0))
    if seconds>0:
        for key in effects:
            if not key.begins_with("boost_") or key=="boost_time" or effects[key]==0:continue
            var value:=float(effects[key])
            _boosts[key]={"value":value,"seconds":seconds}
            boost_started.emit(key,value,seconds)
    _publish(previous,true)
    return true

func advance(seconds:float) -> bool:
    if _updating or not is_finite(seconds) or seconds<=0:return false
    if health<=0 or (_pending.is_empty() and _boosts.is_empty()):return true
    _updating=true
    var previous:=boost_value("boost_max_weight")
    if not _pending.is_empty():
        var step:=minf(seconds,_pending.seconds)
        _apply(_pending.effects,step/_pending.duration)
        _pending.seconds-=step
        if _pending.seconds<=0:_pending.clear()
    for key in _boosts.keys():
        var effect:Dictionary=_boosts[key]
        var step:=minf(seconds,effect.seconds)
        if RATES.has(key):
            var sign_value:float=-1.0 if RATES[key] in ["radiation","bleeding"] else 1.0
            _add(RATES[key],sign_value*effect.value*step)
        effect.seconds-=step
        if effect.seconds<=0:
            _boosts.erase(key)
            boost_ended.emit(key)
    _publish(previous,true)
    return true

func _physics_process(delta:float):
    if automatic:advance(delta)

func capture_state() -> Dictionary:
    var data:={"version":1,"boosts":_boosts.duplicate(true),"pending":_pending.duplicate(true)}
    for key in VALUES:data[key]=get(key)
    return data

func restore_state(data:Dictionary) -> bool:
    if _updating or data.get("version")!=1 or not data.get("boosts") is Dictionary or not data.get("pending") is Dictionary:return false
    for key in VALUES:
        if not data.get(key) is float or not is_finite(data[key]) or data[key]<0 or data[key]>1:return false
    for key in data.boosts:
        var effect:Variant=data.boosts[key]
        if not key is String or not key.begins_with("boost_") or not effect is Dictionary:return false
        if not effect.get("seconds") is float or not effect.get("value") is float or not _numeric(effect) or effect.seconds<=0:return false
    var pending:Dictionary=data.pending
    if not pending.is_empty():
        if not pending.get("seconds") is float or not pending.get("duration") is float:return false
        if not is_finite(pending.seconds) or not is_finite(pending.duration) or pending.seconds<=0 or pending.seconds>pending.duration:return false
        if not pending.get("effects") is Dictionary or not _numeric(pending.effects):return false
    _updating=true
    var previous:=boost_value("boost_max_weight")
    for key in VALUES:set(key,data[key])
    _boosts=data.boosts.duplicate(true)
    _pending=pending.duplicate(true)
    _publish(previous,false)
    return true

## Motion consumes power independently of timed inventory effects.
func exert(seconds:float,cost:float,hunger_rate:float,restore_rate:float,health_rate:float,critical:float) -> bool:
    if _updating or health<=0 or seconds<=0 or not is_finite(seconds) or not is_finite(cost):return false
    if not is_finite(hunger_rate) or not is_finite(restore_rate) or not is_finite(health_rate) or not is_finite(critical):return false
    _updating=true
    var hunger:=clampf(critical,.001,.999)
    satiety=clampf(satiety-hunger_rate*seconds,0,1)
    var balance:=(satiety-hunger)/((1.0-hunger) if satiety>=hunger else hunger)
    _add("health",health_rate*balance*seconds)
    _add("power",restore_rate*satiety*seconds-cost)
    _publish(boost_value("boost_max_weight"),true)
    return true

## Blunt impacts reduce health and stamina without opening a bleeding wound.
func take_strike(strength:float,immunity:float=1.0,health_part:float=1.0,power_part:float=.1) -> float:
    if _updating or health<=0 or strength<=0 or not is_finite(strength) or not is_finite(immunity):return 0
    if not is_finite(health_part) or not is_finite(power_part) or health_part<0 or power_part<0:return 0
    var hit:=strength*maxf(0,immunity-boost_value("boost_strike_immunity"))
    if hit<=0:return 0
    _updating=true
    var before:=health
    _add("health",-hit*health_part)
    _add("power",-hit*power_part)
    _publish(boost_value("boost_max_weight"),true)
    return before-health

## A shape can declare an exact gamma_bone. A single capsule can only
## identify broad height bands and the side of the body.
static func hit_bone(event:Dictionary) -> String:
    var collider:=event.get("collider") as CollisionObject3D
    if not is_instance_valid(collider) or int(event.get("shape",-1))<0:return "default"
    var owner_id:=collider.shape_find_owner(event.shape)
    var part:=collider.shape_owner_get_owner(owner_id) as Node
    if not part:return "default"
    if part.has_meta(&"gamma_bone"):return str(part.get_meta(&"gamma_bone"))
    if part is CollisionShape3D and part.shape is CapsuleShape3D:
        var p:Vector3=part.to_local(event.position)
        var height:float=p.y/(part.shape as CapsuleShape3D).height+.5
        if height>=.86:return "bip01_head"
        if height>=.56:return "bip01_spine2"
        if height>=.44:return "bip01_pelvis"
        return ("bip01_l_" if p.x<0 else "bip01_r_")+("thigh" if height>.24 else "calf")
    return "default"

static func wound_profile(settings:GammaSettings,section:String,bone:String,immunity:String="") -> Dictionary:
    var stats:={"immunity":1.0,"health":1.0,"power":.1,"wound":1.0,"loss":.002,"healing":.0003}
    if not settings:return stats
    var cfg:=settings.get_fields(section)
    if immunity.is_empty():immunity=str(cfg.get("immunities_sect",""))
    if not immunity.is_empty():
        stats.immunity=float(settings.get_fields(immunity).get("fire_wound_immunity",1.0))
    if cfg.has("condition_sect"):
        var rates:=settings.get_fields(cfg.condition_sect)
        stats.health=float(rates.get("health_hit_part",1))
        stats.power=float(rates.get("power_hit_part",.1))
        stats.loss=maxf(0,float(rates.get("bleeding_v",0)))
        stats.healing=maxf(0,float(rates.get("wound_incarnation_v",0)))
    if cfg.has("damage"):
        var bones:=settings.get_fields(cfg.damage)
        var scale:=str(bones.get(bone,bones.get("default",""))).split_floats(",")
        if not scale.is_empty():stats.health*=maxf(0,scale[0])
        if scale.size()>2:stats.wound=maxf(0,scale[2])
    return stats

func take_round(event:Dictionary,bag:GammaInventory,section:String,immunity:String="") -> float:
    if health<=0 or _updating:return 0
    var force:=float(event.get("power",0))
    var pierce:=float(event.get("pierce",0))
    if not is_finite(force) or not is_finite(pierce) or force<=0 or pierce<0:return 0
    var bone:=hit_bone(event)
    event.bone=bone
    var stats:=wound_profile(bag.settings() if bag else null,section,bone,immunity)
    _updating=true
    var hit:=bag.absorb_round(force,pierce,bone) if bag else {"power":force,"wound":true}
    var damage:float=hit.power*maxf(0,stats.immunity-boost_value("boost_fire_wound_immunity"))
    var before:=health
    _add("health",-damage*stats.health)
    _add("power",-damage*stats.power)
    if hit.wound:_add("bleeding",damage*stats.wound)
    _publish(boost_value("boost_max_weight"),true)
    return before-health

## Integrate a linearly closing wound, including partial ticks to closure.
static func blood_loss(amount:float,seconds:float,rate:float,healing:float) -> float:
    var dt:=minf(seconds,amount/healing) if healing>0 else seconds
    return maxf(0,rate*dt*(amount-.5*healing*dt))

func advance_wounds(seconds:float,rate:float,healing:float):
    if _updating or health<=0 or bleeding<=0 or seconds<=0 or rate<0 or healing<0:return
    if not is_finite(seconds) or not is_finite(rate) or not is_finite(healing):return
    _updating=true
    _add("health",-blood_loss(bleeding,seconds,rate,healing))
    _add("bleeding",-healing*seconds)
    _publish(boost_value("boost_max_weight"),true)

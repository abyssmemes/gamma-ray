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

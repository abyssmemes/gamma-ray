extends Node
class_name GammaInventory

## Inventory for a GRE character. Items placed in a level keep their spawn ID.
## IDs from 65536 upwards are authored supplies without a world placement.
@export var layer:GammaSpawnLayer3D
@export var holder:Node3D
@export var actor_condition:GammaActorCondition
## Set a unique stable key on inventories that must survive a change in scene hierarchy.
@export var inventory_key:String
@export var owner_section:="actor"
@export var player:=true
@export_range(0.05,10.0,0.05,"suffix:m") var reach:=2.0
@export_range(-1.0,5000.0,0.1,"suffix:kg") var carry_limit:=-1.0
@export_range(-1.0,5000.0,0.1,"suffix:kg") var walk_limit:=-1.0
@export_range(0,32) var base_belt_slots:=0
@export_dir var config_directory:String
@export var legacy_cyrillic:=false

signal inventory_ready
signal changed
signal picked_up(id:int,section:String)
signal dropped(id:int,section:String)
signal used(id:int,section:String,effects:Dictionary)
signal load_changed(weight:float,overloaded:bool,can_walk:bool)
signal fired(id:int,ammo:String,rounds_left:int)

var _settings:GammaSettings
var _items:Dictionary={}
var _categories:Dictionary={}
var _guid:=""
var _busy:=false
var _next_id:=65536

func _ready():
    if actor_condition:actor_condition.weight_bonus_changed.connect(_bonus_changed)
    if is_instance_valid(layer) and is_instance_valid(layer.routes):
        layer.routes.graph_loaded.connect(_world_ready)
        if not layer.routes.graph:return
    _announce.call_deferred()

func _bonus_changed(_kg:float):
    if not _busy:_notify()

func _world_ready(_vertices:int,_objects:int):
    if not _guid.is_empty():
        _items.clear()
        _guid=""
        _next_id=65536
        _notify()
    _announce.call_deferred()

func _announce():
    if is_inside_tree() and not inventory_ready.get_connections().is_empty() and settings():
        inventory_ready.emit()

func _key() -> String:
    if not inventory_key.is_empty():return inventory_key
    return str(get_path()) if is_inside_tree() else ""

func configure(settings:GammaSettings) -> bool:
    if _busy or not _items.is_empty() or not settings or settings.source_count()==0:return false
    _settings=settings
    _categories.clear()
    _guid=""
    return true

func settings() -> GammaSettings:
    if not _settings:
        if not config_directory.is_empty():
            var config:=GammaSettings.new()
            if not config.load_directory(config_directory,"system.ltx",legacy_cyrillic):return null
            _settings=config
        elif is_instance_valid(layer) and is_instance_valid(layer.routes):
            _settings=layer.routes.game_settings()
    return _settings

func _fields(section:String) -> Dictionary:
    if _categories.has(section):return _categories[section]
    var config:=settings()
    if not config:return {}
    var f:=config.get_fields(section)
    if not f.is_empty():_categories[section]=f
    return f

static func _flag(f:Dictionary,key:String,fallback:bool=false) -> bool:
    return str(f[key]).to_lower() in ["1","true","on","yes"] if f.has(key) else fallback

static func _ammo(f:Dictionary) -> PackedStringArray:
    return str(f.get("ammo_class","")).split(",",false)

static func _box(f:Dictionary) -> int:
    return maxi(0,int(f.get("box_size",0))) if not f.has("ammo_mag_size") else 0

static func _capacity(f:Dictionary) -> int:
    return maxi(0,int(f.get("ammo_mag_size",0))) if f.has("ammo_class") else 0

func _valid(item:Dictionary) -> bool:
    if not item.get("id") is int or item.id<0 or item.id>2147483647 or not item.get("section") is String:return false
    var f:=_fields(item.section)
    if not f.has_all(["class","cost","inv_weight","slot"]) or not _flag(f,"can_take",true):return false
    if not str(f.inv_weight).is_valid_float() or float(f.inv_weight)<0 or not is_finite(float(f.inv_weight)):return false
    if not item.get("condition") is float or not is_finite(item.condition) or item.condition<0 or item.condition>1:return false
    if not item.get("ammo_type") is int or item.ammo_type<0 or item.ammo_type>=maxi(1,_ammo(f).size()):return false
    if not item.get("rounds") is int or item.rounds<0 or item.rounds>maxi(_box(f),_capacity(f)):return false
    if _box(f)>0 and item.rounds==0:return false
    if not item.get("jammed",false) is bool:return false
    if not item.get("addons") is int or item.addons<0 or item.addons>255 or not item.get("upgrades") is PackedStringArray:return false
    if not item.get("portions") is int or item.portions<1 or item.portions>maxi(1,int(f.get("eat_portions_num",1))):return false
    return item.get("place") in ["ruck","slot","belt"]

func _weight(item:Dictionary) -> float:
    var f:=_fields(item.section)
    var kg:=float(f.inv_weight)
    if _box(f)>0:return kg*float(item.rounds)/_box(f)
    if _capacity(f)>0 and item.rounds>0:
        var ammo:=_fields(_ammo(f)[item.ammo_type])
        if _box(ammo)>0:kg+=float(ammo.get("inv_weight",0))*item.rounds/_box(ammo)
    return kg

func total_weight() -> float:
    var kg:=0.0
    for item in _items.values():kg+=_weight(item)
    return kg

func _extra(walking:bool) -> float:
    var value:=actor_condition.boost_value("boost_max_weight") if is_instance_valid(actor_condition) else 0.0
    for item in _items.values():
        var f:=_fields(item.section)
        if item.place=="slot" or (walking and item.place=="belt"):
            value+=float(f.get("additional_inventory_weight" if walking else "additional_inventory_weight2",0))
    return value

func max_weight() -> float:
    var base:=float(_fields(owner_section).get("inv_max_weight",_fields("inventory").get("max_weight",50)))
    return (carry_limit if carry_limit>=0 else base)+_extra(false)

func max_walk_weight() -> float:
    if not player:return max_weight()
    var condition:=str(_fields(owner_section).get("condition_sect","actor_condition"))
    return (walk_limit if walk_limit>=0 else float(_fields(condition).get("max_walk_weight",60)))+_extra(true)

func can_walk() -> bool:
    return total_weight()<=max_walk_weight()+.000001

func overloaded() -> bool:
    return total_weight()>max_weight()+.000001

func item_ids() -> PackedInt32Array:
    var ids:=PackedInt32Array(_items.keys())
    ids.sort()
    return ids

func get_item(id:int) -> Dictionary:
    if not _items.has(id):return {}
    var item:Dictionary=_items[id].duplicate(true)
    var f:=_fields(item.section)
    item.weight=_weight(item)
    item.slot=int(f.slot)
    item.quest=_flag(f,"quest_item")
    item.tradable=not item.quest and _flag(f,"can_trade",true)
    item.cost=int(f.cost)
    if _box(f)>0:item.cost=roundi(float(item.cost)*item.rounds/_box(f))
    item.capacity=_capacity(f)
    item.ammo_classes=_ammo(f)
    item.name_key=f.get("inv_name",item.section)
    return item

func slot_item(slot:int) -> int:
    for item in _items.values():
        if item.place=="slot" and int(_fields(item.section).slot)==slot:return item.id
    return -1

func _legal_places(items:Dictionary) -> bool:
    var slots:={}
    var allowed:=base_belt_slots
    var used_slots:=0
    for item in items.values():
        var f:=_fields(item.section)
        if item.place=="slot":
            var slot:=int(f.slot)
            if slot<0 or slots.has(slot):return false
            slots[slot]=item.id
            allowed+=maxi(0,int(f.get("artefact_count",0)))
        elif item.place=="belt":
            if not player or not _flag(f,"belt"):return false
            used_slots+=1
    return used_slots<=allowed

func _notify():
    var kg:=total_weight()
    load_changed.emit(kg,kg>max_weight()+.000001,kg<=max_walk_weight()+.000001)
    changed.emit()

func _accept(item:Dictionary) -> bool:
    if not _valid(item) or _items.has(item.id):return false
    if not player and total_weight()+_weight(item)>max_weight()+.000001:return false
    var f:=_fields(item.section)
    item.place="ruck"
    if int(f.slot)>=0 and not _flag(f,"default_to_ruck") and slot_item(int(f.slot))==-1:item.place="slot"
    return true

func _in_reach(point:Vector3) -> bool:
    var origin:=holder if is_instance_valid(holder) else get_parent() as Node3D
    return is_instance_valid(origin) and origin.is_inside_tree() and origin.global_position.distance_squared_to(point)<=reach*reach

func pickup(id:int) -> bool:
    if _busy or not is_instance_valid(layer) or not settings():return false
    var object:=layer.get_object(id)
    if not object or not _in_reach(object.global_position):return false
    var guid:=layer.spawn_guid()
    if guid.is_empty() or (not _guid.is_empty() and guid!=_guid):return false
    var item:=layer.item_data(id,_settings)
    if item.is_empty() or item.get("id")!=id:return false
    item.place="ruck"
    if not item.has("portions"):item.portions=maxi(1,int(_fields(item.section).get("eat_portions_num",1)))
    if not _accept(item):return false
    _busy=true
    _items[id]=item
    var record:=layer.take_object(id,_key())
    if record.is_empty():
        _items.erase(id)
        _busy=false
        return false
    _guid=guid
    _busy=false
    picked_up.emit(id,item.section)
    _notify()
    return true

func grant(section:String,condition:float=1.0,rounds:int=-1) -> int:
    if _busy or _next_id>=2147483647 or rounds< -1:return -1
    var f:=_fields(section)
    if f.is_empty():return -1
    var id:=_next_id
    var item:={"id":id,"section":section,"condition":condition,"rounds":_box(f) if rounds<0 else rounds,
        "upgrades":PackedStringArray(),"addons":0,"ammo_type":0,"visual":f.get("visual",""),
        "place":"ruck","portions":maxi(1,int(f.get("eat_portions_num",1)))}
    if not _accept(item):return -1
    _items[id]=item
    _next_id+=1
    _notify()
    return id

func move_item(id:int,place:String) -> bool:
    if _busy or not _items.has(id) or place not in ["slot","belt","ruck"]:return false
    var old:String=_items[id].place
    _items[id].place=place
    if not _legal_places(_items):
        _items[id].place=old
        return false
    _notify()
    return true

func drop(id:int,point:Vector3) -> bool:
    if _busy or not _items.has(id) or id>=65536 or not is_instance_valid(layer) or not _in_reach(point):return false
    if _guid!=layer.spawn_guid() or get_item(id).quest:return false
    var item:Dictionary=_items[id]
    var others:=_items.duplicate()
    others.erase(id)
    if not _legal_places(others) or not layer.return_item(item,point,_key()):return false
    _items.erase(id)
    dropped.emit(id,item.section)
    _notify()
    return true

## A magazine holds one cartridge type. Empty packages are removed only
## after the rounds have been credited to the weapon.
func reload_weapon(id:int,ammo_section:String="") -> int:
    if _busy or not _items.has(id):return 0
    var gun:Dictionary=_items[id]
    var f:=_fields(gun.section)
    var classes:=_ammo(f)
    var room:int=_capacity(f)-gun.rounds
    if room<=0 or classes.is_empty():return 0
    var kind:int=gun.ammo_type if ammo_section.is_empty() else classes.find(ammo_section)
    if kind<0 or (gun.rounds>0 and kind!=gun.ammo_type):return 0
    var moved:=0
    for box_id in item_ids():
        var box:Dictionary=_items[box_id]
        if box.section!=classes[kind] or _box(_fields(box.section))<=0:continue
        var count:=mini(room,box.rounds)
        gun.rounds+=count
        gun.ammo_type=kind
        box.rounds-=count
        moved+=count
        room-=count
        if box.rounds==0:_consume_record(box_id)
        if room==0:break
    if moved:_notify()
    return moved

func unload_weapon(id:int) -> int:
    if _busy or not _items.has(id):return 0
    var gun:Dictionary=_items[id]
    var f:=_fields(gun.section)
    if not _capacity(f) or not gun.rounds:return 0
    var klass:=_ammo(f)[gun.ammo_type]
    var ammo:=_fields(klass)
    var capacity:=_box(ammo)
    var count:int=gun.rounds
    if capacity<=0 or _next_id+count>=2147483647:return 0
    var template:={"id":_next_id,"section":klass,"condition":1.0,"rounds":1,"upgrades":PackedStringArray(),
        "addons":0,"ammo_type":0,"visual":ammo.get("visual",""),"place":"ruck","portions":1}
    if not _valid(template):return 0
    for box_id in item_ids():
        var box:Dictionary=_items[box_id]
        if box.section!=klass:continue
        var moved:=mini(capacity-box.rounds,gun.rounds)
        box.rounds+=moved
        gun.rounds-=moved
        if not gun.rounds:break
    while gun.rounds>0:
        var box:=template.duplicate(true)
        box.id=_next_id
        box.rounds=mini(capacity,gun.rounds)
        _items[_next_id]=box
        _next_id+=1
        gun.rounds-=box.rounds
    _notify()
    return count

## Magazine accounting only. The weapon controller owns cadence and hits.
func spend_round(id:int) -> bool:
    if _busy or not _items.has(id):return false
    var gun:Dictionary=_items[id]
    var f:=_fields(gun.section)
    if gun.place!="slot" or not gun.rounds or gun.get("jammed",false) or _capacity(f)<=0:return false
    _consume_round(id,gun,f)
    return true

func _consume_round(id:int,gun:Dictionary,f:Dictionary,queue_shot:bool=false):
    var section:=_ammo(f)[gun.ammo_type]
    var impair:=maxf(0,float(_fields(section).get("impair",1)))
    gun.rounds-=1
    var wear:=float(f.get("condition_shot_dec",0.0))
    if queue_shot:wear=float(f.get("condition_queue_shot_dec",wear))
    gun.condition=clampf(gun.condition-wear*impair,0.0,1.0)
    fired.emit(id,section,gun.rounds)
    _notify()

func has_supply(section:String) -> bool:
    for item in _items.values():
        if item.section==section and item.rounds>0 and _box(_fields(section))>0:return true
    return false

func mark_misfire(id:int) -> bool:
    if _busy or not _items.has(id):return false
    var gun:Dictionary=_items[id]
    if gun.place!="slot" or _capacity(_fields(gun.section))<=0 or not gun.rounds:return false
    gun.jammed=true
    _notify()
    return true

func clear_misfire(id:int) -> bool:
    if _busy or not _items.has(id) or not _items[id].get("jammed",false):return false
    _items[id].erase("jammed")
    _notify()
    return true

## Admit a whole shot before removing a round. A full pool consumes nothing.
func fire_round(id:int,world:GammaWorld3D,shooter:CollisionObject3D,origin:Vector3,velocities:PackedVector3Array,profile:Dictionary) -> int:
    if _busy or not _items.has(id) or not is_instance_valid(world) or not is_instance_valid(shooter):return 0
    var gun:Dictionary=_items[id]
    var fields:=_fields(gun.section)
    if gun.place!="slot" or not gun.rounds or gun.get("jammed",false) or _capacity(fields)<=0:return 0
    if profile.get("weapon")!=id or profile.get("ammo")!=_ammo(fields)[gun.ammo_type]:return 0
    _busy=true
    var salvo:=world.launch_round(origin,velocities,profile,shooter)
    if salvo>0:_consume_round(id,gun,fields,profile.get("queue_shot",false))
    _busy=false
    return salvo

func use_item(id:int) -> Dictionary:
    if _busy or not _items.has(id):return {}
    var item:Dictionary=_items[id]
    var f:=_fields(item.section)
    if f.get("class")!="S_FOOD" or _flag(f,"quest_item"):return {}
    var effects:={}
    for key in f:
        if (key.begins_with("eat_") or key.begins_with("boost_") or key in ["wounds_heal_perc","apply_time_sec"]) and str(f[key]).is_valid_float():
            effects[key]=float(f[key])
    _busy=true
    if is_instance_valid(actor_condition) and not actor_condition.apply_effects(effects):
        _busy=false
        return {}
    item.portions-=1
    if not item.portions:_consume_record(id)
    _busy=false
    used.emit(id,item.section,effects.duplicate())
    _notify()
    return effects

func capture_state() -> Dictionary:
    if _busy:return {}
    return {"version":1,"guid":_guid,"key":_key(),"next_id":_next_id,"items":_items.duplicate(true)}

## Restore the world layer first. An original spawn cannot exist both there
## and in inventory. All records are checked before the live bag is replaced.
func restore_state(data:Dictionary) -> bool:
    if _busy or data.get("version")!=1 or not data.get("items") is Dictionary or not data.get("guid") is String:return false
    if data.get("key")!=_key():return false
    if not data.get("next_id") is int or data.next_id<65536 or data.next_id>2147483647:return false
    if not data.guid.is_empty() and (not is_instance_valid(layer) or layer.spawn_guid()!=data.guid):return false
    var next:Dictionary=data.items.duplicate(true)
    for id in next:
        if not id is int or not next[id] is Dictionary or id>=data.next_id:return false
        var item:Dictionary=next[id]
        if item.get("id")!=id or not _valid(item):return false
        if id<65536:
            if data.guid.is_empty() or layer.item_owner(id)!=_key():return false
            if layer.routes.graph.get_spawn(id).get("section")!=item.section:return false
    if layer:
        for id in layer.owned_ids(_key()):
            if not next.has(id):return false
    if not _legal_places(next):return false
    _guid=data.guid
    _items=next
    _next_id=data.next_id
    _notify()
    return true

func _consume_record(id:int):
    if id<65536 and is_instance_valid(layer):layer.change_item_owner(id,_key(),"")
    _items.erase(id)

## Move one unmodified instance. The receiver assigns a new local ID only
## for authored supplies, never for objects with a persistent spawn record.
func transfer_to(id:int,receiver:GammaInventory) -> int:
    if _busy or not is_instance_valid(receiver) or receiver==self or receiver._busy:return -1
    if not _items.has(id) or not get_item(id).tradable:return -1
    if _key().is_empty() or receiver._key().is_empty() or receiver._key()==_key():return -1
    if settings()!=receiver.settings():return -1
    var item:Dictionary=_items[id].duplicate(true)
    var others:=_items.duplicate()
    others.erase(id)
    if not _legal_places(others):return -1
    if id>=65536:
        if receiver._next_id>=2147483647:return -1
        item.id=receiver._next_id
    elif not is_instance_valid(layer) or receiver.layer!=layer or layer.spawn_guid()!=_guid:
        return -1
    if not receiver._accept(item):return -1
    if id<65536:
        if not layer.change_item_owner(id,_key(),receiver._key()):return -1
        receiver._guid=_guid
    else:receiver._next_id+=1
    _items.erase(id)
    receiver._items[item.id]=item
    _notify()
    receiver._notify()
    return item.id

## X-Ray applies the current protection before wearing the outfit and helmet.
func absorb_strike(strength:float) -> float:
    if not is_finite(strength) or strength<=0:return 0
    if _busy:return strength
    _busy=true
    var worn:=false
    for slot in [6,11]:
        var id:=slot_item(slot)
        if id<0:continue
        var item:Dictionary=_items[id]
        var fields:=_fields(item.section)
        var protection:float=maxf(0,float(fields.get("strike_protection",0)))*item.condition
        var immunity:=str(fields.get("immunities_sect",""))
        var wear:=0.0 if immunity.is_empty() else maxf(0,float(_fields(immunity).get("strike_immunity",0)))
        if wear>0 and strength>0 and item.condition>0:
            item.condition=maxf(0,item.condition-strength*wear)
            worn=true
        strength=maxf(0,strength-protection)
    _busy=false
    if worn:_notify()
    return strength

## Per-bone armour for single-player projectile hits. A stopped projectile
## transmits the configured fraction without inflicting an open wound.
func absorb_round(power:float,pierce:float,bone:String) -> Dictionary:
    if not is_finite(power) or not is_finite(pierce) or power<0 or pierce<0:return {}
    var result:={"power":power,"wound":true}
    if _busy:return result
    _busy=true
    var worn:=false
    for slot in [6,11]:
        var id:=slot_item(slot)
        if id<0:continue
        var item:Dictionary=_items[id]
        var outfit:=_fields(item.section)
        var table:=str(outfit.get("bones_koeff_protection",""))
        if table.is_empty():continue
        var bones:=_fields(table)
        var record:=str(bones.get(bone,bones.get("default",""))).split_floats(",")
        if record.size()<2 or record[1]<0:continue
        var before:float=result.power
        if pierce<=record[1]*item.condition:
            result.power=before*clampf(float(outfit.get("hit_fraction_actor",1)),0,1)
            result.wound=false
        var key:=str(outfit.get("immunities_sect",""))
        if key.is_empty():continue
        var wear:=float(_fields(key).get("fire_wound_immunity",0))
        if wear>0 and before>0 and item.condition>0:
            item.condition=maxf(0,item.condition-before*wear)
            worn=true
    _busy=false
    if worn:_notify()
    return result

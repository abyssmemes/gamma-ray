extends Node
class_name GammaProgress

## One campaign per node. Slot data belongs to the project, not to an X-Ray save.
@export var campaign := "main"
@export var patrol: GammaDistrictPatrol
signal encounter_recorded(character: String, topic: String, count: int, choice: int, trust: int)
signal memory_removed(character: String, topic: String)
signal flag_changed(key: String, value: bool)
signal counter_changed(key: String, value: int)
signal objective_updated(key: String, progress: int, goal: int)
signal objective_completed(key: String)
signal objective_failed(key: String)
signal checkpoint_saved(slot: int)
signal checkpoint_loaded(slot: int)
signal checkpoint_failed(slot: int, reason: String)
var _flags := {}
var _counters := {}
var _objectives := {}
var _memory := {}
var _entries := 0
const MEMORY_LIMIT := 1024
const LIMIT := 2147483647
const MAX_BYTES := 1048576

func _valid(key: String) -> bool:
    return not key.is_empty() and key.length()<=128

func flag(key: String) -> bool:
    return _flags.get(key,false)

func set_flag(key: String, value: bool) -> bool:
    if not _valid(key):
        return false
    if flag(key)!=value:
        _flags[key] = value
        flag_changed.emit(key,value)
    return true

func counter(key: String) -> int:
    return _counters.get(key,0)

func add_to_counter(key: String, amount: int) -> bool:
    if not _valid(key) or amount< -LIMIT or amount>LIMIT:
        return false
    var next := counter(key)+amount
    if next< -LIMIT or next>LIMIT:
        return false
    if amount:
        _counters[key] = next
        counter_changed.emit(key,next)
    return true

func start_objective(key: String, goal: int) -> bool:
    if not _valid(key) or goal<=0 or goal>LIMIT or _objectives.has(key):
        return false
    _objectives[key] = Vector3i(0,goal,1)
    objective_updated.emit(key,0,goal)
    return true

## 0 unavailable, 1 active, 2 completed, 3 failed.
func objective_state(key: String) -> int:
    return _objectives.get(key,Vector3i.ZERO).z

func objective_progress(key: String) -> int:
    return _objectives.get(key,Vector3i.ZERO).x

func advance_objective(key: String, amount: int) -> bool:
    if objective_state(key)!=1 or amount<=0 or amount>LIMIT:
        return false
    var row: Vector3i = _objectives[key]
    row.x = mini(row.x+amount,row.y)
    if row.x==row.y:
        row.z = 2
    _objectives[key] = row
    objective_updated.emit(key,row.x,row.y)
    if row.z==2 and objective_state(key)==2:
        objective_completed.emit(key)
    return true

func fail_objective(key: String) -> bool:
    if objective_state(key)!=1:
        return false
    var row: Vector3i = _objectives[key]
    row.z = 3
    _objectives[key] = row
    objective_failed.emit(key)
    return true

func _path(slot: int) -> String:
    if slot<0 or slot>99 or not campaign.is_valid_ascii_identifier() or campaign.length()>48:
        return ""
    return "user://gre_%s_%02d.sav"%[campaign,slot]

func has_checkpoint(slot: int) -> bool:
    var file := _path(slot)
    return not file.is_empty() and FileAccess.file_exists(file)

func _error(slot: int, reason: String) -> bool:
    checkpoint_failed.emit(slot,reason)
    return false

func _checksum(data: PackedByteArray) -> PackedByteArray:
    var hash := HashingContext.new()
    hash.start(HashingContext.HASH_SHA256)
    hash.update(data)
    return hash.finish()

func save_checkpoint(slot: int) -> bool:
    var path := _path(slot)
    if path.is_empty():
        return _error(slot,"Invalid campaign or slot")
    if has_checkpoint(slot) and not _read_slot(slot).get("world_tag","").is_empty():
        return _error(slot,"Use save_world for a paired checkpoint")
    return _write_slot(slot,_snapshot(),"")

func _snapshot() -> Dictionary:
    var district := patrol.snapshot_patrol() if is_instance_valid(patrol) else PackedByteArray()
    if is_instance_valid(patrol) and district.is_empty():
        return {}
    return {"version":1,"campaign":campaign,"flags":_flags.duplicate(),"counters":_counters.duplicate(),
        "objectives":_objectives.duplicate(),"memory":_memory.duplicate(true),"patrol":district,"closed":patrol.closed if is_instance_valid(patrol) else 0}

func _write_slot(slot: int, snapshot: Dictionary, tag: String) -> bool:
    var path := _path(slot)
    if snapshot.is_empty() or path.is_empty() or snapshot.campaign!=campaign:
        return _error(slot,"Invalid progress or patrol")
    snapshot.world_tag = tag
    var data := var_to_bytes(snapshot)
    if data.size()>MAX_BYTES:
        return _error(slot,"Checkpoint too large")
    var tmp := path+".tmp"
    var file := FileAccess.open(tmp,FileAccess.WRITE)
    if not file:
        return _error(slot,"Failed to open checkpoint")
    file.store_buffer(_checksum(data))
    file.store_buffer(data)
    file.flush()
    var ok := file.get_error()==OK and file.get_length()==32+data.size()
    file.close()
    if not ok or DirAccess.rename_absolute(tmp,path)!=OK:
        DirAccess.remove_absolute(tmp)
        return _error(slot,"Failed to save checkpoint")
    checkpoint_saved.emit(slot)
    return true

func _valid_data(data: Variant) -> bool:
    if not data is Dictionary or data.get("version")!=1 or data.get("campaign")!=campaign:
        return false
    if not data.get("patrol") is PackedByteArray or not data.get("closed") is int or data.closed<0 or data.closed>3:
        return false
    if _memory_count(data.get("memory",{}))<0:
        return false
    for group in ["flags","counters","objectives"]:
        if not data.get(group) is Dictionary:
            return false
        for key in data[group]:
            if not key is String or not _valid(key):
                return false
            var value = data[group][key]
            match group:
                "flags":
                    if not value is bool:
                        return false
                "counters":
                    if not value is int or value< -LIMIT or value>LIMIT:
                        return false
                "objectives":
                    if not value is Vector3i or value.y<1 or value.x<0 or value.x>value.y or value.z<1 or value.z>3 or (value.z==2)!=(value.x==value.y):
                        return false
    return true

func _read_slot(slot: int) -> Dictionary:
    if not has_checkpoint(slot):
        return {}
    var file := FileAccess.open(_path(slot),FileAccess.READ)
    if not file or file.get_length()<=32 or file.get_length()>MAX_BYTES+32:
        return {}
    var digest := file.get_buffer(32)
    var data := file.get_buffer(file.get_length()-32)
    file.close()
    if digest!=_checksum(data):
        return {}
    var saved = bytes_to_var(data)
    if not _valid_data(saved) or not saved.get("world_tag","") is String:
        return {}
    return saved

func load_checkpoint(slot: int) -> bool:
    var saved := _read_slot(slot)
    if saved.is_empty() or not saved.get("world_tag","").is_empty():
        return _error(slot,"Invalid local checkpoint or paired world required")
    return _restore(slot,saved)

func _restore(slot: int, saved: Dictionary) -> bool:
    if is_instance_valid(patrol)==saved.patrol.is_empty():
        return _error(slot,"Different district configuration")
    if is_instance_valid(patrol):
        if not patrol.restore_patrol(saved.patrol):
            return _error(slot,"Incompatible patrol")
        patrol.closed = saved.closed
    _flags = saved.flags
    _counters = saved.counters
    _objectives = saved.objectives
    _memory = saved.get("memory",{})
    _entries = _memory_count(_memory)
    # No replay of completion or reward events on load.
    checkpoint_loaded.emit(slot)
    return true

## Stable authored identities survive changes of the X-Ray network ID.
## Each topic stores the meeting count, last answer and cumulative trust.
func remember_encounter(character: String, topic: String, choice: int, trust_delta: int) -> bool:
    if not _valid(character) or not _valid(topic) or choice< -1 or choice>65535 or trust_delta< -1000 or trust_delta>1000:
        return false
    var topics: Dictionary = _memory.get(character,{})
    if not topics.has(topic):
        if _entries>=MEMORY_LIMIT:
            return false
        _entries+=1
    var old: Vector3i = topics.get(topic,Vector3i(0,-1,0))
    var next := Vector3i(mini(LIMIT,old.x+1),choice,clampi(old.z+trust_delta,-1000,1000))
    topics[topic] = next
    _memory[character] = topics
    encounter_recorded.emit(character,topic,next.x,next.y,next.z)
    return true

func encounter_count(character: String, topic: String) -> int:
    return _memory.get(character,{}).get(topic,Vector3i.ZERO).x

func last_choice(character: String, topic: String) -> int:
    return _memory.get(character,{}).get(topic,Vector3i(0,-1,0)).y

func trust_score(character: String, topic: String) -> int:
    return _memory.get(character,{}).get(topic,Vector3i.ZERO).z

func forget_encounter(character: String, topic: String) -> bool:
    if not _memory.has(character) or not _memory[character].erase(topic):
        return false
    _entries-=1
    if _memory[character].is_empty():
        _memory.erase(character)
    memory_removed.emit(character,topic)
    return true

func _memory_count(data: Variant) -> int:
    if not data is Dictionary:
        return -1
    var count := 0
    for key in data:
        if not key is String or not _valid(key) or not data[key] is Dictionary or data[key].is_empty():
            return -1
        for topic in data[key]:
            var row = data[key][topic]
            count+=1
            if count>MEMORY_LIMIT or not topic is String or not _valid(topic) or not row is Vector3i or row.x<1 or row.y< -1 or row.y>65535 or row.z< -1000 or row.z>1000:
                return -1
    return count

extends Node
class_name GammaR4Save

## Two alternating native saves per slot. The .sav manifest commits last.
@export var world: GammaR4World
@export var progress: GammaProgress
## -1 starts a fresh game. Other values resume only when a paired slot exists.
@export_range(-1,99,1) var resume_slot := -1
var _boot := false
signal world_saved(slot: int)
signal world_loaded(slot: int)
signal operation_failed(slot: int, reason: String)
var _slot := -1
var _next := 0
var _deadline := 0
var _token := 0
var _phase := ""
var _snapshot := {}
var _waiting: Array[Node] = []
var _remaining := {}
var _tag := ""
var _name := ""
var _native_path := ""
var _previous_hash := ""

func _ready():
    if not world:
        world = get_parent() as GammaR4World
    if world:
        world.reply.connect(_reply)
        world.stopped.connect(_release)
        if resume_slot>=0 and progress and progress.has_checkpoint(resume_slot):
            if not world._register_resume(self):
                operation_failed.emit(resume_slot,"Resume already configured or session started")
    set_process(false)

func _resume():
    _boot = true
    if not load_world(resume_slot) and _boot:
        _boot = false
        world._end_resume(resume_slot,"Cannot resume checkpoint")

func is_busy() -> bool:
    return _slot>=0

func _release():
    if is_busy():
        _finish("Session closed")

func _exit_tree():
    _release()

func _finish(reason: String):
    var slot := _slot
    var loading := _phase in ["restored","binding"]
    _waiting.clear()
    _remaining.clear()
    _slot = -1
    _phase = ""
    _token = 0
    _snapshot = {}
    if is_instance_valid(world) and world.get_meta(&"gre_save_owner",0)==get_instance_id():
        world.remove_meta(&"gre_save_owner")
    set_process(false)
    if _boot:
        _boot = false
        if is_instance_valid(world):
            world._end_resume(slot,reason)
    if not reason.is_empty():
        operation_failed.emit(slot,reason)
    elif loading:
        world_loaded.emit(slot)
    else:
        world_saved.emit(slot)

func save_world(slot: int) -> bool:
    return _begin(slot,false)

func load_world(slot: int) -> bool:
    return _begin(slot,true)

func _begin(slot: int, loading: bool) -> bool:
    if not is_instance_valid(world) or world.current.is_empty() or world.has_meta(&"gre_save_owner") or not is_instance_valid(progress) or progress._path(slot).is_empty():
        operation_failed.emit(slot,"World busy or configuration invalid")
        return false
    if not world._trading.is_empty():
        operation_failed.emit(slot,"Wait for pending trades")
        return false
    if not world._placement_replies.is_empty() or world._placement_cursor<world._placements.size():
        operation_failed.emit(slot,"Wait for pending placements")
        return false
    var squads := {}
    var nodes := world._squad_nodes()
    for path in nodes:
        if nodes[path].is_busy():
            operation_failed.emit(slot,"Wait for squad command")
            return false
        squads[path] = nodes[path]._snapshot()
    var old := progress._read_slot(slot)
    var prev: String = old.get("world_tag","")
    var prefix := "gre_"+(OS.get_user_data_dir()+"/"+progress.campaign).sha256_text().left(16)+"_%02d_"%slot
    if loading and (prev.length()!=17 or not prev.is_valid_hex_number(false) or not prev.left(1) in ["0","1"] or is_instance_valid(progress.patrol)==old.patrol.is_empty()):
        operation_failed.emit(slot,"Incompatible or missing paired checkpoint")
        return false
    _slot = slot
    world.set_meta(&"gre_save_owner",get_instance_id())
    _deadline = Time.get_ticks_msec()+45000
    set_process(true)
    if loading:
        _snapshot = old
        _tag = prev
        _name = prefix+prev.left(1)
        return _send("verify",_resolve())
    _snapshot = progress._snapshot()
    if _snapshot.is_empty():
        _finish("Patrol not initialized")
        return false
    _snapshot.markers = world._marker_snapshot()
    _snapshot.squads = squads
    _tag = ("1" if prev.begins_with("0") else "0")+Crypto.new().generate_random_bytes(8).hex_encode()
    _name = prefix+_tag.left(1)
    return _send("prepare",_resolve())

func _resolve() -> String:
    return "return getFS():update_path('$game_saves$','%s.scop')"%_name

func _queue_native_save():
    _send("save","""
local actor=level.object_by_id(0)
if not actor or not actor:alive() or game.get_saves_lock_status() then error('Saving unavailable') end
xr_logic.pstor_store(actor,'gre_checkpoint','%s')
get_console():execute('save %s')
return 'queued'
"""%[_tag,_name])

func _send(phase: String, code: String) -> bool:
    _phase = phase
    _token = world.execute_lua(code)
    if not _token:
        _finish("Native queue unavailable")
        return false
    return true

func _process(_delta: float):
    if Time.get_ticks_msec()>_deadline or not is_instance_valid(progress) or not is_instance_valid(world):
        _finish("Session unavailable or timed out")
        return
    if _phase=="binding":
        _bind_squads()
        return
    if _token or Time.get_ticks_msec()<_next:
        return
    if _phase=="saved":
        _send("saved","return valid_saved_game('%s')"%_name)
    elif _phase=="restored":
        _send("restored","local actor=level.object_by_id(0) return actor and db.actor and xr_logic.pstor_retrieve(actor,'gre_checkpoint') or 'pending'")

func _reply(token: int, response: Dictionary):
    if not is_busy() or token!=_token:
        return
    _token = 0
    if response.status or not is_instance_valid(progress) or progress.campaign!=_snapshot.campaign:
        _finish("World operation failed: "+str(response.text))
        return
    _next = Time.get_ticks_msec()+150
    match _phase:
        "verify","prepare":
            _native_path = str(response.text).replace("\\","/")
            if not _native_path.is_absolute_path() or _native_path.get_file()!=_name+".scop":
                _finish("Invalid X-Ray save path")
                return
            _previous_hash = FileAccess.get_sha256(_native_path) if FileAccess.file_exists(_native_path) else ""
            if _phase=="prepare":
                _queue_native_save()
                return
            if _previous_hash.is_empty() or _previous_hash!=_snapshot.get("world_sha256",""):
                _finish("Native checkpoint missing or altered")
                return
            _send("load","""
local name='%s'
if not valid_saved_game(name) then error('Missing or damaged native save') end
local actor=level.object_by_id(0)
if actor then xr_logic.pstor_store(actor,'gre_checkpoint','pending') end
get_console():execute('load '..name)
return 'queued'
"""%_name)
        "save":
            _phase = "saved"
        "load":
            _phase = "restored"
        "saved":
            if response.text=="true":
                var digest := FileAccess.get_sha256(_native_path)
                if digest.is_empty() or digest==_previous_hash:
                    return
                _snapshot.world_sha256 = digest
                var ok := progress._write_slot(_slot,_snapshot,_tag)
                _finish("" if ok else "Failed to commit checkpoint")
        "restored":
            if response.text==_tag:
                var ok := progress._restore(_slot,_snapshot)
                if ok and _snapshot.get("markers") is Dictionary:
                    world._restore_markers(_snapshot.markers)
                if not ok:
                    _finish("Failed to restore checkpoint")
                    return
                _phase = "binding"
                _remaining = world._squad_nodes()
                _bind_squads()
            elif response.text!="pending":
                _finish("World and progress revisions differ")

# Keep the input/save gate closed until the simulation replies. Do not flood
# the 32-command queue when loading a level populated by many authored squads.
func _bind_squads():
    for i in range(_waiting.size()-1,-1,-1):
        var pending = _waiting[i]
        if not is_instance_valid(pending) or not pending.is_inside_tree():
            _finish("Squad node removed during load")
            return
        if not pending.is_busy():
            if pending._restore_error!="":
                _finish(pending._restore_error)
                return
            _waiting.remove_at(i)
    if _remaining.is_empty() and _waiting.is_empty():
        _finish("")
        return
    if _waiting.size()>=4:
        return
    var saved = _snapshot.get("squads",{})
    if not saved is Dictionary:
        _finish("Invalid squad data")
        return
    for path in _remaining.keys():
        if _waiting.size()>=4:
            break
        var node = _remaining[path]
        _remaining.erase(path)
        var entry = saved.get(path,{})
        if not is_instance_valid(node) or not node.is_inside_tree() or not entry is Dictionary:
            _finish("Invalid squad binding")
            return
        node._rebind(entry)
        _waiting.append(node)

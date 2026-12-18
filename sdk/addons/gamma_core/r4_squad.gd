extends Node
class_name GammaR4Squad

## One authored squad per node. The A-Life simulation owns movement and combat.
@export var world: GammaR4World
@export var section := "simulation_stalker"
@export var start_terrain := "zat_sim_14"
@export var waypoints := PackedStringArray()
@export var loop_route := false
@export var auto_deploy := false
@export_range(0.0,60.0,0.25,"suffix:s") var poll_seconds := 2.0
signal deployed(squad_id: int)
signal rebound(squad_id: int)
signal orders_changed(squad_id: int, target_id: int)
signal relation_changed(squad_id: int, stance: String)
signal roster_changed(squad_id: int, commander_id: int, members: PackedInt32Array)
signal status(squad_id: int, online: bool, terrain_id: int, assigned_target: int, route_target: int, action: String)
signal disbanded(squad_id: int)
signal failed(reason: String)
var squad_id := -1
var commander_id := -1
var terrain_id := -1
var assigned_target := -1
var route_target := -1
var online := false
var _members := PackedInt32Array()
var _route := PackedStringArray()
var _loop := false
var _step := 1
var _section := ""
var _elapsed := 0.0
var _token := 0
var _pending := {}
var _stance := ""
var _restore_error := ""

const SNAPSHOT := """
local ids={}
for member in s:squad_members() do ids[#ids+1]=member.id end
if #ids==0 then return 'gone' end
table.sort(ids)
local planned=-1
if controlled then
    if refreshing then
        local name=points[s.next_target or 1]
        if name=='loop' then name=points[1] end
        local terrain=name and b.smarts_by_names[name]
        planned=terrain and terrain.id or -1
    else
        planned=s:get_script_target() or -1
    end
end
return table.concat({s.id,s:commander_id(),tostring(s.online),s.smart_id or -1,s.assigned_target_id or -1,
    planned,s.current_action and s.current_action.name or '',s.next_target or 1,table.concat(ids,',')},'|')
"""
const LOOKUP := """
local b=sim_board.get_sim_board()
local s=b.squads[%d]
if not s or s:section_name()~='%s' then return 'gone' end
local known={%s}
local match=false
for member in s:squad_members() do if known[member.id] then match=true break end end
if not match then return 'gone' end
"""
const PREFLIGHT := """
local route='%s'
local points=utils.parse_names(route)
local b=sim_board.get_sim_board()
for i,key in ipairs(points) do
    if key~='loop' and not b.smarts_by_names[key] then error('Unknown smart terrain '..key) end
end
"""
const APPLY := """
s.action_condlist=xr_logic.parse_condlist(s,'assign_action','target_smart',route)
s.last_target=nil
s.parsed_targets=nil
s.next_target=%d
s.need_free_update=true
"""

func _ready():
    if not world:
        world = get_parent() as GammaR4World
    set_process(false)
    if not world:
        _reject("Assign GammaR4World")
        return
    world._squads.append(weakref(self))
    world.reply.connect(_reply)
    world.stopped.connect(_clear)
    if auto_deploy:
        world.world_ready.connect(deploy,CONNECT_ONE_SHOT)

func _clear():
    _pending = {}
    _token = 0
    squad_id = -1
    commander_id = -1
    assigned_target = -1
    terrain_id = -1
    route_target = -1
    online = false
    _members.clear()
    _route.clear()
    _section = ""
    _stance = ""
    _step = 1
    _loop = false
    set_process(false)

func _reject(reason: String) -> bool:
    failed.emit(reason)
    return false

func is_busy() -> bool:
    return _token!=0

func members() -> PackedInt32Array:
    return _members.duplicate()

func _identifier(key: String) -> bool:
    return key.is_valid_ascii_identifier() and key.length()<=63 and key not in ["loop","nil"]

func deploy() -> bool:
    if squad_id>=0 or not _identifier(start_terrain) or not _identifier(section) or not section.begins_with("simulation_"):
        return _reject("Expected an unbound simulation squad and a start terrain")
    return _submit("spawn",waypoints,loop_route,1,"")

func inspect_squad() -> bool:
    return _submit("inspect",_route,_loop,_step,"")

func order_move(target: String) -> bool:
    return order_route(PackedStringArray([target]),false)

func order_route(points: PackedStringArray, repeat: bool) -> bool:
    if points.is_empty():
        return _reject("Expected at least one waypoint")
    return _submit("route",points,repeat,1,"")

func return_to_simulation() -> bool:
    return _submit("route",PackedStringArray(),false,1,"")

func set_relation_to_player(stance: String) -> bool:
    if stance not in ["friend","neutral","enemy"]:
        return _reject("Expected friend, neutral or enemy")
    return _submit("relation",_route,_loop,_step,stance)

func _submit(op: String, points: PackedStringArray, repeat: bool, step: int, stance: String) -> bool:
    if is_busy() or not is_instance_valid(world) or world.current.is_empty():
        return _reject("Squad or session unavailable")
    if op!="restore" and (world._resuming or world.has_meta(&"gre_save_owner")):
        return _reject("Checkpoint in progress")
    if points.size()>24 or (repeat and points.size()<2):
        return _reject("Invalid patrol length")
    for key in points:
        if not _identifier(key):
            return _reject("Invalid terrain")
    var route := ":".join(points)+(":loop" if repeat else "")
    var code := "local controlled="+str(not points.is_empty())+"\n"
    if op in ["inspect","relation"]:
        code += "local refreshing=true local points=utils.parse_names('%s')\n"%route
    else:
        code += "local refreshing=false\n"+PREFLIGHT%route
    if op=="spawn":
        code += """
local key,home='%s',b.smarts_by_names['%s']
local ini=system_ini()
if not home or not ini:section_exist(key) or not ini:line_exist(key,'class') or ini:r_string(key,'class')~='ON_OFF_S'
    or not ini:line_exist(key,'faction') or not ini:line_exist(key,'npc_random')
    or ini:line_exist(key,'story_id') or ini:line_exist(key,'target_smart') then error('Expected generic simulation squad and valid start terrain') end
local s=b:create_squad(home,key)
b:enter_smart(s,home.id)
for member in s:squad_members() do b:setup_squad_and_group(member.object) end
"""%[section,start_terrain]
    else:
        if squad_id<1 or _members.is_empty():
            return _reject("No squad")
        var known := PackedStringArray()
        for id in _members:
            known.append("[%d]=true"%id)
        code += LOOKUP%[squad_id,_section,",".join(known)]
    if op in ["route","restore"] or (op=="spawn" and not points.is_empty()):
        code += APPLY%step
    if not stance.is_empty():
        code += "s:set_squad_relation('%s')\n"%stance
    _token = world.execute_lua(code+SNAPSHOT)
    if not _token:
        return _reject("Queue unavailable")
    _pending = {"op":op,"points":points.duplicate(),"repeat":repeat,"stance":stance,"section":section}
    _elapsed = 0
    return true

func _reply(token: int, response: Dictionary):
    if token!=_token or not token:
        return
    var request := _pending
    _token = 0
    _pending = {}
    if response.status:
        if request.op=="restore":
            _clear()
            _restore_error = "Squad restore failed: "+str(response.text)
        _reject(str(response.text))
        return
    if response.text=="gone":
        var previous := squad_id
        _clear()
        disbanded.emit(previous)
        return
    var parts := str(response.text).split("|")
    if parts.size()!=9:
        if request.op=="restore":
            _clear()
            _restore_error = "Malformed squad state"
        _reject("Malformed squad state")
        return
    var ids := PackedInt32Array()
    for raw in parts[8].split(",",false):
        ids.append(raw.to_int())
    var changed := commander_id!=parts[1].to_int() or _members!=ids
    squad_id = parts[0].to_int()
    commander_id = parts[1].to_int()
    online = parts[2]=="true"
    terrain_id = parts[3].to_int()
    assigned_target = parts[4].to_int()
    route_target = parts[5].to_int()
    _step = parts[7].to_int()
    _members = ids
    if request.op=="spawn":
        _section = request.section
    _route = request.points
    _loop = request.repeat
    if request.stance!="":
        _stance = request.stance
    set_process(true)
    if changed or request.op=="restore":
        roster_changed.emit(squad_id,commander_id,members())
    match request.op:
        "spawn": deployed.emit(squad_id)
        "restore": rebound.emit(squad_id)
        "route": orders_changed.emit(squad_id,route_target)
        "relation": relation_changed.emit(squad_id,_stance)
    status.emit(squad_id,online,terrain_id,assigned_target,route_target,parts[6])

func _process(delta: float):
    if poll_seconds<=0 or is_busy() or not is_instance_valid(world) or world._resuming or world.has_meta(&"gre_save_owner"):
        return
    _elapsed += delta
    if _elapsed>=maxf(0.25,poll_seconds):
        _elapsed = 0
        inspect_squad()

func _snapshot() -> Dictionary:
    if squad_id<0:
        return {}
    return {"id":squad_id,"section":_section,"members":members(),"points":_route.duplicate(),
        "loop":_loop,"step":_step,"stance":_stance}

func _rebind(saved: Dictionary):
    _clear()
    _restore_error = ""
    if saved.is_empty():
        return
    if not saved.get("section") is String or saved.section!=section or not _identifier(section) or not saved.get("id") is int or saved.id<=0 or saved.id>=65535 or not saved.get("members") is PackedInt32Array or saved.members.is_empty() or saved.members.size()>128 or not saved.get("points") is PackedStringArray or not saved.get("loop") is bool or not saved.get("step") is int or saved.get("stance") not in ["","friend","neutral","enemy"]:
        _restore_error = "Incompatible saved squad"
        _reject(_restore_error)
        return
    _section = section
    _members = saved.members
    squad_id = saved.id
    if not _submit("restore",saved.points,saved.loop,clampi(saved.step,1,maxi(1,saved.points.size())),saved.stance):
        _clear()
        _restore_error = "Could not queue squad restore"

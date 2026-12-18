extends Node
class_name GammaR4Gameplay

## Typed gameplay commands. Each request is executed by xrGame on the simulation thread.
const World = preload("res://addons/gamma_core/r4_world.gd")
@export var world: World
signal player_status(token: int, health: float, stamina: float, satiety: float, radiation: float, money: int, alive: bool)
signal item_checked(token: int, section: String, found: bool, item_id: int)
signal item_given(token: int, section: String, item_id: int)
signal wallet_changed(token: int, balance: int)
signal time_received(token: int, hours: int, minutes: int, time_factor: float)
signal npc_received(token: int, id: int, community: String, goodwill: int, alive: bool)
signal command_failed(token: int, action: String, reason: String)
var _requests := {}
const ACTOR := """
local actor = level.object_by_id(0)
if not actor or not actor:is_actor() then error('No active player') end
"""
const CLOCK := "return level.get_time_hours()..'|'..level.get_time_minutes()..'|'..level.get_time_factor()"
const NPC_RESULT := "return npc:character_community()..'|'..npc:goodwill(actor)..'|'..tostring(npc:alive())"

func _ready():
    if not world:
        world = get_parent() as World
    if world:
        world.reply.connect(_reply)
        world.stopped.connect(_cancel)

func _cancel():
    var pending := _requests
    _requests = {}
    for token in pending:
        command_failed.emit(token,pending[token].action,"World stopped")

func _fail(action: String, reason: String) -> int:
    command_failed.emit(0,action,reason)
    return 0

func _request(action: String, code: String, key := "") -> int:
    if not is_instance_valid(world) or world.current.is_empty():
        return _fail(action,"World is not ready")
    var token := world.execute_lua(code)
    if not token:
        return _fail(action,"Queue unavailable")
    _requests[token] = {"action":action,"key":key}
    return token

func request_player_status() -> int:
    return _request("player",ACTOR+"return table.concat({actor.health,actor.power,actor.satiety,actor.radiation,actor:money(),tostring(actor:alive())},'|')")

func check_item(section: String) -> int:
    if not section.is_valid_ascii_identifier() or section.length()>63:
        return _fail("check","Invalid item section")
    return _request("check",ACTOR+"local i=actor:object('%s') return i and i:id() or -1"%section,section)

func give_item(section: String) -> int:
    if not section.is_valid_ascii_identifier() or section.length()>63:
        return _fail("give","Invalid item section")
    return _request("give",ACTOR+"""
local section = '%s'
local ini = system_ini()
if not ini:section_exist(section) or not ini:line_exist(section,'class') or not ini:line_exist(section,'visual') then error('Invalid item') end
local cls = ini:r_string(section,'class')
if cls~='S_FOOD' and cls~='AMMO_S' then error('Unsupported class') end
local created = alife():create(section,actor:position(),actor:level_vertex_id(),actor:game_vertex_id(),actor:id())
if not created then error('Creation failed') end
return created.id
"""%section,section)

func change_money(amount: int) -> int:
    if amount < -2147483647 or amount > 2147483647:
        return _fail("money","Amount outside range")
    return _request("money",ACTOR+"""
local delta = %d
local total = actor:money()+delta
if total<0 or total>2147483647 then error('Insufficient funds or wallet limit') end
actor:give_money(delta)
return actor:money()
"""%amount)

func request_time() -> int:
    return _request("clock",CLOCK)

func advance_time(minutes: int) -> int:
    if minutes<0 or minutes>1440:
        return _fail("advance","Expected 0 to 1440 minutes")
    return _request("advance","level.change_game_time(%d,%d,%d) "%[minutes/1440,(minutes/60)%24,minutes%60]+CLOCK)

func set_time_factor(factor: float) -> int:
    if not is_finite(factor) or factor<0.1 or factor>100:
        return _fail("rate","Invalid time factor")
    return _request("rate","level.set_time_factor(%.5f) "%factor+CLOCK)

func inspect_stalker(id: int) -> int:
    return _stalker(id,0,false)

func change_stalker_goodwill(id: int, delta: int) -> int:
    return _stalker(id,delta,true)

func _stalker(id: int,delta: int,edit: bool) -> int:
    if id<=0 or id>=65535 or delta< -1000 or delta>1000:
        return _fail("npc","Invalid NPC or goodwill")
    var code := ACTOR+"local npc=level.object_by_id(%d) if not npc or not npc:is_stalker() then error('Expected an online stalker') end "%id
    if edit:
        code += "if not npc:alive() then error('NPC is dead') end npc:change_goodwill(%d,actor) "%delta
    return _request("npc",code+NPC_RESULT,str(id))

func _reply(token: int, response: Dictionary):
    if not _requests.has(token):
        return
    var req: Dictionary = _requests[token]
    _requests.erase(token)
    var text: String = response.text
    if response.status!=0:
        command_failed.emit(token,req.action,text)
        return
    var fields := text.split("|")
    match req.action:
        "player":
            if fields.size()==6:
                player_status.emit(token,fields[0].to_float(),fields[1].to_float(),fields[2].to_float(),fields[3].to_float(),fields[4].to_int(),fields[5]=="true")
                return
        "check":
            if text.is_valid_int():
                item_checked.emit(token,req.key,text.to_int()>=0,text.to_int())
                return
        "give":
            if text.is_valid_int() and text.to_int()>0 and text.to_int()<65535:
                item_given.emit(token,req.key,text.to_int())
                return
        "money":
            if text.is_valid_int():
                wallet_changed.emit(token,text.to_int())
                return
        "advance","rate","clock":
            if fields.size()==3:
                time_received.emit(token,fields[0].to_int(),fields[1].to_int(),fields[2].to_float())
                return
        "npc":
            if fields.size()==3:
                npc_received.emit(token,req.key.to_int(),fields[0],fields[1].to_int(),fields[2]=="true")
                return
    command_failed.emit(token,req.action,"Invalid reply")

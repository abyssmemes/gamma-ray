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
signal inventory_page(token: int, owner_id: int, total: int, first: int, ids: PackedInt32Array, sections: PackedStringArray)
signal item_details(token: int, item_id: int, owner_id: int, section: String, condition: float, price: int, weight: float, quest: bool)
signal weapon_state(token: int, weapon_id: int, loaded: int, capacity: int, ammo_type: int, condition: float)
signal equipment_changed(token: int, slot: int, item_id: int)
signal trade_completed(token: int, item_id: int, recipient: int)
signal trade_submitted(token: int, item_id: int, recipient: int, player_money: int, npc_money: int)
signal faction_status(token: int, community: String, goodwill: int)
signal npc_behavior(token: int, id: int, talk: bool, trade: bool, vision: bool, enemy: int, sees_player: bool)
signal faction_relation(token: int, from_community: String, to_community: String, goodwill: int)
signal server_stalker(token: int, id: int, online: bool, alive: bool, community: String, rank: int, terrain_id: int, travel_speed: float, level_speed: float, total_goodwill: int)
signal simulation_policy(token: int, id: int, online: bool, switch_online: bool, switch_offline: bool)
signal health_changed(token: int, id: int, health: float)
signal local_lights(token: int, mask: int)
signal active_weapon(token: int, weapon_id: int, state: int, ready_to_fire: bool)
signal weapon_command(token: int, weapon_id: int, action: String)
signal trace_result(token: int, hit: bool, point: Vector3, distance: float, object_id: int, element: int)
signal hit_submitted(token: int, receiver_id: int)
signal command_failed(token: int, action: String, reason: String)
var _requests := {}
var _trades := {}
var _confirmations := {}
const ACTOR := """
local actor = level.object_by_id(0)
if not actor or not actor:is_actor() then error('No active player') end
"""
const CLOCK := "return level.get_time_hours()..'|'..level.get_time_minutes()..'|'..level.get_time_factor()"
const NPC_RESULT := "return npc:character_community()..'|'..npc:goodwill(actor)..'|'..tostring(npc:alive())"

func _ready():
    set_process(false)
    if not world:
        world = get_parent() as World
    if world:
        world.reply.connect(_reply)
        world.stopped.connect(_cancel)

func _cancel():
    var pending := _requests
    _requests = {}
    set_process(false)
    var active := _trades
    _trades = {}
    _confirmations.clear()
    for token in active:
        _unlock(active[token].item)
        command_failed.emit(token,"trade","Trade was not confirmed")
    for token in pending:
        if pending[token].action=="trade":
            _unlock(pending[token].key.to_int())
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
    return _request("give",ACTOR+("""
local section = '%s'
""" + preload("res://addons/gamma_core/r4_items.gd").VALIDATE + """
validate_item()
local created = alife():create(section,actor:position(),actor:level_vertex_id(),actor:game_vertex_id(),actor:id())
if not created then error('Creation failed') end
return created.id
""")%section,section)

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
    if _confirmations.has(token):
        var submitted: int = _confirmations[token]
        _confirmations.erase(token)
        if _trades.has(submitted):
            var state: Dictionary = _trades[submitted]
            state.checking = false
            if response.status==0 and response.get("id")==state.item and response.get("parent")==state.to:
                _end_trade(submitted,true)
        return
    if not _requests.has(token):
        return
    var req: Dictionary = _requests[token]
    _requests.erase(token)
    var text: String = response.text
    if response.status!=0:
        if req.action=="trade":
            _unlock(req.key.to_int())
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
        "trace":
            if fields.size()==4 and fields[1].is_valid_float():
                var t := clampf(fields[1].to_float()/req.length,0,1)
                var point: Vector3 = req.origin.lerp(req.end,t)
                trace_result.emit(token,fields[0]=="true",point,req.origin.distance_to(point),fields[2].to_int(),fields[3].to_int())
                return
        "hit":
            if text.is_valid_int():
                hit_submitted.emit(token,text.to_int())
                return
        "active":
            if fields.size()==3:
                active_weapon.emit(token,fields[0].to_int(),fields[1].to_int(),fields[2]=="true")
                return
        "lights":
            if text.is_valid_int():
                local_lights.emit(token,text.to_int())
                return
        "fire","reload","fire_mode":
            if text.is_valid_int():
                weapon_command.emit(token,text.to_int(),req.action)
                return
        "page":
            if fields.size()>=2 and fields.size()%2==0:
                var ids := PackedInt32Array()
                var sections := PackedStringArray()
                for i in range(2,fields.size(),2):
                    ids.append(fields[i].to_int())
                    sections.append(fields[i+1])
                inventory_page.emit(token,req.key.to_int(),fields[0].to_int(),fields[1].to_int(),ids,sections)
                return
        "item":
            if fields.size()==6:
                item_details.emit(token,req.key.to_int(),fields[0].to_int(),fields[1],fields[2].to_float(),fields[3].to_int(),fields[4].to_float(),fields[5]=="true")
                return
        "weapon":
            if fields.size()==4:
                weapon_state.emit(token,req.key.to_int(),fields[0].to_int(),fields[1].to_int(),fields[2].to_int(),fields[3].to_float())
                return
        "equip":
            if text.is_valid_int():
                equipment_changed.emit(token,req.key.to_int(),text.to_int())
                return
        "trade":
            if fields.size()==3:
                _trades[token] = {"item":req.key.to_int(),"to":fields[0].to_int(),"checking":false,
                    "next":0,"deadline":Time.get_ticks_msec()+5000}
                set_process(true)
                trade_submitted.emit(token,req.key.to_int(),fields[0].to_int(),fields[1].to_int(),fields[2].to_int())
                return
            _unlock(req.key.to_int())
        "faction":
            if text.is_valid_int():
                faction_status.emit(token,req.key,text.to_int())
                return
        "behavior":
            if fields.size()==5:
                npc_behavior.emit(token,req.key.to_int(),fields[0]=="true",fields[1]=="true",fields[2]=="true",fields[3].to_int(),fields[4]=="true")
                return
        "relation":
            if fields.size()==3:
                faction_relation.emit(token,fields[0],fields[1],fields[2].to_int())
                return
        "server_stalker":
            if fields.size()==8:
                server_stalker.emit(token,req.key.to_int(),fields[0]=="true",fields[1]=="true",fields[2],fields[3].to_int(),fields[4].to_int(),fields[5].to_float(),fields[6].to_float(),fields[7].to_int())
                return
        "policy":
            if fields.size()==3:
                simulation_policy.emit(token,req.key.to_int(),fields[0]=="true",fields[1]=="true",fields[2]=="true")
                return
        "health":
            if text.is_valid_float():
                health_changed.emit(token,req.key.to_int(),text.to_float())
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

const STALKER := """
local npc=level.object_by_id(%d)
if not npc or not npc:is_stalker() or not npc:alive() then error('Expected a living online stalker') end
"""
const ITEM := """
local item=level.object_by_id(%d)
if not item or not item:is_inventory_item() then error('Expected an online inventory item') end
local owner=item:parent()
"""

func request_inventory(owner_id: int, first: int) -> int:
    if owner_id<0 or owner_id>=65535 or first<0 or first>65535:
        return _fail("page","Invalid owner or index")
    return _request("page","""
local owner=level.object_by_id(%d)
if not owner or not owner:is_inventory_owner() then error('Expected an inventory owner') end
local count,first=owner:object_count(),%d
local result={count,first}
for i=first,math.min(first+15,count-1) do
    local obj=owner:object(i)
    if not obj or #obj:section()>100 then error('Invalid inventory row') end
    result[#result+1]=obj:id()
    result[#result+1]=obj:section()
end
return table.concat(result,'|')
"""%[owner_id,first],str(owner_id))

func inspect_item(item_id: int) -> int:
    return _item(item_id,-1.0)

func set_item_condition(item_id: int, condition: float) -> int:
    if not is_finite(condition) or condition<0 or condition>1:
        return _fail("item","Condition outside 0..1")
    return _item(item_id,condition)

func _item(id: int, condition: float) -> int:
    if id<=0 or id>=65535:
        return _fail("item","Invalid item")
    var code := ITEM%id
    if condition>=0:
        code += "item:set_condition(%.6f) "%condition
    return _request("item",code+"""
return table.concat({owner and owner:id() or -1,item:section(),item:condition(),item:cost(),item:weight(),tostring(item:is_quest_item())},'|')
""",str(id))

func request_weapon(weapon_id: int) -> int:
    return _weapon(weapon_id,-1)

func set_magazine(weapon_id: int, rounds: int) -> int:
    if rounds<0 or rounds>65535:
        return _fail("weapon","Invalid number of rounds")
    return _weapon(weapon_id,rounds)

func _weapon(id: int, rounds: int) -> int:
    if id<=0 or id>=65535:
        return _fail("weapon","Invalid weapon")
    return _request("weapon",ITEM%id+"""
if not item:is_weapon_magazined() or item:weapon_in_grenade_mode() then error('Expected a firearm in normal mode') end
local capacity=gre_capacity(item:id())
if capacity<=0 then error('No magazine') end
local rounds=%d
if rounds>capacity then error('Magazine overflow') end
if rounds>=0 then item:set_ammo_elapsed(rounds) end
return table.concat({item:get_ammo_in_magazine(),capacity,item:get_ammo_type(),item:condition()},'|')
"""%rounds,str(id))

func equip_player_slot(slot: int) -> int:
    if slot<1 or slot>5:
        return _fail("equip","Expected an equipment slot 1..5")
    return _request("equip",ACTOR+"""
local slot=%d
local item=actor:item_in_slot(slot)
if not item then error('Empty slot') end
actor:activate_slot(slot)
return item:id()
"""%slot,str(slot))

## Price is set by the designer. Money changes immediately. Ownership follows via server events.
func trade_item(stalker_id: int, item_id: int, buy_from_npc: bool, price: int) -> int:
    if stalker_id<1 or stalker_id>=65535 or item_id<1 or item_id>=65535 or price<0 or price>2147483647:
        return _fail("trade","Invalid trade")
    if not is_instance_valid(world) or world._trading.has(item_id) or world.has_meta(&"gre_save_owner"):
        return _fail("trade","World unavailable or trade pending")
    var token := _request("trade",ACTOR+STALKER%stalker_id+ITEM%item_id+"""
local seller,buyer=actor,npc
if %s then seller,buyer=npc,actor end
local price=%d
if not actor:alive() or not npc:is_trade_enabled() or not owner or owner:id()~=seller:id() or item:is_quest_item() then error('Trade unavailable') end
if actor:position():distance_to(npc:position())>5 then error('Too far away') end
if buyer:money()<price or seller:money()+price>2147483647 then error('Wallet limit') end
local now=time_global()
local last=rawget(_G,'gre_last_trade')
if last and last[item:id()] and now-last[item:id()]<500 then error('Pending trade') end
if not last then last={} rawset(_G,'gre_last_trade',last) end
last[item:id()]=now
seller:transfer_item(item,buyer)
if price>0 then buyer:transfer_money(price,seller) end
return table.concat({buyer:id(),actor:money(),npc:money()},'|')
"""%[str(buy_from_npc),price],str(item_id))
    if token:
        world._trading[item_id] = get_instance_id()
    return token

const COMMUNITY := """
local community='%s'
local ini=system_ini()
if not ini:line_exist('game_relations','communities') then error('Missing community registry') end
local known=false
for token in string.gmatch(ini:r_string('game_relations','communities'),'[a-zA-Z_]+') do
    if token==community then known=true break end
end
if not known then error('Unknown community') end
"""

func faction_goodwill(community: String, delta: int) -> int:
    if community not in ["stalker","bandit","military","dolg","freedom","killer","ecolog","monolith"] or delta< -1000 or delta>1000:
        return _fail("faction","Invalid faction or adjustment")
    return _request("faction",ACTOR+COMMUNITY%community+"""
local delta=%d
if delta~=0 then relation_registry.change_community_goodwill(community,actor:id(),delta) end
return relation_registry.community_goodwill(community,actor:id())
"""%delta,community)

func set_stalker_faction(id: int, community: String) -> int:
    if id<=0 or id>=65535 or community not in ["stalker","bandit","military","dolg","freedom","killer","ecolog","monolith"]:
        return _fail("npc","Invalid stalker or faction")
    return _request("npc",ACTOR+STALKER%id+COMMUNITY%community+"npc:set_character_community(community,npc:squad(),npc:group()) "+NPC_RESULT,str(id))

func configure_stalker(id: int, talk: bool, trade: bool, vision: bool) -> int:
    if id<=0 or id>=65535:
        return _fail("behavior","Invalid stalker")
    return _request("behavior",ACTOR+STALKER%id+"""
if %s then npc:enable_talk() else npc:disable_talk() end
if %s then npc:enable_trade() else npc:disable_trade() end
npc:enable_vision(%s)
local enemy=npc:best_enemy()
return table.concat({tostring(npc:is_talk_enabled()),tostring(npc:is_trade_enabled()),tostring(npc:vision_enabled()),enemy and enemy:id() or -1,tostring(npc:see(actor))},'|')
"""%[str(talk),str(trade),str(vision)],str(id))

func set_simulation_policy(id: int, allow_online: bool, allow_offline: bool) -> int:
    if id<=0 or id>=65535 or not (allow_online or allow_offline):
        return _fail("policy","Expected an object and at least one permitted state")
    return _request("policy","""
local id,on,off=%d,%s,%s
local sim=alife()
local obj=sim:object(id)
if not obj or obj.parent_id~=65535 then error('Unknown or attached A-Life object') end
sim:set_switch_online(id,on)
sim:set_switch_offline(id,off)
return table.concat({tostring(obj.online),tostring(on),tostring(off)},'|')
"""%[id,str(allow_online),str(allow_offline)],str(id))

func change_health(id: int, amount: float) -> int:
    if id<0 or id>=65535 or not is_finite(amount) or amount< -1 or amount>1:
        return _fail("health","Invalid entity or health delta")
    return _request("health","""
local target=level.object_by_id(%d)
if not target or not target:is_entity_alive() or not target:alive() then error('Expected a living entity') end
target:set_health_ex(target.health+%.6f)
return target.health
"""%[id,amount],str(id))

## Bits 0..3 reflect live point lights, bit 4 the local volumetric spotlight.
func request_local_lights() -> int:
    return _request("lights","return gre_r4_lights()")

func fire_once() -> int:
    return _weapon_action(0,"fire")

func reload_weapon() -> int:
    return _weapon_action(1,"reload")

func next_fire_mode() -> int:
    return _weapon_action(2,"fire_mode")

func _weapon_action(action: int, label: String) -> int:
    if is_inside_tree() and get_viewport().has_meta(&"gre_dialogue"):
        return _fail(label,"Dialogue open")
    return _request(label,ACTOR+"""
local item=actor:active_item()
if not item or not item:is_weapon_magazined() then error('No active firearm') end
if item:get_state()~=0 then error('Weapon is busy') end
local id=item:id()
gre_weapon_action(%d)
return id
"""%action)

## Cast an arbitrary GRE segment against the live X-Ray collision database.
func trace_segment(origin: Vector3, end: Vector3, static_only: bool, ignore_player: bool) -> int:
    if not is_instance_valid(world) or not origin.is_finite() or not end.is_finite():
        return _fail("trace","Invalid ray")
    var p := world.to_local(origin)
    var d := world.to_local(end)-p
    if not p.is_finite() or not d.is_finite() or d.length()<0.001 or d.length()>5000:
        return _fail("trace","Invalid trace length")
    var token := _request("trace","""
local hit,dist,id,element=gre_trace(%.8f,%.8f,%.8f,%.8f,%.8f,%.8f,%s,%s)
return table.concat({tostring(hit),dist,id,element},'|')
"""%[p.x,p.y,-p.z,d.x,d.y,-d.z,str(static_only),str(ignore_player)])
    if token:
        _requests[token].origin = origin
        _requests[token].end = end
        _requests[token].length = d.length()
    return token

func trace_aim(range_m: float) -> int:
    if not is_instance_valid(world) or world.look_direction().is_zero_approx() or not is_finite(range_m) or range_m<=0:
        return _fail("trace","No camera or invalid range")
    var start := world.eye_position()
    return trace_segment(start,start+world.look_direction()*range_m,false,true)

func submit_hit(source_id: int, receiver_id: int, kind: String, power: float, impulse: float, direction: Vector3) -> int:
    if not is_instance_valid(world) or source_id<0 or source_id>=65535 or receiver_id<0 or receiver_id>=65535 or kind not in ["burn","shock","strike","wound","radiation","telepatic","chemical_burn","explosion","fire_wound","light_burn"]:
        return _fail("hit","Invalid participants or damage type")
    if not direction.is_finite() or direction.is_zero_approx() or not is_finite(power) or power<0 or power>100 or not is_finite(impulse) or impulse<0 or impulse>10000:
        return _fail("hit","Invalid hit parameters")
    var d := (world.global_basis.inverse()*direction).normalized()
    if not d.is_finite() or d.is_zero_approx():
        return _fail("hit","Invalid direction")
    return _request("hit","""
local from,target=level.object_by_id(%d),level.object_by_id(%d)
if not from or not target or not target:is_entity_alive() or not target:alive() then error('Expected an active target and source') end
local h=hit()
h.draftsman=from
h.type=hit.%s
h.power=%.6f
h.impulse=%.6f
h.direction=vector():set(%.8f,%.8f,%.8f)
target:hit(h)
return target:id()
"""%[source_id,receiver_id,kind,power,impulse,d.x,d.y,-d.z])

func inspect_active_weapon() -> int:
    return _request("active",ACTOR+"""
local item=actor:active_item()
if not item or not item:is_weapon_magazined() then return '-1|-1|false' end
local state=item:get_state()
return table.concat({item:id(),state,tostring(state==0 and item:get_ammo_in_magazine()>0)},'|')
""")

## Server-side calls work even without a live level object for this stalker.
func inspect_server_stalker(id: int) -> int:
    return _server_stalker(id,"")

func set_stalker_travel(id: int, map_speed: float, level_speed: float) -> int:
    if not is_finite(map_speed) or not is_finite(level_speed) or map_speed<0 or level_speed<0 or map_speed>30 or level_speed>30:
        return _fail("server_stalker","Expected speeds from 0 to 30 m/s")
    return _server_stalker(id,"npc:travel_speed(%.6f) npc:current_level_travel_speed(%.6f)"%[map_speed,level_speed])

func set_stalker_standing(id: int, rank: int, total_goodwill: int) -> int:
    if rank<0 or rank>100000 or total_goodwill< -1000 or total_goodwill>1000:
        return _fail("server_stalker","Invalid rank or goodwill")
    return _server_stalker(id,"npc:set_rank(%d) npc:force_set_goodwill(%d,0)"%[rank,total_goodwill])

func _server_stalker(id: int, change: String) -> int:
    if id<1 or id>=65535:
        return _fail("server_stalker","Invalid ID")
    return _request("server_stalker","""
local npc=alife():object(%d)
if not npc then error('Unknown A-Life object') end
local section=npc:section_name()
local ini=system_ini()
if not ini:line_exist(section,'class') or ini:r_string(section,'class')~='AI_STL_S' then error('Expected a server stalker') end
local alive=npc:alive()
"""%id+("if not alive then error('Dead stalker') end "+change if not change.is_empty() else "")+"""
local terrain=npc:smart_terrain_id()
return table.concat({tostring(npc.online),tostring(alive),npc:community(),npc:rank(),terrain==65535 and -1 or terrain,npc:travel_speed(),npc:current_level_travel_speed(),relation_registry.get_general_goodwill_between(npc.id,0)},'|')
""",str(id))

func inspect_faction_relation(from_community: String, to_community: String) -> int:
    return _relation(from_community,to_community,0,false)

func set_faction_relation(from_community: String, to_community: String, value: int) -> int:
    return _relation(from_community,to_community,value,true)

func _relation(a: String, b: String, value: int, write: bool) -> int:
    if not a.is_valid_ascii_identifier() or not b.is_valid_ascii_identifier() or a.length()>63 or b.length()>63 or value< -1000 or value>1000 or (write and a==b):
        return _fail("relation","Invalid community pair or value")
    var code := COMMUNITY%a+"local sender=community "+COMMUNITY%b
    if write:
        code += "relation_registry.set_community_relation(sender,community,%d) "%value
    return _request("relation",code+"return sender..'|'..community..'|'..relation_registry.community_relation(sender,community)")

func _unlock(item_id: int):
    if is_instance_valid(world) and world._trading.get(item_id)==get_instance_id():
        world._trading.erase(item_id)

func _end_trade(token: int, success: bool):
    var state: Dictionary = _trades[token]
    _trades.erase(token)
    _unlock(state.item)
    if _trades.is_empty():
        set_process(false)
    if success:
        trade_completed.emit(token,state.item,state.to)
    else:
        command_failed.emit(token,"trade","Ownership was not confirmed in time")

func _process(_delta: float):
    var now := Time.get_ticks_msec()
    for token in _trades.keys():
        if not _trades.has(token):
            continue
        var state: Dictionary = _trades[token]
        if not is_instance_valid(world) or now>state.deadline:
            _end_trade(token,false)
        elif not state.checking and now>=state.next:
            state.next = now+100
            var check := world.query_alife(state.item)
            if check:
                _confirmations[check] = token
                state.checking = true

func _exit_tree():
    _cancel()

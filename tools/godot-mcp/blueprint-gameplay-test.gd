extends SceneTree
const World = preload("res://addons/gamma_core/r4_world.gd")
const Gameplay = preload("res://addons/gamma_core/r4_gameplay.gd")
const EnvironmentNode = preload("res://addons/gamma_core/environment_node.gd")
var responses := {}
var errors := {}
var receipts := {}
var world
var game
var environment

func _initialize():
    go.call_deferred()

func check(token: int) -> Array:
    var start := Time.get_ticks_msec()
    while token>0 and not responses.has(token) and not errors.has(token) and Time.get_ticks_msec()-start<3500:
        await process_frame
    print("REQUEST ",token," ",responses.get(token,errors.get(token,"timeout")))
    return responses.get(token,[])

func go():
    world = World.new()
    world.filesystem = OS.get_cmdline_user_args()[0]
    world.take_input = false
    game = Gameplay.new()
    game.name = "Gameplay"
    world.add_child(game)
    environment = EnvironmentNode.new()
    environment.r4_world = world
    world.add_child(environment)
    game.player_status.connect(func(t,h,p,s,r,m,a): responses[t]=[h,p,s,r,m,a])
    game.time_received.connect(func(t,h,m,f): responses[t]=[h,m,f])
    game.item_given.connect(func(t,s,id): responses[t]=[s,id])
    game.wallet_changed.connect(func(t,b): responses[t]=[b])
    game.item_checked.connect(func(t,s,found,id): responses[t]=[s,found,id])
    game.npc_received.connect(func(t,id,c,g,a): responses[t]=[id,c,g,a])
    game.command_failed.connect(func(t,action,why): errors[t]=[action,why])
    game.inventory_page.connect(func(t,id,total,first,ids,sections): responses[t]=[id,total,first,ids,sections])
    game.item_details.connect(func(t,id,owner,s,c,p,w,q): responses[t]=[id,owner,s,c,p,w,q])
    game.weapon_state.connect(func(t,id,n,cap,kind,c): responses[t]=[id,n,cap,kind,c])
    game.npc_behavior.connect(func(t,id,talk,trade,vision,enemy,sees): responses[t]=[id,talk,trade,vision,enemy,sees])
    game.trade_completed.connect(func(t,id,owner): receipts[t]=[id,owner])
    game.trade_submitted.connect(func(t,id,owner,m,n): responses[t]=[id,owner,m,n])
    game.faction_status.connect(func(t,c,g): responses[t]=[c,g])
    game.faction_relation.connect(func(t,a,b,g): responses[t]=[a,b,g])
    game.server_stalker.connect(func(t,id,on,alive,community,rank,terrain,speed,level_speed,total): responses[t]=[id,on,alive,community,rank,terrain,speed,level_speed,total])
    game.simulation_policy.connect(func(t,id,on,a,b): responses[t]=[id,on,a,b])
    game.health_changed.connect(func(t,id,h): responses[t]=[id,h])
    game.equipment_changed.connect(func(t,slot,id): responses[t]=[slot,id])
    game.active_weapon.connect(func(t,id,state,ready): responses[t]=[id,state,ready])
    game.weapon_command.connect(func(t,id,action): responses[t]=[id,action])
    game.trace_result.connect(func(t,h,p,d,id,element): responses[t]=[h,p,d,id,element])
    game.hit_submitted.connect(func(t,id): responses[t]=[id])
    game.local_lights.connect(func(t,mask): responses[t]=[mask])
    var marker := preload("res://addons/gamma_core/r4_spawn.gd").new()
    marker.name = "Stalker"
    marker.auto_spawn = false
    marker.section = "sim_default_stalker_1"
    marker.position = Vector3(258.04,20.01,-550.824)
    marker.failed.connect(func(why): errors[-1]=why)
    world.add_child(marker)
    var graph: Script
    for i in Engine.get_script_language_count():
        var lang = Engine.get_script_language(i)
        if lang.has_method("get_blueprint_templates"):
            for t in lang.get_blueprint_templates("Node"):
                if t.name=="Gamma Stalker":
                    graph = lang.make_blueprint(t.content,"Encounter","Node")
    var path := "user://encounter_%d.torch"%OS.get_process_id()
    if not graph or ResourceSaver.save(graph,path)!=OK:
        quit(2)
        return
    var node := Node.new()
    node.set_script(ResourceLoader.load(path,"",ResourceLoader.CACHE_MODE_IGNORE))
    DirAccess.remove_absolute(path)
    world.add_child(node)
    var reward := []
    game.wallet_changed.connect(func(_token,total): reward.append(total))
    root.add_child(world)
    await world.world_ready
    var wait_start := Time.get_ticks_msec()
    while reward.is_empty() and errors.is_empty() and Time.get_ticks_msec()-wait_start<6000:
        await process_frame
    print("ENCOUNTER ",marker.spawned_id," reward ",reward," errors ",errors)
    if reward.is_empty():
        world.shutdown()
        quit(2)
        return
    var rejected:bool=not world.runtime.advance_time(1441) and not world.runtime.set_time_factor(NAN)
    rejected=rejected and not world.runtime.change_stalker_goodwill(marker.spawned_id,1001)
    rejected=rejected and not world.runtime.set_simulation_policy(marker.spawned_id,false,false)
    rejected=rejected and not world.runtime.configure_stalker(4294967297,true,true,true)
    var status := await check(game.request_player_status())
    var clock := await check(game.request_time())
    var money := await check(game.change_money(17))
    var item := await check(game.give_item("bandage"))
    var inventory := await check(game.check_item("bandage"))
    var bad: int = game.give_item("gre_missing_item")
    await check(bad)
    var npc := [marker.spawned_id]
    var before := []
    var after := []
    if npc and npc[0]>0:
        before = await check(game.inspect_stalker(npc[0]))
        after = await check(game.change_stalker_goodwill(npc[0],10))
    var changed := await check(game.advance_time(5))
    var rate := await check(game.set_time_factor(2))
    var elapsed:int=(60*(rate[0]-clock[0])+rate[1]-clock[1]+1440)%1440 if clock and rate else -1
    print("NATIVE CLOCK ",clock," -> ",rate," elapsed ",elapsed," rejected ",rejected)
    var fog: bool = environment.configure_fog(100,50,1,50,0,100,100,100)
    var start := Time.get_ticks_msec()
    while absf(world.current.density-0.45)>0.003 and Time.get_ticks_msec()-start<3000:
        await process_frame
    print("FOG ",fog," ",world.current.density)
    var passed: bool = rejected and elapsed>=5 and elapsed<=6 and status and status[5] and reward[0]==status[4] and clock and money==[status[4]+17] and item and inventory and inventory[1] and errors.has(bad) and before and after and after[2]==before[2]+10 and changed and rate and is_equal_approx(rate[2],2.0) and fog and absf(world.current.density-0.45)<0.003
    var extra := await exercise_gameplay(marker.spawned_id,item[1],money[0])
    var effects := await exercise_renderer_and_weapon()
    var offline := await exercise_offline(marker.spawned_id)
    print("GAMEPLAY GROUPS actor ",passed," inventory ",extra," weapon ",effects," alife ",offline)
    passed = passed and extra and effects and offline
    world.shutdown()
    if passed:
        print("GRE GAMEPLAY OK")
    quit(0 if passed else 2)

func exercise_gameplay(id: int, item_id: int, balance: int) -> bool:
    var bag := await check(game.request_inventory(0,0))
    var details := await check(game.inspect_item(item_id))
    var policy := await check(game.set_simulation_policy(id,true,false))
    var disabled:=await check(game.configure_stalker(id,false,false,false))
    var behavior := await check(game.configure_stalker(id,true,true,true))
    print("NATIVE NPC ",disabled," -> ",behavior)
    if disabled.slice(1,4)!=[false,false,false] or behavior.slice(1,4)!=[true,true,true]:return false
    var sale: int = game.trade_item(id,item_id,false,0)
    var duplicate: int = game.trade_item(id,item_id,false,0)
    var sell := await check(sale)
    await create_timer(0.6).timeout
    var receipt := await check(game.inspect_item(item_id))
    var purchase: int = game.trade_item(id,item_id,true,7)
    var buy := await check(purchase)
    for i in 30:
        if receipts.has(purchase):
            break
        await create_timer(0.1).timeout
    print("RECEIPTS ",receipts," duplicate ",duplicate)
    if duplicate or receipts.get(sale)!=[item_id,id] or receipts.get(purchase)!=[item_id,0]:
        return false
    var returned := await check(game.inspect_item(item_id))
    var f := await check(game.faction_goodwill("stalker",0))
    var f2 := await check(game.faction_goodwill("stalker",5))
    var hp := await check(game.change_health(0,-0.02))
    var weapon := await check(game.give_item("wpn_pm"))
    var mag := []
    var repaired := []
    if weapon:
        await create_timer(0.2).timeout
        mag = await check(game.set_magazine(weapon[1],3))
        repaired = await check(game.set_item_condition(weapon[1],0.8))
        var overflow: int = game.set_magazine(weapon[1],500)
        if await check(overflow):
            return false
    print("INVENTORY TEST ",errors," owner ",details[1] if details else -1," balance ",balance," sale ",sell," purchase ",buy," repair ",repaired)
    return bag and bag[1]>0 and details and details[1]==0 and policy and behavior and sell and receipt and receipt[1]==id and buy and buy[2]==balance-7 and returned and returned[1]==0 and f and f2 and f2[1]==f[1]+5 and hp and hp[1]<0.99 and mag and mag[1]==3 and repaired and is_equal_approx(repaired[3],0.8)

func exercise_renderer_and_weapon() -> bool:
    var pos := Vector3(257,21,-550)
    environment.configure_clock(12,0,50,20)
    for i in range(1,5):
        environment.configure_lamp(i,pos+Vector3(i,0,0),4,Color.WHITE,1.2,i==4)
    environment.configure_mist_volume(pos,15,65,18,6,55)
    await create_timer(0.6).timeout
    var sun := await check(game.request_local_lights())
    environment.configure_clock(0,0,50,20)
    await create_timer(0.6).timeout
    var moon := await check(game.request_local_lights())
    for i in range(1,5):
        environment.configure_lamp(i,pos,4,Color.WHITE,0,false)
    environment.configure_mist_volume(pos,15,65,18,6,0)
    await create_timer(0.6).timeout
    var off := await check(game.request_local_lights())
    print("LIGHTS ",sun,moon,off)
    var ground := await check(game.trace_segment(pos,pos-Vector3.UP*9,true,true))
    var hit := await check(game.submit_hit(0,0,"strike",0.002,0,Vector3.UP))
    var los := await check(game.trace_aim(50))
    print("TRACE ",ground,hit,los)
    if not ground or not ground[0] or ground[3]!=-1 or ground[4]<0 or not hit or not los:
        return false
    var slot := await check(game.equip_player_slot(2))
    if not slot:
        return false
    var idle := false
    for i in 32:
        await create_timer(0.25).timeout
        var current := await check(game.inspect_active_weapon())
        if current and current[0]==slot[1] and current[1]==0:
            idle = true
            break
    if not idle:
        return false
    var initial := await check(game.set_magazine(slot[1],4))
    var shot := await check(game.fire_once())
    await create_timer(0.6).timeout
    var fired := await check(game.request_weapon(slot[1]))
    var reload := await check(game.reload_weapon())
    await create_timer(4.0).timeout
    var final := await check(game.request_weapon(slot[1]))
    print("WEAPON TEST ",initial,shot,fired,reload,final)
    return sun==[23] and moon==[31] and off==[0] and initial and shot and fired and fired[1]<initial[1] and reload and final and final[1]>fired[1]

func exercise_offline(id: int) -> bool:
    var original := await check(game.inspect_server_stalker(id))
    if not original:
        return false
    var move_off := await check(game.set_simulation_policy(id,false,true))
    var away := await wait_online_state(id,false)
    if not move_off or not away:
        return false
    if world.runtime.set_stalker_travel(id,NAN,1.75) or world.runtime.set_stalker_standing(id,100001,65):return false
    var speed := await check(game.set_stalker_travel(id,1.25,1.75))
    var rank := await check(game.set_stalker_standing(id,500,65))
    var move_on := await check(game.set_simulation_policy(id,true,false))
    if not move_on or move_on.slice(1,4)!=[false,true,false]:return false
    var back := await wait_online_state(id,true)
    if not back or back[0]!=id or back[6]!=1.25 or back[7]!=1.75:return false
    var live := await check(game.inspect_stalker(id))
    print("ALIFE ROUNDTRIP ",original,away,speed,rank,move_on,back,live)
    var standing := await check(game.inspect_faction_relation("stalker","bandit"))
    if not standing:
        return false
    var edited := await check(game.set_faction_relation("stalker","bandit",-337))
    var restored := await check(game.set_faction_relation("stalker","bandit",standing[2]))
    return edited and edited[2]==-337 and restored==standing and speed and is_equal_approx(speed[6],1.25) and is_equal_approx(speed[7],1.75) and rank and rank[4]==500 and move_on and back and back[4]==500 and live and back[8]==65 and rank[8]==65

func wait_online_state(id: int, expected: bool) -> Array:
    for i in 24:
        await create_timer(0.25).timeout
        var found := await check(game.inspect_server_stalker(id))
        if found and found[1]==expected and world.has_active_object(id)==expected:
            return found
    return []

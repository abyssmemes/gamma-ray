extends SceneTree
const World = preload("res://addons/gamma_core/r4_world.gd")
const Gameplay = preload("res://addons/gamma_core/r4_gameplay.gd")
const EnvironmentNode = preload("res://addons/gamma_core/environment_node.gd")
var responses := {}
var errors := {}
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
    var fog: bool = environment.configure_fog(100,50,1,50,0,100,100,100)
    var start := Time.get_ticks_msec()
    while absf(world.current.density-0.45)>0.003 and Time.get_ticks_msec()-start<3000:
        await process_frame
    print("FOG ",fog," ",world.current.density)
    var passed: bool = status and status[5] and reward[0]==status[4] and clock and money==[status[4]+17] and item and inventory and inventory[1] and errors.has(bad) and before and after and after[2]==before[2]+10 and changed and rate and is_equal_approx(rate[2],2.0) and fog and absf(world.current.density-0.45)<0.003
    world.shutdown()
    if passed:
        print("GRE GAMEPLAY OK")
    quit(0 if passed else 2)

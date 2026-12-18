extends Node

var items := []

func _ready():
    var stage := load("res://author.tscn").instantiate() as Node3D
    var world := stage.get_node("World") as GammaR4World
    var panel := world.get_node("Dialogue") as GammaDialogue
    world.take_input = false
    world.filesystem = OS.get_cmdline_user_args()[0]
    var squad := stage.get_node("World/Rangers") as GammaR4Squad
    world.water_reflections = false
    world.light_history = 0
    world.reflection_probe = false
    world.aim_edge_blur = 8
    world.hdr_lighting = false
    var dxr := OS.get_cmdline_user_args().has("dxr")
    var paths := []
    var rays := []
    var transport := []
    world.light_transport.connect(func(probe,two,_history,hdr):
        if probe and two and hdr:
            transport.append(true))
    world.lighting_report.connect(func(mask,faces,builds,dispatches,fallback):
        paths.append(mask)
        if mask==16256 and faces>0 and builds>0 and dispatches>0 and fallback==0:
            rays.append([faces,builds,dispatches]))
    var optics := []
    world.horizon_applied.connect(func(_r,m,_size): optics.append(m))
    var bursts := []
    var emitter := world.get_node("Emitter") as GammaAirEmitter
    emitter.emitted.connect(func(token): bursts.append(token))
    var service := world.get_node("Gameplay2") as GammaR4Gameplay
    service.item_given.connect(func(_t,s,id): items.append([s,id]))
    add_child(stage)
    var start := Time.get_ticks_msec()
    while Time.get_ticks_msec()-start<45000 and not panel.is_open():
        await get_tree().process_frame
    var ok := panel.choose(0)
    while Time.get_ticks_msec()-start<50000 and (not optics.has(31) or bursts.is_empty() or items.is_empty() or squad.is_busy() or squad.squad_id<1):
        await get_tree().process_frame
    ok = ok and not OS.has_feature("editor") and items.size()==1 and items[0][0]=="medkit" and items[0][1]>0
    print("AIR GRAPH ",bursts)
    ok = ok and bursts.size()==1 and squad.members().size()>=2 and squad.route_target>0 and panel.progress.last_choice(panel.character_key,panel.topic)==0
    print("PLAYER RANGERS ",squad.squad_id," ",squad.members()," ",squad.route_target)
    var leader := world.get_node("CommanderLink") as GammaR4Object
    var follower := world.get_node("StalkerLink2") as GammaR4Object
    print("LINK TARGETS ",leader.tracked_id()," ",follower.tracked_id())
    ok = ok and leader.tracked_id()==squad.commander_id and leader.tracked_id()>0 and follower.tracked_id()>0 and follower.tracked_id()==world.get_node("Stalker2").spawned_id
    print("OPTICS GRAPH ",optics," ",world.aperture_radius," ",world.aim_edge_blur," ",paths)
    ok = ok and optics.has(31) and world.post_mode==1 and world.aperture_radius==14 and world.aim_edge_blur==65 and world.light_history==72 and world.reflection_probe and world.water_reflections and paths.has(16256 if dxr else 384)
    if dxr:
        print("EXPORTED DXR ",rays)
        print("EXPORTED TRANSPORT ",transport)
        ok = ok and not rays.is_empty() and not transport.is_empty() and world.second_bounce
    world.shutdown()
    if ok:
        print("GRE PLAYER OK ",items)
    get_tree().quit(0 if ok else 3)

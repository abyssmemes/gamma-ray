extends SceneTree

func _initialize():
    run.call_deferred()

func run():
    var stage := load("res://author.tscn").instantiate() as Node3D
    var world := stage.get_node("World") as GammaR4World
    var weather := stage.get_node("Weather") as GammaEnvironment
    var progress := stage.get_node("Weather/Progress") as GammaProgress
    var patrol := stage.get_node("Weather/Patrol") as GammaDistrictPatrol
    var marker := world.get_node("Stalker") as GammaR4Spawn
    var supply := world.get_node("Supply") as GammaR4Spawn
    var game := world.get_node("Gameplay") as GammaR4Gameplay
    var panel := world.get_node("Dialogue") as GammaDialogue
    var squad := world.get_node("Rangers") as GammaR4Squad
    world.water_reflections = false
    world.light_history = 0
    world.reflection_probe = false
    world.native_distance = 250
    world.configure_native_characters(false,false,20,false)
    world.display_hdr = true
    world.aim_edge_blur = 8
    world.hdr_lighting = false
    var paths := []
    world.lighting_report.connect(func(mask,_faces,_builds,_dispatches,_fallback): paths.append(mask))
    var optics := []
    world.horizon_applied.connect(func(_r,m,_size): optics.append(m))
    var bursts := []
    var emitter := world.get_node("Emitter") as GammaAirEmitter
    emitter.emitted.connect(func(token): bursts.append(token))
    var orders := []
    squad.relation_changed.connect(func(id,stance): orders.append([id,stance]))
    var meds := []
    world.get_node("Gameplay2").item_given.connect(func(_token,section,id): meds.append([section,id]))
    var reward := []
    var alife := []
    var signals_from_lua: Array=[]
    var ids: Array=[]
    world.script_event.connect(func(topic,payload):signals_from_lua.append([topic,payload]))
    world.resident_changed.connect(func(id,record):
        if record.online and not ids.has(id):ids.append(id))
    world.filesystem = OS.get_cmdline_user_args()[0]
    world.take_input = false
    world.alife_resolved.connect(func(_token,id,section,_p,_online,_g,_cell,_parent): alife.append([id,section]))
    game.wallet_changed.connect(func(_token,total): reward.append(total))
    root.add_child(stage)
    current_scene = stage
    var start := Time.get_ticks_msec()
    while (reward.is_empty() or alife.is_empty() or weather.parameters().Leaves!=70) and Time.get_ticks_msec()-start<40000:
        await process_frame
    while not panel.is_open() and Time.get_ticks_msec()-start<40000:
        await process_frame
    var did_open := panel.is_open()
    if did_open:
        if DisplayServer.get_name()!="headless":
            for frame in 12:
                await process_frame
            await RenderingServer.frame_post_draw
            root.get_texture().get_image().save_png("res://dialogue.png")
        var accept := InputEventKey.new()
        accept.keycode = KEY_1
        accept.pressed = true
        root.push_input(accept)
        accept.pressed = false
        root.push_input(accept)
    for i in 100:
        if meds:
            break
        await process_frame
    print("DIALOGUE ",did_open," ",meds," ",panel.next_line()," ",orders)
    var remembered := panel.progress.encounter_count(panel.character_key,panel.topic)==1 and panel.next_line()==panel.follow_up[0]
    var formed: bool = orders.size()==1 and squad.squad_id>0 and squad.members().size()>=2 and squad.route_target>0 and orders[0]==[squad.squad_id,"friend"]
    var zone := world.get_node("Trigger") as Area3D
    var r4_progress := world.get_node("Progress") as GammaProgress
    var r4_patrol := world.get_node("Patrol") as GammaDistrictPatrol
    var track := world.get_node("PlayerLink") as GammaR4Object
    print("LINK ",track.online," ",track.global_position," ",zone.collision_mask)
    var was_locked := r4_patrol.closed==1 and r4_progress.counter("supplies")==0
    var start_point := track.global_position
    var forward := world.look_direction()
    forward.y = 0
    var key := InputEventKey.new()
    key.physical_keycode = KEY_W
    key.pressed = true
    world.take_input = true
    world._focused = true
    world.capture_mouse = false
    world._input(key)
    var walk := Time.get_ticks_msec()
    while r4_patrol.closed!=0 and Time.get_ticks_msec()-walk<5000:
        await process_frame
    world.set_player_input(false,false)
    var travelled := start_point.distance_to(track.global_position)
    print("WALK ",travelled," ",forward.normalized())
    for i in 8:
        await physics_frame
    var unlocked := travelled>0.9 and r4_patrol.closed==0 and r4_progress.counter("supplies")==1
    print("R4 ZONE ",was_locked," -> ",unlocked)
    var visitor := CharacterBody3D.new()
    var shape := CollisionShape3D.new()
    shape.shape = BoxShape3D.new()
    visitor.add_child(shape)
    stage.add_child(visitor)
    for i in 6:
        await physics_frame
    print("AIR GRAPH ",bursts)
    var valid: bool = bursts.size()==1 and remembered and formed and did_open and meds.size()==1 and meds[0][0]=="medkit" and not panel.is_open() and was_locked and unlocked and reward.size()==1 and alife.has([supply.spawned_id,"bandage"]) and marker.spawned_id>0 and world.sunlight==0.75 and world.fog_density==0.5
    valid = valid and progress.patrol==patrol and patrol.closed==0 and progress.objective_state("outpost")==2 and progress.counter("supplies")==1 and weather.parameters().Rain==65 and weather.parameters().Leaves==70
    print("REOPEN ",reward," ",alife," NPC ",marker.spawned_id," gate ",patrol.closed," supplies ",progress.counter("supplies"))
    var player_state:=world.read_entity(0)
    print("DYNAMICS GRAPH ",world.scene_body_limit," radius ",world.scene_body_radius," actor ",player_state!=null)
    valid=valid and world.scene_body_limit==24 and world.scene_body_radius==8.0 and player_state and player_state.is_actor()
    var leader := world.get_node("CommanderLink") as GammaR4Object
    var follower := world.get_node("StalkerLink2") as GammaR4Object
    print("LINK TARGETS ",leader.tracked_id()," ",follower.tracked_id())
    valid = valid and leader.tracked_id()==squad.commander_id and leader.tracked_id()>0 and follower.tracked_id()>0 and follower.tracked_id()==world.get_node("Stalker2").spawned_id
    print("OPTICS GRAPH ",optics," ",world.aperture_radius," ",world.aim_edge_blur," ",paths)
    valid = valid and optics.has(31) and world.post_mode==1 and world.aperture_radius==14 and world.native_distance==550 and world.native_characters and world.native_hands and world.character_distance==120 and world.trace_characters and not world.display_hdr and world.aim_edge_blur==65 and world.light_history==72 and world.reflection_probe and world.water_reflections and paths.has(384)
    print("SIMULATION GRAPH ",signals_from_lua," TRACKED ",ids)
    valid = valid and ids.has(0) and not signals_from_lua.is_empty() and signals_from_lua[0][0]=="simulation.ready"
    world.shutdown()
    if valid:
        print("GRE AUTHOR PLAY OK")
    quit(0 if valid else 2)

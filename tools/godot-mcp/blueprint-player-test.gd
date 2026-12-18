extends Node

var items := []

func _ready():
    var stage := load("res://author.tscn").instantiate() as Node3D
    var world := stage.get_node("World") as GammaR4World
    var panel := world.get_node("Dialogue") as GammaDialogue
    var notices: Array=[]
    var live_ids: Array=[]
    world.script_event.connect(func(topic,_payload):notices.append(topic))
    world.resident_changed.connect(func(id,record):
        if record.online and not live_ids.has(id):live_ids.append(id))
    world.take_input = false
    world.filesystem = OS.get_cmdline_user_args()[0]
    var squad := stage.get_node("World/Rangers") as GammaR4Squad
    world.water_reflections = false
    world.light_history = 0
    world.reflection_probe = false
    world.aim_edge_blur = 8
    world.hdr_lighting = false
    var native_mode := OS.get_cmdline_user_args().has("native")
    var native_frames := []
    var poses := []
    world.native_skins.connect(func(parts,hands,bones,triangles):
        if hands>0 and bones>0:poses.append([parts,hands,bones,triangles]))
    world.native_frame.connect(func(frames,solid,alpha,triangles,textures,returned,error):
        if frames>0 and solid>0 and alpha>0 and textures>0 and returned>0 and not error:
            native_frames.append([frames,solid,alpha,triangles,textures,returned]))
    var post_mask := 31
    var dxr := OS.get_cmdline_user_args().has("dxr")
    var paths := []
    var rays := []
    var transport := []
    world.light_transport.connect(func(probe,two,_history,hdr):
        if (probe or native_mode) and two and hdr:
            transport.append(true))
    world.lighting_report.connect(func(mask,faces,builds,dispatches,fallback):
        paths.append(mask)
        if mask==16256 and faces>0 and builds>0 and (native_mode or dispatches>0) and fallback==0:
            rays.append([faces,builds,dispatches]))
    var optics := []
    world.horizon_applied.connect(func(_r,m,_size): optics.append(m))
    var bursts := []
    var emitter := world.get_node("Emitter") as GammaAirEmitter
    emitter.emitted.connect(func(token): bursts.append(token))
    var service := world.get_node("Gameplay2") as GammaR4Gameplay
    service.item_given.connect(func(_t,s,id): items.append([s,id]))
    var shared:=GammaWorld3D.new()
    var stream:=GammaALife3D.new()
    stream.radius=1024
    stream.max_active=3
    stream.activation_budget=2
    stream.scan_budget=256
    world.add_child(stream)
    var carriage:=install_guide(world)
    shared.add_child(stage)
    # This scene also contains an independent first-person camera. Stream
    # the embedded actor for this test regardless of the active viewport.
    shared.observer_path=shared.get_path_to(world.get_node("PlayerLink"))
    add_child(shared)
    var start := Time.get_ticks_msec()
    while Time.get_ticks_msec()-start<45000 and not panel.is_open():
        await get_tree().process_frame
    var ok := panel.choose(0)
    while Time.get_ticks_msec()-start<50000 and (not optics.has(post_mask) or bursts.is_empty() or items.is_empty() or squad.is_busy() or squad.squad_id<1):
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
    ok = ok and optics.has(post_mask) and world.post_mode==1 and world.aperture_radius==14 and world.aim_edge_blur==65 and world.light_history==72 and world.reflection_probe and world.water_reflections and paths.has(16256 if dxr else 384)
    if dxr:
        print("EXPORTED DXR ",rays)
        print("EXPORTED TRANSPORT ",transport)
        ok = ok and not rays.is_empty() and not transport.is_empty() and world.second_bounce
    if native_mode:
        for i in 12:
            if not native_frames.is_empty():
                break
            world.request_horizon_state()
            await get_tree().create_timer(.15).timeout
        print("EXPORTED NATIVE ",native_frames)
        print("EXPORTED SKINNING ",poses)
        ok = ok and not poses.is_empty() and world.native_characters and world.trace_characters
        var driver := RenderingServer.get_current_rendering_driver_name()
        await RenderingServer.frame_post_draw
        print("EXPORTED OUTPUT ",driver," HDR REQUEST ",world.display_hdr," LINEAR ",get_window().get_output_max_linear_value())
        ok = ok and driver=="d3d12" and world.native_level and world.display_hdr and not native_frames.is_empty() and world.texture is Texture2DRD
        var plants:=world.ground_cover_instances()
        var cover_graph:=Node.new()
        cover_graph.set_script(load("res://cover-test.torch"))
        world.add_child(cover_graph)
        for i in 6:await get_tree().physics_frame
        print("EXPORTED COVER GRAPH ",plants," -> ",world.ground_cover_instances())
        ok=ok and plants>0 and world.ground_cover_distance==0 and world.ground_cover_instances()==0
        cover_graph.queue_free()
        ok=ok and world.configure_ground_cover(36)
    var actor_physics:=world.get_motion(0) as CharacterBody3D
    print("EXPORTED PHYSICS ",ProjectSettings.get_setting("physics/3d/physics_engine")," actor ",actor_physics!=null)
    ok=ok and actor_physics!=null and ProjectSettings.get_setting("physics/3d/physics_engine")=="Jolt Physics"
    print("EXPORTED SIMULATION ",notices," ",live_ids)
    ok = ok and notices.has("simulation.ready") and live_ids.has(0)
    var ids:=stream.resident_ids()
    print("EXPORTED ALIFE ",ids)
    ok=ok and not ids.is_empty() and ids.size()<=3
    for id in ids:
        var resident:=stream.get_resident(id)
        ok=ok and resident!=null and resident.get_meta("alife_id")==id and shared.identify(resident)!=&""
    if ok:
        ok=await check_simulation_commands(service,follower.tracked_id())
    if ok:
        ok=await check_impact_graph(world,actor_physics)
    if ok:
        ok=await preload("res://step-test.gd").check(world,actor_physics)
    print("EXPORTED GUIDE ",carriage.position," progress ",world.load_fraction())
    ok=ok and absf(carriage.position.x-.3)<.02 and world.load_fraction()==1.0
    if native_mode and ok:
        ok=await preload("res://shared-frame-test.gd").check(world)
    world.shutdown()
    ok=ok and stream.resident_ids().is_empty()
    if ok:
        print("GRE PLAYER OK ",items)
    get_tree().quit(0 if ok else 3)

# Only the exported Orchestrator graph changes the player's damage multiplier.
# A failed connection or stripped graph keeps the second hit damaging.
func check_impact_graph(world:GammaR4World,actor:CharacterBody3D) -> bool:
    var graph:=Node.new()
    graph.set_script(load("res://impact-test.torch"))
    world.add_child(graph)
    var impacts:Array=[]
    world.character_impact.connect(func(id,speed,power,_point,_normal):
        if id==0:impacts.append([speed,power]))
    for trial in 2:
        if not is_instance_valid(actor) or actor!=world.get_motion(0):return false
        var before:=world.read_entity(0).health()
        if not world.drive_character(0,Vector3.ZERO,true,4.0):return false
        for tick in 7:await get_tree().physics_frame
        impacts.clear()
        actor.velocity=Vector3.DOWN*19.0
        for tick in 25:await get_tree().physics_frame
        var after:=world.read_entity(0).health()
        print("EXPORTED IMPACT ",trial," hp ",before," -> ",after," events ",impacts)
        if impacts.size()!=1 or impacts[0][0]<18.0:return false
        if trial==0 and (impacts[0][1]<=0 or after>=before):return false
        if trial==1 and (impacts[0][1]!=0 or after<before-.001):return false
    graph.queue_free()
    return true

# No GDScript command starts the motor. An exported graph awaits loading_finished.
func install_guide(world:GammaR4World) -> RigidBody3D:
    var anchor:=StaticBody3D.new()
    var carriage:=RigidBody3D.new()
    carriage.gravity_scale=0
    carriage.collision_layer=0
    carriage.collision_mask=0
    var box:=CollisionShape3D.new()
    box.shape=BoxShape3D.new()
    carriage.add_child(box)
    var guide:=Generic6DOFJoint3D.new()
    guide.name="TestGuide"
    var drive:=GammaJointDrive3D.new()
    drive.name="Drive"
    drive.mode=GammaJointDrive3D.Drive.GUIDE
    drive.start_enabled=false
    drive.upper=.3
    guide.add_child(drive)
    world.add_child(anchor)
    world.add_child(carriage)
    world.add_child(guide)
    guide.node_a=guide.get_path_to(anchor)
    guide.node_b=guide.get_path_to(carriage)
    var graph:=Node.new()
    graph.set_script(load("res://guide-test.torch"))
    world.add_child(graph)
    return carriage

func check_simulation_commands(service:GammaR4Gameplay,id:int) -> bool:
    var received:Dictionary={}
    service.time_received.connect(func(token,hour,minute,rate):received[token]=[hour,minute,rate])
    service.server_stalker.connect(func(token,who,online,alive,team,rank,_terrain,map_speed,level_speed,standing):
        received[token]=[who,online,alive,team,rank,map_speed,level_speed,standing])
    var clock:=service.request_time()
    var resident:=service.inspect_server_stalker(id)
    if not clock or not resident or clock==resident:return false
    for i in 90:
        if received.has(clock) and received.has(resident):break
        await get_tree().physics_frame
    if not received.has(clock) or not received.has(resident):return false
    print("EXPORTED CLOCK ",received[clock]," SERVER STALKER ",received[resident])
    return received[clock][2]>0 and received[resident][0]==id and received[resident][2]

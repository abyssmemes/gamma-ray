extends SceneTree

const Model = preload("res://addons/gamma_core/environment.gd")

func _initialize():
    run.call_deferred()

func run():
    assert(ClassDB.class_exists("GammaWorldRuntime") and ClassDB.class_exists("GammaPatrolGraph"))
    assert(ClassDB.class_exists("GammaR4Runtime") and ClassDB.class_has_method("GammaR4Runtime","execute_lua"))
    assert(ClassDB.class_exists("GammaDistrictSimulation") and ClassDB.class_exists("GammaXRayLevel"))
    assert(ClassDB.class_has_method("GammaWorldRuntime","exchange_layers"))
    for native in [["GammaSettings","spawn_item"],["GammaSettings","load_directory"],["GammaLevelNavigation","find_path"],["GammaLifeGraph","find_route"],["GammaXRayDatabase","read_file"],["GammaALife3D","get_resident"],["GammaWorld3D","ray_query"],["GammaRegion3D","restore_region"],["GammaR4Runtime","collision_window"],["GammaR4Runtime","start_shared"],["GammaR4Runtime","step"],["GammaR4Runtime","alife_page"],["GammaR4Runtime","physics_body"],["GammaR4Runtime","invoke_lua"],
            ["GammaSkeletonAsset","decode_model"],["GammaSkeletonAsset","animation"],["GammaR4Runtime","add_skinned_geometry"],["GammaWorld3D","launch_round"],["GammaCharacterBody3D","advance_motion"],["GammaR4Runtime","read_entity"],["GammaGameEntity","inventory_ids"],["GammaGameEntity","is_weapon"],
            ["GammaR4Runtime","inspect_body"],["GammaR4Runtime","get_body"],["GammaR4Runtime","adopt_body"],
            ["GammaR4Runtime","release_body"],["GammaR4Runtime","begin_geometry"],["GammaR4Runtime","add_geometry"],
            ["GammaR4Runtime","draw_geometry"],["GammaR4Runtime","inspect_motion"],
            ["GammaR4Runtime","adopt_motion"],["GammaR4Runtime","get_motion"],["GammaR4Runtime","release_motion"],
            ["GammaR4Runtime","drive_character"],["GammaR4Runtime","request_inventory"],["GammaR4Runtime","change_health"],
            ["GammaR4Runtime","weapon_details"],["GammaR4Runtime","item_details"],["GammaR4Runtime","fire_once"],
            ["GammaR4Runtime","set_impact_damage"],["GammaR4Runtime","take_motion_events"],["GammaR4Runtime","joint_load"],
            ["GammaR4Runtime","configure_guide"],["GammaR4Runtime","set_joint_drive"],
            ["GammaR4Runtime","request_time"],["GammaR4Runtime","advance_time"],["GammaR4Runtime","set_time_factor"],
            ["GammaR4Runtime","inspect_stalker"],["GammaR4Runtime","change_stalker_goodwill"],
            ["GammaR4Runtime","configure_stalker"],["GammaR4Runtime","set_simulation_policy"],
            ["GammaR4Runtime","inspect_server_stalker"],["GammaR4Runtime","set_stalker_travel"],
            ["GammaR4Runtime","set_stalker_standing"]]:
        if not ClassDB.class_has_method(native[0],native[1]):
            push_error("Missing world binding "+str(native))
            quit(2)
            return
    assert(not ClassDB.class_exists("GammaRuntime"))
    var missing := ["Gamma R4","Gamma Stalker","Gamma Outpost","Gamma Atmosphere","Gamma Dialogue","Gamma Rangers","Gamma Air","Gamma Optics","Gamma Simulation","Gamma Dynamics","Gamma Routes","Gamma Inventory","Gamma Player","Gamma Weapon","Gamma Animation"]
    for i in Engine.get_script_language_count():
        var language = Engine.get_script_language(i)
        if language.has_method("get_blueprint_templates"):
            for t in language.get_blueprint_templates("Node"):
                if t.name in missing:
                    var graph: Script = language.make_blueprint(t.content,"Rules","Node")
                    var path := "user://gre_test_%d_%d.torch" % [OS.get_process_id(),Time.get_ticks_usec()]
                    if graph and ResourceSaver.save(graph,path)==OK:
                        var loaded := ResourceLoader.load(path,"",ResourceLoader.CACHE_MODE_IGNORE) as Script
                        if loaded and loaded.can_instantiate():
                            missing.erase(t.name)
                        DirAccess.remove_absolute(path)
    if not missing.is_empty():
        push_error("Missing blueprint templates "+str(missing))
        quit(2)
        return
    print("OSCRIPT TEMPLATE OK")
    assert(Model.initialize())
    print("BUILTIN ENGINE OK")
    var names := ["dawn","drizzle","downpour","autumn","marsh"]
    for i in names.size():
        var path: String = "res://examples/atmosphere/"+names[i]+".json"
        var v := Model.defaults(i)
        assert(Model.export_preset(ProjectSettings.globalize_path(path),v)==OK)
        assert(Model.import_preset(path).values==v)
    var scene := load("res://examples/atmosphere/drizzle.tscn") as PackedScene
    var host := Node3D.new()
    root.add_child(host)
    var rig := scene.instantiate()
    host.add_child(rig)
    rig.owner = host
    await process_frame
    await process_frame
    assert(Model.inspect(host).values.LampPower==180)
    assert(rig._rig.get_node("Drizzle").emitting)
    assert(rig._rig.get_node("Lamp0").light_energy>0)
    var patrol := load("res://examples/patrol/patrol.tscn") as PackedScene
    var stage := patrol.instantiate()
    root.add_child(stage)
    var player := stage.get_node("Agent/BTPlayer")
    var results := []
    player.updated.connect(func(status): results.append(status))
    await physics_frame
    await physics_frame
    print("Patrol board ",player.blackboard.get_vars_as_dict())
    assert(player.blackboard.get_var("patrol_speed_percent")==60)
    assert(results.back()==BTTask.SUCCESS)
    results.clear()
    stage.get_node("Agent").position.x = 64.0
    await physics_frame
    await physics_frame
    assert(player.blackboard.get_var("patrol_speed_percent")==100)
    assert(results.back()==BTTask.FAILURE)
    print("EXAMPLES OK")
    quit()

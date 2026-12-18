extends SceneTree

const Model = preload("res://addons/gamma_core/environment.gd")

func _initialize():
    run.call_deferred()

func run():
    assert(ClassDB.class_exists("GammaWorldRuntime") and ClassDB.class_exists("GammaPatrolGraph"))
    assert(ClassDB.class_exists("GammaR4Runtime") and ClassDB.class_has_method("GammaR4Runtime","execute_lua"))
    assert(ClassDB.class_exists("GammaDistrictSimulation") and ClassDB.class_exists("GammaXRayLevel"))
    assert(ClassDB.class_has_method("GammaWorldRuntime","exchange_layers"))
    assert(not ClassDB.class_exists("GammaRuntime"))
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

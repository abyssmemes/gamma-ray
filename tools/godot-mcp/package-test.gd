extends SceneTree

const Model = preload("res://addons/gamma_core/environment.gd")

func _initialize():
    run.call_deferred()

func run():
    assert(Model.initialize())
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
    print("EXAMPLES OK")
    quit()

extends SceneTree
var got := {}
func _initialize():
    go.call_deferred()
func go():
    var graph: Script
    for i in Engine.get_script_language_count():
        var lang = Engine.get_script_language(i)
        if lang.has_method("get_blueprint_templates"):
            for t in lang.get_blueprint_templates("Node"):
                print(t.name)
                if t.name.replace(" ","").to_lower()=="gammar4":
                    graph = lang.make_blueprint(t.content,"Rules","Node")
    if not graph or ResourceSaver.save(graph,"res://rules.torch")!=OK:
        quit(2)
        return
    else:
        graph = ResourceLoader.load("res://rules.torch","",ResourceLoader.CACHE_MODE_IGNORE)
    print("OScript: ",graph)
    if not graph or not graph.can_instantiate():
        quit(2)
        return
    var world := GammaR4World.new()
    world.filesystem = OS.get_cmdline_user_args()[0]
    world.take_input = false
    var item := GammaR4Spawn.new()
    item.auto_spawn = false
    item.name = "Supply"
    item.position = Vector3(256.24,20.01,-550.824)
    world.add_child(item)
    var rules := Node.new()
    rules.set_script(graph)
    world.add_child(rules)
    world.alife_resolved.connect(func(token,id,section,pos,online,vertex,cell,parent):
        got = {"id":id,"section":section,"position":pos,"vertex":vertex,"cell":cell})
    root.add_child(world)
    var start := Time.get_ticks_msec()
    while not got and world.runtime and Time.get_ticks_msec()-start<36000:
        await process_frame
    print("GRAPH RESULT ",world.sunlight," ",world.fog_density," ",item.spawned_id," ",got)
    world.shutdown()
    quit(0 if got.get("id")==item.spawned_id and got.get("section")=="bandage" and world.sunlight==0.75 and world.fog_density==0.5 else 3)

extends SceneTree
var seen := []
var success := true
var scripts := {}

func _initialize():
    go.call_deferred()

func expect(value: bool, why: String):
    if not value:
        push_error(why)
        success = false

func attach_rule(parent: Node, title: String):
    var rule := Node.new()
    rule.set_script(scripts[title])
    parent.add_child(rule)

func go():
    for i in Engine.get_script_language_count():
        var lang = Engine.get_script_language(i)
        if not lang.has_method("get_blueprint_templates"):
            continue
        for t in lang.get_blueprint_templates("Node"):
            if not t.name.begins_with("Gamma "):
                continue
            var sc: Script = lang.make_blueprint(t.content,"Rules","Node")
            var path := "user://bp_%d_%d.torch"%[OS.get_process_id(),Time.get_ticks_usec()]
            if not sc or ResourceSaver.save(sc,path)!=OK:
                quit(2)
                return
            var saved := ResourceLoader.load(path,"",ResourceLoader.CACHE_MODE_IGNORE) as Script
            DirAccess.remove_absolute(path)
            expect(saved!=null and saved.can_instantiate(),"Graph failed: "+t.name)
            scripts[t.name] = saved
    print("GRAPHS ",scripts.keys())
    if not success or not scripts.has("Gamma Outpost") or not scripts.has("Gamma Atmosphere"):
        quit(2)
        return
    var stage := Node3D.new()
    root.add_child(stage)
    current_scene = stage
    var climate := GammaEnvironment.new()
    climate.name = "Weather"
    stage.add_child(climate)
    var base := climate.parameters()
    expect(base.size()==113,"Climate schema")
    expect(climate.configure_display(1440,false,120,true,7),"Display controls")
    expect(climate.configure_lamp(4,Vector3(1,2,3),5,Color.WHITE,1.1,true),"Lamp controls")
    var before := climate.preset
    expect(before.parameters.Lamp4Z==-30 and before.parameters.Lamp4Power==-110,"Lamp conversion")
    expect(not climate.configure_display(718,false,99,true,7) and climate.preset==before,"Invalid screen")
    expect(climate.configure_image_quality(3,1,1,true,true,true,true,true),"Quality")
    expect(climate.configure_shadows_and_rays(2,true,true,true) and climate.parameters().Reflections==2,"Ray reflection dependency")
    expect(before.parameters.Reflections==base.Reflections,"Original preset mutated")
    var stream := GammaTerrainStream.new()
    expect(stream.configure_streaming(2,1,10,32,2) and stream.capacity()==10 and not stream.configure_streaming(0,2,10,32,2),"Stream bounds")
    expect(stream.cell_at(Vector3(-1,0,515))==Vector2i(-1,1),"Negative coordinates")
    stream.free()
    var patrol := GammaDistrictPatrol.new()
    patrol.name = "Patrol"
    patrol.curve = Curve3D.new()
    patrol.curve.add_point(Vector3.ZERO)
    patrol.curve.add_point(Vector3(0,0,240))
    patrol.gates_m = Vector2(80,160)
    stage.add_child(patrol)
    expect(patrol.resident_ids().size()==24 and patrol.set_gate_locked(0,true),"District initialization")
    var progress := GammaProgress.new()
    progress.name = "Progress"
    progress.campaign = "test_%d_%d"%[OS.get_process_id(),Time.get_ticks_usec()]
    progress.patrol = patrol
    progress.objective_completed.connect(func(key): seen.append(key))
    stage.add_child(progress)
    var trigger := Area3D.new()
    trigger.name = "Trigger"
    var shape := CollisionShape3D.new()
    shape.shape = BoxShape3D.new()
    trigger.add_child(shape)
    stage.add_child(trigger)
    attach_rule(stage,"Gamma Outpost")
    await physics_frame
    expect(progress.objective_state("outpost")==1 and patrol.closed==1,"Outpost did not start")
    var visitor := CharacterBody3D.new()
    visitor.add_child(shape.duplicate())
    stage.add_child(visitor)
    for frame in 6:
        await physics_frame
    print("OUTPOST ",progress.objective_state("outpost")," ",progress.counter("supplies")," rain ",climate.parameters().Rain," gate ",patrol.closed)
    expect(seen==["outpost"] and progress.counter("supplies")==1 and climate.parameters().Rain==65 and patrol.closed==0,"Area event chain")
    expect(not progress.advance_objective("outpost",1),"Repeated completion")
    var saved := patrol.snapshot_patrol()
    expect(progress.save_checkpoint(1),"Save")
    patrol.simulation.advance(500,1,0)
    patrol.set_gate_locked(0,true)
    progress.add_to_counter("supplies",4)
    expect(progress.load_checkpoint(1) and patrol.closed==0 and saved==patrol.snapshot_patrol() and progress.counter("supplies")==1 and seen.size()==1,"Restore")
    expect(progress.save_checkpoint(1),"Replace slot")
    var slot := progress._path(1)
    var broken := FileAccess.open(slot,FileAccess.WRITE)
    broken.store_string("corrupt")
    broken.close()
    expect(not progress.load_checkpoint(1) and progress.counter("supplies")==1,"Reject corrupt slot")
    DirAccess.remove_absolute(slot)
    attach_rule(climate,"Gamma Atmosphere")
    await create_timer(3.0).timeout
    print("WEATHER ",climate.parameters().Heading," ",climate.parameters().Leaves)
    expect(climate.parameters().Heading==75 and climate.parameters().Leaves==70,"Weather graph did not finish")
    if success:
        print("BLUEPRINT SYSTEMS OK")
    quit(0 if success else 2)

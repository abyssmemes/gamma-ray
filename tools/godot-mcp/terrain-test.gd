extends SceneTree

const World = preload("res://addons/gamma_core/horizon_world.gd")
const Baker = preload("res://addons/gamma_core/terrain_baker.gd")

func _initialize():
    exercise.call_deferred()

func exercise():
    var path := OS.get_cmdline_user_args()[0]
    var terrain = ClassDB.instantiate("Terrain3D")
    terrain.free_editor_textures = false
    var camera := Camera3D.new()
    root.add_child(camera)
    camera.current = true
    terrain.set_camera(camera)
    root.add_child(terrain)
    var world := World.new()
    root.add_child(world)
    world.terrain_source = terrain
    await process_frame
    terrain.change_region_size(128)
    terrain.vertex_spacing = 2.0
    for x in [-1,0]:
        var pos := Vector2i(x,0)
        terrain.data.add_region_blank(pos,false)
        var heights: Image = terrain.data.get_region(pos).get_height_map()
        for j in 128:
            for i in 128:
                heights.set_pixel(i,j,Color(2.0+(128*x+i)/16.0+j/32.0,0,0))
    terrain.data.update_maps()
    assert(is_equal_approx(terrain.data.get_height(Vector3(-2,0,64)),2.9375))
    var baker := Baker.new()
    assert(baker.begin(world,terrain,path)==OK)
    while baker.worker.is_alive():
        await process_frame
    var result: Dictionary = baker.worker.wait_to_finish()
    assert(result.get("regions")==2 and result.pages>0 and result.pages<300,str(result))
    print("TERRAIN OK ",result)
    world.terrain = path
    assert(world.package_files().size()==2)
    var stage := Node3D.new()
    root.add_child(stage)
    var area := preload("res://addons/gamma_core/patrol_area.gd").new()
    stage.add_child(area)
    area.owner = stage
    area.terrain_source = terrain
    area.region = Vector2i(-1,0)
    area.area_id = "marsh"
    area.speed_percent = 47
    var box := area.region_box()
    assert(box.position==Vector3(-128,0,128) and box.size.x==256)
    area.global_position = box.position
    area.size_m = box.size
    var actor := Node3D.new()
    stage.add_child(actor)
    var task := preload("res://ai/tasks/gamma_ray/bt_gamma_patrol.gd").new()
    var board := Blackboard.new()
    task.initialize(actor,board,stage)
    var rules := FileAccess.open(path+".grbp",FileAccess.WRITE)
    rules.store_string(task.program.code)
    rules.close()
    for x in [-256.0,-0.001,0.0,0.001,64.0]:
        actor.position = Vector3(x,0,64)
        assert(task.execute(0.1)==BTTask.SUCCESS)
        assert(board.get_var("patrol_speed_percent")== (47 if x<0 else 100))
        assert(board.get_var("patrol_area_id")== ("marsh" if x<0 else ""))
    print("LIMBO PATROL OK")
    world.scale = Vector3(2,1,1)
    assert(baker.snapshot(world,terrain).has("error"))
    quit()

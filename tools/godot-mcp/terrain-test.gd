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
    for layer in 2:
        var asset = ClassDB.instantiate("Terrain3DTextureAsset")
        var img := Image.create(128,128,false,Image.FORMAT_RGBA8)
        var color := Color("9e7544") if layer==0 else Color("508647")
        var rng := RandomNumberGenerator.new()
        rng.seed = 140+layer
        for row in 128:
            for col in 128:
                var shade := 0.13*sin(col*PI/8)*sin(row*PI/16)+rng.randf_range(-0.17,0.17)
                img.set_pixel(col,row,color.lightened(shade) if shade>0 else color.darkened(-shade))
        img.set_pixel(0,0,color)
        img.generate_mipmaps()
        asset.set_albedo_texture(ImageTexture.create_from_image(img))
        terrain.assets.set_texture_asset(layer,asset)
    for x in [-1,0]:
        var pos := Vector2i(x,0)
        terrain.data.add_region_blank(pos,false)
        var heights: Image = terrain.data.get_region(pos).get_height_map()
        for j in 128:
            for i in 128:
                heights.set_pixel(i,j,Color(2.0+(128*x+i)/16.0+j/32.0,0,0))
    for z in range(0,256,2):
        for x in range(-256,256,2):
            var blend := clampi(128+12*x,0,255)
            terrain.data.set_control(Vector3(x,0,z),Terrain3DUtil.enc_overlay(1)|Terrain3DUtil.enc_blend(blend))
    terrain.data.update_maps()
    assert(is_equal_approx(terrain.data.get_height(Vector3(-2,0,64)),2.9375))
    var plant = ClassDB.instantiate("Terrain3DMeshAsset")
    terrain.assets.set_mesh_asset(0,plant)
    var mat := StandardMaterial3D.new()
    mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
    mat.albedo_color = Color("6d8e35")
    var patch := Image.create(64,64,false,Image.FORMAT_RGBA8)
    patch.fill(Color(1,1,1,0))
    for i in 19:
        var tip := 5+(i*13)%34
        for j in range(tip,64):
            var v := float(j-tip)/(64-tip)
            var x := roundi(10+2.35*i+(1-v)*(1-v)*9*sin(1.2*i))
            var color := Color("c9ca6b").lerp(Color("3e5723"),v)
            for k in range(1+int(v*3)):
                patch.set_pixel(x+k,j,color)
    mat.albedo_texture = ImageTexture.create_from_image(patch)
    plant.set_material_override(mat)
    var transforms: Array[Transform3D] = []
    for i in range(-18,19):
        for row in range(6):
            var p := Vector3(i*0.48+0.18*sin(i*row),0,80+row*1.45+sin(i))
            p.y = terrain.data.get_height(p)
            transforms.append(Transform3D(Basis(Vector3.UP,float(i)*0.3),p))
    terrain.instancer.add_transforms(0,transforms,[])
    var baker := Baker.new()
    assert(baker.begin(world,terrain,path)==OK)
    while baker.worker.is_alive():
        await process_frame
    var result: Dictionary = baker.worker.wait_to_finish()
    assert(result.get("regions")==2 and result.pages>0 and result.pages<300,str(result))
    print("TERRAIN OK ",result)
    var original := FileAccess.get_sha256(path)
    var snapshot := Baker.snapshot(world,terrain)
    var repeat := baker.write(snapshot,path)
    assert(repeat.reused==result.pages and FileAccess.get_sha256(path)==original)
    var damaged := FileAccess.open(path,FileAccess.READ_WRITE)
    damaged.seek_end(-1)
    damaged.store_8(127)
    damaged.close()
    var repair := baker.write(snapshot,path)
    assert(repair.rebuilt==1 and FileAccess.get_sha256(path)==original)
    terrain.data.set_color(Vector3(128,0,128),Color(0.4,0.8,0.2))
    var partial := baker.write(Baker.snapshot(world,terrain),path)
    assert(partial.reused>partial.rebuilt and partial.rebuilt>0 and FileAccess.get_sha256(path)!=original)
    assert(partial.instances.count==222 and partial.instances.meshes==1 and partial.instances.groups==2)
    assert(partial.instances.path==result.instances.path)
    # Preserve the previously published pair when the plant transform cannot be represented.
    var bad := Baker.snapshot(world,terrain)
    bad.instances.placements[0][1] = Transform3D(Basis(Vector3.RIGHT,0.5),Vector3.ZERO)
    var before := FileAccess.get_sha256(path)
    assert(baker.write(bad,path).has("error"))
    assert(FileAccess.get_sha256(path)==before and FileAccess.file_exists(partial.instances.path))
    var link := FileAccess.open(path+".plants",FileAccess.WRITE)
    link.store_string(partial.instances.path)
    link.close()
    print("PARTIAL OK ",partial)
    world.generated_geometry = partial.instances.path
    world.terrain = path
    assert(world.package_files()[0]==ProjectSettings.globalize_path(partial.instances.path).simplify_path())
    world.include_instances = false
    assert(world.package_files()[0]=="-")
    world.include_instances = true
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
    assert(task.sampler.native)
    var positions := PackedVector3Array([Vector3(-1,0,64),Vector3(0,0,64),Vector3(-256,0,64)])
    assert(task.sampler.batch(positions)==PackedByteArray([47,1,100,0,47,1]))
    var group := PackedVector3Array()
    group.resize(4096)
    for n in group.size():
        group[n] = positions[n%positions.size()]
    var results := task.sampler.batch(group)
    assert(results.size()==8192)
    for n in group.size():
        assert(results[n*2]==(100 if n%3==1 else 47))
        assert(results[n*2+1]==(0 if n%3==1 else 1))
    group.push_back(Vector3.ZERO)
    assert(task.sampler.batch(group).is_empty())
    if ClassDB.class_exists("GammaPatrolGraph"):
        assert(task.sampler.graph and not task.sampler.packet.size())
        var graph = ClassDB.instantiate("GammaPatrolGraph")
        assert(graph.compile_rules(task.program.code))
        assert(not graph.compile_rules("GRBP1 1\\nend"))
        assert(graph.sample(positions).is_empty())
        print("BUILTIN PATROL OK")
    else:
        var invalid := task.sampler.packet.duplicate()
        invalid[invalid.size()-2] = 0
        assert(ClassDB.class_call_static("GammaRuntime","patrol_sample",invalid).is_empty())
    assert(task.sampler.batch(positions)==PackedByteArray([47,1,100,0,47,1]))
    var condition := preload("res://ai/tasks/gamma_ray/bt_gamma_in_patrol_area.gd").new()
    condition.initialize(actor,board,stage)
    assert(condition.execute(0.1)==BTTask.FAILURE)
    var rules := FileAccess.open(path+".grbp",FileAccess.WRITE)
    rules.store_string(task.program.code)
    rules.close()
    for x in [-256.0,-0.001,0.0,0.001,64.0]:
        actor.position = Vector3(x,0,64)
        assert(task.execute(0.1)==BTTask.SUCCESS)
        assert(board.get_var("patrol_speed_percent")== (47 if x<0 else 100))
        assert(board.get_var("patrol_area_id")== ("marsh" if x<0 else ""))
        for selected in ["","marsh","road"]:
            condition.area_id = selected
            var matches: bool = x<0 and selected!="road"
            assert(condition.execute(0.1)==(BTTask.SUCCESS if matches else BTTask.FAILURE))
    var road := preload("res://addons/gamma_core/patrol_area.gd").new()
    stage.add_child(road)
    road.owner = stage
    road.area_id = "road"
    road.size_m = Vector3(16,10,160)
    road.speed_percent = 40
    const Blueprint = preload("res://addons/gamma_core/patrol_blueprint.gd")
    for speed in [40,47,180]:
        road.speed_percent = speed
        var program := Blueprint.compile(stage,stage)
        var sampler := Blueprint.Sampler.new(program)
        for pos in positions:
            assert(sampler.sample(pos)==Blueprint.evaluate(program.areas,pos))
        assert(sampler.sample(positions[0]).id==("road" if speed==40 else "marsh"))
    assert(task.sampler.batch(positions)==PackedByteArray([47,1,100,0,47,1]))
    print("LIMBO PATROL OK")
    world.scale = Vector3(2,1,1)
    assert(baker.snapshot(world,terrain).has("error"))
    await stream_test(terrain,camera,area,path)
    quit()

func stream_test(source: Node3D,camera: Camera3D,area: Node3D,path: String):
    var stream := preload("res://addons/gamma_core/terrain_stream.gd").new()
    stream.regions = path.get_base_dir().path_join("test-regions-"+str(OS.get_process_id()))
    assert(DirAccess.make_dir_recursive_absolute(stream.regions)==OK)
    stream.region_size = 128
    stream.vertex_spacing = 2.0
    stream.target = camera
    stream.max_regions = 4
    stream.batch_size = 2
    var files := {}
    for x in range(-4,5):
        var loc := Vector2i(x,0)
        var region = ClassDB.instantiate("Terrain3DRegion")
        region.set_region_size(stream.region_size)
        region.set_vertex_spacing(stream.vertex_spacing)
        region.set_location(loc)
        var heights := Image.create(128,128,false,Image.FORMAT_RF)
        heights.fill(Color(x+6.0,0,0))
        region.set_height_map(heights)
        region.set_control_map(source.data.get_region(Vector2i.ZERO).get_control_map().duplicate())
        region.set_color_map(source.data.get_region(Vector2i.ZERO).get_active_color_map().duplicate())
        var file := stream.file_for(loc)
        assert(ResourceSaver.save(region,file)==OK)
        files[file] = FileAccess.get_sha256(file)
    var settings := stream.source_settings(stream.file_for(Vector2i(-1,0)))
    assert(settings.region_size==128 and settings.vertex_spacing==2.0 and settings.regions.simplify_path()==stream.regions.simplify_path())
    # The authoring fixture overlaps the stream in world space.
    source.queue_free()
    await process_frame
    await physics_frame
    var events := []
    stream.region_loaded.connect(func(loc): events.append(loc))
    camera.position = Vector3(-384,20,64)
    root.add_child(stream)
    assert(stream.catalog.size()==9)
    assert(stream.wanted(Vector2i(-2,0),Vector2i.RIGHT).has(Vector2i(0,0)))
    assert(stream.wanted(Vector2i(-2,0),Vector2i.LEFT).has(Vector2i(-4,0)))
    area.terrain_source = stream
    area.region = Vector2i(4,0)
    assert(area.region_box().position.x==1152)
    # Complete an abandoned request after a turn. No stale tile may be published.
    stream._process(0.2)
    assert(stream._thread.is_started())
    camera.position.x = 896
    for i in 90:
        await process_frame
        if stream.loaded.has(Vector2i(3,0)):
            break
    assert(stream.loaded.has(Vector2i(3,0)) and not events.has(Vector2i(-2,0)))
    for x in [-2,0,3,-3]:
        camera.position = Vector3(x*256+128,20,64)
        var id := Vector2i(x,0)
        for i in 90:
            await process_frame
            if stream.loaded.has(id) and not stream._thread.is_started():
                break
        assert(stream.loaded.has(id))
        assert(stream.loaded.size()<=4)
        assert(stream.terrain.data.get_regions_all().size()==stream.loaded.size())
        assert(stream.terrain.data.get_height(camera.position)==x+6)
        assert(stream.terrain.data_directory.is_empty())
        await physics_frame
        await physics_frame
        var ray := PhysicsRayQueryParameters3D.create(camera.position,camera.position-Vector3.UP*19)
        var hit := camera.get_world_3d().direct_space_state.intersect_ray(ray)
        assert(not hit.is_empty() and hit.collider==stream.terrain and absf(hit.position.y-(x+6))<0.05,str(hit))
    assert(events.size()>4 and not stream.loaded.has(Vector2i(3,0)))
    camera.position.x = 3000
    for i in 90:
        await process_frame
        if stream.loaded.is_empty():
            break
    assert(stream.loaded.is_empty() and stream.terrain.data.get_regions_all().is_empty())
    for file in files:
        assert(FileAccess.get_sha256(file)==files[file])
    print("REGION STREAM OK ",events.size()," loads, ",stream.loaded.size()," resident")
    stream.queue_free()
    await process_frame
    if ClassDB.class_exists("GammaWorldRuntime"):
        var world := World.new()
        world.terrain = path
        world.render_in_game = OS.get_cmdline_user_args().has("--render")
        world.generated_geometry = FileAccess.get_file_as_string(path+".plants")
        world.collision_target = camera
        world.position = Vector3(8,3,-7)
        world.collision_layer = 8
        root.add_child(world)
        for x in [-140.0,-1.0,0.0,72.0,142.0,-140.0]:
            camera.position = world.position+Vector3(x,25,80)
            var ray := PhysicsRayQueryParameters3D.create(camera.position,camera.position-Vector3.UP*45,8)
            var hit := {}
            for i in 60:
                await physics_frame
                hit = camera.get_world_3d().direct_space_state.intersect_ray(ray)
                if not hit.is_empty():
                    break
            assert(not hit.is_empty() and hit.collider==world._body and absf(hit.position.y-(6.25+x/32))<0.01,str(hit))
        if world.render_in_game:
            camera.position = world.position+Vector3(2,8,93)
            camera.look_at(world.position+Vector3(0,4.5,80))
            var deadline := Time.get_ticks_msec()+210000
            while not world._frame and Time.get_ticks_msec()<deadline:
                await process_frame
            assert(world._frame and world._view.active())
            for i in 8:
                await process_frame
            var capture := root.get_texture().get_image()
            assert(capture.save_png(path.get_base_dir().path_join("game-view.png"))==OK)
            assert(not root.disable_3d and world._depth)
            var probe := MeshInstance3D.new()
            var cube := BoxMesh.new()
            var mat := StandardMaterial3D.new()
            mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
            mat.albedo_color = Color(1,0,1)
            cube.material = mat
            probe.mesh = cube
            camera.add_child(probe)
            var middle := capture.get_size()/2
            for distance in [1.0,40.0,1.0]:
                probe.position = Vector3(0,0,-distance)
                for i in 5:
                    await process_frame
                var pixel := root.get_texture().get_image().get_pixelv(middle)
                print("OCCLUSION ",distance," ",pixel)
                assert((pixel.r>0.8 and pixel.g<0.2 and pixel.b>0.8)==(distance<2.0))
            probe.queue_free()
            print("HORIZON GAME OK")
        world.queue_free()
        await process_frame
        assert(not root.disable_3d)
        print("BUILTIN GRH COLLISION OK")

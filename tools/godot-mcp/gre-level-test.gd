extends Node

func _ready():
    test.call_deferred()

func test():
    var args:=OS.get_cmdline_user_args()
    var success:=false
    if args.size()>=1:
        success=await exercise(args)
    print("NATIVE LEVEL ",success)
    get_tree().quit(0 if success else 2)

func exercise(args:PackedStringArray) -> bool:
    var root:=get_tree().root
    var camera:=Camera3D.new()
    camera.far=2000
    root.add_child(camera)
    camera.current=true
    var level:=GammaR4Geometry3D.new()
    level.camera=camera
    level.auto_start=false
    var archived:=args[0]=="-"
    var database:=args.size()>4 and args[3]!="-"
    if database:
        level.archive_root=args[3]
        if archived:level.archive_level=args[4]
    if OS.has_feature("editor") and not archived:level.level_directory=args[0]
    level.texture_directory=args[1] if args.size()>1 and args[1]!="-" else ""
    level.distance=650
    level.sun_direction=Vector3(.5,.9,.3)
    level.fog=.0015
    level.failed.connect(func(why):print("LEVEL FAILED ",why))
    level.position=Vector3(-72,9,103)
    level.rotation.y=.37
    level.level_collision=OS.has_feature("editor")
    level.level_collision_layer=8
    level.collision_target=camera
    var windows:=[]
    level.collision_window_ready.connect(func(cell):windows.append(cell))
    root.add_child(level)
    var origin:=level.to_global(Vector3(306.24,90,-570.82))
    camera.look_at_from_position(origin,origin+Vector3.DOWN,Vector3.FORWARD)
    await get_tree().process_frame
    if not OS.has_feature("editor"):
        if archived:
            print("LEVEL METHOD open_archive_level")
            if not level.open_archive_level(args[3],args[4],true):return false
        else:
            print("LEVEL METHOD open_static_level")
            if not level.open_static_level(args[0],level.texture_directory,true):return false
    elif not level.rebuild():return false
    if level.open_static_level("",level.texture_directory,true):return false
    # Depth probe measures only the collision surface, excluding grass.
    if not level.configure_ground_cover(0):return false
    var body:=level.get_level_collision()
    if archived:
        if not body or not body.database or body.database.mount(args[3]):return false
        if not body.database.has_file("LEVELS/"+args[4]+"/LEVEL.GEOM"):return false
        if not body.database.read_file("levels/"+args[4]+"/level.geom",32).is_empty():return false
    if not body or not body.global_transform.is_equal_approx(level.global_transform):return false
    for i in 600:
        await get_tree().physics_frame
        if body.covers_point(origin):break
    if not body.covers_point(origin):return false
    await get_tree().physics_frame
    var query:=PhysicsRayQueryParameters3D.create(origin,origin+Vector3.DOWN*200.0,8)
    var hit:=body.get_world_3d().direct_space_state.intersect_ray(query)
    if hit.is_empty() or hit.collider!=body:return false
    var ground:Vector3=hit.position
    camera.look_at_from_position(ground+Vector3.UP*1.65,ground,Vector3.FORWARD)
    for i in 6:await RenderingServer.frame_post_draw
    # Measure occlusion in the actual GRE viewport. The probe is never in saved frames.
    var probe:=MeshInstance3D.new()
    var plane:=BoxMesh.new()
    plane.size=Vector3(.2,.01,.2)
    probe.mesh=plane
    var color:=StandardMaterial3D.new()
    color.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    color.albedo_color=Color.MAGENTA
    probe.material_override=color
    root.add_child(probe)
    var near:=1.0
    var far:=2.3
    for i in 6:
        var distance:float=(near+far)*.5
        probe.global_position=camera.global_position+Vector3.DOWN*distance
        for j in 4:await RenderingServer.frame_post_draw
        var display:=root.get_texture().get_image()
        var center:=display.get_pixelv(display.get_size()/2)
        if center.r>.7 and center.b>.7 and center.g<.2:near=distance
        else:far=distance
    probe.queue_free()
    print("LEVEL PHYSICS ",body.source_faces," ground ",level.to_local(ground)," D3D12 depth ",near," .. ",far)
    if near<1.5 or far>1.8:return false
    var initial:=0
    var initial_cover:=0
    if not level.configure_ground_cover(36):return false
    for phase in 3:
        if phase!=1:
            camera.look_at_from_position(ground+Vector3.UP*1.65,level.to_global(Vector3(250,24,-490)))
        else:
            camera.look_at_from_position(level.to_global(Vector3(270,75,-274)),level.to_global(Vector3(140,16,-200)))
            level.ray_tracing=true
        for i in 180:
            await get_tree().physics_frame
            if body.covers_point(camera.global_position):break
        if not body.covers_point(camera.global_position):return false
        for i in 6:await RenderingServer.frame_post_draw
        var info:=level.frame_data()
        if info.is_empty() or not level.is_active():return false
        var image:=root.get_texture().get_image()
        var lo:=1.0
        var hi:=0.0
        for y in range(image.get_height()>>1,image.get_height(),16):
            for x in range(0,image.get_width(),16):
                var light:=image.get_pixel(x,y).get_luminance()
                lo=minf(light,lo)
                hi=maxf(light,hi)
        print("STATIC LEVEL ",phase," meshes ",info.level_meshes," textures ",info.level_textures,
              " draws ",info.draws," triangles ",info.triangles," DXR ",info.ray_triangles," light ",lo," ",hi)
        if args.size()>2:image.save_png(args[2].path_join("level-%d.png"%phase))
        if info.level_meshes<1 or info.level_textures<1 or hi-lo<.03 or info.triangles<1:return false
        if database and info.level_textures<300:return false
        if archived and args[4]=="zaton":
            print("LEVEL COVER ",phase," ",level.ground_cover_draws()," ",level.ground_cover_instances())
            if phase==0:
                initial_cover=level.ground_cover_instances()
                if initial_cover==0 or level.ground_cover_draws() not in range(1,17):return false
                if not level.configure_ground_cover(0):return false
            elif phase==1:
                if level.ground_cover_instances()!=0 or not level.configure_ground_cover(36):return false
            elif level.ground_cover_instances()!=initial_cover:return false
        if phase==0:initial=info.triangles
        elif phase==1 and (info.triangles==initial or info.ray_triangles==0):return false
        elif phase==2 and info.triangles!=initial:return false
    print("LEVEL WINDOWS ",windows)
    if windows.size()<3 or windows[0]!=windows[-1] or windows[0]==windows[1]:return false
    level.stop()
    if level.is_active() or level.get_level_collision():return false
    for i in 3:
        if not is_instance_valid(body):break
        await get_tree().process_frame
    await get_tree().physics_frame
    var released:=not is_instance_valid(body) and camera.get_world_3d().direct_space_state.intersect_ray(query).is_empty()
    print("LEVEL RELEASE ",released)
    return released

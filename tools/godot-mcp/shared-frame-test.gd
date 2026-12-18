extends RefCounted

static func sample(world:GammaR4World, label:String) -> Color:
    for i in 8:
        await RenderingServer.frame_post_draw
    var image:=world.get_viewport().get_texture().get_image()
    if not OS.has_feature("template"):
        image.save_png("res://"+label+".png")
    # Avoid UI crosshairs in the middle of the image.
    return image.get_pixel(int(image.get_width()*0.509),image.get_height()>>1)

static func frame_id(world:GammaR4World) -> int:
    var frames:=[]
    var collect:=func(n,_solid,_alpha,_triangles,_textures,_sent,_error):frames.append(n)
    world.native_frame.connect(collect)
    for i in 60:
        world.request_horizon_state()
        await world.get_tree().process_frame
        if not frames.is_empty():break
    world.native_frame.disconnect(collect)
    return -1 if frames.is_empty() else frames.back()

static func check_dispatch(world:GammaR4World, direct:bool) -> bool:
    # Sample both endpoints before _physics_process, including when called from a render timer.
    await world.get_tree().physics_frame
    var first:=world.last_step
    if not first.has("direct_passes") or not first.has("legacy_passes"):return false
    for i in 16:
        await world.get_tree().physics_frame
    var last:=world.last_step
    if not last.has("direct_passes") or not last.has("legacy_passes"):return false
    var native:int=last.direct_passes-first.direct_passes
    var raster:int=last.legacy_passes-first.legacy_passes
    print("R4 DISPATCH expected direct=",direct," ticks=",last.tick-first.tick," native=",native," legacy=",raster)
    if last.tick-first.tick!=16 or last.frame-first.frame!=16:return false
    return (native==16 and raster==0) if direct else (native==0 and raster>=16)

static func check(world:GammaR4World, check_depth:=false) -> bool:
    if not await check_dispatch(world,true):return false
    var before:=await frame_id(world)
    if before<1:return false
    var layer:=GammaR4Geometry3D.new()
    layer.game_world=world
    layer.auto_start=false
    var box:=MeshInstance3D.new()
    box.mesh=BoxMesh.new()
    box.layers=5
    var material:=StandardMaterial3D.new()
    material.albedo_color=Color(1,0.005,0.03)
    box.material_override=material
    world.add_child(box)
    box.global_position=world.eye_position()+world.look_direction()*2.3
    layer.source=box
    world.add_child(layer)
    layer.failed.connect(func(reason):print("ATTACH FAILED ",reason))
    if not layer.rebuild():return false
    var start:=Time.get_ticks_msec()
    while not layer.is_active() and Time.get_ticks_msec()-start<16000:
        await world.get_tree().process_frame
    if not layer.is_active() or box.layers!=0:return false
    var busy:=GammaR4Geometry3D.new()
    busy.auto_start=false
    busy.game_world=world
    busy.source=box
    world.add_child(busy)
    if busy.rebuild():return false
    busy.queue_free()
    var front:=await sample(world,"shared-r4")
    if check_depth:
        # The editor lab faces an opaque tree canopy. Move along the same ray.
        var rays:=[]
        var count:=func(_parts,_hands,_bones,triangles):rays.append(triangles)
        world.native_skins.connect(count)
        for i in 12:
            world.request_horizon_state()
            await world.get_tree().create_timer(0.1).timeout
            if rays.has(12):break
        world.native_skins.disconnect(count)
        box.global_position=world.eye_position()+world.look_direction()*18.0
        var behind:=await sample(world,"shared-behind")
        print("SHARED DEPTH ",behind," DXR ",rays)
        if not rays.has(12) or behind.r>behind.g+0.08:return false
    box.position+=Vector3.UP*12.0
    var away:=await sample(world,"shared-moved")
    print("SHARED R4 ",front," -> ",away)
    if not layer.is_active() or box.layers!=0:return false
    box.global_position=world.eye_position()+world.look_direction()*2.3
    # Replace faster than the three frame slots can be retired as a group.
    for i in 7:
        material.albedo_color=Color.GREEN if i%2==0 else Color.BLUE
        if not layer.rebuild():return false
        for j in 90:
            await world.get_tree().process_frame
            if layer.is_active():break
        if not layer.is_active() or box.layers!=0:return false
    var replaced:=await sample(world,"shared-replaced")
    if replaced.g<replaced.r+0.10:return false
    layer.stop()
    var restored:bool=box.layers==5 and not layer.is_active() and world.runtime.active()
    layer.queue_free()
    box.queue_free()
    var after:=await frame_id(world)
    print("SHARED REPLACEMENT ",replaced," frames ",before," -> ",after)
    return after>before and restored and front.r>front.g+0.10 and front.r-front.g>away.r-away.g+0.08

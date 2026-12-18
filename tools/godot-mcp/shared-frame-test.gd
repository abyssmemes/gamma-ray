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

static func check_dispatch(world:GammaR4World, direct:bool,initial:bool=true) -> bool:
    # Sample both endpoints before _physics_process, including when called from a render timer.
    await world.get_tree().physics_frame
    var first:=world.last_step
    if direct and initial:
        print("R4 PRECACHE native=",first.direct_precache," legacy=",first.legacy_precache," total legacy passes=",first.legacy_passes)
        if not first.render_ready or first.direct_precache<60 or first.legacy_precache!=0 or first.legacy_passes!=0:return false
        if not world.runtime.horizon_options(PackedInt32Array([1])).is_empty():return false
        if not world.runtime.horizon_options(PackedInt32Array([1,1,1,1])).is_empty():return false
        var report:PackedInt32Array=world.runtime.horizon_options(PackedInt32Array())
        if report.size()!=33 or report[6]!=3 or report[22]<1:return false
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
    if not (after>before and restored and front.r>front.g+0.10 and front.r-front.g>away.r-away.g+0.08):return false
    return await check_skinned_submission(world)

static func check_skinned_submission(world:GammaR4World) -> bool:
    var layer:=GammaR4Geometry3D.new()
    layer.game_world=world
    layer.auto_start=false
    var rig:=Skeleton3D.new()
    rig.add_bone("root")
    rig.add_bone("arm")
    rig.set_bone_parent(1,0)
    rig.reset_bone_poses()
    var mesh:=ArrayMesh.new()
    var source:=BoxMesh.new().get_mesh_arrays()
    var joints:=PackedInt32Array()
    var weights:=PackedFloat32Array()
    for i in source[Mesh.ARRAY_VERTEX].size():
        joints.append_array(PackedInt32Array([0,1,0,0]))
        weights.append_array(PackedFloat32Array([.25,.75,0,0]))
    source[Mesh.ARRAY_BONES]=joints
    source[Mesh.ARRAY_WEIGHTS]=weights
    mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,source)
    var skin:=MeshInstance3D.new()
    skin.mesh=mesh
    skin.skin=rig.create_skin_from_rest_transforms()
    skin.skeleton=NodePath("..")
    skin.layers=3
    var material:=StandardMaterial3D.new()
    material.albedo_color=Color.RED
    skin.material_override=material
    rig.add_child(skin)
    world.add_child(rig)
    var eye:=world.eye_position()
    var forward:=world.look_direction()
    rig.global_position=eye+forward*2.3
    layer.source=rig
    world.add_child(layer)
    layer.failed.connect(func(reason):print("SHARED SKIN FAILURE ",reason))
    if not layer.rebuild():return false
    var front:=await sample(world,"skin-shared")
    if not layer.is_active() or skin.layers!=0:return false
    rig.set_bone_pose_position(1,Vector3.UP*3.0)
    var moved:=await sample(world,"skin-posed")
    rig.set_bone_pose_position(1,Vector3.ZERO)
    skin.hide()
    var hidden:=await sample(world,"skin-hidden")
    skin.show()
    var restored:=await sample(world,"skin-restored")
    print("SHARED SKIN front ",front," pose ",moved," hidden ",hidden," restored ",restored)
    if front.r-front.g<.08 or restored.r-restored.g<.08:return false
    if front.r-front.g<moved.r-moved.g+.07 or front.r-front.g<hidden.r-hidden.g+.07:return false
    # Replace a skinned-only revision with a mix of rigid and skinned surfaces.
    var fixed:=MeshInstance3D.new()
    fixed.mesh=BoxMesh.new()
    fixed.position=Vector3.UP*5.0
    rig.add_child(fixed)
    for i in 5:
        material.albedo_color=Color.GREEN if i%2==0 else Color.BLUE
        if not layer.rebuild():return false
        for j in 90:
            await world.get_tree().process_frame
            if layer.is_active():break
        if not layer.is_active() or fixed.layers!=0 or skin.layers!=0:return false
    var replaced:=await sample(world,"skin-replaced")
    rig.global_position=eye-forward*8.0
    var behind:=await sample(world,"skin-behind")
    print("SHARED SKIN replacement ",replaced," behind ",behind)
    layer.stop()
    var ok:=skin.layers==3 and fixed.layers==1 and replaced.g-replaced.r>.08 and replaced.g-replaced.r>behind.g-behind.r+.06
    layer.queue_free()
    rig.queue_free()
    return ok

static func skin_report(world:GammaR4World) -> Array:
    var reports:=[]
    var collect:=func(parts,hands,bones,triangles):reports.append([parts,hands,bones,triangles])
    world.native_skins.connect(collect)
    for i in 40:
        world.request_horizon_state()
        await world.get_tree().process_frame
        if reports.size()>2:break
    world.native_skins.disconnect(collect)
    return [] if reports.is_empty() else reports.back()

static func check_animated_actor(world:GammaR4World) -> bool:
    var db:=GammaXRayDatabase.new()
    if not db.mount(world.filesystem.get_base_dir()):return false
    var settings:=GammaSettings.new()
    if not settings.load_archive(db):return false
    var model:=GammaSkeletalModel3D.new()
    model.auto_start=false
    world.add_child(model)
    model.initial_clip="norm_walk_fwd_1"
    if not model.load_section(db,settings,"actor"):return false
    var layer:=GammaR4Geometry3D.new()
    layer.game_world=world
    layer.source=model
    layer.auto_start=false
    world.add_child(layer)
    var eye:=world.eye_position()
    var forward:=world.look_direction()
    model.global_position=eye+forward*3.0-Vector3.UP
    if not layer.rebuild():return false
    for i in 12:await RenderingServer.frame_post_draw
    if not layer.is_active():return false
    var near:=await skin_report(world)
    model.global_position=eye+forward*22.0-Vector3.UP
    for i in 8:await RenderingServer.frame_post_draw
    var far:=await skin_report(world)
    model.global_position=eye+forward*3.0-Vector3.UP
    for i in 8:await RenderingServer.frame_post_draw
    var back:=await skin_report(world)
    print("SHARED ACTOR near ",near," far ",far," back ",back)
    layer.stop()
    layer.queue_free()
    model.queue_free()
    if near.size()!=4 or far.size()!=4 or back.size()!=4:return false
    for visible in [near,back]:
        if visible[0]-far[0]!=2 or visible[2]-far[2]!=94 or visible[3]-far[3]!=6352:return false
    return true

extends Node

func _ready():
    run.call_deferred()

func run():
    var ok:=await test()
    print("GRE SKELETON ",ok)
    get_tree().quit(0 if ok else 2)

func test() -> bool:
    var db:=GammaXRayDatabase.new()
    var settings:=GammaSettings.new()
    if not db.mount(OS.get_cmdline_user_args()[0]) or not settings.load_archive(db):return false
    var model:=GammaSkeletalModel3D.new()
    model.auto_start=false
    model.failed.connect(func(reason):print("MODEL FAILED ",reason))
    add_child(model)
    if not model.load_section(db,settings,"medkit") or model.get_skeleton().get_bone_count()!=1:return false
    if not model.load_section(db,settings,"wpn_ak74") or model.get_skeleton().get_bone_count()!=6:return false
    if not model.load_section(db,settings,"wpn_ak74",true):return false
    var clips:=model.available_clips()
    print("WEAPON MODEL ",model.get_skeleton().get_bone_count()," clips ",clips.size()," missing ",model.missing_textures())
    if model.get_skeleton().get_bone_count()!=12 or clips.size()!=8:return false
    for clip in clips:
        if not model.select_clip(clip,0,false,false):return false
    model.release_bank(0)
    if not model.select_clip("ak74_reload",0,false,true):return false
    var packed:=model.pack_model()
    if not packed:return false
    var copy:=packed.instantiate()
    add_child(copy)
    var player:=copy.get_node("AnimationPlayer") as AnimationPlayer
    var rig:=copy.get_node("Skeleton3D") as Skeleton3D
    var skin:=rig.get_node("Skin") as MeshInstance3D
    if not skin.skin or skin.skin.get_bind_count()!=12 or player.get_animation_list().size()!=8:return false
    var clip_name:="0_ak74_reload"
    player.play(clip_name)
    player.advance(0)
    var bone:=rig.find_bone("magazin")
    var before:=rig.get_bone_global_pose(bone)
    var delta:=0.0
    for i in 20:
        player.advance(player.current_animation_length/22)
        delta=maxf(delta,rig.get_bone_global_pose(bone).origin.distance_to(before.origin))
    print("WEAPON PLAYBACK ",delta)
    if delta<.01:return false
    copy.free()
    if not await test_weapon(model,settings):return false
    var rules:=Node.new()
    rules.set_script(load("res://motion.torch"))
    model.add_child(rules)
    if not model.load_section(db,settings,"actor"):return false
    if model.get_player().current_animation!="0_norm_walk_fwd_1":return false
    var skeleton:=model.get_skeleton()
    var visual:=skeleton.get_node("Skin") as MeshInstance3D
    var names:=model.available_clips(0)
    var count:=0
    for i in 4:
        var all:=model.available_clips(i)
        if all.is_empty() or not model.select_clip(all[0],i,false,false):return false
        count+=all.size()
        if i:model.release_bank(i)
    print("ACTOR ",skeleton.get_bone_count()," banks ",count," missing ",model.missing_textures())
    if count!=2544 or skeleton.get_bone_count()!=47 or not model.missing_textures().is_empty():return false
    if not names.has("norm_walk_fwd_1"):return false
    for i in visual.mesh.get_surface_count():
        var mat:=visual.mesh.surface_get_material(i) as StandardMaterial3D
        if not mat or not mat.albedo_texture:return false
    model.get_player().advance(.1)
    model.get_player().pause()
    var head:=skeleton.find_bone("bip01_head")
    var pelvis:=skeleton.find_bone("bip01_pelvis")
    print("POSE head ",skeleton.get_bone_global_pose(head).origin," pelvis ",skeleton.get_bone_global_pose(pelvis).origin)
    if skeleton.get_bone_global_pose(head).origin.y-skeleton.get_bone_global_pose(pelvis).origin.y<.3:return false
    if not GammaSkeletonAsset.decode_model(PackedByteArray([4,1,0])).is_empty():return false
    if not GammaSkeletonAsset.decode_model(db.read_file("meshes/"+settings.get_text("actor","visual").replace("\\","/")).slice(0,255)).is_empty():return false
    return await test_frame(model)

func sample() -> Image:
    for i in 8:await RenderingServer.frame_post_draw
    return get_viewport().get_texture().get_image()

func test_frame(model:GammaSkeletalModel3D) -> bool:
    var camera:=Camera3D.new()
    add_child(camera)
    camera.current=true
    camera.fov=47
    camera.position=Vector3(0,1,3)
    var renderer:=GammaR4Geometry3D.new()
    renderer.source=model
    renderer.auto_start=false
    renderer.camera=camera
    renderer.failed.connect(func(reason):print("FRAME FAILED ",reason))
    add_child(renderer)
    await get_tree().process_frame
    if not renderer.rebuild():return false
    var first:=await sample()
    var frame:=renderer.frame_data()
    print("SKIN GPU ",frame.get("skin_draws")," palettes ",frame.get("skin_bones")," triangles ",frame.get("triangles"))
    if frame.get("skin_draws")!=2 or frame.get("skin_bones")!=94:return false
    model.get_player().play("0_norm_walk_fwd_1")
    model.get_player().advance(.33)
    model.get_player().pause()
    var second:=await sample()
    var different:=0
    for y in range(0,first.get_height(),3):
        for x in range(0,first.get_width(),3):
            var c:=first.get_pixel(x,y)-second.get_pixel(x,y)
            if absf(c.r)+absf(c.g)+absf(c.b)>.05:different+=1
    model.position.z=30
    await sample()
    print("SKIN PIXELS ",different," culled draws ",renderer.frame_data().get("skin_draws"))
    var ok:bool=different>25 and renderer.frame_data().get("skin_draws")==0
    renderer.stop()
    return ok and model.get_skeleton().get_node("Skin").layers!=0

func test_weapon(model:GammaSkeletalModel3D,settings:GammaSettings) -> bool:
    var world:=GammaWorld3D.new()
    add_child(world)
    var shooter:=CharacterBody3D.new()
    world.add_child(shooter)
    var bag:=GammaInventory.new()
    shooter.add_child(bag)
    if not bag.configure(settings):return false
    var id:=bag.grant("wpn_ak74",1.0,2)
    if id<0 or bag.grant("ammo_5.45x39_fmj")<0:return false
    var weapon:=GammaWeapon.new()
    weapon.inventory=bag
    weapon.model=model
    weapon.aim=shooter
    weapon.idle_clip="idle"
    weapon.reload_clip="ak74_reload"
    weapon.shot_clip="ak74_shoot"
    weapon.reload_seconds=10
    weapon.reload_fraction=.2
    shooter.add_child(weapon)
    var player:=model.get_player()
    if player.current_animation!="0_idle" or not weapon.trigger(true):return false
    weapon.trigger(false)
    for i in 2:await get_tree().physics_frame
    if player.current_animation!="0_ak74_shoot" or bag.get_item(id).rounds!=1:return false
    if not weapon.request_reload() or player.current_animation!="0_ak74_reload":return false
    var delay:=player.current_animation_length*.2
    if delay<=0 or delay>3:return false
    player.pause()
    for i in ceili(60*delay)+2:await get_tree().physics_frame
    if bag.get_item(id).rounds!=1:return false
    player.play()
    player.speed_scale=2
    for i in maxi(1,floori(30*delay)-2):await get_tree().physics_frame
    if bag.get_item(id).rounds!=1:return false
    for i in 5:await get_tree().physics_frame
    print("ANIMATED WEAPON transfer ",delay," loaded ",bag.get_item(id).rounds)
    var ok:bool=bag.get_item(id).rounds==30
    world.free()
    return ok

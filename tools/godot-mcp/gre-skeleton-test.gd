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
    var condition:=GammaActorCondition.new()
    add_child(condition)
    model.death_source=condition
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
    if not await test_frame(model):return false
    var asset:=model.pack_model()
    if not asset:return false
    var path:=OS.get_cmdline_user_args()[1]
    if ResourceSaver.save(asset,path)!=OK:return false
    asset=ResourceLoader.load(path,"PackedScene",ResourceLoader.CACHE_MODE_IGNORE)
    if not await test_physics(model,condition):return false
    if not test_graph(asset):return false
    return await test_fallen(db,asset)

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

func test_physics(model:GammaSkeletalModel3D,condition:GammaActorCondition) -> bool:
    var ground:=StaticBody3D.new()
    var floor_shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(40,1,40)
    floor_shape.shape=box
    ground.add_child(floor_shape)
    ground.position.y=-.5
    add_child(ground)
    model.position=Vector3(3,1,-2)
    model.rotation.y=.7
    var skeleton:=model.get_skeleton()
    var index:=skeleton.find_bone("bip01_pelvis")
    var original:=skeleton.get_bone_global_pose(index)
    var start:=skeleton.global_transform*original
    var events:=[]
    model.ragdoll_changed.connect(func(value):events.append(value))
    if condition.take_strike(1.0)<=0:return false
    for i in 3:await get_tree().physics_frame
    if not model.ragdoll_active() or model.get_player().active:return false
    var pelvis:=model.bone_body("bip01_pelvis")
    var calf:=model.bone_body("bip01_l_calf")
    var knee:=model.bone_joint("bip01_l_calf") as Generic6DOFJoint3D
    if not pelvis or not calf or not knee:return false
    var parts:=0
    var links:=0
    var shapes:=0
    for node in pelvis.get_parent().get_children():
        if node is RigidBody3D:
            parts+=1
            shapes+=node.get_child_count()
        if node is Joint3D:links+=1
    var drift:=pelvis.global_position.distance_to(start.origin)
    print("RIG parts ",parts," links ",links," shapes ",shapes," initial drift ",drift," knee ",knee.get_param_y(Generic6DOFJoint3D.PARAM_ANGULAR_LOWER_LIMIT))
    if drift>.1 or parts!=11 or links!=10 or shapes!=21:return false
    if knee.get_param_y(Generic6DOFJoint3D.PARAM_ANGULAR_LOWER_LIMIT)>-1.8:return false
    if model.bone_body("bip01_l_foot")!=calf or model.bone_body("eye_left")!=null:return false
    if not is_equal_approx(calf.mass,6.5):return false
    var world:=GammaWorld3D.new()
    add_child(world)
    var hits:=[]
    world.projectile_hit.connect(func(event):hits.append(GammaActorCondition.hit_bone(event)))
    var skull:=model.bone_body("bip01_head")
    var center:Vector3=skull.get_child(0).global_position
    if world.launch_round(center+Vector3.UP*.35,PackedVector3Array([Vector3.DOWN*40]),{"mask":4,"range":1,"impulse":.2})<=0:return false
    for i in 3:await get_tree().physics_frame
    print("RIG projectile ",hits)
    if hits!=["bip01_head"]:return false
    world.free()
    if not model.push_bone("bip01_pelvis",Vector3(14,0,0)):return false
    for i in 115:await get_tree().physics_frame
    await get_tree().process_frame
    var pose:=skeleton.global_transform*skeleton.get_bone_global_pose(index)
    var error:=pose.origin.distance_to(pelvis.global_position)
    var spread:=0.0
    for body in pelvis.get_parent().get_children():
        if body is RigidBody3D:spread=maxf(spread,pelvis.global_position.distance_to(body.global_position))
    print("RIG fall ",start.origin," -> ",pose.origin," spread ",spread," error ",error)
    if not pose.is_finite() or error>.02 or pose.origin.y<-.05 or pose.origin.y>.95 or spread>1.5:return false
    if not model.set_ragdoll(false) or is_instance_valid(pelvis) or not model.get_player().active:return false
    if not skeleton.get_bone_global_pose(index).is_equal_approx(original) or events!=[true,false]:return false
    if not model.set_ragdoll(true,Vector3.RIGHT):return false
    if model.bone_body("bip01_pelvis").linear_velocity.x<.9:return false
    model.clear_model()
    return not model.ragdoll_active() and model.get_child_count()==1

func test_graph(asset:PackedScene) -> bool:
    var host:=CharacterBody3D.new()
    host.collision_layer=19
    add_child(host)
    var actor:=GammaSkeletalModel3D.new()
    actor.auto_start=false
    actor.load_textures=false
    host.add_child(actor)
    var graph:=Node.new()
    graph.set_script(load("res://fall.torch"))
    actor.add_child(graph)
    actor.packed_model=asset
    if not actor.load_model() or not actor.ragdoll_active():return false
    if not actor.available_clips().has("norm_walk_fwd_1") or actor.motion_references().size()!=4:return false
    var pelvis:=actor.bone_body("bip01_pelvis")
    if not pelvis or actor.pack_model() or host.collision_layer!=0:return false
    print("RIG GRAPH ",pelvis.linear_velocity," parent layer ",host.collision_layer)
    if not pelvis.linear_velocity.is_equal_approx(Vector3.RIGHT*1.5):return false
    if not actor.set_ragdoll(false) or host.collision_layer!=19:return false
    if not actor.get_player().is_playing() or not actor.get_player().active:return false
    if not actor.set_ragdoll(true):return false
    host.remove_child(actor)
    if host.collision_layer!=19 or actor.ragdoll_active():return false
    actor.free()
    host.free()
    return true

func test_fallen(db:GammaXRayDatabase,asset:PackedScene) -> bool:
    var world:=GammaWorld3D.new()
    add_child(world)
    var routes:=GammaLifeRoutes3D.new()
    routes.auto_start=false
    routes.time_scale=0
    var focus:=Node3D.new()
    world.add_child(focus)
    routes.observer=focus
    world.add_child(routes)
    if not routes.load_database(db) or not routes.set_anchor("zaton",world):return false
    var id:=routes.find_spawns("actor","zaton")[0]
    if not routes.send_to(id,6,1.0):return false
    var actor:=CharacterBody3D.new()
    var visual:=GammaSkeletalModel3D.new()
    visual.packed_model=asset
    visual.initial_clip="norm_walk_fwd_1"
    actor.add_child(visual)
    visual.owner=actor
    var capsule:=CollisionShape3D.new()
    capsule.shape=CapsuleShape3D.new()
    capsule.position.y=1
    actor.add_child(capsule)
    capsule.owner=actor
    var scene:=PackedScene.new()
    if scene.pack(actor)!=OK:return false
    actor.free()
    if not routes.set_actor_scene(id,scene):return false
    var position:Vector3=routes.spawn_state(id).world_position
    focus.global_position=position
    var falls:=[]
    var releases:=[]
    routes.actor_fell.connect(func(who,_model):falls.append(who))
    routes.fall_released.connect(func(who):releases.append(who))
    await get_tree().physics_frame
    if not routes.advance(.01) or not routes.actor_body(id):return false
    for i in 2:await get_tree().physics_frame
    var alive:=routes.capture_state()
    if world.launch_round(position+Vector3.UP*1.7+Vector3.BACK*2,PackedVector3Array([Vector3.FORWARD*160]),{"mask":1,"range":4,"power":50,"impulse":2})<=0:return false
    for i in 4:await get_tree().physics_frame
    var model:=routes.fallen_model(id)
    if not model or not model.ragdoll_active() or routes.actor_body(id) or world.get_entity(routes.actor_key(id)):return false
    var dead:=routes.capture_state()
    focus.global_position=position+Vector3.UP*50
    for i in 2:await get_tree().physics_frame
    if routes.fallen_model(id) or releases!=[id] or not routes.restore_state(dead):return false
    focus.global_position=position
    if not routes.advance(.1) or routes.actor_body(id) or routes.spawn_state(id).health>0:return false
    if not routes.restore_state(alive) or not routes.advance(.1):return false
    for i in 2:await get_tree().physics_frame
    routes.fallen_seconds=.1
    if routes.wound_actor(id,50)<=0 or not routes.fallen_model(id):return false
    for i in 9:await get_tree().physics_frame
    if routes.fallen_model(id) or releases!=[id,id]:return false
    var bleeding:=alive.duplicate(true)
    bleeding.agents[id].injury={"health":.1,"bleeding":.5,"loss":.4,"healing":0.0}
    if not routes.restore_state(bleeding) or not routes.advance(.01):return false
    for i in 2:await get_tree().physics_frame
    if not routes.advance(2) or not routes.fallen_model(id):return false
    if not routes.restore_state(bleeding) or routes.fallen_model(id) or releases.size()!=3:return false
    focus.global_position=position+Vector3.UP*100
    if not routes.advance(2) or routes.fallen_model(id) or routes.spawn_state(id).health>0:return false
    focus.global_position=position
    routes.fallen_limit=0
    if not routes.restore_state(alive) or not routes.advance(.1):return false
    for i in 2:await get_tree().physics_frame
    if routes.wound_actor(id,50)<=0 or routes.fallen_model(id):return false
    print("A-LIFE FALL ",falls," released ",releases," dead ",routes.spawn_state(id).health)
    world.free()
    return falls==[id,id,id]

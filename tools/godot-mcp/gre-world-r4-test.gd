extends SceneTree
var world: GammaWorld3D
var camera: Node3D
var game: GammaR4World
var actor: GammaR4Object
var windows := []
var errors := 0
var replies: Dictionary={}
var received: Array=[]

func _initialize():
    run.call_deferred()

func run():
    print("PHYSICS ",ProjectSettings.get_setting("physics/3d/physics_engine")," ",PhysicsServer3D.get_class())
    if ProjectSettings.get_setting("physics/3d/physics_engine")!="Jolt Physics":
        quit(4)
        return
    world=GammaWorld3D.new()
    world.name="Shared"
    world.position=Vector3(50,5,-20)
    camera=Node3D.new()
    camera.name="Observer"
    camera.position=Vector3(256.24,20,-550.82)
    world.add_child(camera)
    world.observer_path=NodePath("Observer")
    game=GammaR4World.new()
    game.name="Legacy"
    game.filesystem=OS.get_cmdline_user_args()[0]
    game.take_input=false
    game.simulation_advanced.connect(func(_tick,_frame,_time):
        if not game.runtime.step(0.016).is_empty():errors+=1)
    game.script_event.connect(func(topic,data):received.append([topic,data]))
    game.static_layer=8
    game.motion_policy=0
    var wall:=StaticBody3D.new()
    wall.name="Block"
    wall.position=Vector3(256.24,27,-550.82)
    wall.collision_layer=32
    var collider:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(2,1,2)
    collider.shape=box
    wall.add_child(collider)
    game.add_child(wall)
    game.shared_static_root=wall
    game.shared_level="zaton"
    game.reply.connect(func(token,result):replies[token]=result)
    game.collision_changed.connect(func(cell,faces):windows.append(cell); print("LIVE CELL ",cell," FACES ",faces))
    game.collision_unavailable.connect(func():errors+=1)
    actor=GammaR4Object.new()
    actor.object_id=0
    actor.trigger_layer=16
    game.add_child(actor)
    var panel:=Control.new()
    var bar:=ProgressBar.new()
    bar.show_percentage=false
    bar.min_value=10
    bar.max_value=210
    panel.add_child(bar)
    panel.hide()
    world.add_child(panel)
    game.loading_screen=panel
    game.loading_bar=bar
    var fractions:Array[float]=[]
    var events:Array=[]
    game.loading_started.connect(func():events.append(panel.visible))
    game.loading_finished.connect(func():events.append(panel.visible))
    game.loading_progress.connect(func(value):fractions.append(value))
    world.add_child(game)
    root.add_child(world)
    var ok:=await drive_test() and await joint_test() and await exercise()
    print("LOAD CYCLE ",events," progress ",fractions," bar ",bar.value," draws ",game.last_step.get("load_draws",0))
    ok=ok and events==[true,false] and not game.is_loading() and game.load_fraction()==1.0
    ok=ok and fractions.size()>=3 and fractions[0]==0.0 and fractions.back()==1.0
    ok=ok and bar.value==210 and game.last_step.get("load_draws",0)>0
    for i in range(1,fractions.size()):
        if fractions[i]<=fractions[i-1]:ok=false
    game.shutdown()
    await physics_frame
    if world.get_entity("Legacy/cform") or world.get_entity("Legacy/xr/0") or world.get_entity("Legacy/alife/0"):
        ok=false
    print("LIVE WORLD ",ok)
    quit(0 if ok else 3)

func ground(point: Vector3) -> Dictionary:
    return world.ray_query(point+Vector3.UP*3,point-Vector3.UP*12,8)

func exercise() -> bool:
    var start:=Time.get_ticks_msec()
    while Time.get_ticks_msec()-start<60000 and game.runtime and not errors:
        await physics_frame
        if not windows.is_empty() and actor.online and world.get_entity("Legacy/xr/0"):
            break
    if windows.is_empty() or not actor.online or errors:return false
    await physics_frame
    var step:=game.last_step.duplicate()
    if not step.get("ready",false):return false
    var rows:=game.alife_page(0,32)
    var record:=game.alife_record(0)
    print("ALIFE ",rows.size()," ACTOR ",record," STEP ",step)
    if rows.size()!=32 or record.get("id")!=0 or not record.online:return false
    var player:=actor.read_entity()
    if not player or not player.is_actor() or not player.alive() or not player.has_inventory() or player.network_id()!=0:return false
    if game.read_entity(-1) or game.read_entity(65535) or game.read_entity(0,-1):return false
    var loaded:=0
    var weapons:=0
    var ammo:=0
    while loaded<player.total():
        var page:=game.read_entity(0,loaded)
        if not page or page.first()!=loaded or page.inventory_ids().is_empty():return false
        for id in page.inventory_ids():
            var item:=game.read_entity(id)
            if not item or item.parent_id()!=0 or not item.is_item() or not item.section():return false
            if item.is_weapon():weapons+=1
            if item.is_ammo():ammo+=1
            loaded+=1
    print("ENTITY ",player.section()," items ",loaded," weapons ",weapons," ammo ",ammo)
    if loaded!=player.total() or not weapons or not ammo:return false
    var next_page:=game.alife_page(rows.back().id+1,32)
    if next_page.size()!=32 or next_page[0].id<=rows.back().id:return false
    var script:=game.invoke_lua("gre_emit('world.ready','awake') return level.get_time_hours()")
    if script.get("status")!=0:return false
    await physics_frame
    if not received.has(["world.ready","awake"]) or game.last_step.thread!=step.thread:return false
    if game.last_step.frame!=step.frame+1 or game.last_step.time_ms-step.time_ms not in [16,17]:return false
    var at_pause: Dictionary=game.runtime.snapshot(false)
    paused=true
    for i in 6:await physics_frame
    paused=false
    var after: Dictionary=game.runtime.snapshot(false)
    print("LUA ",script," EVENTS ",received," PAUSE ",at_pause.frame," -> ",after.frame)
    if at_pause.frame!=after.frame:return false
    for i in 5:await physics_frame
    if game.runtime.snapshot(false).frame<=after.frame:return false
    var props:=0
    var lightest:=1000.0
    var prop_id: int=-1
    for id in game.objects:
        var state:=game.physics_body(id)
        if not state.is_empty():
            if props<2:print("XR BODY ",id," ",game.objects[id]," ",state)
            props+=1
            if state.mass>0.05 and state.mass<lightest and game.alife_record(id).get("section") == game.objects[id].section:
                lightest=state.mass
                prop_id=id
    print("ACTIVE SHELLS ",props)
    if prop_id<0 or not await contact_test(prop_id):return false
    if not await ownership_test():return false
    var before:=camera.global_position
    var hit:=ground(before)
    print("LIVE WALL ",hit," XR POSITION ",actor.global_position)
    if hit.get("key")!=&"Legacy/cform" or hit.get("material",-1)<0 or world.get_entity("Legacy/xr/0")!=actor:return false
    if actor.global_position.distance_to(game.to_global(game.objects[0].position))>.3:return false
    var target:=actor.global_position+Vector3.UP*.85
    var contact:=world.ray_query(target+Vector3.RIGHT,target-Vector3.RIGHT,16)
    if contact.get("key")!=&"Legacy/xr/0":return false
    var start_ray:=game.to_global(Vector3(256.24,30,-550.82))
    var end_ray:=start_ray-Vector3.UP*5
    var gre:=world.ray_query(start_ray,end_ray,32)
    if gre.is_empty() or not world.ray_query(start_ray,end_ray,8).is_empty():return false
    var token:=game.execute_lua("local hit,dist=gre_trace(256.24,30,550.82,0,-5,0,true,false) return hit and dist or -1")
    for i in 120:
        await physics_frame
        if replies.has(token):break
    if not replies.has(token) or replies[token].status!=0:return false
    var r4_distance:=float(replies[token].text)
    var gre_distance:=start_ray.distance_to(gre.position)
    print("GRE STATIC BOX ",gre_distance," X-RAY CDB ",r4_distance)
    if absf(gre_distance-2.5)>.002 or absf(r4_distance-gre_distance)>.002:return false
    if not await projection_test():return false
    if not await motion_test():return false
    var count_before:=windows.size()
    camera.position=Vector3(270,-5.9,-274)
    for i in 180:
        await physics_frame
        if windows.size()>count_before:break
    await physics_frame
    var next:=ground(camera.global_position)
    print("MOVED ",next," OLD ",ground(before))
    if windows.size()!=count_before+1 or not ground(before).is_empty() or next.get("key")!=&"Legacy/cform":return false
    if not game.configure_static_collision(2,8):return false
    await physics_frame
    await physics_frame
    return not world.get_entity("Legacy/cform") and ground(camera.global_position).is_empty() and not errors

func contact_test(id: int) -> bool:
    var proxy:=GammaR4Object.new()
    proxy.object_id=id
    proxy.trigger_height=0
    proxy.trigger_radius=.4
    proxy.contact_mask=64
    var impulses: Array=[]
    proxy.contact_impulse.connect(func(_id,_other,value):impulses.append(value))
    game.add_child(proxy)
    for i in 5:
        await physics_frame
        if proxy.online:break
    var start_body:=game.physics_body(id)
    var target:=game.alife_record(id)
    if start_body.is_empty() or target.is_empty():return false
    var ball:=RigidBody3D.new()
    ball.mass=2
    ball.collision_layer=64
    ball.collision_mask=0
    ball.gravity_scale=0
    ball.linear_damp_mode=RigidBody3D.DAMP_MODE_REPLACE
    ball.linear_damp=0
    ball.linear_velocity=Vector3(3,0,0)
    var shape:=CollisionShape3D.new()
    shape.shape=SphereShape3D.new()
    shape.shape.radius=.25
    ball.add_child(shape)
    ball.position=target.position-Vector3.RIGHT*.76
    root.add_child(ball)
    for i in 24:
        await physics_frame
        if not impulses.is_empty():break
    proxy.contact_mask=0
    for i in 2:await physics_frame
    var end_body:=game.physics_body(id)
    print("CONTACT ",id," ",target.section," BEFORE ",start_body," AFTER ",end_body," JOLT ",ball.linear_velocity," PAIR ",impulses)
    var ok:=not impulses.is_empty() and not end_body.is_empty() and ball.linear_velocity.x<2.95
    if ok:
        # The light is constrained to its hanger. The joint redirects motion.
        var change: Vector3=end_body.velocity-start_body.velocity
        ok=absf((3-ball.linear_velocity.x)*ball.mass-impulses[0].x)<.01 and change.length()>.01
    proxy.queue_free()
    ball.queue_free()
    return ok

func projection_test() -> bool:
    var stream:=GammaALife3D.new()
    stream.section_prefix="actor"
    stream.scan_budget=3
    stream.activation_budget=1
    stream.max_active=1
    stream.radius=2
    stream.retention=2
    var node:=Marker3D.new()
    var prefab:=PackedScene.new()
    var code:=prefab.pack(node)
    node.free()
    if code!=OK:return false
    stream.resident_scene=prefab
    var events: Array=[]
    stream.resident_entered.connect(func(id,section,_node):events.append([id,section]))
    stream.resident_left.connect(func(id):events.append([id,"left"]))
    game.add_child(stream)
    for i in 3:await physics_frame
    if not events.is_empty():return false
    actor.track(65534)
    for i in 3:await process_frame
    stream.rescan()
    for i in 3:await physics_frame
    var first:=stream.get_resident(0)
    if not first is Marker3D or first!=world.get_entity("Legacy/alife/0"):return false
    var first_id:=first.get_instance_id()
    if first.global_position.distance_to(game.alife_record(0).position)>.02:return false
    if first.get_meta("alife_id")!=0 or first.get_meta("alife_section")!="actor":return false
    camera.position.x+=3
    for i in 2:await physics_frame
    if stream.get_resident(0)!=first:return false
    camera.position.x+=3
    for i in 2:await physics_frame
    if stream.get_resident(0) or game.alife_record(0).is_empty():return false
    camera.position.x-=6
    stream.rescan()
    for i in 3:await physics_frame
    if not stream.get_resident(0) or stream.get_resident(0).get_instance_id()==first_id:return false
    actor.track(0)
    for i in 4:await process_frame
    await physics_frame
    print("ALIFE STREAM ",events," MANUAL ",world.get_entity("Legacy/xr/0"))
    return events==[[0,"actor"],[0,"left"],[0,"actor"],[0,"left"]] and stream.resident_ids().is_empty() and world.get_entity("Legacy/xr/0")==actor

func ownership_test() -> bool:
    if game.adopt_body(0)!=null or game.adopt_body(-1)!=null:return false
    var info: Dictionary
    var prop: int=-1
    for id in game.objects:
        info=game.inspect_body(id)
        if info.is_empty() or game.alife_record(id).is_empty():continue
        if info.size.length()>4 or info.transform.origin.y<-50:continue
        prop=id
        break
    if prop<0:
        print("NO MOVABLE PROP")
        return false
    var snapshot:=game.read_entity(prop)
    if not snapshot or not snapshot.has_shell() or snapshot.is_actor():return false
    var body:=game.adopt_body(prop,128,256)
    if not body or game.get_body(prop)!=body or game.adopt_body(prop)!=null:return false
    if not verify_shapes(body,info):return false
    var key:=StringName("Legacy/physics/%d"%prop)
    if world.get_entity(key)!=body or not game.runtime.physics_body(prop).is_empty():return false
    body.gravity_scale=0
    body.linear_damp_mode=RigidBody3D.DAMP_MODE_REPLACE
    body.linear_damp=0
    body.linear_velocity=Vector3.ZERO
    body.angular_velocity=Vector3.ZERO
    var orig:=body.global_position
    var wall:=StaticBody3D.new()
    var shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(.2,10,10)
    shape.shape=box
    wall.add_child(shape)
    wall.collision_layer=256
    wall.collision_mask=0
    var center:=body.to_global(info.center)
    var size: Vector3=info.size
    var width: float=body.global_basis.transposed().x.abs().dot(size)
    wall.position=center+Vector3.RIGHT*(width*.5+.6)
    root.add_child(wall)
    print("TRANSFER ",prop," ",info," BOUNDS ",width," SURFACE ",body.get_child_count())
    var response:=game.physics_body(prop,Vector3.RIGHT*body.mass*3)
    if not response.get("scene_body",false):return false
    for i in 18:await physics_frame
    if not is_instance_valid(body) or not game.get_body(prop):
        print("BODY RETIRED EARLY ",prop)
        return false
    var moved:=body.global_position-orig
    var xr: Vector3=game.alife_record(prop).position
    print("JOLT BODY ",prop," ",game.objects[prop].section," MOTION ",moved," LIVE ERROR ",xr.distance_to(body.global_position)," SPEED ",body.linear_velocity)
    if moved.x<.1 or moved.x>.75 or xr.distance_to(body.global_position)>.12:return false
    if not game.release_body(prop) or game.get_body(prop) or game.release_body(prop):return false
    if game.runtime.physics_body(prop).is_empty():return false
    wall.queue_free()
    await physics_frame
    if world.get_entity(key):return false
    var saved:=camera.global_position
    var candidates: Array[Vector3]=[]
    var tested:Dictionary={}
    for id in game.objects:
        var candidate:=game.inspect_body(id)
        if candidate.is_empty():continue
        candidates.append(candidate.transform.origin)
        var kind:String=candidate.shapes[0].shape
        if candidate.shapes.size()>1:kind="compound"
        if tested.has(kind):continue
        var sample:=game.adopt_body(id,0,0)
        if not sample or not verify_shapes(sample,candidate):return false
        tested[kind]=sample.get_child_count()
        if not game.release_body(id):return false
    print("COLLIDERS ",tested)
    candidates.sort_custom(func(a,b):return a.distance_squared_to(saved)<b.distance_squared_to(saved))
    game.scene_body_limit=1
    for pos in candidates.slice(0,4):
        camera.global_position=pos
        for i in 90:
            await physics_frame
            if game.local_body_count():break
        if game.local_body_count():break
    print("LOCAL BODY COUNT ", game.local_body_count()," observer ",camera.global_position)
    var joined:=game.local_body_count()==1
    camera.global_position+=Vector3(40,0,0)
    await physics_frame
    await physics_frame
    var left:=game.local_body_count()==0
    game.scene_body_limit=0
    camera.global_position=saved
    for i in 15:
        await physics_frame
        if game.get_static_collision().gamma_collision_ready(saved):break
    return joined and left

func verify_shapes(body:RigidBody3D,info:Dictionary) -> bool:
    if not body.center_of_mass.is_equal_approx(info.center_of_mass):return false
    if body.get_child_count()!=info.shapes.size() or not body.get_child_count():return false
    for i in body.get_child_count():
        var collider:=body.get_child(i) as CollisionShape3D
        var expected:Dictionary=info.shapes[i]
        if not collider or not collider.transform.is_equal_approx(expected.transform):return false
        var shape:=collider.shape
        match expected.shape:
            "box":
                if not shape is BoxShape3D or not shape.size.is_equal_approx(expected.size):return false
            "sphere":
                if not shape is SphereShape3D or not is_equal_approx(shape.radius*2,expected.size.x):return false
            "cylinder":
                if not shape is CylinderShape3D or not is_equal_approx(shape.radius*2,expected.size.x) or not is_equal_approx(shape.height,expected.size.y):return false
            _:return false
    return true

func motion_test() -> bool:
    var state:=game.inspect_motion(0)
    print("CONTROLLER ",state)
    if state.is_empty() or game.inspect_motion(0,true).size()>0:return false
    var impacts:Array=[]
    game.character_impact.connect(func(id,speed,power,point,normal):
        if id==0:impacts.append([speed,power,point,normal]))
    if game.invoke_lua("return gre_character_backend(0)").get("text","")!="ode":return false
    var body:=actor.adopt_character(4,8|32)
    if not body or game.adopt_character(0) or game.get_motion(0)!=body:return false
    var start:=body.global_position
    var wall:=StaticBody3D.new()
    var bounds:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(.2,5,5)
    bounds.shape=box
    wall.add_child(bounds)
    wall.collision_layer=32
    root.add_child(wall)
    wall.global_position=start+Vector3(1.2,1,0)
    for i in 42:
        if not actor.drive_character(Vector3(4,0,0)):return false
        await physics_frame
    var travelled:=body.global_position-start
    var pos:Vector3=game.alife_record(0).position
    print("ACTOR WALL ",travelled," XR ",pos.distance_to(body.global_position)," floor ",body.is_on_floor())
    if travelled.x<.15 or travelled.x>1.05 or absf(travelled.y)>.7 or pos.distance_to(body.global_position)>.1:return false
    var material:=actor.floor_material()
    var sampled:=game.invoke_lua("return gre_floor_material(0)")
    print("JOLT CFORM FLOOR ",material," xrGame ",sampled)
    if material<0 or game.floor_material(0)!=material or sampled.get("text","")!=str(material):return false
    var y:=body.global_position.y
    var high:=y
    for i in 80:
        if not actor.drive_character(Vector3.ZERO,i==0,4.0):return false
        await physics_frame
        if i==10 and (actor.floor_material()!=-1 or game.invoke_lua("return gre_floor_material(0)==nil and 'air' or 'old'").get("text","")!="air"):return false
        high=maxf(high,body.global_position.y)
    print("JUMP ",high-y," land ",body.global_position.y-y)
    if high-y<.3 or absf(body.global_position.y-y)>.1:return false
    if not await check_impacts(body,state,impacts):return false
    wall.queue_free()
    if not await check_push(body):return false
    var input_start:=body.global_position
    var key:=InputEventKey.new()
    key.physical_keycode=KEY_W
    key.pressed=true
    game.take_input=true
    game._focused=true
    game.capture_mouse=false
    game._input(key)
    for i in 30:await physics_frame
    game.set_player_input(false,false)
    print("XR INPUT ",body.global_position.distance_to(input_start))
    if body.global_position.distance_to(input_start)<.15:return false
    if not await preload("res://step-test.gd").check(game,body,actor):return false
    var end_position:=body.global_position
    var end_velocity:=body.velocity
    if not actor.release_motion() or game.get_motion(0) or game.release_motion(0):return false
    if game.floor_material(0)!=-1 or actor.floor_material()!=-1:return false
    if game.character_gravity(0)!=-1 or actor.set_character_gravity(false):return false
    var returned:=game.inspect_motion(0)
    if returned.is_empty():return false
    print("JOLT HANDOFF ",end_position.distance_to(returned.position)," ",end_velocity.distance_to(returned.velocity))
    if end_position.distance_to(returned.position)>.001 or end_velocity.distance_to(returned.velocity)>.001:return false
    var expired:=game.invoke_lua("return gre_character_backend(0)=='ode' and gre_character_state(0)==nil and 'released' or 'stale'")
    if expired.get("text","")!="released":return false
    await physics_frame
    await physics_frame
    if world.get_entity("Legacy/motion/0"):return false
    var marker:=GammaR4Spawn.new()
    marker.auto_spawn=false
    marker.section="sim_default_stalker_1"
    marker.position=Vector3(258.04,20.01,-550.824)
    game.add_child(marker)
    marker.spawn()
    for i in 180:
        await physics_frame
        if marker.spawned_id>0 and game.objects.has(marker.spawned_id) and not game.inspect_motion(marker.spawned_id).is_empty():break
    print("SPAWN ",marker.spawned_id," ",game.inspect_motion(marker.spawned_id))
    var choices:=0
    var seen:Dictionary={}
    var npc:=false
    for id in game.objects:
        if not npc and id==marker.spawned_id and not game.inspect_motion(id).is_empty():
            var entity:=game.read_entity(id)
            if entity and entity.alive() and (entity.is_stalker() or entity.is_monster()):
                var walker:=game.adopt_character(id,4,8)
                if walker:
                    if game.invoke_lua("return gre_character_backend(%d)"%id).get("text","")!="jolt":return false
                    var origin:=walker.global_position
                    for j in 5:
                        if not game.drive_character(id,Vector3.RIGHT):return false
                        await physics_frame
                    print("NPC ",id," ",entity.section()," delta ",walker.global_position-origin)
                    if walker.global_position.x-origin.x<.01:return false
                    var destination:=walker.global_position+Vector3.UP*.3
                    var placed:=[]
                    var receive:=func(key:int,_point:Vector3,accepted:bool):
                        if key==id:placed.append([accepted,walker.global_position])
                    game.relocation_resolved.connect(receive)
                    if not game.request_relocation(id,destination):return false
                    for j in 5:
                        await physics_frame
                        if not placed.is_empty():break
                    game.relocation_resolved.disconnect(receive)
                    print("NPC RELOCATION ",id," ",placed)
                    if placed.size()!=1 or not placed[0][0] or destination.distance_to(placed[0][1])>.01:return false
                    if game.get_motion(id)!=walker or not game.release_motion(id):return false
                    if game.invoke_lua("return gre_character_backend(%d)"%id).get("text","")!="ode":return false
                    print("NPC BODY HANDOFF ",id," jolt -> ode")
                    npc=true
        var rig:=game.inspect_motion(id,true)
        if rig.is_empty():continue
        choices+=1
        for limits in rig.break_limits:
            if limits!=Vector2.ZERO:print("BREAKABLE SHELL ",id," ",limits)
        if seen.has(str(rig.joints)):continue
        if not await check_rig(id,rig):return false
        seen[str(rig.joints)]=true
    print("AVAILABLE RIGS ",choices," NPC ",npc)
    if not game.configure_motion(3,3,8.0,4,6):return false
    for i in 90:
        await physics_frame
        if game.get_motion(0) and game.get_motion(marker.spawned_id):break
    print("MANAGED PLAYER ",game.get_motion(0)," NPC ",game.get_motion(marker.spawned_id))
    if not game.get_motion(0) or not game.get_motion(marker.spawned_id):return false
    if not game.configure_motion(0,3,8.0,4,6):return false
    return choices>0 and npc and not game.get_motion(0) and not game.get_motion(marker.spawned_id)

func check_rig(id:int,info:Dictionary) -> bool:
    print("TAKE RIG ",id," ",game.objects[id].section," ",info)
    var rig:=game.adopt_rig(id,4,0)
    if not rig or game.adopt_rig(id) or game.get_motion(id)!=rig:return false
    var bones:Array[RigidBody3D]=[]
    for index in info.bones:
        var part:=game.rig_bone(id,index)
        if not part:return false
        part.gravity_scale=0
        bones.append(part)
    var anchors:Array=[]
    for i in info.joints.size():
        var joint:=game.rig_joint(id,i)
        if not joint or joint!=rig.get_node("Joint_%d"%i):return false
        if game.drive_joint(id,i,3,1,10) or game.drive_joint(id,i,0,NAN,1):return false
        if info.joints[i]==1:
            if not game.drive_joint(id,i,0,0.3,2):return false
            if not joint.get_flag(HingeJoint3D.FLAG_ENABLE_MOTOR):return false
            if not game.drive_joint(id,i,0,info.motor_speeds[i].x,info.motor_limits[i].x):return false
        if info.joints[i]==3:
            if not game.drive_joint(id,i,2,0.1,1):return false
            if not joint.get_flag_z(Generic6DOFJoint3D.FLAG_ENABLE_ANGULAR_MOTOR):return false
            if not game.drive_joint(id,i,2,info.motor_speeds[i].z,info.motor_limits[i].z):return false
        var a:=joint.get_node(joint.node_a) as RigidBody3D
        var b:=joint.get_node(joint.node_b) as RigidBody3D
        anchors.append([a,b,a.to_local(joint.global_position),b.to_local(joint.global_position)])
    await physics_frame
    var part:=bones.back() as RigidBody3D
    var before:=part.global_position
    part.apply_central_impulse(Vector3.RIGHT*part.mass*.5)
    for j in 15:
        await physics_frame
        if not game.get_motion(id):
            print("RIG RETIRED ",id," tick ",j)
            return false
    var worst:=0.0
    for pair in anchors:
        worst=maxf(worst,pair[0].to_global(pair[2]).distance_to(pair[1].to_global(pair[3])))
    print("RIG SOLVED ",id," ",game.objects[id].section," bones ",bones.size()," joint types ",info.joints," error ",worst," motion ",part.global_position.distance_to(before))
    if worst>.05 or not game.release_motion(id):return false
    await physics_frame
    return not game.get_motion(id)

func joint_test() -> bool:
    var anchor:=StaticBody3D.new()
    root.add_child(anchor)
    anchor.position=Vector3(0,50,0)
    var weight:=RigidBody3D.new()
    var shape:=CollisionShape3D.new()
    shape.shape=BoxShape3D.new()
    weight.add_child(shape)
    weight.mass=2.0
    weight.position=Vector3(0,49,0)
    root.add_child(weight)
    var joint:=PinJoint3D.new()
    root.add_child(joint)
    joint.position=Vector3(0,49,0)
    joint.node_a=joint.get_path_to(anchor)
    joint.node_b=joint.get_path_to(weight)
    var sensor:=GammaBreakableJoint3D.new()
    joint.add_child(sensor)
    var breaks:Array=[]
    sensor.broken.connect(func(f,t):breaks.append([f,t]))
    if not sensor.set_limits(1000,0):return false
    for i in 6:await physics_frame
    print("PIN LOAD ",sensor.current_load())
    if sensor.is_broken() or sensor.current_load().x<10.0:return false
    if not sensor.set_limits(5,0,2):return false
    for i in 12:await physics_frame
    print("PIN BREAK ",breaks," displacement ",49-weight.position.y)
    if not sensor.is_broken() or breaks.size()!=1 or weight.position.y>48.95:return false
    sensor.enabled=false
    if not sensor.restore_joint() or joint.node_b!=joint.get_path_to(weight):return false
    joint.queue_free()
    await physics_frame
    # A one metre lever along Z loads the constrained X axis of a Z hinge.
    weight.position=anchor.position+Vector3.BACK
    weight.linear_velocity=Vector3.ZERO
    weight.angular_velocity=Vector3.ZERO
    var hinge:=HingeJoint3D.new()
    root.add_child(hinge)
    hinge.position=anchor.position
    hinge.node_a=hinge.get_path_to(anchor)
    hinge.node_b=hinge.get_path_to(weight)
    var torque:=GammaBreakableJoint3D.new()
    hinge.add_child(torque)
    if not torque.set_limits(0,1000):return false
    for i in 6:await physics_frame
    print("HINGE LOAD ",torque.current_load())
    if torque.is_broken() or absf(torque.current_load().y-19.6)>2:return false
    if not torque.set_limits(0,5,3):return false
    for i in 2:await physics_frame
    if torque.is_broken():return false
    torque.enabled=false
    await physics_frame
    torque.enabled=true
    for i in 2:await physics_frame
    if torque.is_broken():return false
    await physics_frame
    print("HINGE BROKEN ",torque.is_broken())
    if not torque.is_broken():return false
    weight.queue_free()
    await physics_frame
    if torque.restore_joint():return false
    hinge.queue_free()
    anchor.queue_free()
    return true

func check_impacts(body:CharacterBody3D,state:Dictionary,impacts:Array) -> bool:
    var test_speed:=lerpf(state.min_crash_speed,state.max_crash_speed,.15)
    if actor.set_impact_damage(-1.0) or actor.set_impact_damage(1.1):return false
    for scale in [0.0,1.0]:
        if not actor.set_impact_damage(scale):return false
        var before:=game.read_entity(0).health()
        if not actor.drive_character(Vector3.ZERO,true,4.0):return false
        for i in 7:await physics_frame
        impacts.clear()
        body.velocity=Vector3.DOWN*test_speed
        for i in 25:await physics_frame
        var after:=game.read_entity(0).health()
        print("IMPACT ",scale," hp ",before," -> ",after," events ",impacts)
        if impacts.size()!=1 or impacts[0][0]<state.min_crash_speed:return false
        if scale==0 and (impacts[0][1]!=0 or after<before-.001):return false
        if scale>0 and (impacts[0][1]<=0 or after>=before):return false
    return true

func check_push(body:CharacterBody3D) -> bool:
    var crate:=RigidBody3D.new()
    crate.mass=6
    crate.gravity_scale=0
    crate.collision_layer=32
    crate.collision_mask=0
    var collider:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(.3,.8,.8)
    collider.shape=box
    crate.add_child(collider)
    crate.position=body.global_position+Vector3(-.85,.75,0)
    root.add_child(crate)
    var start:=crate.global_position
    var peak_speed:=0.0
    for i in 20:
        if not actor.drive_character(Vector3.LEFT*3):return false
        await physics_frame
        peak_speed=maxf(peak_speed,crate.linear_velocity.length())
    var displacement:=start.x-crate.global_position.x
    print("JOLT PUSH ",displacement," velocity ",crate.linear_velocity," peak ",peak_speed)
    var moved:=displacement>.05 and crate.linear_velocity.x<0 and peak_speed<3.2
    crate.queue_free()
    return moved

func drive_test() -> bool:
    var anchor:=StaticBody3D.new()
    var weight:=RigidBody3D.new()
    var shape:=CollisionShape3D.new()
    shape.shape=BoxShape3D.new()
    weight.add_child(shape)
    weight.mass=2
    weight.gravity_scale=0
    weight.can_sleep=false
    root.add_child(anchor)
    root.add_child(weight)
    var guide:=Generic6DOFJoint3D.new()
    guide.rotation.y=PI/2
    if not GammaR4Runtime.configure_guide(guide,-.15,.3):return false
    if GammaR4Runtime.configure_guide(guide,NAN,.4):return false
    root.add_child(guide)
    guide.node_a=guide.get_path_to(anchor)
    guide.node_b=guide.get_path_to(weight)
    var drive:=GammaJointDrive3D.new()
    drive.mode=GammaJointDrive3D.Drive.GUIDE
    drive.lower=-.15
    drive.upper=.3
    drive.target_speed=1.5
    drive.max_effort=90
    guide.add_child(drive)
    if not drive.is_driving():return false
    if GammaR4Runtime.set_joint_drive(guide,0,-1.5,-90,true):return false
    weight.apply_central_impulse(Vector3(5,5,0))
    for step in 25:await physics_frame
    var upper:=weight.global_position
    if not drive.set_target(-1.5,90):return false
    for step in 35:await physics_frame
    var lower:=weight.global_position
    print("GUIDE TRAVEL ",upper," ",lower)
    if upper.distance_to(Vector3.FORWARD*.3)>.025 or lower.distance_to(Vector3.BACK*.15)>.025:return false
    if not drive.release_drive() or drive.is_driving():return false
    for step in 6:await physics_frame
    if weight.global_position.distance_to(lower)>.02:return false
    if not drive.resume_drive() or not drive.is_driving():return false
    guide.queue_free()
    await physics_frame
    weight.position=Vector3.ZERO
    weight.linear_velocity=Vector3.ZERO
    weight.angular_velocity=Vector3.ZERO
    var hinge:=HingeJoint3D.new()
    root.add_child(hinge)
    hinge.node_a=hinge.get_path_to(anchor)
    hinge.node_b=hinge.get_path_to(weight)
    if GammaR4Runtime.set_joint_drive(hinge,0,1,10,true):return false
    if not GammaR4Runtime.set_joint_drive(hinge,0,1.25,12):return false
    for step in 8:await physics_frame
    print("HINGE DRIVE ",weight.angular_velocity)
    if absf(weight.angular_velocity.z+1.25)>.06:return false
    hinge.queue_free()
    weight.queue_free()
    anchor.queue_free()
    return true

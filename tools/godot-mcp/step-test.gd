extends RefCounted

static func check(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object=null) -> bool:
    if world.invoke_lua("return gre_character_backend(0)").get("text","")!="jolt":return false
    var collider:=body.get_child(0) as CollisionShape3D
    var capsule:=collider.shape as CapsuleShape3D
    if not capsule or world.set_step_height(0,-0.01) or world.set_step_height(0,0.61) or world.set_step_height(0,NAN):return false
    if not world.set_step_height(0,0.0):return false
    var origin:=body.global_position
    var bottom:float=collider.position.y-capsule.height*.5
    var platform:=StaticBody3D.new()
    platform.collision_layer=32
    platform.collision_mask=0
    platform.name="Footing"
    world.add_child(platform)
    platform.global_position=origin+Vector3.UP*bottom
    var ceiling:CollisionShape3D
    for entry in [[Vector3(7,.2,3),Vector3(0,-.1,0)],
                  [Vector3(3,.30,3),Vector3(2.5,.15,0)],
                  [Vector3(5,.2,3),Vector3(0,capsule.height+.19,0)]]:
        var shape:=BoxShape3D.new()
        shape.size=entry[0]
        var part:=CollisionShape3D.new()
        part.shape=shape
        part.position=entry[1]
        platform.add_child(part)
        ceiling=part
    if not await check_grip(world,body,actor):return false
    var old_mask:=body.collision_mask
    body.collision_mask=32
    body.velocity=Vector3.ZERO
    if not await check_stance(world,body,capsule,ceiling,actor):return false
    if not check_sweep(world,body,actor):return false
    var changes:Array[int]=[]
    var on_floor_changed:=func(id:int,material:int):
        if id==0:changes.append(material)
    world.floor_material_changed.connect(on_floor_changed)
    for phase in 3:
        if phase==2 and not actor:
            var floor_graph:=Node.new()
            floor_graph.set_script(load("res://floor-test.torch"))
            world.add_child(floor_graph)
            if platform.get_meta(&"gamma_step_material")!=12:return false
        elif not world.set_step_material([10,16383,12][phase],platform):return false
        if phase==1:
            if actor:
                if not actor.set_step_height(.32):return false
            else:
                var graph:=Node.new()
                graph.set_script(load("res://step-test.torch"))
                world.add_child(graph)
        ceiling.disabled=phase!=1
        for i in 36:
            if not world.drive_character(0,Vector3.RIGHT*3.0):return false
            await world.get_tree().physics_frame
        var expected:int=[10,-1,12][phase]
        var material:=world.floor_material(0)
        var query:=world.invoke_lua("return gre_floor_material(0) or -1")
        print("JOLT STEP MATERIAL ",material," xrGame ",query," changes ",changes)
        if material!=expected or query.get("text","")!=str(expected) or changes.is_empty() or changes.back()!=expected:return false
        if actor and actor.floor_material()!=expected:return false
        var delta:=body.global_position-origin
        print("JOLT STEP ",phase," ",delta," floor ",body.is_on_floor())
        if phase<2 and (delta.x>.90 or delta.y>.10):return false
        if phase==2 and (delta.x<1.25 or absf(delta.y-.30)>.03 or not body.is_on_floor()):return false
    world.floor_material_changed.disconnect(on_floor_changed)
    if world.set_step_material(16384,platform) or world.set_step_material(-2,platform):return false
    if not world.set_step_material(-1,platform) or platform.has_meta(&"gamma_step_material"):return false
    if not await check_relocation(world,body,origin,actor):return false
    if not await check_gravity(world,body,actor):return false
    if not await check_impulse(world,body,actor):return false
    body.collision_mask=old_mask
    body.global_position=origin
    body.velocity=Vector3.ZERO
    platform.queue_free()
    await world.get_tree().physics_frame
    return true

static func check_relocation(world:GammaR4World,body:CharacterBody3D,origin:Vector3,actor:GammaR4Object) -> bool:
    var answers:=[]
    var callback:=func(id:int,destination:Vector3,accepted:bool):
        if id==0:answers.append([accepted,destination,body.global_position,body.velocity])
    world.relocation_resolved.connect(callback)
    if world.request_relocation(-1,origin) or world.request_relocation(0,Vector3.INF):return false
    var before:=body.global_position
    var blocked:=origin+Vector3.DOWN*.5
    if not world.request_relocation(0,blocked) or world.request_relocation(0,origin):return false
    for i in 4:
        await world.get_tree().physics_frame
        if not answers.is_empty():break
    print("JOLT RELOCATION blocked ",answers," from ",before)
    if answers.size()!=1 or answers[0][0] or before.distance_to(answers[0][2])>.12:return false
    var free:=origin+Vector3(-1,.22,0)
    if actor:
        if not actor.request_relocation(free):return false
    else:
        var marker:=Marker3D.new()
        marker.name="Arrival"
        world.add_child(marker)
        marker.global_position=free
        var graph:=Node.new()
        graph.set_script(load("res://relocate-test.torch"))
        world.add_child(graph)
        graph.queue_free()
        marker.queue_free()
    for i in 4:
        await world.get_tree().physics_frame
        if answers.size()>=2:break
    if answers.size()!=2 or not answers[1][0] or free.distance_to(answers[1][2])>.01 or answers[1][3]!=Vector3.ZERO:return false
    var target:=origin+Vector3(.1,.25,0)
    var local:=world.to_local(target)
    if not world.execute_lua("db.actor:set_actor_position(vector():set(%f,%f,%f)) return true"%[local.x,local.y,-local.z]):return false
    for i in 30:
        await world.get_tree().physics_frame
        if answers.size()>=3:break
    world.relocation_resolved.disconnect(callback)
    print("JOLT RELOCATION script ",answers)
    return answers.size()==3 and answers[2][0] and target.distance_to(answers[2][2])<.01 and world.get_motion(0)==body

static func check_gravity(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    if world.set_character_gravity(-1,false) or world.character_gravity(65535)!=-1:return false
    if world.character_gravity(0)!=1:return false
    if actor:
        if not actor.set_character_gravity(false) or actor.character_gravity()!=0:return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://gravity-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if world.character_gravity(0)!=0:return false
    if world.invoke_lua("return gre_character_gravity(0) and 'on' or 'off'").get("text","")!="off":return false
    var free:=GammaCharacterBody3D.new()
    var shape:=CollisionShape3D.new()
    shape.shape=SphereShape3D.new()
    free.add_child(shape)
    free.collision_layer=0
    free.collision_mask=0
    world.add_child(free)
    if not free.gravity_enabled:return false
    free.gravity_enabled=false
    free.velocity=Vector3.UP*.6
    body.velocity=free.velocity
    var y:=body.global_position.y
    for i in 6:
        if not free.advance_motion(Vector3.ZERO,0,0,0):return false
        await world.get_tree().physics_frame
        if absf(body.velocity.y-.6)>.005 or absf(body.velocity.y-free.velocity.y)>.005:return false
    var rise:=body.global_position.y-y
    if absf(rise-.06)>.005:return false
    if world.invoke_lua("return gre_character_gravity(0,true) and 'on' or 'off'").get("text","")!="on":return false
    free.gravity_enabled=true
    if not free.advance_motion(Vector3.ZERO,0,0,0):return false
    var standalone:=free.velocity.y
    free.queue_free()
    await world.get_tree().physics_frame
    print("JOLT GRAVITY rise ",rise," restored ",body.velocity.y," standalone ",standalone)
    if absf(standalone-body.velocity.y)>.005:return false
    return world.character_gravity(0)==1 and absf(body.velocity.y-.4367)<.01

static func check_impulse(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    if world.apply_character_impulse(0,Vector3.INF) or world.apply_character_impulse(0,Vector3.ZERO):return false
    if world.apply_character_impulse(0,Vector3(0,10001,0)) or world.apply_character_impulse(-1,Vector3.UP):return false
    body.velocity=Vector3.ZERO
    if actor:
        if not actor.apply_character_impulse(Vector3.UP*160):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://impulse-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if not world.apply_character_impulse(0,Vector3.UP*160):return false
    await world.get_tree().physics_frame
    var first:=body.velocity.y
    await world.get_tree().physics_frame
    var second:=body.velocity.y
    print("JOLT IMPULSE 320 Ns ",first," -> ",second)
    if not check_snapshot(world,body):return false
    # The CoP fixture uses an 80 kg actor at 60 Hz.
    if absf(first-3.84)>.08 or second>=first or first-second>.25:return false
    if not world.execute_lua("return gre_character_impulse(0,0,160,0)"):return false
    var prior:=second
    for i in 12:
        await world.get_tree().physics_frame
        var speed:=body.velocity.y
        if speed>prior+1:
            print("JOLT XR IMPULSE 160 Ns ",prior," -> ",speed)
            await world.get_tree().physics_frame
            return absf(speed-prior-1.84)<.08 and body.velocity.y<speed
        prior=speed
    return false

static func check_stance(world:GammaR4World,body:CharacterBody3D,capsule:CapsuleShape3D,ceiling:CollisionShape3D,actor:GammaR4Object) -> bool:
    if world.set_player_stance(-2) or world.set_player_stance(3):return false
    var changes:=[]
    var heights:=[]
    var callback:=func(pose:int):
        changes.append(pose)
        heights.append(capsule.height)
    world.player_stance_changed.connect(callback)
    var standing:=capsule.height
    var high:=ceiling.position
    var origin:=body.global_position
    if actor:
        if not world.set_player_stance(2):return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://stance-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    for i in 15:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    var low:=capsule.height
    print("STANCE low ",world.player_stance()," ",standing," -> ",low," ",changes)
    if world.player_stance()!=2 or low>=standing-.05:return false
    if not world.set_player_stance(1):return false
    for i in 10:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    var medium:=capsule.height
    print("STANCE crouch ",world.player_stance()," ",medium)
    if world.player_stance()!=1 or medium<=low or medium>=standing:return false
    ceiling.position=Vector3.UP*((standing+medium)*.5+.1)
    await world.get_tree().physics_frame
    if not world.set_player_stance(0):return false
    for i in 10:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    print("STANCE blocked ",world.player_stance()," ",capsule.height)
    if world.player_stance()!=1 or not is_equal_approx(capsule.height,medium):return false
    ceiling.position=high
    for i in 12:
        world.drive_character(0,Vector3.ZERO)
        await world.get_tree().physics_frame
    print("STANCE clear ",world.player_stance()," ",capsule.height," ",changes," shift ",body.global_position-origin)
    world.player_stance_changed.disconnect(callback)
    if changes!=[2,1,0] or heights!=[low,medium,standing]:return false
    return world.player_stance()==0 and is_equal_approx(standing,capsule.height) and world.set_player_stance(-1) and body.global_position.distance_to(origin)<.08

static func check_sweep(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    var start:=body.global_position
    var speed:=body.velocity
    if not world.sweep_character(0,start+Vector3.UP*10.0).is_empty():return false
    if not world.sweep_character(0,Vector3.INF).is_empty():return false
    var left:=start+Vector3.LEFT
    var free:=actor.sweep_character(left) if actor else world.sweep_character(0,left)
    var right:=world.sweep_character(0,start+Vector3.RIGHT*2)
    print("JOLT SWEEP ",free," ",right," from ",start)
    if not free.get("clear",false) or left.distance_to(free.position)>.003:return false
    if right.get("clear",true) or not is_instance_valid(body):return false
    var dx:float=right.position.x-start.x
    return dx>.4 and dx<.9 and body.global_position==start and body.velocity==speed

static func check_snapshot(world:GammaR4World,body:CharacterBody3D) -> bool:
    var backend:=world.invoke_lua("return gre_character_backend(0)").get("text","") as String
    print("PLAYER BODY ",backend)
    if backend!="jolt":return false
    var snapshot:=world.invoke_lua("return string.format('%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f',gre_character_state(0))")
    if snapshot.get("status",-1)!=0:return false
    var v:=String(snapshot.text).split_floats(" ")
    if v.size()!=12:return false
    var p:=world.to_global(Vector3(v[0],v[1],v[2]))
    var velocity:=world.global_basis*Vector3(v[3],v[4],v[5])
    var previous:=world.to_global(Vector3(v[6],v[7],v[8]))
    print("JOLT SNAPSHOT ",p," previous ",previous," velocity ",velocity," body ",body.global_position," ",body.velocity)
    return p.distance_to(body.global_position)<.001 and velocity.distance_to(body.velocity)<.001 and previous.distance_to(p-body.get_position_delta())<.002

static func check_grip(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object) -> bool:
    if world.grab_body(0) or world.grab_body(65535) or world.drop_body():return false
    var id:=-1
    var info:Dictionary
    for key in world.objects:
        info=world.inspect_body(key)
        if not info.is_empty() and info.mass>0.2 and info.mass<=10 and info.size.length()<1.6 and info.center.length()<.5:
            id=key
            break
    if id<0:return false
    var prop:=world.adopt_body(id,128,0)
    if not prop:return false
    prop.gravity_scale=0
    var eye:=world.eye_position()
    var dir:=world.look_direction()
    print("GRIP START ",id," ",eye," ",dir," player ",body.global_position," mass ",prop.mass)
    var target:=eye+dir*world.grab_hold_distance
    prop.global_position=eye+dir*2.0-prop.global_basis*prop.center_of_mass
    prop.linear_velocity=Vector3.ZERO
    prop.angular_velocity=Vector3.ZERO
    var traces:=[]
    var begin:=func(key:int,_prop:RigidBody3D):traces.append(key)
    var end:=func(key:int):traces.append(-key)
    world.body_grabbed.connect(begin)
    world.body_dropped.connect(end)
    var prior:=prop.to_global(prop.center_of_mass).distance_to(target)
    if not world.grab_body(id) or world.grab_body(id):return false
    for i in 22:
        await world.get_tree().physics_frame
        if world.held_body()!=id:return false
    var moving:=world.eye_position()+world.look_direction()*world.grab_hold_distance
    var after:=prop.to_global(prop.center_of_mass).distance_to(moving)
    print("JOLT GRIP ",id," error ",prior," -> ",after," target shift ",moving.distance_to(target)," events ",traces)
    if after>=prior*.7:return false
    if actor:
        if not world.drop_body():return false
    else:
        var graph:=Node.new()
        graph.set_script(load("res://release-test.torch"))
        world.add_child(graph)
        graph.queue_free()
    if world.held_body()!=-1 or world.drop_body() or traces!=[id,-id] or world.get_body(id)!=prop:return false
    var barrier:=StaticBody3D.new()
    var wall:=CollisionShape3D.new()
    var sphere:=SphereShape3D.new()
    sphere.radius=.20
    wall.shape=sphere
    barrier.add_child(wall)
    barrier.collision_layer=world.static_layer
    barrier.collision_mask=0
    world.add_child(barrier)
    barrier.global_position=eye+dir*.65
    prop.global_position=eye+dir*1.8-prop.global_basis*prop.center_of_mass
    prop.linear_velocity=Vector3.ZERO
    await world.get_tree().physics_frame
    if not world.grab_body(id):return false
    await world.get_tree().physics_frame
    print("GRIP BLOCKED ",world.held_body()," events ",traces)
    if world.held_body()!=-1 or world.runtime.player_grip()!=-1 or traces!=[id,-id]:return false
    barrier.queue_free()
    await world.get_tree().physics_frame
    var limit:=world.grab_mass_limit
    world.grab_mass_limit=prop.mass*.5
    if not world.grab_body(id):return false
    await world.get_tree().physics_frame
    if world.held_body()!=-1 or world.runtime.player_grip()!=-1 or traces!=[id,-id]:return false
    world.grab_mass_limit=limit
    prop.global_position=eye+dir*4
    if not world.grab_body(id):return false
    await world.get_tree().physics_frame
    if world.held_body()!=-1 or world.runtime.player_grip()!=-1 or traces!=[id,-id]:return false
    # Release the manually adopted body. A second grab must create its own
    # Jolt body and return it on drop, preserving external ownership above.
    prop.global_position=world.eye_position()+world.look_direction()*1.5-prop.global_basis*prop.center_of_mass
    if not world.release_body(id):return false
    await world.get_tree().physics_frame
    if not world.grab_body(id):return false
    for i in 3:await world.get_tree().physics_frame
    print("GRIP AUTO ",world.held_body()," events ",traces)
    if world.held_body()!=id or not world.drop_body() or world.get_body(id)!=null or traces!=[id,-id,id,-id]:return false
    world.body_grabbed.disconnect(begin)
    world.body_dropped.disconnect(end)
    prop=world.adopt_body(id,128,0)
    print("GRIP RECLAIM ",prop!=null," events ",traces)
    if not prop:return false
    prop.global_transform=info.transform
    prop.linear_velocity=info.linear_velocity
    prop.angular_velocity=info.angular_velocity
    return world.release_body(id)

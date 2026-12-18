extends Node

func _ready():
    run.call_deferred()

func run():
    var result:bool=await exercise()
    print("GRE LIFE ",result)
    get_tree().quit(0 if result else 2)

func exercise() -> bool:
    var world:=GammaWorld3D.new()
    add_child(world)
    var routes:=GammaLifeRoutes3D.new()
    routes.auto_start=false
    routes.time_scale=0.0
    routes.archive_root=OS.get_cmdline_user_args()[0]
    var visual:=Node.new()
    var script:=load("res://routes.torch") as Script
    if not script or not script.can_instantiate():return false
    visual.set_script(script)
    routes.add_child(visual)
    world.add_child(routes)
    var events:=[]
    routes.graph_loaded.connect(func(v,n):events.append([v,n]))
    routes.arrived.connect(func(a,v):events.append([a,v]))
    routes.region_changed.connect(func(a,r,t):events.append([a,r,t]))
    routes.route_blocked.connect(func(a,v):events.append([a,"blocked",v]))
    if not routes.reload_graph():return false
    var g:GammaLifeGraph=routes.get_graph()
    print("SPAWN ",events," ",g.get_spawn_guid())
    if events!=[[934,6464]] or g.load_spawn(PackedByteArray([1,2,3])):return false
    if g.find_spawns("actor","zaton")!=PackedInt32Array([982]):return false
    var actors:=g.find_spawns("actor","zaton")
    var id:=actors[0]
    var start:=int(g.get_spawn(id).vertex)
    var finish:=868
    var path:=g.find_route(start,finish)
    print("ROUTE ",id," ",g.get_spawn(id).section," ",path)
    if path.size()<3 or not g.find_route(start,finish,PackedInt32Array([822])).is_empty():return false
    if g.edge_cost(45,368)<=0 or g.edge_cost(368,45)>=0:return false
    var anchor:=Node3D.new()
    anchor.position=Vector3(-36,3,-273)
    anchor.rotation.y=.7
    world.add_child(anchor)
    if not routes.set_anchor("zaton",anchor):return false
    if routes.nearest("zaton",anchor.to_global(g.get_vertex(start).position))!=start:return false
    for i in 3:await get_tree().process_frame
    var command:Dictionary=routes.capture_state().agents.get(id,{})
    print("BLUEPRINT ROUTE ",command)
    if command.get("path")!=path or command.get("speed")!=1.5:return false
    var first:=g.edge_cost(start,path[1])
    if first<=0 or not routes.advance(first/3.0):return false
    var state:=routes.spawn_state(id)
    var expected:Vector3=g.get_vertex(start).position.lerp(g.get_vertex(path[1]).position,.5)
    if not state.has("world_position") or not state.world_position.is_equal_approx(anchor.to_global(expected)):return false
    var save:Dictionary=bytes_to_var(var_to_bytes(routes.capture_state()))
    var bad:=save.duplicate(true)
    bad.agents[id].path[1]=-1
    if routes.restore_state(bad) or routes.capture_state()!=save:return false
    routes.blocked_vertices=PackedInt32Array([path[1]])
    routes.advance(2000)
    routes.advance(2000)
    if events.size()!=2 or events[1]!=[id,"blocked",path[1]]:return false
    if not routes.restore_state(save):return false
    var transit:=0.0
    for i in range(1,path.size()):
        var length:=g.edge_cost(path[i-1],path[i])
        if g.get_vertex(path[i-1]).region!=g.get_vertex(path[i]).region:
            transit+=length*.5
            break
        transit+=length
    if not routes.advance((transit-first*.5)/1.5):return false
    state=routes.spawn_state(id)
    if not state.in_transit or state.has("world_position"):return false
    var mid:=routes.capture_state()
    if not routes.reload_graph() or not routes.restore_state(mid):return false
    routes.time_scale=1000.0
    for i in 180:
        await get_tree().physics_frame
        if not routes.spawn_state(id).traveling:break
    state=routes.spawn_state(id)
    print("ARRIVAL ",state.region," ",state.vertex," events ",events)
    if state.region!="labx8" or state.vertex!=finish or events[-1]!=[id,finish] or events[-2]!=[id,"pripyat","labx8"]:return false
    if not await test_layer(world,routes,anchor):return false
    return await test_actor(world,routes,anchor,save,id,path[1])

func test_layer(world:GammaWorld3D,routes:GammaLifeRoutes3D,anchor:Node3D) -> bool:
    var meds:PackedInt32Array=routes.graph.find_spawns("medkit","zaton")
    if meds.is_empty():return false
    var id:=meds[0]
    var record:Dictionary=routes.graph.get_spawn(id)
    var observer:=Node3D.new()
    world.add_child(observer)
    observer.global_position=anchor.to_global(record.position)
    var body:=RigidBody3D.new()
    body.gravity_scale=0
    var shape:=CollisionShape3D.new()
    shape.shape=SphereShape3D.new()
    body.add_child(shape)
    shape.owner=body
    var packed:=PackedScene.new()
    var error:=packed.pack(body)
    body.free()
    if error!=OK:return false
    var layer:=GammaSpawnLayer3D.new()
    layer.routes=routes
    layer.scenes["medkit"]=packed
    layer.observer=observer
    layer.activation_budget=1
    layer.radius=2
    world.add_child(layer)
    layer.set_physics_process(false)
    if not layer.refresh():return false
    var item:=layer.get_object(id) as RigidBody3D
    if not item or world.get_entity(layer.entity_key(id))!=item:return false
    if not item.global_position.is_equal_approx(observer.global_position):return false
    var p:=item.global_position
    item.apply_central_impulse(Vector3.RIGHT)
    for i in 8:await get_tree().physics_frame
    if item.global_position.distance_to(p)<.04:return false
    var saved:=layer.capture_state()
    var local:=anchor.to_local(item.global_position)
    observer.global_position+=Vector3.UP*200
    layer.refresh()
    if world.get_entity(layer.entity_key(id)) or layer.get_object(id):return false
    await get_tree().physics_frame
    anchor.position+=Vector3(12,-5,16)
    anchor.rotation.y+=.6
    observer.global_position=anchor.to_global(local)
    if not layer.restore_state(saved) or not layer.refresh():return false
    item=layer.get_object(id)
    if not item or not item.global_position.is_equal_approx(observer.global_position) or item.linear_velocity.length()<.9:return false
    if layer.take_object(id).get("section")!="medkit" or not layer.take_object(id).is_empty():return false
    var consumed:=layer.capture_state()
    if not layer.restore_state(saved) or not layer.refresh() or not layer.get_object(id):return false
    if not layer.restore_state(consumed) or not layer.refresh() or layer.get_object(id):return false
    print("LAYER ",id," Jolt moved ",local.distance_to(record.position)," taken ",consumed.removed)
    return true

func test_actor(world:GammaWorld3D,routes:GammaLifeRoutes3D,anchor:Node3D,save:Dictionary,id:int,next:int) -> bool:
    var scene:=PackedScene.new()
    var actor:=CharacterBody3D.new()
    var shape:=CollisionShape3D.new()
    var capsule:=CapsuleShape3D.new()
    capsule.radius=.2
    capsule.height=1.7
    shape.shape=capsule
    actor.add_child(shape)
    shape.owner=actor
    var err:=scene.pack(actor)
    actor.free()
    if err!=OK:return false
    var focus:=Node3D.new()
    world.add_child(focus)
    routes.time_scale=0
    if not routes.restore_state(save) or not routes.set_actor_scene(id,scene):return false
    var state:=routes.spawn_state(id)
    var start:Vector3=state.world_position
    var finish:=anchor.to_global(routes.get_vertex(next).position)
    if start.distance_to(finish)<3:return false
    var obstacle:=StaticBody3D.new()
    var collision:=CollisionShape3D.new()
    collision.shape=BoxShape3D.new()
    obstacle.add_child(collision)
    obstacle.position=start.lerp(finish,.5)
    world.add_child(obstacle)
    routes.observer=focus
    focus.global_position=start
    var events:=[]
    routes.obstruction_changed.connect(func(a,blocked):events.append([a,blocked]))
    var dt:float=routes.graph.edge_cost(state.vertex,next)/3.0
    for i in 2:await get_tree().physics_frame
    if not routes.advance(dt):return false
    var body:=routes.actor_body(id)
    if not body or not routes.is_obstructed(id) or world.get_entity(routes.actor_key(id))!=body:return false
    if not body.global_position.is_equal_approx(start) or not routes.spawn_state(id).world_position.is_equal_approx(start):return false
    var paused:=routes.capture_state()
    focus.global_position+=Vector3.UP*200
    await get_tree().physics_frame
    if not routes.advance(dt) or routes.actor_body(id) or world.get_entity(routes.actor_key(id)):return false
    if not routes.restore_state(paused) or not routes.advance(dt) or routes.capture_state()!=paused:return false
    focus.global_position=start
    await get_tree().physics_frame
    if not routes.advance(dt) or not routes.actor_body(id) or not routes.is_obstructed(id):return false
    obstacle.queue_free()
    for i in 2:await get_tree().physics_frame
    if not routes.advance(dt) or routes.is_obstructed(id):return false
    state=routes.spawn_state(id)
    body=routes.actor_body(id)
    if not body or state.vertex!=next or not body.global_position.is_equal_approx(finish):return false
    routes.tick_seconds=.5
    routes.time_scale=1.0
    var last:=finish
    var steps:=0
    for i in 8:
        await get_tree().physics_frame
        if not is_instance_valid(body) or not routes.spawn_state(id).world_position.is_equal_approx(body.global_position):return false
        var step:=last.distance_to(body.global_position)
        if step>.1:return false
        if step>.0001:steps+=1
        last=body.global_position
    if steps<7:return false
    var checkpoint:=routes.capture_state()
    if not routes.restore_state(checkpoint):return false
    await get_tree().physics_frame
    var resumed:=routes.actor_body(id)
    if not resumed or resumed.global_position.distance_to(last)>.1:return false
    print("ACTOR blocked/reload/resumed ",events," moved ",start.distance_to(finish)," smooth steps ",steps)
    return events==[[id,true],[id,false]] and routes.set_actor_scene(id,null)

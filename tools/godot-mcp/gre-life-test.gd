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
    if not await test_player(world,routes):return false
    if not await test_impact(world,routes):return false
    if not await test_rounds(world,routes):return false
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
    if not layer.restore_state(saved) or not layer.refresh():return false
    return await test_inventory(layer,observer,anchor,packed)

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
    routes.time_scale=0
    if not await test_wounded_actor(world,routes,id,focus,resumed):return false
    if not routes.restore_state(checkpoint):return false
    if events!=[[id,true],[id,false]] or not routes.set_actor_scene(id,null):return false
    return await test_navigation(world,routes,anchor,id,scene)

func test_navigation(world:GammaWorld3D,routes:GammaLifeRoutes3D,anchor:Node3D,id:int,scene:PackedScene) -> bool:
    routes.time_scale=0
    routes.navigation_regions=PackedStringArray(["zaton"])
    if not routes.reload_graph():return false
    var nav:=routes.navigation("zaton") as GammaLevelNavigation
    if not nav or nav.get_cell_count()!=1851251:return false
    var a:=int(routes.get_vertex(292).node)
    var b:=int(routes.get_vertex(6).node)
    if not nav.find_path(a,b,PackedInt32Array(),1).is_empty():return false
    var path:=routes.find_cell_path("zaton",a,b)
    if path.is_empty():return false
    var cells:PackedInt32Array=path.cells
    if cells[0]!=a or cells[-1]!=b or cells.size()<25:return false
    print("NAV ",nav.get_cell_count()," cells, route ",cells.size()," search ",path.visited," length ",path.length)
    if not routes.send_to(id,6,1.0) or routes.path_cells(id)!=cells:return false
    if routes.release_navigation("zaton"):return false
    var start:=anchor.to_global(path.points[0])
    if routes.nearest_cell("zaton",start)!=a:return false
    routes.observer.global_position=start
    routes.actor_radius=180
    if not routes.set_actor_scene(id,scene):return false
    var blocked:=cells[12]
    var obstacle:=StaticBody3D.new()
    var shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=Vector3(.32,2,.32)
    shape.shape=box
    obstacle.add_child(shape)
    obstacle.position=anchor.to_global(path.points[12])
    world.add_child(obstacle)
    var reroutes:=[]
    routes.rerouted.connect(func(actor_id):reroutes.append(actor_id))
    for i in 3:await get_tree().physics_frame
    if not routes.advance(path.offsets[11]+.18):return false
    var initial:=routes.actor_body(id)
    if not initial:return false
    var before:=initial.global_position
    if not routes.advance(1):return false
    var state:=routes.spawn_state(id)
    print("DETOUR ",reroutes," distance ",before.distance_to(state.world_position)," blocked ",routes.is_obstructed(id))
    if reroutes!=[id] or before.distance_to(state.world_position)>.01:return false
    var save:Dictionary=bytes_to_var(var_to_bytes(routes.capture_state()))
    var corrupt:=save.duplicate(true)
    corrupt.agents[id].cells[2]=a+99
    if routes.restore_state(corrupt) or not routes.restore_state(save):return false
    if routes.spawn_state(id).world_position.distance_to(before)>.01:return false
    for i in 2:await get_tree().physics_frame
    if not routes.advance(200.0):return false
    var body:=routes.actor_body(id)
    if not body or routes.is_obstructed(id) or routes.spawn_state(id).vertex!=6:return false
    if not body.global_position.is_equal_approx(anchor.to_global(path.points[-1])):return false
    print("NAV REACHED ",routes.spawn_state(id).node," resumed ",before," finish ",body.global_position)
    if not routes.release_navigation("zaton"):return false
    obstacle.queue_free()
    if not await test_ground(world,routes,anchor,id,path):return false
    return await test_stream(world,routes)

func test_ground(world:GammaWorld3D,routes:GammaLifeRoutes3D,anchor:Node3D,id:int,path:Dictionary) -> bool:
    if not routes.reload_graph() or not routes.send_to(id,6,1):return false
    routes.follow_floor=true
    var terrain:=GammaXRayCollision.new()
    terrain.collision_layer=8
    terrain.archive_id="zaton"
    terrain.database=routes._database
    terrain.target=routes.observer
    var windows:=[]
    terrain.window_changed.connect(func(cell):windows.append(cell))
    anchor.add_child(terrain)
    var actor:=CharacterBody3D.new()
    actor.collision_mask=8
    var shape:=CollisionShape3D.new()
    var capsule:=CapsuleShape3D.new()
    capsule.radius=.22
    capsule.height=1.75
    shape.shape=capsule
    shape.position.y=.875
    actor.add_child(shape)
    shape.owner=actor
    var scene:=PackedScene.new()
    var error:=scene.pack(actor)
    actor.free()
    if error!=OK or not routes.set_actor_scene(id,scene):return false
    var start:=anchor.to_global(path.points[0])
    routes.observer.global_position=start
    if not await test_player_window(world,terrain,start):return false
    for i in 600:
        await get_tree().physics_frame
        if terrain.covers_point(start):break
        OS.delay_msec(3)
    if not terrain.covers_point(start):return false
    var high_point:=start+Vector3.UP*.55
    var low_point:=start-Vector3.UP*.55
    var near:=world.ray_query(high_point,low_point,8)
    if near.is_empty() or near.collider!=terrain or near.face<0 or near.source_face!=-1:return false
    var peak:=0.0
    var moves:=0
    var previous:=start
    var high:=start.y
    var low:=start.y
    for i in 200:
        OS.delay_msec(1)
        await get_tree().physics_frame
        if not routes.advance(.57):return false
        var body:=routes.actor_body(id)
        if not body:return false
        var p:=body.global_position
        routes.observer.global_position=p
        if routes.is_obstructed(id):
            print("CFORM BLOCKED ",i," at ",anchor.to_local(p)," node ",routes.spawn_state(id).node," windows ",windows)
            return false
        if p.distance_to(previous)>.01:moves+=1
        if p.distance_to(previous)>.9:return false
        previous=p
        var ray:=PhysicsRayQueryParameters3D.create(p+Vector3.UP*.5,p+Vector3.DOWN*.6,8)
        var hit:=world.get_world_3d().direct_space_state.intersect_ray(ray)
        if hit.is_empty() or hit.collider!=terrain:return false
        peak=maxf(peak,absf(hit.position.y-p.y))
        high=maxf(high,p.y)
        low=minf(low,p.y)
        if routes.spawn_state(id).vertex==6:break
    print("CFORM TRAVEL ",moves," height delta ",high-low," max foot error ",peak," windows ",windows)
    if routes.spawn_state(id).vertex!=6 or moves<=150 or peak>=.14 or windows.size()<3:return false
    if terrain.covers_point(start):return false
    var far:=world.ray_query(high_point,low_point,8)
    if far.is_empty() or far.collider!=terrain or far.source_face<0 or far.face!=-1:return false
    if far.material!=near.material or far.sector!=near.sector or far.position.distance_to(near.position)>.002:return false
    if far.normal.dot(near.normal)<.99:return false
    var hits:=[]
    var on_hit:=func(e):hits.append(e)
    world.projectile_hit.connect(on_hit)
    var profile:={"power":.5,"range":2.0,"mask":8,"gravity":0}
    if not world.launch_round(high_point,PackedVector3Array([Vector3.DOWN*90]),profile):return false
    for i in 3:await get_tree().physics_frame
    world.projectile_hit.disconnect(on_hit)
    if hits.size()!=1 or hits[0].source_face!=far.source_face or hits[0].material!=near.material:return false
    print("FAR CFORM face ",far.source_face," error ",far.position.distance_to(near.position)," material ",far.material," sector ",far.sector)
    return true

func test_stream(world:GammaWorld3D,routes:GammaLifeRoutes3D) -> bool:
    var received:=[]
    routes.navigation_ready.connect(func(region,count):received.append([region,count]))
    var observer:=routes.observer
    var region:=GammaRegion3D.new()
    region.region_id=&"laboratory"
    region.scene_path="res://nav_region.tscn"
    region.position=observer.global_position
    world.add_child(region)
    world.observer_path=world.get_path_to(observer)
    if not routes.set_anchor("labx8",region):return false
    if not routes.request_navigation("jupiter"):return false
    await get_tree().physics_frame
    if not routes.release_navigation("jupiter"):return false
    routes.stream_navigation=true
    for i in 2:
        observer.global_position=region.global_position
        for frame in 500:
            OS.delay_msec(3)
            await get_tree().physics_frame
            if routes.navigation("labx8"):break
        if not region.get_content() or not routes.navigation("labx8"):return false
        observer.global_position+=Vector3.UP*500
        for frame in 10:
            await get_tree().physics_frame
            if not region.get_content() and not routes.navigation("labx8"):break
        if region.get_content() or routes.navigation("labx8"):return false
    print("REGION GRID ",received)
    return not routes.navigation("jupiter") and received==[["labx8",6781],["labx8",6781]]

func test_inventory(layer:GammaSpawnLayer3D,observer:Node3D,anchor:Node3D,packed:PackedScene) -> bool:
    var routes:=layer.routes
    var authored:=GammaInventory.new()
    authored.config_directory="res://test-config"
    observer.add_child(authored)
    var fruit:=authored.grant("fruit")
    if fruit<0 or authored.get_item(fruit).cost!=7 or authored.get_item(fruit).name_key!='"Тестовый фрукт"':return false
    if authored.use_item(fruit).get("eat_satiety")!=.2 or authored.get_item(fruit).portions!=1:return false
    if authored.use_item(fruit).is_empty() or not authored.item_ids().is_empty():return false
    var config:=routes.game_settings()
    if not config or config.source_count()!=187 or config.sections().size()!=4109:return false
    if config.get_text("medkit","class")!="S_FOOD":return false
    var count:=0
    for i in routes.graph.get_spawn_count():
        if not config.spawn_item(routes.graph,i).is_empty():count+=1
    if count!=1234:return false
    if not is_equal_approx(config.spawn_item(routes.graph,3438).condition,.9):return false
    var condition:=GammaActorCondition.new()
    condition.automatic=false
    condition.health=.5
    condition.bleeding=.4
    observer.add_child(condition)
    var bag:=GammaInventory.new()
    bag.actor_condition=condition
    bag.inventory_key="player"
    bag.layer=layer
    bag.holder=observer
    observer.add_child(bag)
    if bag.max_weight()!=50 or bag.max_walk_weight()!=60:return false
    var npc:=GammaInventory.new()
    npc.inventory_key="trader"
    npc.player=false
    npc.layer=layer
    npc.holder=observer
    npc.carry_limit=.05
    observer.add_child(npc)
    var med:=159
    if not layer.get_object(med) or npc.pickup(med) or layer.is_taken(med):return false
    bag.carry_limit=.05
    bag.walk_limit=.09
    if not bag.pickup(med) or bag.pickup(med) or not bag.overloaded() or bag.can_walk():return false
    var effects:=bag.use_item(med)
    if effects.get("boost_time")!=10.0 or bag.total_weight()!=0 or not bag.can_walk():return false
    if not condition.advance(4) or not is_equal_approx(condition.health,.54):return false
    var mid_effect:Dictionary=bytes_to_var(var_to_bytes(condition.capture_state()))
    if not condition.advance(8) or not is_equal_approx(condition.health,.6):return false
    if not condition.restore_state(mid_effect) or condition.seconds_left("boost_health_restore")!=6.0:return false
    if not condition.advance(6) or not is_equal_approx(condition.bleeding,.35):return false
    bag.walk_limit=-1
    bag.carry_limit=-1
    for section in ["wpn_ak74","ammo_5.45x39_fmj","toolkit_1","wpn_svd"]:
        layer.scenes[section]=packed
    layer.activation_budget=32
    if not layer.rebuild():return false
    var gun:=664
    var box:=663
    for id in [gun,box,1232,713]:
        observer.global_position=anchor.to_global(routes.graph.get_spawn(id).position)
        if not layer.refresh() or not bag.pickup(id):return false
    if bag.transfer_to(gun,npc)!=-1 or not npc.item_ids().is_empty():return false
    if bag.slot_item(2)!=gun or bag.get_item(713).rounds!=1:return false
    if bag.drop(1232,observer.global_position) or bag.get_item(1232).tradable:return false
    var initial:=bag.total_weight()
    if bag.reload_weapon(gun)!=30 or bag.get_item(box).rounds!=30:return false
    if not is_equal_approx(initial,bag.total_weight()) or bag.get_item(box).cost!=325:return false
    if not bag.spend_round(gun) or bag.get_item(gun).rounds!=29:return false
    if not is_equal_approx(initial-bag.total_weight(),.32/60.0):return false
    if bag.reload_weapon(gun,"ammo_5.45x39_ap")!=0:return false
    var bag_save:Dictionary=bytes_to_var(var_to_bytes(bag.capture_state()))
    var layer_save:=layer.capture_state()
    if not bag.drop(gun,observer.global_position) or bag.restore_state(bag_save):return false
    var dropped:=layer.capture_state()
    if not layer.restore_state(dropped) or not layer.refresh() or not bag.pickup(gun):return false
    if bag.get_item(gun).rounds!=29 or bag.unload_weapon(gun)!=29 or bag.get_item(box).rounds!=59:return false
    if not layer.restore_state(layer_save) or not bag.restore_state(bag_save):return false
    var invalid:=bag_save.duplicate(true)
    invalid.items[gun].rounds=31
    if bag.restore_state(invalid) or bag.capture_state()!=bag_save:return false
    npc.carry_limit=20.0
    if bag.transfer_to(1232,npc)!=-1 or bag.transfer_to(gun,npc)!=gun:return false
    if layer.item_owner(gun)!="trader" or npc.get_item(gun).rounds!=29:return false
    if bag.restore_state(bag_save) or not bag.get_item(gun).is_empty():return false
    if npc.transfer_to(gun,bag)!=gun or layer.item_owner(gun)!="player":return false
    var starter:=GammaInventory.new()
    starter.inventory_key="starter"
    starter.layer=layer
    var logic:=Node.new()
    var rules:=load("res://inventory.torch") as Script
    if not rules or not rules.can_instantiate():return false
    logic.set_script(rules)
    starter.add_child(logic)
    observer.add_child(starter)
    for i in 3:await get_tree().process_frame
    if starter.item_ids().size()!=1 or starter.get_item(65536).section!="bandage":return false
    print("INVENTORY BLUEPRINT ",starter.get_item(65536).section," owner ",layer.item_owner(gun))
    for i in 2:
        var booster:=bag.grant("drug_booster")
        if booster<0 or bag.use_item(booster).is_empty():return false
        if bag.max_weight()!=70 or bag.max_walk_weight()!=80:return false
        if not condition.advance(10):return false
    if condition.seconds_left("boost_max_weight")!=290.0:return false
    if not condition.advance(400) or bag.max_weight()!=50 or bag.max_walk_weight()!=60:return false
    if not condition.apply_effects({"eat_health":.2,"apply_time_sec":2.0}):return false
    var food:=bag.grant("bread")
    if food<0 or not bag.use_item(food).is_empty() or bag.get_item(food).is_empty():return false
    if not condition.advance(4) or not is_equal_approx(condition.health,.8):return false
    if bag.use_item(food).is_empty():return false
    print("CONDITION health ",condition.health," bleeding ",condition.bleeding," max kg ",bag.max_walk_weight())
    var suit:=bag.grant("stalker_outfit")
    var stone:=bag.grant("af_medusa")
    if suit<0 or stone<0 or not bag.move_item(stone,"belt") or bag.move_item(suit,"ruck"):return false
    if not bag.move_item(stone,"ruck") or not bag.move_item(suit,"ruck"):return false
    print("INVENTORY sections ",config.sections().size()," items ",count," gun ",bag.get_item(gun).rounds," box ",bag.get_item(box).rounds," kg ",bag.total_weight())
    return true

func _box(parent:Node3D,center:Vector3,size:Vector3) -> StaticBody3D:
    var block:=StaticBody3D.new()
    var shape:=CollisionShape3D.new()
    var box:=BoxShape3D.new()
    box.size=size
    shape.shape=box
    block.add_child(shape)
    block.position=center
    parent.add_child(block)
    return block

func test_player(world:GammaWorld3D,routes:GammaLifeRoutes3D) -> bool:
    var room:=Node3D.new()
    world.add_child(room)
    room.position=Vector3(100,150,100)
    _box(room,Vector3(0,-.5,0),Vector3(20,1,20))
    var player:=GammaPlayer3D.new()
    player.local_input=false
    player.position.y=.15
    var bag:=GammaInventory.new()
    var condition:=GammaActorCondition.new()
    bag.actor_condition=condition
    if not bag.configure(routes.game_settings()):return false
    player.inventory=bag
    player.add_child(bag)
    player.add_child(condition)
    var graph:=Node.new()
    graph.set_script(load("res://player.torch"))
    player.add_child(graph)
    var jumps:=[]
    var landings:=[]
    var uses:=[]
    player.jumped.connect(func():jumps.append(true))
    player.landed.connect(func(speed):landings.append(speed))
    player.used_object.connect(func(hit,_pt):uses.append(hit))
    room.add_child(player)
    for i in 30:await get_tree().physics_frame
    if not is_equal_approx(player.walk_speed,.7) or not is_equal_approx(player.step_height,.7):return false
    if not player.is_on_floor() or absf(player.position.y)>.02 or absf(player.camera.position.y-1.656)>.005:return false
    if not player.set_locomotion(1.7,.34) or player.set_locomotion(1,-.1):return false
    var wall:=_box(room,Vector3(0,1,-1),Vector3(2,2,.1))
    _box(room,Vector3(0,1,-1.6),Vector3(2,2,.1))
    player.request_use()
    player.drive(Vector2.ZERO,false,false,GammaPlayer3D.Stance.LOW,false)
    for i in 15:await get_tree().physics_frame
    if uses!=[wall] or player.get_stance()!=2 or player.camera.position.y>1.13:return false
    var ceiling:=_box(room,Vector3(0,1.45,0),Vector3(1,.2,1))
    await get_tree().physics_frame
    player.drive(Vector2.ZERO,false,false,GammaPlayer3D.Stance.STANDING,false)
    for i in 3:await get_tree().physics_frame
    if player.get_stance()!=2:return false
    ceiling.free()
    for i in 3:await get_tree().physics_frame
    if player.get_stance()!=0:return false
    player.drive(Vector2.ZERO,false,false,GammaPlayer3D.Stance.STANDING,true)
    for i in 8:await get_tree().physics_frame
    if jumps.size()!=1 or player.position.y<.4 or condition.power>=.995:return false
    player.drive(Vector2.ZERO,false,false,GammaPlayer3D.Stance.STANDING,true)
    for i in 81:await get_tree().physics_frame
    if not player.is_on_floor() or jumps.size()!=1 or landings.size()!=2 or landings.back()<5:return false
    var item:=bag.grant("medkit")
    if item<0:return false
    bag.walk_limit=0
    player.drive(Vector2.RIGHT,false,false,GammaPlayer3D.Stance.STANDING,true)
    for i in 8:await get_tree().physics_frame
    if jumps.size()!=1 or absf(player.position.x)>.01:return false
    bag.walk_limit=-1
    condition.power=.005
    for i in 3:await get_tree().physics_frame
    condition.power=.07
    for i in 3:await get_tree().physics_frame
    if absf(player.position.x)>.01:return false
    player.rotation.y=-PI*.5
    player.drive(Vector2.DOWN,false,true,GammaPlayer3D.Stance.STANDING,false)
    condition.power=.23
    for i in 10:await get_tree().physics_frame
    if player.is_sprinting() or player.position.x<.1:return false
    condition.power=.5
    bag.carry_limit=.2
    _box(room,Vector3(2,0,0),Vector3(2.5,.44,2))
    var peak:=0.0
    for i in 25:
        await get_tree().physics_frame
        peak=maxf(peak,player.position.y)
    print("PLAYER step ",peak," sprint ",player.is_sprinting()," position ", player.position," power ",condition.power," landing ",landings)
    if not player.is_sprinting() or player.position.x<1.3 or peak<.20 or peak>.26 or condition.power>=.5:return false
    room.free()
    return true

func test_player_window(world:GammaWorld3D,terrain:GammaXRayCollision,start:Vector3) -> bool:
    terrain.set_physics_process(false)
    var observer:=terrain.target
    var player:=GammaPlayer3D.new()
    player.local_input=false
    player.collision_mask=8
    player.collision_window=terrain
    player.position=world.to_local(start+Vector3.UP*.5)
    world.add_child(player)
    for i in 6:await get_tree().physics_frame
    if not player.is_waiting() or absf(player.global_position.y-start.y-.5)>.001:return false
    terrain.set_physics_process(true)
    for i in 600:
        await get_tree().physics_frame
        if player.is_on_floor():break
        OS.delay_msec(3)
    var distance:=absf(player.global_position.y-start.y)
    var ok:=player.is_on_floor() and not player.is_waiting() and distance<.2
    print("PLAYER CFORM ",ok," height error ",distance)
    terrain.target=observer
    player.free()
    return ok

func test_impact(world:GammaWorld3D,routes:GammaLifeRoutes3D) -> bool:
    var room:=Node3D.new()
    world.add_child(room)
    room.position=Vector3(120,150,100)
    _box(room,Vector3(0,-.5,0),Vector3(20,1,20))
    var body:=GammaPlayer3D.new()
    body.local_input=false
    body.metabolism=false
    var bag:=GammaInventory.new()
    var condition:=GammaActorCondition.new()
    bag.actor_condition=condition
    if not bag.configure(routes.game_settings()):return false
    body.inventory=bag
    body.add_child(bag)
    body.add_child(condition)
    var hits:=[]
    var deaths:=[]
    condition.died.connect(func():deaths.append(true))
    body.impact.connect(func(speed,lost,_point,normal):hits.append([speed,lost,normal]))
    body.position.y=.6
    body.velocity=Vector3.DOWN*20
    room.add_child(body)
    for i in 10:await get_tree().physics_frame
    if hits.size()!=1 or hits[0][2].y<.99 or hits[0][0]<20 or not body.is_on_floor():return false
    var loss:float=(hits[0][0]-17)/13*.3
    if absf(hits[0][1]-loss)>.0001 or absf(condition.power-1+loss*.1)>.0001:return false
    if body.apply_impact(17)!=0 or body.apply_impact(NAN)!=0 or condition.bleeding!=0:return false
    body.damage_scale=0
    if body.apply_impact(30)!=0:return false
    body.damage_scale=1
    var outfit:=bag.grant("novice_outfit",.5)
    if outfit<0 or not bag.move_item(outfit,"slot"):return false
    var armoured:=body.apply_impact(23.5)
    if absf(armoured-.135)>.0001:return false
    if not condition.apply_effects({"boost_time":1,"boost_strike_immunity":.4}) or body.apply_impact(30)!=0:return false
    condition.advance(1)
    var prop:=RigidBody3D.new()
    var part:=CollisionShape3D.new()
    part.shape=BoxShape3D.new()
    prop.add_child(part)
    prop.position=Vector3(1.2,.5,0)
    prop.mass=4
    room.add_child(prop)
    body.drive(Vector2.RIGHT,false,false,GammaPlayer3D.Stance.STANDING,false)
    for i in 24:await get_tree().physics_frame
    print("PLAYER IMPACT ",loss," armour ",armoured," prop ",prop.position.x," hits ",hits.size())
    if prop.position.x<1.32 or hits.size()<2:return false
    if not bag.move_item(outfit,"ruck"):return false
    body.immunity_section="actor_immunities_gd_master"
    body.apply_impact(30)
    body.apply_impact(30)
    if deaths.size()!=1 or condition.health!=0:return false
    room.free()
    return true

func test_rounds(world:GammaWorld3D,routes:GammaLifeRoutes3D) -> bool:
    var room:=Node3D.new()
    room.position=Vector3(170,150,100)
    world.add_child(room)
    _box(room,Vector3(0,-.5,-15),Vector3(20,1,55))
    var shooter:=GammaPlayer3D.new()
    var target:=GammaPlayer3D.new()
    for actor in [shooter,target]:
        actor.local_input=false
        actor.metabolism=false
        actor.inventory=GammaInventory.new()
        actor.inventory.actor_condition=GammaActorCondition.new()
        actor.inventory.actor_condition.automatic=false
        actor.add_child(actor.inventory)
        actor.add_child(actor.inventory.actor_condition)
        if not actor.inventory.configure(routes.game_settings()):return false
    target.position.z=-30
    room.add_child(target)
    room.add_child(shooter)
    var gun:=shooter.inventory.grant("wpn_ak74",1.0,5)
    var supply:=shooter.inventory.grant("ammo_5.45x39_fmj")
    if gun<0 or supply<0 or shooter.inventory.slot_item(2)!=gun:return false
    var weapon:=GammaWeapon.new()
    weapon.inventory=shooter.inventory
    weapon.active_slot=1
    # This player uses the camera created by its controller.
    weapon.random_seed=42
    weapon.spread_scale=0
    var script:=Node.new()
    script.set_script(load("res://weapon.torch"))
    weapon.add_child(script)
    shooter.add_child(weapon)
    var shots:=[]
    var hits:=[]
    var spent:=[]
    weapon.discharged.connect(func(_id,key,pellets,_pos):shots.append([key,pellets,Engine.get_physics_frames()]))
    var observe:=func(e):hits.append(e)
    var expired:=func(e):spent.append(e)
    world.projectile_hit.connect(observe)
    world.projectile_expired.connect(expired)
    for i in 3:await get_tree().physics_frame
    if weapon.aim!=shooter.camera or weapon.equipped_id()!=gun or weapon.fire_mode!=1 or weapon.configure_weapon(2,3):return false
    if not weapon.trigger(true):return false
    for i in 2:await get_tree().physics_frame
    if world.projectile_count()!=1 or hits or shooter.inventory.get_item(gun).rounds!=4:return false
    for i in 12:await get_tree().physics_frame
    if not weapon.trigger(false) or hits.size()!=1 or shots.size()!=1:return false
    var first:Dictionary=hits[0]
    if first.collider!=target or first.bone!="bip01_head" or first.salvo!=shots[0][0]:return false
    if first.position.y>=shooter.camera.global_position.y or absf(first.distance-30)>.5:return false
    var condition:=target.actor_condition
    if first.damage<=0 or first.damage>=.31 or condition.bleeding<=0 or condition.health>=1:return false
    var hp:=condition.health
    condition.advance_wounds(15,.002,.0003)
    if condition.health>=hp:return false
    var cover:=_box(room,Vector3(0,1,-2),Vector3(4,2,.01))
    if not weapon.cycle_mode() or weapon.fire_mode!=-1:return false
    if not weapon.trigger(true):return false
    for i in 30:await get_tree().physics_frame
    weapon.trigger(false)
    if hits.size()!=5 or shots.size()!=5 or shooter.inventory.get_item(gun).rounds!=0:return false
    for i in range(1,5):
        if hits[i].collider!=cover:return false
        if i>1 and shots[i][2]-shots[i-1][2] not in [6,7]:return false
    if absf(shooter.inventory.get_item(gun).condition-.9944)>.0001:return false
    if not weapon.request_reload():return false
    weapon.cancel_reload()
    if weapon.finish_reload() or shooter.inventory.get_item(gun).rounds!=0:return false
    weapon.reload_seconds=.03
    if not weapon.request_reload() or weapon.trigger(true):return false
    for i in 4:await get_tree().physics_frame
    if shooter.inventory.get_item(gun).rounds!=30 or shooter.inventory.get_item(supply).rounds!=30:return false
    if not shooter.inventory.mark_misfire(gun) or weapon.trigger(true):return false
    if not weapon.request_reload() or not weapon.finish_reload() or weapon.finish_reload():return false
    weapon.collision_mask=0
    if not weapon.trigger(true):return false
    for i in 2:await get_tree().physics_frame
    weapon.trigger(false)
    if shooter.inventory.get_item(gun).rounds!=30:return false
    weapon.collision_mask=1
    if not shooter.inventory.move_item(gun,"ruck"):return false
    var shotgun:=shooter.inventory.grant("wpn_bm16",1.0,2)
    if shotgun<0 or not weapon.configure_weapon(2,1) or not weapon.trigger(true):return false
    for i in 4:await get_tree().physics_frame
    weapon.trigger(false)
    if shots.back()[1]!=15 or hits.size()!=20 or shooter.inventory.get_item(shotgun).rounds!=1:return false
    var suit:=target.inventory.grant("novice_outfit")
    if suit<0 or not target.inventory.move_item(suit,"slot"):return false
    var before:=condition.bleeding
    var point:=target.global_position+Vector3.UP*1.2
    var start:=point+Vector3.BACK*1.5
    var profile:={"range":2.0,"power":.4,"pierce":0,"gravity":0}
    var bullet:=PackedVector3Array([Vector3.FORWARD*120])
    if not world.launch_round(start,bullet,profile,shooter):return false
    for i in 3:await get_tree().physics_frame
    if hits.back().bone!="bip01_spine2" or absf(hits.back().damage-.045)>.0001:return false
    if target.inventory.get_item(suit).condition>=1 or condition.bleeding!=before:return false
    profile.range=.35
    if not world.launch_round(start,bullet,profile,shooter):return false
    for i in 3:await get_tree().physics_frame
    if spent.size()!=1 or spent[0].reason!="range" or absf(spent[0].distance-.35)>.001:return false
    world.projectile_hit.disconnect(observe)
    world.projectile_expired.disconnect(expired)
    print("WEAPON graph ",shots," distance ",first.distance," damage ",first.damage," cover ",hits.size()," expired ",spent.size())
    room.free()
    return world.projectile_count()==0

func test_wounded_actor(world:GammaWorld3D,routes:GammaLifeRoutes3D,id:int,focus:Node3D,body:CharacterBody3D) -> bool:
    var deaths:=[]
    routes.actor_died.connect(func(who):deaths.append(who))
    var start:=body.global_position
    var origin:=start+Vector3.BACK*3
    var speed:=PackedVector3Array([Vector3.FORWARD*150])
    if not world.launch_round(origin,speed,{"gravity":0,"range":5,"power":.5}):return false
    for i in 4:await get_tree().physics_frame
    var wounded:=routes.spawn_state(id)
    if wounded.health>=1 or wounded.health<=0 or wounded.bleeding<=0:return false
    focus.global_position=start+Vector3.UP*250
    if not routes.advance(1.0) or routes.actor_body(id):return false
    var saved:Dictionary=bytes_to_var(var_to_bytes(routes.capture_state()))
    var bad:=saved.duplicate(true)
    bad.agents[id].injury.health=NAN
    if routes.restore_state(bad) or not routes.restore_state(saved):return false
    if not routes.advance(1.0) or routes.actor_body(id):return false
    var away:=routes.spawn_state(id)
    if away.health>=wounded.health or away.bleeding>=wounded.bleeding:return false
    focus.global_position=away.world_position
    if not routes.advance(.01) or not routes.actor_body(id):return false
    if routes.spawn_state(id).health>=wounded.health:return false
    if routes.wound_actor(id,50)<=0 or routes.actor_body(id) or routes.send_to(id,6,1):return false
    var dead:=routes.capture_state()
    if not routes.restore_state(dead) or not routes.advance(10) or routes.actor_body(id):return false
    var end:=routes.spawn_state(id)
    print("WOUND ",wounded.health," offline ",away.health," death ",deaths," restored ",end.health)
    return deaths==[id] and end.health==0 and not end.traveling

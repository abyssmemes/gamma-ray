extends SceneTree
var world: GammaWorld3D
var camera: Node3D
var game: GammaR4World
var actor: GammaR4Object
var windows := []
var errors := 0
var replies: Dictionary={}

func _initialize():
    run.call_deferred()

func run():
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
    game.static_layer=8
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
    world.add_child(game)
    root.add_child(world)
    var ok:=await exercise()
    game.shutdown()
    await physics_frame
    if world.get_entity("Legacy/cform") or world.get_entity("Legacy/xr/0"):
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
    camera.position=Vector3(270,-5.9,-274)
    for i in 180:
        await physics_frame
        if windows.size()>1:break
    await physics_frame
    var next:=ground(camera.global_position)
    print("MOVED ",next," OLD ",ground(before))
    if windows.size()!=2 or not ground(before).is_empty() or next.get("key")!=&"Legacy/cform":return false
    if not game.configure_static_collision(2,8):return false
    await physics_frame
    await physics_frame
    return not world.get_entity("Legacy/cform") and ground(camera.global_position).is_empty() and not errors

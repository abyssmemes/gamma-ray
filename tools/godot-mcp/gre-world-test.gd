extends Node
# Only a synthetic X-Ray v4 wall and a Godot capsule. No game installation.
var world: GammaWorld3D
var marker: GammaRegion3D
var observer: Node3D
var patrol: GammaDistrictPatrol
var events: Array = []

func _ready():
    var ok := await exercise()
    if ok:
        print("GRE WORLD OK")
    get_tree().quit(0 if ok else 4)

func wait_region(loaded: bool) -> bool:
    for i in 180:
        await get_tree().physics_frame
        var scene := world.get_entity("sector")
        if not loaded and not scene:
            return true
        if loaded and scene and scene.source_faces>0 and scene.covers_point(observer.global_position):
            return true
    return false

func exercise() -> bool:
    world=GammaWorld3D.new()
    world.name="Shared"
    world.position=Vector3(17,2,-11)
    observer=Node3D.new()
    observer.name="Player"
    observer.position=Vector3(1,0,0)
    world.add_child(observer)
    world.observer_path=NodePath("Player")
    world.lookahead=0.0
    world.activation_budget=1
    world.entity_entered.connect(func(key,_node):events.append("+"+str(key)))
    world.entity_left.connect(func(key):events.append("-"+str(key)))
    marker=GammaRegion3D.new()
    marker.region_id=&"sector"
    marker.scene_path="res://wall.tscn"
    marker.bounds=AABB(Vector3(-3,-2,-3),Vector3(6,4,6))
    marker.radius=2
    marker.retention=2
    marker.load_failed.connect(func(path):print("LOAD FAILED ",path))
    world.add_child(marker)
    add_child(world)
    if not await wait_region(true):
        print("NO CFORM ",events)
        return false
    var body := marker.get_content() as StaticBody3D
    if not body or world.get_entity("sector")!=body or world.track_entity("sector",observer):
        return false
    var hit := world.ray_query(world.to_global(Vector3.ZERO),world.to_global(Vector3(4,0,0)),2)
    print("XR WALL ",hit)
    if hit.get("key")!=&"sector" or hit.get("material")!=37 or hit.get("sector")!=9:
        return false
    if not world.ray_query(world.to_global(Vector3.ZERO),world.to_global(Vector3(4,0,0)),1).is_empty():
        return false
    var prop := body.get_node("Box") as Node3D
    prop.position=Vector3(1,2,3)
    var snapshot:=marker.snapshot_region()
    prop.position=Vector3.ZERO
    if not marker.restore_region(snapshot) or prop.position!=Vector3(1,2,3):return false
    snapshot.region=&"wrong"
    if marker.restore_region(snapshot):return false
    var capsule := CharacterBody3D.new()
    capsule.collision_layer=4
    capsule.collision_mask=2
    var shape := CollisionShape3D.new()
    var sphere := SphereShape3D.new()
    sphere.radius=.25
    shape.shape=sphere
    capsule.add_child(shape)
    shape.owner=capsule
    var prefab := PackedScene.new()
    var err := prefab.pack(capsule)
    capsule.free()
    if err!=OK:return false
    patrol=GammaDistrictPatrol.new()
    patrol.name="Patrol"
    patrol.curve=Curve3D.new()
    patrol.curve.add_point(Vector3.ZERO)
    patrol.curve.add_point(Vector3(24,0,0))
    patrol.gates_m=Vector2(2.2,14)
    patrol.actor_scene=prefab
    patrol.radius=1
    patrol.retention=1
    world.add_child(patrol)
    await get_tree().physics_frame
    await get_tree().physics_frame
    var id: int=patrol.resident_ids()[0]
    var key:=patrol.resident_key(id)
    var actor := world.get_entity(key) as CharacterBody3D
    if not actor or world.identify(actor.get_child(0))!=key:return false
    var initial := patrol.snapshot_patrol()
    var start := actor.global_position
    for i in 95:
        await get_tree().physics_frame
    var stop := world.to_local(actor.global_position)
    print("XR BLOCK ",stop," region ",patrol.resident_region(id)," actor ",actor.get_instance_id())
    if not patrol.is_resident_blocked(id) or stop.x<1.7 or stop.x>1.751 or patrol.resident_region(id)!=0:return false
    if actor.global_position.distance_to(patrol.resident_position(id))>.001:return false
    var blocked := patrol.snapshot_patrol()
    if not patrol.restore_patrol(initial) or actor.global_position.distance_to(start)>.001:return false
    if not patrol.restore_patrol(blocked) or stop.distance_to(world.to_local(actor.global_position))>.001:return false
    body.collision_layer=0
    for i in 36:
        await get_tree().physics_frame
    if patrol.resident_region(id)!=1 or patrol.is_resident_blocked(id):return false
    observer.position.x=6
    await get_tree().physics_frame
    await get_tree().physics_frame
    if marker.get_content()!=body or world.get_entity(key):return false
    observer.position.x=60
    if not await wait_region(false):return false
    var before:=patrol.resident_position(id)
    for i in 10:
        await get_tree().physics_frame
    if before.distance_to(patrol.resident_position(id))<.05:return false
    observer.position=world.to_local(patrol.resident_position(id))
    if not await wait_region(true):return false
    var returned := world.get_entity(key) as CharacterBody3D
    if not returned or returned.global_position.distance_to(patrol.resident_position(id))>.001:return false
    if marker.get_content().get_node("Box").position!=Vector3(1,2,3):return false
    print("STREAM ",events)
    return events.count("+sector")==2 and events.count("-sector")==1

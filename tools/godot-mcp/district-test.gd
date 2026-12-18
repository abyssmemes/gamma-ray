extends SceneTree
const Patrol = preload("res://addons/gamma_core/district_patrol.gd")
const Area = preload("res://addons/gamma_core/patrol_area.gd")

func _initialize():
    run.call_deferred()

func run():
    var scene := Node3D.new()
    root.add_child(scene)
    scene.position = Vector3(100,2,-50)
    var area := Area.new()
    area.position.z = 10
    area.size_m = Vector3(4,4,4)
    area.speed_percent = 50
    scene.add_child(area)
    area.owner = scene
    var route := Patrol.new()
    route.survey = scene
    route.curve = Curve3D.new()
    route.curve.add_point(Vector3.ZERO)
    route.curve.add_point(Vector3(0,0,240))
    route.gates_m = Vector2(80,160)
    var prefab := PackedScene.new()
    var proxy := Node3D.new()
    var result := prefab.pack(proxy)
    assert(result==OK)
    proxy.free()
    route.actor_scene = prefab
    route.radius = 8
    scene.add_child(route)
    route.set_physics_process(false)
    var sim = route.simulation
    var first: Dictionary = sim.residents()
    assert(first.ids.size()==24 and first.positions[0].is_equal_approx(area.position))
    route.update_actors(area.position)
    var id: int = first.ids[0]
    assert(route.actors.has(id))
    var old := weakref(route.actors[id]) as WeakRef
    route.update_actors(Vector3(500,0,0))
    await process_frame
    await process_frame
    assert(route.actors.is_empty() and not old.get_ref())
    assert(sim.advance(1000,0,0))
    var state: Dictionary = sim.residents()
    assert(is_equal_approx(state.positions[0].z,10.475))
    assert(is_equal_approx(state.positions[1].z,31.087))
    var saved: PackedByteArray = sim.snapshot()
    assert(saved.size()==280)
    for i in 250:
        assert(sim.advance(1000,3,3))
    state = sim.residents()
    assert(state.positions[0].z==80 and state.positions[23].z==80)
    assert(state.positions[12].z==160)
    var bad := saved.duplicate()
    bad[90] ^= 1
    assert(not sim.restore(bad) and sim.residents().positions==state.positions)
    assert(sim.restore(saved) and sim.snapshot()==saved)
    route.update_actors(area.position)
    assert(is_equal_approx(route.actors[id].position.z,10.475))
    area.speed_percent = 90
    assert(route.initialize() and not route.simulation.restore(saved))
    print("DISTRICT OK 24 residents, gates, rules, eviction, restore")
    quit()

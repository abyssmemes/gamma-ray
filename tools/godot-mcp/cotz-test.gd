extends SceneTree
const Atlas = preload("res://addons/gamma_core/xray_atlas.gd")

func _initialize():
    run.call_deferred()

func run():
    var focus := Node3D.new()
    root.add_child(focus)
    var atlas := Atlas.new()
    atlas.layout = OS.get_cmdline_user_args()[0]
    atlas.mounted_archives = true
    atlas.target = focus
    root.add_child(atlas)
    if atlas.regions.size()!=32 or not atlas.is_physics_processing():
        quit(1)
        return
    for id in ["zaton","jupiter_underground","l01_escape","pripyat"]:
        var box: AABB = atlas.regions[id].bounds
        focus.position = box.get_center()
        var body: GammaXRayCollision
        var start := Time.get_ticks_msec()
        for i in 800:
            await physics_frame
            if not atlas.unavailable.is_empty():
                quit(2)
                return
            body = atlas.loaded.get(id)
            if body and body.source_faces and atlas.loaded.size()==1:
                break
        if not body or not body.source_faces or atlas.loaded.size()!=1:
            push_error("Failed "+id+" "+str(atlas.loaded.keys()))
            quit(3)
            return
        print("REGION ",id," ",body.source_faces," window ",body.attributes.size()," ms ",Time.get_ticks_msec()-start)
        if not body.attributes.is_empty():
            var tri: PackedVector3Array = body._shape.shape.get_faces()
            var a := body.to_global(tri[0])
            var b := body.to_global(tri[1])
            var c := body.to_global(tri[2])
            var p := (a+b+c)/3.0
            var n := (b-a).cross(c-a).normalized()
            var ray := PhysicsRayQueryParameters3D.create(p+n,p-n)
            var hit := focus.get_world_3d().direct_space_state.intersect_ray(ray)
            assert(not hit.is_empty() and hit.collider==body)
    print("COTZ OK")
    quit()

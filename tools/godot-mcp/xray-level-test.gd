extends SceneTree
const Atlas = preload("res://addons/gamma_core/xray_atlas.gd")
const Collision = preload("res://addons/gamma_core/xray_collision.gd")

func _initialize():
    run.call_deferred()

func run():
    var camera := Camera3D.new()
    root.add_child(camera)
    var directory := OS.get_cmdline_user_args()[0]
    for level in ["zaton","jupiter","pripyat"]:
        var body := Collision.new()
        body.target = camera
        body.level_file = directory.path_join(level+"/level.cform")
        body.position = Vector3(1000,3,-1000)
        camera.position = body.position+Vector3(2,300,3)
        root.add_child(body)
        var initial := 0
        var hit_y := 0.0
        for x in [2,128,2,8192]:
            camera.position.x = body.position.x+x
            var cell := Vector2i(floori(x/32.0),0)
            for i in 300:
                await physics_frame
                if body._previous==cell:
                    break
            assert(body._previous==cell)
            if x==8192:
                assert(body.attributes.is_empty() and not body._shape.shape)
                continue
            assert(body.attributes.size()>0 and body.attributes.size()<body.source_faces)
            assert(body._shape.shape.get_faces().size()==body.attributes.size()*3)
            var ray := PhysicsRayQueryParameters3D.create(camera.position,camera.position-Vector3.UP*700)
            var hit := camera.get_world_3d().direct_space_state.intersect_ray(ray)
            assert(not hit.is_empty() and hit.collider==body,level+" "+str(cell))
            if not initial:
                initial = body.attributes.size()
                hit_y = hit.position.y
            elif x==2:
                assert(initial==body.attributes.size() and is_equal_approx(hit.position.y,hit_y))
        print("CFORM OK ",level," ",initial," of ",body.source_faces)
        body.queue_free()
        await process_frame
    var atlas := Atlas.new()
    atlas.levels_directory = directory
    atlas.layout = OS.get_cmdline_user_args()[1]
    atlas.target = camera
    atlas.position = Vector3(-100,3,200)
    atlas.collision_layer = 8
    camera.position = atlas.position+Vector3(2,15,3)
    root.add_child(atlas)
    assert(atlas.regions.size()==5)
    var wrong: Dictionary = atlas.regions.zaton.duplicate()
    wrong.offset.y += 0.5
    assert(not Atlas.matches_file(directory.path_join("zaton/level.cform"),wrong))
    var old: WeakRef
    for step in [[3,"zaton"],[616,"zaton","jupiter"],[1283,"jupiter"],[3123,"pripyat"],[3,"zaton"]]:
        camera.position.z = atlas.position.z+step[0]
        var ready := false
        for i in 300:
            await physics_frame
            ready = atlas.loaded.size()==step.size()-1
            for id in step.slice(1):
                var body: Collision = atlas.loaded.get(id)
                if not body or body._previous!=Vector2i(0,floori((step[0]-body.position.z)/32.0)):
                    ready = false
            if ready:
                break
        assert(ready,str(step)+" "+str(atlas.loaded.keys())+str(atlas.unavailable))
        await physics_frame
        if step[0]==616:
            old = weakref(atlas.loaded.zaton)
        else:
            if old:
                assert(not old.get_ref())
            var start := camera.position+Vector3.UP*300
            var ray := PhysicsRayQueryParameters3D.create(start,start-Vector3.UP*700,8)
            var hit := camera.get_world_3d().direct_space_state.intersect_ray(ray)
            assert(not hit.is_empty() and hit.collider==atlas.loaded[step[1]],str(step))
        print("ATLAS OK ",step[0]," ",atlas.loaded.keys())
    atlas.queue_free()
    await process_frame
    print("XR LEVELS OK")
    quit()

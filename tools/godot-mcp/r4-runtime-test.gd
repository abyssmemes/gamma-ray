extends SceneTree

const R4 = preload("res://addons/gamma_core/r4_world.gd")
const ObjectBinding = preload("res://addons/gamma_core/r4_object.gd")
const Model = preload("res://addons/gamma_core/environment.gd")
const Spawn = preload("res://addons/gamma_core/r4_spawn.gd")
var results := {}
var actor_node
var startup := {}
var world
var ids := {}

func _initialize():
    go.call_deferred()

func fail(reason: String):
    push_error(reason)
    world.shutdown()
    quit(2)

func go():
    world = R4.new()
    world.position = Vector3(37,4,-75)
    world.rotation.y = 0.36
    var item := Spawn.new()
    item.position = Vector3(256.24,20.01,-550.824)
    world.add_child(item)
    var ammo := Spawn.new()
    ammo.auto_spawn = false
    ammo.position = item.position + Vector3(0,0.35,0)
    ammo.section = "ammo_9x18_fmj"
    ammo.snap_to_ground = false
    world.add_child(ammo)
    var outside := Spawn.new()
    outside.position = Vector3(100000,0,100000)
    world.add_child(outside)
    var rejected := []
    outside.failed.connect(func(reason): rejected.append(reason))
    world.filesystem = OS.get_cmdline_user_args()[0]
    world.take_input = false
    world.startup_lua = "return level.get_time_minutes()"
    world.startup_finished.connect(func(d): startup=d)
    var camera := Camera3D.new()
    world.add_child(camera)
    world.scene_camera = camera
    actor_node = ObjectBinding.new()
    world.add_child(actor_node)
    Model.initialize()
    var preset := Model.defaults(0)
    preset.Mist=100
    preset.Haze=50
    preset.FrontSeconds=0
    world.weather = Model.make_profile(preset)
    world.object_entered.connect(func(id,section): ids[id]=section)
    world.object_left.connect(func(id): ids.erase(id))
    world.reply.connect(func(token,data): results[token]=data)
    root.add_child(world)
    var start := Time.get_ticks_msec()
    var first := 0
    var script := 0
    var actor := 0
    var invalid := 0
    var after := 0
    var lookup := 0
    var distant := 0
    var placed := 0
    var got_frame := false
    var from := Vector3.ZERO
    var begin := 0
    while world.runtime and Time.get_ticks_msec()-start<150000:
        await process_frame
        if not world.texture:
            continue
        if not got_frame:
            got_frame = true
            print("R4 FRAME ",world.texture.get_size())
        var snap: Dictionary = world.current
        if snap.is_empty() or snap.frame<260 or snap.online<1 or snap.population<1:
            continue
        if not first:
            # A lightning flash adds to the directional term after the weather mixer.
            # Require a nonzero initial sample and observe the following interval.
            if snap.sun.r<=0 or not world._surface or actor_node.server.is_empty() or startup.is_empty():
                if Time.get_ticks_msec()-start>45000:
                    print("R4 state ",snap.sun," ",is_instance_valid(world._surface)," ",actor_node.server," ",startup)
                    fail("R4 depth, startup script or server state unavailable")
                    return
                continue
            if absf(snap.density-0.45)>0.003 or not actor_node.online or startup.status:
                fail("Initial R4 preset or actor did not match")
                return
            first = snap.frame
            from = world.objects.get(0,{"position":Vector3.ZERO}).position
            print("WORLD ",first," online ",snap.online," population ",snap.population," Lua ",snap.lua_hour," hour ",snap.hour," fog ",snap.density," sun ",snap.sun)
            if not ids.size() or ids.size()!=world.objects.size() or snap.lua_hour<0 or snap.lua_hour>=24 or not ids.has(0):
                fail("Invalid level snapshot")
                return
            print("OBJECT ",ids[0]," ",world.objects[0].position)
            var z: Image = world._surface.get_meta(&"gamma_z_texture").get_image()
            var samples := 0
            for x in range(0,z.get_width(),23):
                for y in range(0,z.get_height(),17):
                    var distance := z.get_pixel(x,y).r
                    if distance>0.05 and distance<500:
                        samples += 1
            print("DEPTH ",samples," camera ",camera.global_position," track ",actor_node.global_position)
            if samples<100 or camera.global_position.distance_to(world.to_global(from))>20 or actor_node.global_position.distance_to(world.to_global(from))>0.5:
                fail("Empty R4 depth or incorrect camera")
                return
            if DisplayServer.get_name()!="headless":
                var view := root.get_texture().get_image()
                view.save_png("res://viewport.png")
                var middle := Vector2i(view.get_width()/2,view.get_height()*3/4)
                var dist := z.get_pixel(z.get_width()/2,z.get_height()*3/4).r
                print("GROUND DEPTH ",dist)
                if dist<=0.16 or dist>=500:
                    fail("Missing ground depth")
                    return
                var probe := MeshInstance3D.new()
                var mesh := BoxMesh.new()
                var material := StandardMaterial3D.new()
                material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
                material.albedo_color = Color(1,0,1)
                mesh.material = material
                probe.mesh = mesh
                camera.add_child(probe)
                for near_camera in [true,false,true]:
                    var offset := 0.12 if near_camera else minf(900,dist*4+15)
                    probe.global_position = camera.project_position(Vector2(middle),offset)
                    probe.scale = Vector3.ONE*offset*0.06
                    for i in 4:
                        await process_frame
                    var c := root.get_texture().get_image().get_pixelv(middle)
                    print("R4 OCCLUSION ",offset," ",c)
                    if (c.r>0.85 and c.b>0.85 and c.g<0.18)!=near_camera:
                        fail("GRE mesh was composited at the wrong depth")
                        return
                probe.queue_free()
            var img: Image = world.texture.get_image()
            img.save_png("res://r4.png")
            var before: Color = img.get_pixel(36,36)
            if before.a<0.9 or snap.density<=0:
                fail("Invalid frame or initial environment")
                return
            if item.spawned_id<=0 or rejected.size()!=1 or not "outside the active level" in rejected[0]:
                fail("Spawn and boundary checks failed: %d %s" % [item.spawned_id,rejected])
                return
            item.spawn()
            ammo.spawn()
            placed = world.query_alife(item.spawned_id)
            script = world.execute_lua("return level.get_time_hours()")
            actor = world.query_alife(0)
            invalid = world.execute_lua("return (")
            after = world.execute_lua("return alife():object(0) ~= nil")
            lookup = world.execute_lua("for i=1,4096 do if alife():object(i) and not level.object_by_id(i) then return i end end return -1")
            if script<=0 or actor<=0 or invalid<=0 or after<=0 or world.query_alife(65535)!=0:
                fail("Command validation failed")
                return
            world._focused = true
            world.take_input = true
            world.capture_mouse = false
            var key := InputEventKey.new()
            key.physical_keycode = KEY_W
            key.pressed = true
            world._input(key)
            begin = Time.get_ticks_msec()
            world.sunlight = 0
            world.fog_density = 0
        elif results.has(lookup) and not distant:
            if results[lookup].status or results[lookup].text.to_int()<=0:
                fail("Lua could not find a distant object")
                return
            distant = world.query_alife(results[lookup].text.to_int())
        elif snap.frame>first+12 and distant and results.has(distant) and results.has(script) and results.has(actor) and results.has(invalid) and results.has(after) and Time.get_ticks_msec()-begin>=800:
            if (snap.sun.r>0.001 or snap.density>0.001) and Time.get_ticks_msec()-begin<4000:
                continue
            if from.distance_to(world.objects[0].position)<0.6:
                if Time.get_ticks_msec()-begin<5000:
                    continue
                fail("Actor did not move after receiving W")
                return
            world.take_input = false
            var remote: Dictionary = results[distant]
            print("OFFLINE ",remote)
            if not results.has(placed) or results[placed].status or results[placed].text!="bandage" or results[placed].position.distance_to(item.position)>2.0 or not world.objects.has(item.spawned_id) or item._token:
                fail("A-Life did not retain the authored item %s" % [results.get(placed,{})])
                return
            if not world.objects.has(ammo.spawned_id) or world.objects[ammo.spawned_id].section!=ammo.section:
                fail("On-demand ammunition marker was not created")
                return
            print("AMMO ",ammo.spawned_id," ",world.objects[ammo.spawned_id])
            print("PLACED ",results[placed]," INVALID MARKER ",rejected)
            if remote.status or remote.online or remote.id!=results[lookup].text.to_int() or world.objects.has(remote.id):
                fail("A-Life server and active object list disagree")
                return
            print("WALK ",from.distance_to(world.objects[0].position))
            world.texture.get_image().save_png("res://gre-fog.png")
            print("CHANGED ",snap.frame," fog ",snap.density," sun ",snap.sun)
            print("ALIFE ",results[actor]," Lua ",results[script].text," recovery ",results[after].text)
            if results[script].status or results[actor].status or results[script].text.to_int()!=snap.lua_hour or results[invalid].status==0 or results[after].text!="true" or results[actor].id!=0 or not results[actor].online or snap.sun.r>0.001 or snap.density>0.001:
                fail("Unexpected R4 reply")
                return
            world.shutdown()
            print("GRE R4 OK")
            quit()
            return
    fail("R4 stopped or timed out")

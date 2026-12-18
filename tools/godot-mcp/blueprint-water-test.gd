extends SceneTree
# Isolated Zaton stand only. Run with the lab fsgame.ltx.
var world: GammaR4World
var active := false
var traced := false

func _initialize():
    start.call_deferred()

func start():
    world=GammaR4World.new()
    world.filesystem=OS.get_cmdline_user_args()[0]
    world.take_input=false
    world.configure_horizon(2,true,true,true,true)
    world.configure_render_path(true,true,true,true,true,true,true)
    world.configure_light_transport(true,true,72)
    world.water_reflections_active.connect(func(enabled): active=enabled)
    world.lighting_report.connect(func(mask,faces,_built,_passes,error):
        traced=mask==16256 and faces>0 and error==0)
    root.add_child(world)
    var ok := await exercise()
    world.shutdown()
    print("R4 WATER ",ok)
    quit(0 if ok else 2)

func exercise() -> bool:
    var start_ms := Time.get_ticks_msec()
    while world.current.is_empty() and world.runtime and Time.get_ticks_msec()-start_ms<48000:
        await process_frame
    if world.current.is_empty():
        return false
    var move := """if level.name()~="zaton" then return false end
local id,y=gre_level_vertex(270,-7.47,274)
db.actor:set_actor_position(vector():set(270,y+.1,274))
db.actor:set_actor_direction(1.3)
return true"""
    if not world.execute_lua(move):
        return false
    await create_timer(1.15).timeout
    world.take_input=true
    world._focused=true
    var motion := InputEventMouseMotion.new()
    motion.screen_relative=Vector2(0,125)
    world._input(motion)
    for enabled in [true,false]:
        world.set_water_reflections(enabled)
        await create_timer(.71).timeout
        world.request_horizon_state()
        await create_timer(.2).timeout
        print("PLANE ",active," DXR ",traced," eye ",world.eye_position())
        if active!=enabled or not traced or world.eye_position().distance_to(Vector3(270,-5.92,-274))>2:
            return false
        await RenderingServer.frame_post_draw
        var frame := root.get_texture().get_image()
        if not frame or frame.save_png("res://shore-%s.png"%("ray" if enabled else "off"))!=OK:
            return false
        var clipped := 0
        var high := 0
        for y in range(385,636):
            for x in range(370,731):
                var c := frame.get_pixel(x,y)
                if c.get_luminance()>.75:
                    high+=1
                if c.get_luminance()>.99:
                    clipped+=1
        print("HIGHLIGHTS ",high," CLIPPED ",clipped)
    return true

extends SceneTree

var world: GammaR4World
var climate: GammaEnvironment
var confirmed := -1
var last := []
var reason := ""
var updates := 0
var sky := -1
var active_light := 0
var triangles := 0
var light_error := 0
var transport := []
var passes := []
func _transport(probe: bool, two: bool, history: bool, hdr: bool):
    transport = [probe,two,history,hdr]
    print("TRANSPORT ",transport)
func _passes(draws: int, resolves: int):
    passes = [draws,resolves]
    print("PASSES ",passes)
var light_frames := 0
func _light(mask: int, count: int, builds: int, frames: int, fallback: int):
    active_light = mask
    triangles = count
    light_error = fallback
    light_frames = frames
    print("LIGHT ",mask," faces ",count," builds ",builds," frames ",frames," fallback ",fallback)

func check_lighting() -> bool:
    if world.configure_render_path(true,true,false,true,true,false,false) or world.configure_aim_blur(101):
        return false
    if world.configure_light_transport(true,true,96) or not world.configure_light_transport(true,false,72):
        return false
    if not climate.configure_precipitation(0,0,100,100):
        return false
    if not world.configure_render_path(true,true,true,false,false,false,false):
        return false
    if not await wait_mask(31) or await sample("post-dx12")<=0:
        return false
    world.request_horizon_state()
    await create_timer(.15).timeout
    if active_light!=896 or light_error!=0 or light_frames<=0:
        return false
    if passes.size()!=2 or passes[0]<6 or passes[1]<2 or transport!=[true,false,true,true]:
        return false
    var count := light_frames
    if not world.configure_light_transport(true,true,72):
        return false
    if not world.configure_render_path(true,true,true,true,true,true,true):
        return false
    if not await wait_mask(31) or await sample("post-dxr")<=0:
        return false
    world.request_horizon_state()
    await create_timer(.2).timeout
    if active_light!=16256 or light_error!=0 or triangles<=0 or light_frames<=count:
        return false
    if transport!=[true,true,true,true]:
        return false
    if not world.configure_light_transport(false,false,0) or not await wait_mask(31):
        return false
    await create_timer(.2).timeout
    world.request_horizon_state()
    await create_timer(.18).timeout
    if transport!=[false,false,false,true]:
        return false
    if not world.configure_render_path(true,true,false,false,false,false,false):
        return false
    return await wait_mask(31)
var armed := false
var aiming := 0.0
var moving := 0.0

func _lens(mask: bool, aim: float, motion: float):
    armed = mask
    aiming = aim
    moving = motion
    print("POST LENS ",mask," ",aim," ",motion)

func check_lens() -> bool:
    if not armed or not world.set_focus_style(0):
        return false
    var obj := Marker3D.new()
    world.add_child(obj)
    obj.global_position = world.eye_position()+world.look_direction()*1.2
    if not world.track_focus(obj,Vector3.ZERO,.08,12):
        return false
    obj.global_position = world.eye_position()+world.look_direction()*2.8
    await create_timer(.4).timeout
    print("TRACKED ",world.focus_distance)
    if absf(world.focus_distance-2.8)>.3:
        return false
    obj.queue_free()
    await create_timer(.24).timeout
    if world.lens_mode!=1:
        return false
    world.take_input = true
    world.capture_mouse = false
    world._focused = true
    var key := InputEventKey.new()
    key.physical_keycode = KEY_W
    key.pressed = true
    world._input(key)
    await create_timer(.65).timeout
    world.request_horizon_state()
    await create_timer(.14).timeout
    var motion := moving
    key.pressed = false
    world._input(key)
    await create_timer(.42).timeout
    var button := InputEventMouseButton.new()
    button.button_index = MOUSE_BUTTON_RIGHT
    button.pressed = true
    world._input(button)
    await create_timer(.8).timeout
    world.request_horizon_state()
    await create_timer(.16).timeout
    var zoom := aiming
    await sample("post-aim")
    if not world.configure_aim_blur(0) or not await wait_mask(31):
        return false
    await sample("post-aim-off")
    button.pressed = false
    world._input(button)
    world.set_player_input(false,false)
    print("FOCUS CONTROL ",motion," ",zoom)
    return motion>.35 and zoom>.7

func _atmosphere(dome: bool, shadows: bool, scatter: bool):
    sky = int(dome)+2*int(shadows)+4*int(scatter)
    print("POST SKY ", sky)

func check_sky(clouds: bool, multi: bool) -> bool:
    if not climate.configure_atmosphere_layers(clouds,multi) or not await wait_mask(31):
        return false
    var expected := (3 if clouds else 0)+(4 if multi else 0)
    for i in 5:
        await create_timer(0.12).timeout
        if sky==expected:
            return true
        world.request_horizon_state()
    return false

func _initialize():
    run.call_deferred()

func _applied(revision: int, mask: int, size: Vector2i):
    print("POST APPLIED ",revision," ",mask," ",size)
    confirmed = mask

func _state(revision: int, applied: int, mask: int, frames: int, size: Vector2i, status: int, accumulated: int):
    last = [revision,applied,mask,frames,size,status,accumulated]
    updates += 1
    print("POST STATE ",last)

func wait_mask(mask: int) -> bool:
    var start := Time.get_ticks_msec()
    while reason=="" and confirmed!=mask and Time.get_ticks_msec()-start<9000:
        await process_frame
    if confirmed!=mask or not reason.is_empty():
        print("POST WAIT FAILED ",mask," ",reason," ",last)
        return false
    confirmed = -1
    return true

func sample(label: String) -> float:
    await create_timer(0.48).timeout
    if DisplayServer.get_name()=="headless":
        return 1.0
    await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    if image==null or image.is_empty() or image.save_png("res://"+label+".png")!=OK:
        return -1.0
    if label.begins_with("post-aim"):
        # Measure horizontal detail away from the minimap and ammo panel.
        var detail := Vector2.ZERO
        for y in range(220,485,2):
            for x in range(18,162):
                detail.x += absf(image.get_pixel(x,y).get_luminance()-image.get_pixel(x+1,y).get_luminance())
                detail.y += absf(image.get_pixel(x+550,y).get_luminance()-image.get_pixel(x+551,y).get_luminance())
        print(label," detail edge/centre ",detail)
    # Keep sky out of the exposure test. Opaque HDR applies to geometry.
    var total := 0.0
    for y in range(390,615,3):
        for x in range(185,675,3):
            total += image.get_pixel(x,y).get_luminance()
    print(label," luma ",total)
    return total

func exercise() -> bool:
    var start := Time.get_ticks_msec()
    while world.current.is_empty() and world.runtime and Time.get_ticks_msec()-start<48000:
        await process_frame
    if world.current.is_empty() or not await wait_mask(31):
        return false
    var standard := await sample("post-auto")
    var old := updates
    if not world.request_horizon_state():
        return false
    for i in 160:
        if updates>old:
            break
        await process_frame
    if updates<=old or last[6]<=0 or last[3]<3 or last[5]!=1 or last[4].x<320:
        return false
    if not await check_sky(false,false) or not await check_sky(true,false) or not await check_sky(true,true):
        return false
    if world.configure_lens(2,0.01,10) or world.configure_horizon(5,true,true,true,true):
        return false
    if not world.focus_on_point(world.eye_position()+world.look_direction()*0.75,21):
        return false
    if not await wait_mask(31) or await sample("post-near")<=0:
        return false
    if not world.configure_horizon(1,true,false,false,false) or not world.configure_lens(0,1,16):
        return false
    if not await wait_mask(1):
        return false
    if not climate.configure_color_grade(-180,100,100,0):
        return false
    var low := await sample("post-low")
    if not climate.configure_color_grade(120,100,100,0):
        return false
    var high := await sample("post-high")
    if low<=0 or standard<=0 or (DisplayServer.get_name()!="headless" and high<low*1.25):
        return false
    world.use_environment_post(false)
    if not await wait_mask(0):
        return false
    if await sample("post-off")<=0:
        return false
    if not climate.configure_color_grade(0,100,100,25):
        return false
    world.use_environment_post(true)
    if not await wait_mask(31):
        return false
    if OS.get_cmdline_user_args().has("dxr") and not await check_lighting():
        return false
    return await check_lens()

func run():
    world=GammaR4World.new()
    world.filesystem=OS.get_cmdline_user_args()[0]
    world.take_input=false
    world.horizon_applied.connect(_applied)
    world.lighting_report.connect(_light)
    world.water_reflections_active.connect(func(enabled): print("WATER PLANE ",enabled))
    world.light_transport.connect(_transport)
    world.light_passes.connect(_passes)
    world.horizon_failed.connect(func(msg): reason=msg)
    world.horizon_state.connect(_state)
    world.atmosphere_state.connect(_atmosphere)
    world.lens_state.connect(_lens)
    climate=GammaEnvironment.new()
    climate.r4_world=world
    if not climate.select_weather(0,0) or not climate.configure_image_quality(0,2,1,true,true,true,true,false):
        print("Cannot set optics profile")
        quit(3)
        return
    world.add_child(climate)
    root.add_child(world)
    var ok := await exercise()
    print("POST TEST ",ok," ",reason," ",last)
    world.shutdown()
    if ok:
        print("GRE OPTICS OK")
    quit(0 if ok else 2)

extends SceneTree
# Exercise the transfer format even on an SDR lab monitor. This overrides
# only the R4 frame request and never reports a physical HDR display.
class LabWorld extends GammaR4World:
    var linear_test := false
    func _display_peak() -> int:
        return 80 if linear_test else super._display_peak()
var world: LabWorld
var draw := []
var active := 0
var mode := -1
var skins: Array = []
var aim := 0.0
func _initialize():
    run.call_deferred()
func run():
    world=LabWorld.new()
    print("WINDOW DRIVER ",RenderingServer.get_current_rendering_driver_name())
    world.filesystem=OS.get_cmdline_user_args()[0]
    world.take_input=false
    world.configure_horizon(2,true,true,true,true)
    world.configure_render_path(true,true,true,true,true,true,true)
    world.configure_light_transport(true,true,72)
    world.lens_state.connect(func(has_mask,zoom,_motion):aim=zoom if has_mask else 0.0)
    world.native_skins.connect(func(parts,hands,bones,triangles):
        skins=[parts,hands,bones,triangles]
        print("SKINS ",skins))
    world.native_frame.connect(func(frames,solid,alpha,triangles,textures,returned,err):
        draw=[frames,solid,alpha,triangles,textures,returned,err]
        print("FRAME ",draw))
    world.lighting_report.connect(func(mask,faces,_b,_d,error):
        active=mask
        print("LIGHT ",mask," ",faces," error ",error))
    world.horizon_state.connect(func(_r,_a,_m,_f,_s,status,_h): mode=status)
    world.horizon_failed.connect(func(msg): print("FAILED ",msg))
    root.add_child(world)
    var ok := await exercise()
    print("NATIVE FRAME RESULT ",ok)
    world.shutdown()
    quit(0 if ok else 2)
func wait_for_frame(enabled: bool, alpha: bool) -> bool:
    var start := Time.get_ticks_msec()
    var first := 0 if draw.is_empty() else int(draw[5])
    while Time.get_ticks_msec()-start<24000:
        await create_timer(.25).timeout
        world.request_horizon_state()
        if draw.is_empty():
            continue
        if draw[6]!=0:
            return false
        if enabled and mode==3 and draw[5]>first+2 and draw[1]>0 and (draw[2]>0)==alpha and draw[4]>0:
            return true
        if not enabled and mode==1 and draw[0]==0:
            return true
    return false
func snap(label: String):
    await RenderingServer.frame_post_draw
    root.get_texture().get_image().save_png("res://"+label+".png")
func exercise() -> bool:
    var start := Time.get_ticks_msec()
    var early:=false
    while world.current.is_empty() and world.runtime and Time.get_ticks_msec()-start<48000:
        await process_frame
        if world.is_loading() and world.last_step.get("direct_precache",0)>0:
            early=true
            if world.texture:return false
    if world.current.is_empty():return false
    if world.native_level and not early:return false
    var d3d12:=RenderingServer.get_current_rendering_driver_name()=="d3d12"
    if world.native_level!=d3d12:return false
    if world.configure_native_frame(true,true,20,1):return false
    await create_timer(.6).timeout
    if d3d12 and not await preload("res://shared-frame-test.gd").check_dispatch(world,true):return false
    if not world.configure_native_frame(true,true,520,1):return false
    if not await wait_for_frame(true,true):return false
    print("NATIVE COLOR ",world.texture.get_class())
    if RenderingServer.get_current_rendering_driver_name()=="d3d12" and not world.texture is Texture2DRD:return false
    if OS.get_cmdline_user_args().has("shared-skin"):
        if not world.configure_native_characters(true,false,10,true):return false
        var probe:=preload("res://shared-frame-test.gd")
        if not await probe.check_skinned_submission(world):return false
        return await probe.check_animated_actor(world)
    print("GROUND COVER ",world.ground_cover_draws()," ",world.ground_cover_instances())
    if world.ground_cover_draws()<1 or world.ground_cover_draws()>16 or world.ground_cover_instances()<1:return false
    await snap("native-level")
    if world.configure_ground_cover(-1) or world.configure_ground_cover(57):return false
    if not world.configure_ground_cover(0) or not await wait_for_frame(true,true):return false
    if world.ground_cover_draws()!=0 or world.ground_cover_instances()!=0:return false
    await snap("native-no-cover")
    if not world.configure_ground_cover(36) or not await wait_for_frame(true,true):return false
    if world.ground_cover_instances()<1:return false
    if not await check_characters():return false
    if active!=16256:return false
    if RenderingServer.get_current_rendering_driver_name()=="d3d12":
        if not world.configure_native_characters(true,false,90,false):return false
        if not await preload("res://shared-frame-test.gd").check(world,true):return false
        # Switch while the player and nearby characters are in the same view.
        for offset in [-1.5,1.5]:
            var extra:=GammaR4Spawn.new()
            extra.section="sim_default_stalker_1"
            extra.position=Vector3(256.238+offset,20.01,-555.2)
            world.add_child(extra)
        if not world.configure_native_characters(true,true,90,false):return false
        await create_timer(1.35).timeout
        if not await wait_for_frame(true,true) or skins[0]==0 or skins[1]==0:return false
        await snap("native-skins-before-restore")
        if not world.configure_native_frame(false,true,520,1) or not await wait_for_frame(false,true):return false
        await snap("native-skins-restored")
        if not world.configure_native_frame(true,true,520,1) or not await wait_for_frame(true,true):return false
        world.configure_native_characters(false,false,90)
        draw.clear()
    var move := """if level.name()~="zaton" then return false end
local id,y=gre_level_vertex(270,-7.47,274)
db.actor:set_actor_position(vector():set(270,y+.1,274))
db.actor:set_actor_direction(1.3)
return true"""
    if not world.execute_lua(move):return false
    await create_timer(1.15).timeout
    world.take_input=true
    world._focused=true
    var motion := InputEventMouseMotion.new()
    motion.screen_relative=Vector2(0,125)
    world._input(motion)
    await create_timer(.68).timeout
    await snap("native-shore")
    world.configure_native_frame(true,false,520,1)
    if not await wait_for_frame(true,false):return false
    await snap("native-solid")
    world.configure_native_frame(true,true,520,1)
    world.scene_camera=Camera3D.new()
    world.add_child(world.scene_camera)
    var climate := GammaEnvironment.new()
    climate.r4_world=world
    world.add_child(climate)
    if not climate.select_weather(0,0) or not climate.configure_precipitation(70,40,100,100):
        return false
    if not world.configure_render_path(true,true,true,false,false,false,false):
        return false
    if not await wait_for_frame(true,true):return false
    await create_timer(.65).timeout
    world.request_horizon_state()
    await create_timer(.18).timeout
    if not is_instance_valid(world._surface) or active!=896:return false
    var z_texture: Texture2D=world._surface.get_meta(&"gamma_z_texture")
    print("NATIVE DEPTH ",world.scene_camera.global_position," LIGHT ",active," ",z_texture.get_class())
    if RenderingServer.get_current_rendering_driver_name()=="d3d12" and not z_texture is Texture2DRD:return false
    var levels := []
    for ev in [-150,90]:
        if not climate.configure_color_grade(ev,100,100,20):return false
        await create_timer(.56).timeout
        await snap("native-weather-%d"%ev)
        var image := root.get_texture().get_image()
        var sum := 0.0
        for y in range(100,image.get_height()-60,8):
            for x in range(120,image.get_width()-120,8):
                sum+=image.get_pixel(x,y).get_luminance()
        levels.append(sum)
    print("NATIVE EXPOSURE ",levels)
    # 2.4 stops before tone mapping and gamma must not be applied twice.
    if levels[0]<=0 or levels[1]<levels[0]*1.2 or levels[1]>levels[0]*4.0:return false
    if RenderingServer.get_current_rendering_driver_name()=="d3d12":
        var before_hdr:=await preload("res://shared-frame-test.gd").frame_id(world)
        if before_hdr<1:return false
        var saved := root.hdr_output_requested
        world.configure_display_hdr(true)
        await create_timer(.45).timeout
        print("WINDOW HDR ",root.hdr_output_requested," LIMIT ",root.get_output_max_linear_value())
        if not root.hdr_output_requested:return false
        var supported := DisplayServer.window_is_hdr_output_enabled(root.get_window_id()) and root.get_output_max_linear_value()>1.0625
        if not supported:
            world.configure_display_hdr(false)
            world.linear_test=true
        for i in 50:
            await create_timer(.12).timeout
            if world.texture and world.texture.get_meta(&"gamma_format",-1)==Image.FORMAT_RGBAH:break
        if not world.texture or world.texture.get_meta(&"gamma_format",-1)!=Image.FORMAT_RGBAH:return false
        var during_hdr:=await preload("res://shared-frame-test.gd").frame_id(world)
        var half := world.texture.get_image()
        var high := 0.0
        for y in range(0,half.get_height(),4):
            for x in range(0,half.get_width(),4):
                high=maxf(high,half.get_pixel(x,y).r)
        print("FP16 TEST READBACK ",high," WINDOW ACTIVE ",supported)
        var limit := root.get_output_max_linear_value() if supported else 5.0
        if high<=1 or high>limit+.01:return false
        world.configure_display_hdr(false)
        world.linear_test=false
        for i in 50:
            await create_timer(.12).timeout
            if world.texture and world.texture.get_meta(&"gamma_format",-1)==Image.FORMAT_RGBA8:break
        if not world.texture or world.texture.get_meta(&"gamma_format",-1)!=Image.FORMAT_RGBA8 or root.hdr_output_requested!=saved:return false
        var after_hdr:=await preload("res://shared-frame-test.gd").frame_id(world)
        print("HDR CONTINUITY ",before_hdr," -> ",during_hdr," -> ",after_hdr)
        if during_hdr<=before_hdr or after_hdr<=during_hdr:return false
    world.scene_camera.queue_free()
    world.scene_camera=null
    climate.queue_free()
    world.change_weather(null)
    if not world.configure_native_characters(true,true,90,false):return false
    world.configure_native_frame(false,true,520,1)
    if not await wait_for_frame(false,true):return false
    if not await preload("res://shared-frame-test.gd").check_dispatch(world,false):return false
    if world.ground_cover_draws()!=0 or world.ground_cover_instances()!=0:return false
    await snap("native-restored")
    if d3d12:
        # A second switch must reuse the compatibility hierarchy without
        # re-registering sectors or overwriting the current gameplay state.
        var initial_cycle:int=world.last_step.load_cycle
        if not world.configure_native_frame(true,true,520,1) or not await wait_for_frame(true,true):return false
        if not await preload("res://shared-frame-test.gd").check_dispatch(world,true,false):return false
        if not world.configure_native_frame(false,true,520,1) or not await wait_for_frame(false,true):return false
        if not await preload("res://shared-frame-test.gd").check_dispatch(world,false):return false
        if initial_cycle!=world.last_step.load_cycle or not world.last_step.ready:return false
    return true

func check_characters() -> bool:
    if world.configure_native_characters(true,true,0):return false
    var actor := GammaR4Spawn.new()
    actor.section="sim_default_stalker_1"
    actor.position=Vector3(256.238,20.01,-555.2)
    actor.failed.connect(func(why):print("SPAWN FAILURE ",why))
    world.add_child(actor)
    if not world.execute_lua("db.actor:set_actor_direction(0) db.actor:activate_slot(2) return true"):return false
    await create_timer(2.0).timeout
    for option in [[true,true,true],[true,true,false],[true,false,true],[false,true,true],[false,false,true]]:
        if not world.configure_native_characters(option[0],option[1],90,option[2]):return false
        if not await wait_for_frame(true,true):return false
        await create_timer(.25).timeout
        world.request_horizon_state()
        await create_timer(.2).timeout
        print("PARTS ",option," ",skins," NPC ",actor.spawned_id)
        await snap("parts-%d-%d-%d"%[int(option[0]),int(option[1]),int(option[2])])
        if actor.spawned_id<=0 or skins.size()!=4:return false
        if (skins[0]>0)!=option[0] or (skins[1]>0)!=option[1]:return false
        if (skins[3]>0)!=(option[0] and option[2]):return false
    world.configure_native_characters(false,true,90)
    world.set_player_input(true,false)
    world._focused=true
    var press := InputEventMouseButton.new()
    press.button_index=MOUSE_BUTTON_RIGHT
    press.pressed=true
    world._input(press)
    await create_timer(1.0).timeout
    world.request_horizon_state()
    await create_timer(.25).timeout
    print("NATIVE ADS ",aim)
    await snap("native-aim")
    if aim<.7:return false
    if not world.configure_aim_blur(0) or not await wait_for_frame(true,true):return false
    await snap("native-aim-off")
    press.pressed=false
    world._input(press)
    world.set_player_input(false,false)
    world.configure_native_characters(false,false,90)
    return true

var check_phase := 0
var shot_pid := -1
var initial_light := 0.0
var turn_start := 0
var base_view: Image

func brightness(frame: Image) -> float:
    frame.resize(1,1,Image.INTERPOLATE_LANCZOS)
    return frame.get_pixel(0,0).get_luminance()
var changed_at := 0

func choose_view(i: int):
    shading.menu.select(i)
    shading.menu.item_selected.emit(i)

func capture_view(label: String):
    var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
    assert(frame.save_png(folder.path_join(label+".png"))==OK)
    print(label," ",shading.frames)

var view_steps := 0

func check_viewport():
    if not view_steps and (not in_3d or not is_instance_valid(world_view.active) or EditorInterface.get_resource_filesystem().is_scanning()):
        return
    view_steps += 1
    var scene := EditorInterface.get_edited_scene_root()
    if view_steps==40:
        assert(in_3d and is_instance_valid(world_view.active))
        capture_view("Godot")
        choose_view(shading.UNSHADED)
    if view_steps==55:
        assert(shading.viewport.debug_draw==Viewport.DEBUG_DRAW_UNSHADED)
        capture_view("Color")
        choose_view(shading.LIGHTING)
    if view_steps==70:
        assert(shading.viewport.debug_draw==Viewport.DEBUG_DRAW_LIGHTING)
        capture_view("Clay")
        if OS.get_cmdline_user_args().has("--viewport-ray-test"):
            sky.refresh()
            sky.change({"Shadows":2,"RayReflection":1,"RayGI":1,"RayFog":1})
        choose_view(shading.HORIZON)
    if check_phase==0 and shading.frames>=16:
        assert(not world_view.active.visible)
        capture_view("Horizon-3D")
        shot_pid = shading.pid
        assert(shot_pid==-1 and shading.runtime and shading.runtime.active())
        print("IN PROCESS HORIZON OK")
        initial_light = brightness(shading.image.get_image())
        atmosphere.pressed.emit()
        assert(lighting.visible and sky.group.get_parent().get_parent()==lighting)
        sky.change({"Exposure":-160})
        changed_at = Time.get_ticks_msec()
        check_phase = 1
    if check_phase==1 and Time.get_ticks_msec()>changed_at+1600 and shading.frames>=24:
        print("updated frames ",shading.frames-16," in ",Time.get_ticks_msec()-changed_at," ms")
        assert(shading.pid==shot_pid and not shading.viewport.disable_3d and shading.surface)
        base_view = shading.image.get_image()
        var final_light := brightness(shading.image.get_image())
        print("exposure ",initial_light," to ",final_light)
        assert(final_light<initial_light*0.85)
        lighting.hide()
        assert(sky.group.get_parent().get_parent()==sky.content)
        capture_view("Horizon-Light")
        shading.viewport.get_camera_3d().h_offset = 2.0
        turn_start = shading.frames
        check_phase = 3
    if check_phase==3 and shading.frames>=turn_start+10:
        capture_view("Horizon-Turn")
        assert(shading.pid==shot_pid)
        var moved := shading.image.get_image()
        base_view.resize(24,14)
        moved.resize(24,14)
        var difference := 0.0
        for i in 24:
            for j in 14:
                difference += absf(base_view.get_pixel(i,j).get_luminance()-moved.get_pixel(i,j).get_luminance())
        print("parallax ",difference)
        assert(difference>1.0)
        shading.viewport.get_camera_3d().h_offset = 0.0
        var history := get_undo_redo().get_history_undo_redo(get_undo_redo().get_object_history_id(scene))
        assert(history.undo())
        choose_view(shading.NATIVE)
        check_phase = 2
    if check_phase==2 and not shading.runtime:
        assert(not shading.session and not shading.layer and not shading.surface and not shading.viewport.disable_3d and shading.viewport.debug_draw==Viewport.DEBUG_DRAW_DISABLED)
        assert(world_view.active.visible)
        print("VIEWPORT OK")
        get_tree().quit()

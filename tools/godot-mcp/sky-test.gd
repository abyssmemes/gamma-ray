var sky_steps := 0

func exercise_environment():
    if not sky_steps and (show_home or not sky.visible or not sky.ready_ui or EditorInterface.get_resource_filesystem().is_scanning()):
        return
    sky_steps += 1
    if sky_steps==34:
        print("start sky test ",sky.info.get("revision","missing"))
        assert(sky.ready_ui and sky.visible)
        var root := EditorInterface.get_edited_scene_root()
        var history := get_undo_redo().get_history_undo_redo(get_undo_redo().get_object_history_id(root))
        var coverage := {}
        for i in sky.GROUPS.size():
            sky.switch_group(i)
            for k in sky.controls:
                coverage[k] = true
        assert(coverage.size()==113,str(coverage.size()))
        sky.load_demo()
        sky.switch_group(1)
        var old: int = sky.info.values.Mist
        sky.controls.Mist[0].value = old-12
        assert(sky.info.values.Mist==old-12)
        assert(history.undo())
        sky.refresh()
        assert(sky.info.values.Mist==old)
        assert(history.redo())
        sky.refresh()
        sky.switch_group(13)
        sky.controls.Shadows[0].item_selected.emit(2)
        assert(sky.info.values.Shadows==2)
        var geo := preload("res://addons/gamma_ray/placements.gd")
        var clean := geo.export_to(folder)
        assert(clean.ok and clean.count==0,str(clean))
        var scene := (load("res://worlds/marsh.scn") as PackedScene).instantiate()
        var plant := scene.get_node("Cell_1823/Mesh_00_0000") as MeshInstance3D
        plant.position.x += 0.15
        plant.rotate_y(0.2)
        plant.scale *= 1.05
        var saved := PackedScene.new()
        assert(saved.pack(scene)==OK)
        scene.free()
        assert(ResourceSaver.save(saved,"res://worlds/marsh.scn")==OK)
        saved.take_over_path("res://worlds/marsh.scn")
        sky.capture.pressed.emit()
        assert(sky.job>0,"Horizon preview")
    if sky_steps>65 and sky.job<0 and sky.picture.texture and not has_meta("done"):
        set_meta("done",sky_steps)
        for label in sky.find_children("*","Label",true,false):
            if label is Label and label.is_visible_in_tree():
                assert(label.get_parent().get_parent()==sky.panel,"Unexpected caption: "+label.text)
        assert(sky.picture.get_parent().get_parent().get_child_count()==1)
        print("GPU ",sky.counters.backend," ",sky.counters.traced)
        assert(sky.rendered==sky.info.revision)
        assert(sky.counters.transforms==1)
        print("ONE GRX1 TRANSFORM APPLIED")
        assert(sky.counters.backend==12 and sky.counters.traced==28)
        var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
        frame.save_png(folder.path_join("studio.png"))
        print("STUDIO CAPTURE OK")
    if has_meta("done") and sky_steps==get_meta("done")+6:
        set_meta("mist",true)
        sky.switch_group(1)
    if has_meta("done") and sky_steps==get_meta("done")+18:
        set_meta("end",true)
        var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
        frame.save_png(folder.path_join("fog.png"))
        sky.switch_group(2)
    if has_meta("done") and sky_steps==get_meta("done")+32:
        var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
        frame.save_png(folder.path_join("particles.png"))
        print("ENVIRONMENT UI OK")
        var source = load("res://patrol_example.gd")
        EditorInterface.edit_script(source,1,0,true)
        EditorInterface.set_main_screen_editor("Script")
    if has_meta("done") and sky_steps==get_meta("done")+48:
        var editor := EditorInterface.get_script_editor()
        var text := editor.get_current_editor().get_base_editor() as CodeEdit
        assert(text and editor.get_current_script().resource_path=="res://patrol_example.gd")
        text.text = text.text.replace("0.55","0.60")
        editor.save_all_scripts()
    if has_meta("done") and sky_steps==get_meta("done")+68:
        var path := "res://patrol_example.gd"
        assert(FileAccess.get_file_as_string(path).contains("0.60"))
        var script = ResourceLoader.load(path,"Script",ResourceLoader.CACHE_MODE_IGNORE)
        assert(is_equal_approx(script.new().patrol_speed(10,true),6.0))
        var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
        frame.save_png(folder.path_join("script.png"))
        print("SCRIPT EDIT + SAVE OK")
        get_tree().quit()
    if sky_steps>90 and sky.job<=0 and not sky.picture.texture:
        push_error("Horizon preview")
        get_tree().quit(1)

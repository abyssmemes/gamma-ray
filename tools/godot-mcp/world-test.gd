var world_steps := 0

func check_scene_switch():
    if not world_steps and (show_home or not EditorInterface.get_edited_scene_root() or EditorInterface.get_resource_filesystem().is_scanning()):
        return
    world_steps += 1
    var scene := EditorInterface.get_edited_scene_root()
    if world_steps==34:
        assert(scene.scene_file_path==Rules.SCENE)
        EditorInterface.set_main_screen_editor("3D")
    if world_steps==56:
        assert(in_3d and is_instance_valid(world_view.active))
        var instances: Array = world_view.active.find_children("Mesh_*","MeshInstance3D",true,false)
        assert(instances.size()==1694,str(instances.size()))
        var state := Rules.inspect_scene(scene)
        assert(state.ok and state.areas[0].center==[-102.0,30.0,600.0])
        var visual: Environment = world_view.active.get_node("Atmosphere").environment
        var start: float = visual.fog_density
        sky.refresh()
        sky.change({"Mist":117})
        world_view.update(scene,true)
        assert(visual.fog_density!=start)
        var u := get_undo_redo()
        var history := u.get_history_undo_redo(u.get_object_history_id(scene))
        assert(history.undo())
        world_view.update(scene,true)
        assert(visual.fog_density==start)
        var packed := PackedScene.new()
        assert(packed.pack(scene)==OK)
        assert(packed.get_state().get_node_count()<10)
        print("WORLD VIEW OK ",instances.size())
    if world_steps==84:
        world_view.open_assets()
    if world_steps==106:
        assert(scene.scene_file_path==world_view.PATH,scene.scene_file_path)
        assert(scene.find_children("Mesh_*","MeshInstance3D",true,false).size()==1694)
        print("MARSH EDIT OK")
        get_tree().quit()

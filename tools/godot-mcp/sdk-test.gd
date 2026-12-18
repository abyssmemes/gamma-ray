func settle(n: int):
    for i in n:
        await get_tree().process_frame

func exercise():
    while not EditorInterface.get_edited_scene_root() or EditorInterface.get_resource_filesystem().is_scanning():
        await settle(2)
    await settle(20)
    var root := EditorInterface.get_edited_scene_root()
    assert(root and root.scene_file_path=="res://studio.tscn")
    EditorInterface.set_main_screen_editor("3D")
    add.pressed.emit()
    await settle(16)
    var node := Model.component(root)
    assert(node is Component and node.owner==root)
    assert(node._rig and node._rig.get_node("Sun").light_energy>0)
    var form = EditorInterface.get_inspector().find_child("GammaProfile",true,false)
    assert(form and form.target==node)
    var all := {}
    for i in form.GROUPS.size():
        form.switch_group(i)
        for key in form.controls:
            all[key] = true
    assert(all.size()==113)
    form.switch_group(1)
    form.change({},2)
    await settle(12)
    assert(node._rig.get_node("Rain").emitting)
    assert(node.preset.parameters.Rain==95)
    var test_path := ProjectSettings.globalize_path("res://storm.json")
    assert(form.transfer(form.EXPORT,test_path)==OK)
    assert(form.transfer(form.PROJECT,"res://storm.tres")==OK)
    var shared := load("res://storm.tres")
    var scene := Node3D.new()
    var other := Component.new()
    scene.add_child(other)
    other.owner = scene
    assert(Model.inspect(scene).values==node.preset.parameters)
    scene.free()
    form.controls.Mist[0].value = 123
    assert(node.preset.parameters.Mist==123 and shared.parameters.Mist!=123)
    await settle(8)
    assert(form.transfer(form.IMPORT,test_path)==OK)
    assert(node.preset.parameters==shared.parameters)
    var manager := get_undo_redo()
    var history := manager.get_history_undo_redo(manager.get_object_history_id(root))
    assert(history.undo())
    assert(node.preset.parameters.Mist==123)
    assert(history.redo())
    assert(node.preset.parameters.Mist==180)
    var bad := FileAccess.open("res://../invalid.json",FileAccess.WRITE)
    bad.store_string("{}")
    bad.close()
    assert(form.transfer(form.IMPORT,"res://../invalid.json")==ERR_INVALID_DATA)
    assert(node.preset.parameters==shared.parameters)
    var packed := PackedScene.new()
    assert(packed.pack(root)==OK and packed.get_state().get_node_count()==4)
    assert(ResourceSaver.save(packed,"res://saved.tscn")==OK)
    var copy := (ResourceLoader.load("res://saved.tscn","",ResourceLoader.CACHE_MODE_IGNORE) as PackedScene).instantiate()
    assert(Model.inspect(copy).values==node.preset.parameters)
    copy.free()
    await settle(10)
    EditorInterface.get_base_control().get_viewport().get_texture().get_image().save_png(ProjectSettings.globalize_path("res://../inspector.png"))
    while EditorInterface.get_resource_filesystem().is_scanning():
        await settle(2)
    form.choose(form.EXPORT)
    await settle(4)
    var dialog := form.find_children("*","EditorFileDialog",true,false)
    assert(dialog.size()==1 and dialog[0].visible)
    dialog[0].hide()
    dialog[0].canceled.emit()
    await settle(8)
    var args := OS.get_cmdline_user_args()
    if args.has("--test-package"):
        var world := preload("res://addons/gamma_core/horizon_world.gd").new()
        world.name = "GammaHorizonWorld"
        world.geometry = "" if args[1]=="-" else args[1]
        world.terrain = args[2]
        world.position = Vector3(0,-4,-80) if args[1]=="-" else Vector3(74,0,-780)
        root.add_child(world)
        world.owner = root
        form.change({},4)
        EditorInterface.set_main_screen_editor("3D")
        await get_tree().create_timer(0.7).timeout
        if shading.menu.is_item_disabled(shading.HORIZON):
            print("Package unavailable ",world.package_files(),shading.anchor,shading.menu.get_parent().is_visible_in_tree(),shading.assets)
            get_tree().quit(1)
            return
        shading.menu.select(shading.HORIZON)
        shading.menu.item_selected.emit(shading.HORIZON)
        var timeout := Time.get_ticks_msec()+240000
        while Time.get_ticks_msec()<timeout:
            if shading.frames>=12 or shading.menu.selected!=shading.HORIZON:
                break
            await settle(1)
        if shading.frames<12:
            print("Package failed ",shading.frames," ",shading.pid)
            get_tree().quit(1)
            return
        var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
        frame.save_png(ProjectSettings.globalize_path("res://../horizon.png"))
        var report_path: String = shading.destination.path_join("render.json")
        var pid: int = shading.pid
        shading.menu.select(shading.NATIVE)
        shading.menu.item_selected.emit(shading.NATIVE)
        timeout = Time.get_ticks_msec()+6000
        while OS.is_process_running(pid) and Time.get_ticks_msec()<timeout:
            await settle(1)
        assert(not OS.is_process_running(pid))
        var report = JSON.parse_string(FileAccess.get_file_as_string(report_path))
        assert(report.terrainReads>0 and report.terrainRequests>=report.terrainReads)
        print("PACKAGE OK ",report.terrainReads,"/",report.terrainRequests)
    print("SDK OK")
    get_tree().quit()

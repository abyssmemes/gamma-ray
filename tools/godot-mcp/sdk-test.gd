func settle(n: int):
    for i in n:
        await get_tree().process_frame

func exercise():
    while not EditorInterface.get_edited_scene_root() or EditorInterface.get_resource_filesystem().is_scanning():
        await settle(2)
    await settle(20)
    var root := EditorInterface.get_edited_scene_root()
    assert(root and root.scene_file_path=="res://studio.tscn")
    if OS.get_executable_path().get_file()=="Gamma Ray Engine.exe":
        assert(not launcher.is_empty() and FileAccess.file_exists(launcher))
        assert(Engine.has_singleton("PhantomCameraManager"))
        assert(ClassDB.class_exists("GammaWorldRuntime") and ClassDB.class_exists("Terrain3D") and ClassDB.class_exists("BTPlayer"))
        for mode in [true,false]:
            choose_project(mode)
            await settle(4)
            var picker := find_children("*","EditorFileDialog",true,false)
            assert(picker.size()==1 and picker[0].visible)
            picker[0].hide()
            picker[0].canceled.emit()
            await settle(3)
        var stream := preload("res://addons/gamma_core/terrain_stream.gd").new()
        root.add_child(stream)
        stream.owner = root
        EditorInterface.inspect_object(stream)
        await settle(6)
        assert(not stream.terrain)
        var picked := false
        for button: Button in EditorInterface.get_inspector().find_children("*","Button",true,false):
            if button.text=="Настроить по региону Terrain3D…" and button.is_visible_in_tree():
                button.pressed.emit()
                await settle(4)
                var chooser := button.find_children("*","EditorFileDialog",true,false)
                assert(chooser.size()==1 and chooser[0].visible)
                chooser[0].hide()
                chooser[0].canceled.emit()
                picked = true
                break
        assert(picked)
        EditorInterface.inspect_object(root)
        stream.queue_free()
        await settle(4)
        print("GRE PROJECTS OK")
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
        var pair := args[2].ends_with("pair.grh")
        if pair:
            world.generated_geometry = args[1]
        else:
            world.geometry = args[1]
        world.terrain = args[2]
        world.position = Vector3(0,-4,-80) if pair else Vector3(74,0,-780)
        root.add_child(world)
        world.owner = root
        form.change({"Autofocus":0} if pair else {},4)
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
        if pair:
            var view_camera: Camera3D = shading.viewport.get_camera_3d()
            var initial: PackedByteArray = shading.request(root,view_camera)
            var real := Camera3D.new()
            real.name = "StudioCamera"
            real.position = Vector3(12,6,18)
            real.keep_aspect = Camera3D.KEEP_WIDTH
            real.fov = 90
            root.add_child(real)
            real.owner = root
            var virtual: Node3D = load("res://addons/phantom_camera/scripts/phantom_camera/phantom_camera_3d.gd").new()
            virtual.name = "Travelling"
            virtual.position = Vector3(-12,9,25)
            var optics: Resource = load("res://addons/phantom_camera/scripts/resources/camera_3d_resource.gd").new()
            optics.fov = 60.0
            virtual.set("camera_3d_resource",optics)
            root.add_child(virtual)
            virtual.owner = root
            await settle(6)
            assert(shading.camera_menu.visible)
            var popup: PopupMenu = shading.camera_menu.get_popup()
            popup.about_to_popup.emit()
            assert(shading.cameras.has(real) and shading.cameras.has(virtual))
            popup.id_pressed.emit(shading.cameras.find(real)+1)
            var pose: PackedByteArray = shading.request(root,view_camera)
            assert(is_equal_approx(pose.decode_float(4),12) and is_equal_approx(pose.decode_float(28),0.5625))
            popup.id_pressed.emit(shading.cameras.find(virtual)+1)
            var count: int = shading.frames
            await settle(12)
            pose = shading.request(root,view_camera)
            assert(is_equal_approx(pose.decode_float(4),-12) and is_equal_approx(pose.decode_float(28),tan(PI/6)))
            virtual.position.x += 3
            await settle(8)
            assert(is_equal_approx(shading.request(root,view_camera).decode_float(4),-9))
            assert(shading.frames>count and shading.picture.stretch_mode==TextureRect.STRETCH_KEEP_ASPECT_CENTERED)
            virtual.queue_free()
            await settle(5)
            assert(shading.request(root,view_camera)==initial)
            real.queue_free()
            print("HORIZON CAMERAS OK")
        var report_path: String = shading.destination.path_join("render.json")
        var pid: int = shading.pid
        if ClassDB.class_exists("GammaWorldRuntime"):
            assert(pid==-1 and shading.runtime and shading.runtime.active())
            print("IN PROCESS HORIZON OK")
        shading.menu.select(shading.NATIVE)
        shading.menu.item_selected.emit(shading.NATIVE)
        timeout = Time.get_ticks_msec()+6000
        while pid>0 and OS.is_process_running(pid) and Time.get_ticks_msec()<timeout:
            await settle(1)
        assert(not shading.runtime and (pid<=0 or not OS.is_process_running(pid)))
        var report = JSON.parse_string(FileAccess.get_file_as_string(report_path))
        assert(report.terrainReads>0 and report.terrainRequests>=report.terrainReads)
        if pair:
            assert(report.paintUploads>0 and report.layers==2 and report.placements==222)
            print("HORIZON PAINT ",report.paintUploads," PLANTS ",report.placements)
        print("PACKAGE OK ",report.terrainReads,"/",report.terrainRequests)
    print("SDK OK")
    get_tree().quit()

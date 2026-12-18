@tool
extends EditorPlugin
const Rules = preload("res://addons/gamma_ray/rules.gd")
const Ops = preload("res://addons/gamma_ray/operations.gd")
const Area = preload("res://addons/gamma_core/patrol_area.gd")
var world_view := preload("res://addons/gamma_ray/world_view.gd").new()
var in_3d := false
var atmosphere := Button.new()
var lighting := PopupPanel.new()
var shading := preload("res://addons/gamma_ray/viewport.gd").new()
var dock := VBoxContainer.new()
var page := VBoxContainer.new()
var sky := preload("res://addons/gamma_ray/sky_panel.gd").new()
var mode := OptionButton.new()
var graph := GraphEdit.new()
var preview := preload("res://addons/gamma_ray/route_map.gd").new()
var road_controls := preload("res://addons/gamma_ray/road_controls.gd").new()
var reload_road := Button.new()
var probe := Button.new()
var play := Button.new()
var photo := Button.new()
var picture := TextureRect.new()
const Log = preload("res://addons/gamma_ray/editor_log.gd")
var report_window := AcceptDialog.new()
var playing := false
var job := -1
var speed := SpinBox.new()
var title := Label.new()
var zone: Node3D
var updating := false
var interval := 0.0
var last_beat := 0
var folder := ""
var channel := ""

var screen := EditorDock.new()
var mark: Texture2D
var workspace := MarginContainer.new()
var show_home := false
var launch_frames := 0
var capture_ui := false
var window_caption := ""

func brand_icon() -> Texture2D:
    if not mark:
        var icon := Image.new()
        if icon.load_png_from_buffer(FileAccess.get_file_as_bytes("res://branding/gamma-ray.png")) == OK:
            icon.resize(20,20,Image.INTERPOLATE_LANCZOS)
            mark = ImageTexture.create_from_image(icon)
    return mark

func identity():
    if DisplayServer.get_name()=="headless":
        return
    var scene := EditorInterface.get_edited_scene_root()
    var caption := "Gamma Ray Editor"
    if scene:
        var unsaved := EditorInterface.get_unsaved_scenes().has(scene.scene_file_path)
        caption += "   /   " + scene.scene_file_path.get_file() + (" *" if unsaved else "")
    if caption!=window_caption:
        window_caption = caption
        DisplayServer.window_set_title(caption)

func brand_header():
    var header := HBoxContainer.new()
    header.add_theme_constant_override("separation",12)
    var badge := TextureRect.new()
    var emblem := Image.new()
    if emblem.load_png_from_buffer(FileAccess.get_file_as_bytes("res://branding/gamma-ray.png")) == OK:
        emblem.resize(84,84,Image.INTERPOLATE_LANCZOS)
        badge.texture = ImageTexture.create_from_image(emblem)
    badge.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
    badge.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
    badge.custom_minimum_size = Vector2(42,42)
    header.add_child(badge)
    var wordmark := Label.new()
    wordmark.text = "GAMMA RAY"
    wordmark.add_theme_font_size_override("font_size",24)
    wordmark.add_theme_color_override("font_color",Color("ff812b"))
    wordmark.add_theme_font_override("font",EditorInterface.get_editor_theme().get_font("bold","EditorFonts"))
    header.add_child(wordmark)
    mode.add_item("A-Life")
    mode.add_item("Окружение")
    mode.item_selected.connect(select_page)
    header.add_child(mode)
    var gap := Control.new()
    gap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    header.add_child(gap)
    play.text = "Играть в R4"
    play.tooltip_text = "Экспортировать маршрут с областями и запустить новую игру"
    play.icon = EditorInterface.get_editor_theme().get_icon("Play","EditorIcons")
    play.pressed.connect(launch_probe.bind(true))
    play.visible = OS.get_name()=="Windows"
    header.add_child(play)
    var assets := Button.new()
    assets.text = "Объекты Топи"
    assets.pressed.connect(world_view.open_assets)
    assets.visible = FileAccess.file_exists(world_view.PATH)
    header.add_child(assets)
    var view := Button.new()
    view.text = "К сцене 3D"
    view.pressed.connect(func():
        if is_instance_valid(zone):
            EditorInterface.get_selection().clear()
            EditorInterface.get_selection().add_node(zone)
        EditorInterface.set_main_screen_editor("3D"))
    header.add_child(view)
    page.add_child(header)

func select_page(index: int):
    mode.select(index)
    dock.visible = index==0
    sky.visible = index==1
    play.visible = index==0 and OS.get_name()=="Windows"
    if sky.visible:
        sky.refresh()

func start_workspace():
    for side in ["margin_left","margin_right","margin_top","margin_bottom"]:
        workspace.add_theme_constant_override(side,12)
    dock.add_theme_constant_override("separation",10)
    dock.size_flags_vertical = Control.SIZE_EXPAND_FILL
    page.add_theme_constant_override("separation",12)
    page.add_child(dock)
    sky.undo = get_undo_redo()
    page.add_child(sky)
    sky.hide()
    workspace.add_child(page)
    screen.title = "Gamma Ray"
    screen.default_slot = EditorDock.DOCK_SLOT_MAIN_SCREEN
    screen.available_layouts = EditorDock.DOCK_LAYOUT_MAIN_SCREEN
    screen.dock_icon = brand_icon()
    screen.add_child(workspace)
    add_dock(screen)
    show_home = OS.get_cmdline_user_args().has("--gamma-home")
    capture_ui = OS.get_cmdline_user_args().has("--gamma-ui-check")
    if DisplayServer.get_name()!="headless":
        if OS.get_name()=="Windows":
            DisplayServer.set_native_icon(ProjectSettings.globalize_path("res://branding/gamma-ray.ico"))
        else:
            if brand_icon():
                DisplayServer.set_icon(mark.get_image())
        identity()

func center_graph():
    if graph.size.x<1:
        return
    graph.zoom = 1.0
    var left := graph.get_node("Inside") as GraphNode
    var right := graph.get_node("Speed") as GraphNode
    var y := maxf(55,(graph.size.y-maxf(left.size.y,right.size.y))*0.5)
    var gap := clampf((graph.size.x-left.size.x-right.size.x)*0.42,30,260)
    var x := (graph.size.x-left.size.x-right.size.x-gap)*0.5
    left.position_offset = Vector2(x,y)
    right.position_offset = Vector2(x+left.size.x+gap,y)
    graph.set_deferred("scroll_offset",Vector2.ZERO)

func on_workspace_frame():
    if not show_home and not capture_ui and launch_frames>=25:
        return
    launch_frames += 1
    if show_home and EditorInterface.get_edited_scene_root()!=null and launch_frames>12:
        show_home = false
        refresh()
        if is_instance_valid(zone):
            EditorInterface.get_selection().clear()
            EditorInterface.get_selection().add_node(zone)
            EditorInterface.inspect_object(zone)
        screen.make_visible()
        if OS.get_cmdline_user_args().has("--gamma-3d"):
            EditorInterface.get_selection().clear()
            EditorInterface.set_main_screen_editor("3D")
            in_3d = true
        if OS.get_cmdline_user_args().has("--gamma-environment"):
            select_page(1)
            if OS.get_cmdline_user_args().has("--gamma-snapshot") and sky.ready_ui:
                sky.launch(false)
        window_caption = ""
        identity()
    if launch_frames==25:
        center_graph()
    if capture_ui and launch_frames>72 and workspace.visible and DisplayServer.get_name()!="headless":
        capture_ui = false
        var frame := EditorInterface.get_base_control().get_viewport().get_texture().get_image()
        if frame:
            frame.save_png(folder.path_join("editor-preview.png"))

func add_block(id: String, heading: String, x: float, control: Control, source: bool):
    var block := GraphNode.new()
    block.name = id
    block.title = heading
    block.position_offset = Vector2(x,82)
    block.resizable = false
    block.draggable = true
    block.add_child(control)
    block.set_slot(0, not source, 1, Color("83eac5"), source, 1, Color("83eac5"))
    graph.add_child(block)

func open_lighting():
    if not in_3d or not sky.ready_ui or lighting.visible:
        return
    sky.refresh()
    if sky.info.is_empty():
        return
    var side := sky.group.get_parent()
    side.reparent(lighting,false)
    var pos := Vector2i(atmosphere.get_screen_position()+Vector2(atmosphere.size.x,atmosphere.size.y))
    var width := maxi(420,ceili(side.get_combined_minimum_size().x)+20)
    lighting.popup(Rect2i(pos.x-width,pos.y,width,mini(608,get_window().size.y-160)))

func restore_lighting():
    if sky.ready_ui and sky.group.get_parent().get_parent()==lighting:
        var side := sky.group.get_parent()
        side.reparent(sky.content,false)
        sky.content.move_child(side,0)

func _enter_tree():
    add_child(lighting)
    lighting.popup_hide.connect(restore_lighting)
    atmosphere.icon = EditorInterface.get_editor_theme().get_icon("WorldEnvironment","EditorIcons")
    atmosphere.tooltip_text = "Окружение"
    atmosphere.flat = true
    atmosphere.pressed.connect(open_lighting)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,atmosphere)
    shading.setup()
    shading.menu.item_selected.connect(func(_mode):
        if is_instance_valid(world_view.active):
            world_view.active.visible = true
    )
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.camera_menu)
    main_screen_changed.connect(func(next: String): in_3d = next=="3D")
    dock.name = "Gamma Ray"
    brand_header()
    var bar := HBoxContainer.new()
    dock.add_child(bar)
    title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    bar.add_child(title)
    var open := Button.new()
    open.text = "Открыть"
    open.pressed.connect(func(): EditorInterface.open_scene_from_path(Rules.SCENE))
    bar.add_child(open)
    reload_road.text = "Обновить"
    reload_road.tooltip_text = "Повторно импортировать worlds/yanov.route и сохранить ручные правки"
    reload_road.pressed.connect(func(): apply_road({"op":"reimport","revision":road_controls.revision}))
    bar.add_child(reload_road)
    var button := Button.new()
    button.text = "Экспорт в Gamma Ray Engine"
    button.pressed.connect(publish)
    bar.add_child(button)
    probe.text = "Проверить в R4"
    probe.tooltip_text = "Короткий запуск с локальными данными ЗП и проверка 24 патрульных"
    probe.pressed.connect(launch_probe)
    probe.visible = OS.get_name()=="Windows"
    bar.add_child(probe)
    dock.add_child(road_controls)
    road_controls.pick.connect(preview.set_station)
    road_controls.change.connect(apply_road)
    road_controls.profile.connect(preview.set_profile)
    road_controls.create_area.connect(new_area)
    preview.picked.connect(road_controls.select_id)
    preview.moved.connect(move_waypoint)
    var content := VSplitContainer.new()
    content.size_flags_vertical = Control.SIZE_EXPAND_FILL
    dock.add_child(content)
    content.add_child(preview)
    graph.custom_minimum_size = Vector2(545,210)
    graph.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    graph.size_flags_vertical = Control.SIZE_EXPAND_FILL
    graph.show_grid = true
    graph.minimap_enabled = false
    graph.right_disconnects = true
    graph.connection_request.connect(connect_rule)
    graph.disconnection_request.connect(disconnect_rule)
    content.add_child(graph)
    var event := Label.new()
    event.text = "Патруль в области"
    add_block("Inside","Условие",54,event,true)
    speed.min_value = 10
    speed.max_value = 250
    speed.suffix = "%"
    speed.value_changed.connect(change_speed)
    add_block("Speed","Скорость патруля",335,speed,false)
    var footer := HBoxContainer.new()
    footer.alignment = BoxContainer.ALIGNMENT_END
    photo.text = "Кадр R4"
    photo.tooltip_text = "Последний снимок из игры"
    photo.pressed.connect(show_report)
    footer.add_child(photo)
    report_window.title = "Gamma Ray   /   R4"
    var panel := VBoxContainer.new()
    panel.add_theme_constant_override("separation",10)
    picture.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
    picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
    picture.size_flags_vertical = Control.SIZE_EXPAND_FILL
    panel.add_child(picture)
    report_window.add_child(panel)
    report_window.visibility_changed.connect(func():
        if not report_window.visible:
            picture.texture = null)
    dock.add_child(report_window)
    var home := Button.new()
    home.text = "Показать узлы"
    home.pressed.connect(center_graph)
    footer.add_child(home)
    dock.add_child(footer)
    start_workspace()
    folder = ProjectSettings.globalize_path(Rules.OUTPUT).simplify_path()
    DirAccess.make_dir_recursive_absolute(folder)
    channel = str(OS.get_process_id())
    refresh()
    set_process(true)

func _exit_tree():
    set_process(false)
    shading.stop()
    restore_lighting()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,atmosphere)
    atmosphere.queue_free()
    lighting.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.camera_menu)
    shading.camera_menu.queue_free()
    shading.menu.queue_free()
    world_view.detach()
    if FileAccess.get_file_as_string(folder.path_join("editor.pid")).strip_edges()==channel:
        DirAccess.remove_absolute(folder.path_join("editor.pid"))
    remove_dock(screen)
    screen.queue_free()

func refresh():
    var current = EditorInterface.get_edited_scene_root()
    var next = null
    if current and current.scene_file_path == Rules.SCENE:
        for node in EditorInterface.get_selection().get_selected_nodes():
            if node is Area:
                next = node
                break
        if next == null:
            for node in current.find_children("*","Node3D",true,false):
                if node is Area:
                    next = node
                    break
    zone = next
    updating = true
    title.text = "Выберите область патруля" if not zone else "Маршрут Янов   /   " + zone.area_id
    speed.editable = zone!=null
    if zone and speed.value != zone.speed_percent:
        speed.set_value_no_signal(zone.speed_percent)
    var linked: bool = zone != null and zone.connected
    if linked != graph.is_node_connected("Inside",0,"Speed",0):
        if linked:
            graph.connect_node("Inside",0,"Speed",0)
        else:
            graph.disconnect_node("Inside",0,"Speed",0)
    updating = false
    if not folder.is_empty():
        var info := Rules.inspect_scene(current)
        road_controls.update_view(info)
        reload_road.disabled = not info.ok
        preview.update_preview(info,folder,Rules.survey(current).get_node("Road").result.curve if info.ok else PackedVector3Array())
        photo.disabled = not (info.ok and preview.report.get("packet","")==info.code and preview.report.get("route_hash","")==info.route_hash and preview.report.get("weather_hash","")==info.weather_hash and preview.report.has("frame_sha256") and preview.report.has("timing"))

func move_waypoint(id: String, axis: String, value: float, revision: String):
    var cmd := {"op":"waypoint","station":id,"revision":revision}
    cmd[axis] = value
    apply_road(cmd)

func apply_road(cmd: Dictionary):
    var root := EditorInterface.get_edited_scene_root()
    var answer := Ops.perform(root,cmd,get_undo_redo())
    if not answer.ok:
        Log.write(answer.error)
        road_controls.update_view(Rules.inspect_scene(root),true)
        return
    refresh()

func new_area(knot: Dictionary):
    var root := EditorInterface.get_edited_scene_root()
    var base := "zone_"+str(knot.id).replace(".","_")
    var id := base
    var index := 1
    var data := Rules.inspect_scene(root)
    if not data.ok:
        Log.write(data.error)
        return
    while data.areas.any(func(a): return a.id==id) or Rules.survey(root).has_node("Zone_"+id):
        index += 1
        id = base+"_"+str(index)
    var cmd := {"op":"set","id":id,"center":[knot.x,knot.y,float(knot.id)],"size":[45,30,65],
        "speed":80,"connected":true,"revision":road_controls.revision}
    var answer := Ops.perform(root,cmd,get_undo_redo())
    if not answer.ok:
        Log.write(answer.error)
        return
    var item := Rules.survey(root).get_node("Zone_"+id)
    EditorInterface.get_selection().clear()
    EditorInterface.get_selection().add_node(item)
    EditorInterface.inspect_object(item)
    refresh()

func edit(key: String, value: Variant):
    if updating or not is_instance_valid(zone) or zone.get(key)==value:
        return
    var undo := get_undo_redo()
    undo.create_action("Gamma Ray · " + zone.area_id, UndoRedo.MERGE_DISABLE, zone)
    undo.add_do_property(zone,key,value)
    undo.add_undo_property(zone,key,zone.get(key))
    undo.commit_action()
    refresh()

func change_speed(value: float):
    edit("speed_percent",int(value))

func connect_rule(a: StringName, _b: int, c: StringName, _d: int):
    if a == &"Inside" and c == &"Speed":
        edit("connected",true)

func disconnect_rule(_a: StringName,_b: int,_c: StringName,_d: int):
    edit("connected",false)

func publish():
    var result := Rules.export_scene(EditorInterface.get_edited_scene_root())
    Log.write("Маршрут и правила сохранены в .build/godot-bridge" if result.ok else result.error)

func show_report():
    refresh()
    var file := folder.path_join("r4-preview.jpg")
    if photo.disabled or not FileAccess.file_exists(file) or FileAccess.get_sha256(file)!=preview.report.frame_sha256:
        Log.write("Кадр устарел. Запустите проверку в R4.")
        return
    var image := Image.new()
    if image.load_jpg_from_buffer(FileAccess.get_file_as_bytes(file))!=OK:
        Log.write("Не удалось открыть снимок R4")
        return
    picture.texture = ImageTexture.create_from_image(image)
    report_window.popup_centered_clamped(Vector2i(1080,680),0.87)

func launch_probe(interactive := false):
    if job>0:
        return
    var packet := Rules.export_scene(EditorInterface.get_edited_scene_root())
    if not packet.ok:
        Log.write(packet.error)
        return
    var script := ProjectSettings.globalize_path("res://../tools/play.ps1").simplify_path()
    playing = interactive
    var args := PackedStringArray(["-NoProfile","-NonInteractive","-WindowStyle","Hidden","-File",script])
    args.append_array(PackedStringArray(["-Yanov","-GodotRules","-NewGame"] if playing else ["-GodotFrame"]))
    var host_path := folder.path_join("host.json")
    var hosts = JSON.parse_string(FileAccess.get_file_as_string(host_path)) if FileAccess.file_exists(host_path) else {}
    var shell := "pwsh.exe"
    if hosts is Dictionary:
        if FileAccess.file_exists(hosts.get("pwsh","")):
            shell = hosts.pwsh
        if FileAccess.file_exists(hosts.get("node","")):
            OS.set_environment("GAMMA_NODE_BIN",hosts.node)
    job = OS.create_process(shell,args)
    probe.disabled = job>0
    play.disabled = job>0
    Log.write("R4 · запуск игры…" if playing else "R4 · проверка патрулей…")
    if job<=0:
        Log.write("Не удалось запустить PowerShell 7")

func _process(delta: float):
    on_workspace_frame()
    shading.tick(EditorInterface.get_edited_scene_root(),in_3d)
    # The baked survey proxy duplicates Horizon terrain and props. Keep
    # authored nodes and editor handles active during depth composition.
    if is_instance_valid(world_view.active):
        world_view.active.visible = not is_instance_valid(shading.surface)
    interval += delta
    if interval<0.15:
        return
    interval = 0
    identity()
    if DisplayServer.get_name()!="headless":
        world_view.update(EditorInterface.get_edited_scene_root(),in_3d)
    atmosphere.visible = in_3d and sky.ready_ui and not shading.menu.is_item_disabled(shading.HORIZON)
    if lighting.visible and not atmosphere.visible:
        lighting.hide()
    if sky.visible or lighting.visible or sky.walk>0:
        sky.refresh()
    sky.poll()
    if job>0 and not OS.is_process_running(job):
        var complete := OS.get_process_exit_code(job)==0
        Log.write("R4 · игра запущена" if playing else "R4 · проверка завершена")
        if not complete:
            Log.write("Ошибка R4 · проверьте, закрыта ли игра, и журнал .build/yanov/mfs_userdata/logs")
        play.disabled = false
        job = -1
        probe.disabled = false
        preview.report_time = -1
    refresh()
    var now := Time.get_ticks_msec()
    if last_beat==0 or now-last_beat>1000:
        last_beat = now
        var pid := FileAccess.open(folder.path_join("editor.pid"),FileAccess.WRITE)
        if pid:
            pid.store_string(channel)
            pid.close()
    for file in DirAccess.get_files_at(folder):
        if file.begins_with("in-"+channel+"-") and file.ends_with(".json"):
            handle(file)

func handle(filename: String):
    var path := folder.path_join(filename)
    var query = JSON.parse_string(FileAccess.get_file_as_string(path))
    if DirAccess.remove_absolute(path)!=OK or not query is Dictionary:
        return
    if query.get("deadline",0)<Time.get_unix_time_from_system():
        return
    var scene := EditorInterface.get_edited_scene_root()
    var result: Dictionary
    if query.get("op")=="open_marsh":
        if not FileAccess.file_exists(world_view.PATH):
            result = Rules.invalid("Marsh import required")
        else:
            world_view.open_assets()
            result = {"ok":true,"scene":world_view.PATH}
    elif query.get("op")=="open":
        EditorInterface.open_scene_from_path(Rules.SCENE)
        result = {"ok":true,"scene":Rules.SCENE}
    elif query.get("op")=="save":
        result = Rules.inspect_scene(scene)
        if result.ok:
            if query.get("revision")!=result.revision:
                result = Rules.invalid("Scene changed")
            else:
                if DisplayServer.get_name() == "headless":
                    # The dummy display has no rendered thumbnail texture.
                    EditorInterface.save_scene_as(Rules.SCENE,false)
                    if EditorInterface.get_unsaved_scenes().has(Rules.SCENE):
                        result = Rules.invalid("Could not save scene")
                elif EditorInterface.save_scene()!=OK:
                    result = Rules.invalid("Could not save scene")
                result.saved = result.ok
    else:
        result = Ops.perform(scene,query,get_undo_redo())
        if result.ok and query.get("op") in ["set","waypoint","reimport","set_environment"]:
            result.saved = false
    result.mode = "editor"
    var target := folder.path_join("out-" + filename.trim_prefix("in-"))
    var writer := FileAccess.open(target+".tmp", FileAccess.WRITE)
    if writer:
        writer.store_string(JSON.stringify(result))
        writer.close()
        DirAccess.rename_absolute(target+".tmp",target)

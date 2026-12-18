@tool
extends EditorPlugin
const Rules = preload("res://addons/gamma_ray/rules.gd")
const Ops = preload("res://addons/gamma_ray/operations.gd")
const Gizmo = preload("res://addons/gamma_ray/gizmo.gd")
const Area = preload("res://addons/gamma_ray/area.gd")
var gizmo := Gizmo.new()
var dock := VBoxContainer.new()
var graph := GraphEdit.new()
var preview := preload("res://addons/gamma_ray/route_map.gd").new()
var probe := Button.new()
var job := -1
var notice := Label.new()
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
    var caption := "Gamma-Ray Editor"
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
    wordmark.text = "GAMMA-RAY"
    wordmark.add_theme_font_size_override("font_size",24)
    wordmark.add_theme_color_override("font_color",Color("ff812b"))
    wordmark.add_theme_font_override("font",EditorInterface.get_editor_theme().get_font("bold","EditorFonts"))
    header.add_child(wordmark)
    var section := Label.new()
    section.text = "   /   A-Life"
    section.add_theme_font_size_override("font_size",18)
    section.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    header.add_child(section)
    var view := Button.new()
    view.text = "К сцене 3D"
    view.pressed.connect(func():
        if is_instance_valid(zone):
            EditorInterface.get_selection().clear()
            EditorInterface.get_selection().add_node(zone)
        EditorInterface.set_main_screen_editor("3D"))
    header.add_child(view)
    dock.add_child(header)

func start_workspace():
    for side in ["margin_left","margin_right","margin_top","margin_bottom"]:
        workspace.add_theme_constant_override(side,12)
    dock.add_theme_constant_override("separation",10)
    workspace.add_child(dock)
    screen.title = "Gamma-Ray"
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
        window_caption = ""
        identity()
    if launch_frames==25 and graph.size.x>0:
        graph.get_node("Inside").position_offset = Vector2(graph.size.x*0.22-55, maxf(62,graph.size.y*0.5-38))
        graph.get_node("Speed").position_offset = Vector2(graph.size.x*0.66-45, maxf(62,graph.size.y*0.5-38))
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

func _enter_tree():
    add_node_3d_gizmo_plugin(gizmo)
    dock.name = "Gamma-Ray"
    brand_header()
    var bar := HBoxContainer.new()
    dock.add_child(bar)
    title.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    bar.add_child(title)
    var open := Button.new()
    open.text = "Открыть маршрут"
    open.pressed.connect(func(): EditorInterface.open_scene_from_path(Rules.SCENE))
    bar.add_child(open)
    var button := Button.new()
    button.text = "Экспорт в Gamma-Ray"
    button.pressed.connect(publish)
    bar.add_child(button)
    probe.text = "Проверить в R4"
    probe.tooltip_text = "Короткий запуск с локальными данными ЗП и проверка 24 патрульных"
    probe.pressed.connect(launch_probe)
    probe.visible = OS.get_name()=="Windows"
    bar.add_child(probe)
    var content := VSplitContainer.new()
    content.size_flags_vertical = Control.SIZE_EXPAND_FILL
    dock.add_child(content)
    content.add_child(preview)
    graph.custom_minimum_size = Vector2(545,210)
    graph.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    graph.size_flags_vertical = Control.SIZE_EXPAND_FILL
    graph.show_grid = true
    notice.text = "Свяжите условие и действие. Правой кнопкой можно удалить связь."
    notice.add_theme_color_override("font_color",Color("acbbc5"))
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
    dock.add_child(notice)
    start_workspace()
    folder = ProjectSettings.globalize_path(Rules.OUTPUT).simplify_path()
    DirAccess.make_dir_recursive_absolute(folder)
    channel = str(OS.get_process_id())
    refresh()
    set_process(true)

func _exit_tree():
    set_process(false)
    if FileAccess.get_file_as_string(folder.path_join("editor.pid")).strip_edges()==channel:
        DirAccess.remove_absolute(folder.path_join("editor.pid"))
    remove_node_3d_gizmo_plugin(gizmo)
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
        preview.update_preview(Rules.inspect_scene(current),folder)

func edit(key: String, value: Variant):
    if updating or not is_instance_valid(zone) or zone.get(key)==value:
        return
    var undo := get_undo_redo()
    undo.create_action("Gamma-Ray · " + zone.area_id, UndoRedo.MERGE_DISABLE, zone)
    undo.add_do_property(zone,key,value)
    undo.add_undo_property(zone,key,zone.get(key))
    undo.commit_action()
    notice.text = "Сохраните сцену и экспортируйте правила для игры."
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
    notice.text = "Пакет записан в " + result.output if result.ok else result.error

func launch_probe():
    if job>0:
        return
    var packet := Rules.export_scene(EditorInterface.get_edited_scene_root())
    if not packet.ok:
        notice.text = packet.error
        return
    var script := ProjectSettings.globalize_path("res://../tools/play.ps1").simplify_path()
    job = OS.create_process("pwsh.exe",["-NoProfile","-NonInteractive","-WindowStyle","Hidden","-File",script,"-GodotCheck"])
    probe.disabled = job>0
    notice.text = "R4 · проверка патрулей…" if job>0 else "Не удалось запустить PowerShell 7"

func _process(delta: float):
    on_workspace_frame()
    interval += delta
    if interval<0.15:
        return
    interval = 0
    identity()
    if job>0 and not OS.is_process_running(job):
        var complete := OS.get_process_exit_code(job)==0
        notice.text = "R4 · проверка завершена" if complete else "Ошибка R4 · проверьте .build/yanov/mfs_userdata/logs"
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
    if query.get("op")=="open":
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
        if result.ok and query.get("op")=="set":
            result.saved = false
            notice.text = "MCP · изменение можно отменить через Ctrl+Z"
    result.mode = "editor"
    var target := folder.path_join("out-" + filename.trim_prefix("in-"))
    var writer := FileAccess.open(target+".tmp", FileAccess.WRITE)
    if writer:
        writer.store_string(JSON.stringify(result))
        writer.close()
        DirAccess.rename_absolute(target+".tmp",target)

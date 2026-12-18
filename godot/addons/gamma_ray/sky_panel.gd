@tool
extends "res://addons/gamma_core/fields.gd"
const Log = preload("res://addons/gamma_ray/editor_log.gd")
var counters := {}
var preset: OptionButton
var picture: TextureRect
var capture: Button
var play: Button
var r4 := CheckBox.new()
var undo: EditorUndoRedoManager
var job := -1
var walk := -1
var submitted := {}
var rendered := ""
var ready_ui := false

var content: HBoxContainer

func _ready():
    field_changed.connect(func(key: String,value: int): change({key:value}))
    size_flags_vertical = Control.SIZE_EXPAND_FILL
    add_theme_constant_override("separation",12)
    if not Model.initialize():
        r4.free()
        Log.write("Для модуля GammaRuntime запустите tools/godot.ps1 и откройте редактор заново.")
        return
    group = OptionButton.new()
    preset = OptionButton.new()
    panel = VBoxContainer.new()
    picture = TextureRect.new()
    var toolbar := HBoxContainer.new()
    toolbar.add_theme_constant_override("separation",8)
    for name in Model.PRESETS:
        preset.add_item(name)
    preset.select(4)
    toolbar.add_child(preset)
    button(toolbar,"Применить пресет",func(): change({},preset.selected))
    button(toolbar,"Из демки",load_demo)
    var gap := Control.new()
    gap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    toolbar.add_child(gap)
    button(toolbar,"Экспорт",publish)
    capture = button(toolbar,"Снять кадр",func(): launch(false))
    play = button(toolbar,"Запустить",func(): launch(true))
    play.icon = EditorInterface.get_editor_theme().get_icon("Play","EditorIcons")
    add_child(toolbar)
    content = HBoxContainer.new()
    content.size_flags_vertical = Control.SIZE_EXPAND_FILL
    content.add_theme_constant_override("separation",16)
    add_child(content)
    var side := VBoxContainer.new()
    side.custom_minimum_size.x = 391
    side.add_theme_constant_override("separation",10)
    content.add_child(side)
    for item in GROUPS:
        group.add_item(item[0])
    group.select(1)
    group.item_selected.connect(build_fields)
    side.add_child(group)
    var scroll := ScrollContainer.new()
    scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
    scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
    side.add_child(scroll)
    panel.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    scroll.add_child(panel)
    var aside := VBoxContainer.new()
    aside.add_theme_constant_override("separation",10)
    aside.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    content.add_child(aside)
    var holder := ColorRect.new()
    holder.color = Color("11191e")
    holder.size_flags_vertical = Control.SIZE_EXPAND_FILL
    aside.add_child(holder)
    picture.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
    picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
    holder.add_child(picture)
    picture.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
    r4.text = "Передавать погоду в R4"
    r4.toggled.connect(func(enabled):
        if not info.is_empty():
            var cmd := {"op":"set_environment","revision":info.revision,"changes":{},"r4":enabled}
            var result := Model.perform(EditorInterface.get_edited_scene_root(),cmd,undo)
            if not result.ok:
                Log.write(result.error)
            refresh())
    side.add_child(r4)
    ready_ui = true
    refresh()
    build_fields(group.selected)

func refresh():
    if not ready_ui:
        return
    var root := EditorInterface.get_edited_scene_root()
    var route := root!=null and root.scene_file_path=="res://worlds/yanov.tscn"
    capture.visible = route
    play.visible = route
    r4.visible = route
    var state := Model.inspect(root)
    if not state.ok:
        Log.write(state.error)
        info = {}
        return
    if info.get("revision","")!=state.revision:
        info = state
        sync()
        picture.visible = rendered==info.revision
        if walk>0 and OS.is_process_running(walk):
            var exported := Model.publish(info)
            Log.write("Окружение обновлено. Для изменения графики перезапустите прогулку." if exported.ok else exported.error)

func sync():
    if not info.is_empty():
        r4.set_pressed_no_signal(info.r4)
    super.sync()

func change(changes: Dictionary, which := -1):
    if info.is_empty():
        return
    var cmd := {"op":"set_environment","revision":info.revision,"changes":changes}
    if which>=0:
        cmd.preset = which
    var result := Model.perform(EditorInterface.get_edited_scene_root(),cmd,undo)
    refresh()
    if not result.ok:
        Log.write(result.error)
    sync()

func load_demo():
    var result := Model.read_weather(ProjectSettings.globalize_path("res://../out/Gamma-Ray-Marsh/environment.grw").simplify_path())
    if result.ok:
        change(result.changes)
    else:
        Log.write(result.error)

func publish():
    refresh()
    if info.is_empty():
        return
    var result := Model.publish(info)
    Log.write("Экспортировано в .build/godot-bridge/horizon/live" if result.ok else result.error)

func launch(interactive: bool):
    refresh()
    if info.is_empty() or job>0 or walk>0 or not capture.visible:
        return
    var exe := ProjectSettings.globalize_path(preload("res://addons/gamma_ray/environment.gd").DEMO).simplify_path()
    if not FileAccess.file_exists(exe):
        Log.write("Подготовьте Топь и запустите tools/marsh-demo.ps1 -Studio")
        return
    var result := Model.publish(info,"live" if interactive else "shot")
    if not result.ok:
        Log.write(result.error)
        return
    var geometry := preload("res://addons/gamma_ray/placements.gd").export_to(result.directory)
    if not geometry.ok:
        Log.write(geometry.error)
        return
    result.transforms = geometry.count
    var pid := OS.create_process(exe,["--studio-play" if interactive else "--studio-shot",result.directory])
    if pid<=0:
        Log.write("Ошибка запуска Horizon")
        return
    if interactive:
        walk = pid
        Log.write("Horizon · прогулка. Параметры окружения обновляются автоматически.")
    else:
        job = pid
        capture.text = "Съёмка…"
        submitted = result
    capture.disabled = true
    play.disabled = true

func poll():
    if walk>0 and not OS.is_process_running(walk):
        Log.write("Прогулка завершена" if OS.get_process_exit_code(walk)==0 else "Ошибка Horizon. Проверьте horizon-error.log")
        walk = -1
        capture.disabled = false
        play.disabled = false
    if job<=0:
        return
    if OS.is_process_running(job):
        return
    var pid := job
    job = -1
    capture.text = "Снять кадр"
    capture.disabled = false
    play.disabled = false
    if OS.get_process_exit_code(pid)!=0:
        Log.write("Ошибка Horizon. Проверьте horizon-error.log")
        return
    show_frame(submitted)

func show_frame(request: Dictionary):
    var folder: String = request.directory
    var result = JSON.parse_string(FileAccess.get_file_as_string(folder.path_join("render.json")))
    var image := Image.new()
    if not result is Dictionary or not result.get("weather") is Array or result.weather.size()!=96:
        Log.write("Нет отчёта Horizon")
        return
    if result.get("transforms",-1)!=request.transforms:
        Log.write("GRX1 placement count mismatch")
        return
    for i in 96:
        if result.weather[i]!=request.values[Model.schema.weather[i][0]]:
            Log.write("Профиль кадра отличается от запроса")
            return
    if not result.get("video") is Array or result.video.size()!=17:
        Log.write("Неизвестная версия настроек Horizon")
        return
    for i in 17:
        var key: String = Model.schema.video[i][0]
        if key!="Fullscreen" and result.video[i]!=request.values[key]:
            Log.write("Настройки графики изменились во время съёмки")
            return
    if image.load_bmp_from_buffer(FileAccess.get_file_as_bytes(folder.path_join("frame.bmp")))!=OK:
        Log.write("Не удалось прочитать кадр Horizon")
        return
    picture.texture = ImageTexture.create_from_image(image)
    rendered = request.revision
    picture.visible = rendered==info.get("revision","")
    counters = result
    Log.write(JSON.stringify(result))
    if request.values.Shadows==2 and not result.traced:
        Log.write("DXR недоступен. Кадр снят в растровом режиме.")

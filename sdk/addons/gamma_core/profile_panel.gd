@tool
extends "res://addons/gamma_core/fields.gd"

const Profile = preload("res://addons/gamma_core/environment_preset.gd")
const Component = preload("res://addons/gamma_core/environment_node.gd")
var target: Object
var history: EditorUndoRedoManager
var presets: OptionButton
var apply: Button
var actions: MenuButton
var elapsed := 0.0
enum { IMPORT, EXPORT, RESOURCE, PROJECT, INHERIT }

func _ready():
    if not Model.initialize():
        log_error("GammaRuntime unavailable")
        return
    compact = true
    name = "GammaProfile"
    add_theme_constant_override("separation",6)
    var row := HBoxContainer.new()
    add_child(row)
    var heading := Label.new()
    heading.text = "Gamma Ray Engine"
    heading.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    row.add_child(heading)
    actions = MenuButton.new()
    actions.text = "Пресеты"
    row.add_child(actions)
    var menu := actions.get_popup()
    menu.add_item("Импорт JSON…",IMPORT)
    menu.add_item("Экспорт JSON…",EXPORT)
    menu.add_separator()
    menu.add_item("Сохранить ресурс…",RESOURCE)
    if target is Component:
        menu.add_item("Задать для проекта…",PROJECT)
        menu.add_item("Сбросить локальные правки",INHERIT)
    menu.id_pressed.connect(choose)
    var line := HBoxContainer.new()
    add_child(line)
    presets = OptionButton.new()
    presets.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    for item in Model.PRESETS:
        presets.add_item(item)
    presets.select(4)
    line.add_child(presets)
    apply = button(line,"Применить",func(): change({},presets.selected))
    presets.item_selected.connect(func(_i: int): apply.disabled = false)
    group = OptionButton.new()
    for item in GROUPS:
        group.add_item(item[0])
    group.item_selected.connect(build_fields)
    add_child(group)
    panel = VBoxContainer.new()
    add_child(panel)
    field_changed.connect(func(key: String,value: int): change({key:value}))
    refresh()
    build_fields(0)
    add_child(HSeparator.new())

func _process(delta: float):
    elapsed += delta
    if elapsed>0.18 and is_visible_in_tree() and panel:
        elapsed = 0
        refresh()

func refresh():
    if not is_instance_valid(target):
        return
    var values: Dictionary
    if target is Profile:
        values = Model.profile_values(target)
    elif target.preset:
        values = Model.profile_values(target.preset)
    else:
        values = Model.inherited(target.owner if target.owner else target)
    if not Model.validate(values).is_empty():
        info = {}
        return
    if info.get("values")!=values:
        info = {"values":values.duplicate()}
        var selected := -1
        for id in Model.PRESETS.size():
            if Model.schema.weather.all(func(row): return values[row[0]]==int(row[3+id])):
                selected = id
                break
        presets.select(selected)
        apply.disabled = selected<0
        if selected<0:
            presets.text = "Выбрать пресет"
        sync()

func change(changes: Dictionary, preset := -1):
    refresh()
    if info.is_empty():
        return
    var command := {"changes":changes}
    if preset>=0:
        command.preset = preset
    var result := Model.edit_values(info.values,command)
    if not result.ok:
        log_error(result.error)
        return
    if info.values!=result.values:
        assign_values(result.values)
    sync()

func assign_values(values: Dictionary):
    if not is_instance_valid(target):
        return
    var property := "parameters" if target is Profile else "preset"
    var next: Variant = values if target is Profile else (null if values.is_empty() else Model.make_profile(values))
    history.create_action("Gamma Ray · пресет",UndoRedo.MERGE_DISABLE,target)
    history.add_do_property(target,property,next)
    history.add_undo_property(target,property,target.get(property))
    history.commit_action()
    refresh()

func choose(action: int):
    if action==INHERIT:
        assign_values({})
        return
    var dialog := EditorFileDialog.new()
    var json := action==IMPORT or action==EXPORT
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM if json else EditorFileDialog.ACCESS_RESOURCES
    dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_FILE if action==IMPORT else EditorFileDialog.FILE_MODE_SAVE_FILE
    dialog.add_filter("*.json" if json else "*.tres","Gamma Ray Engine")
    if action!=IMPORT:
        dialog.current_file = "environment.json" if json else "environment.tres"
    dialog.title = actions.get_popup().get_item_text(actions.get_popup().get_item_index(action))
    add_child(dialog)
    dialog.file_selected.connect(func(path: String):
        var error := transfer(action,path)
        if error!=OK:
            log_error("Gamma-Ray · %s · %s"%[path,error_string(error)])
        dialog.queue_free())
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func transfer(action: int, path: String) -> Error:
    if not is_instance_valid(target):
        return ERR_UNAVAILABLE
    if action==IMPORT:
        var received := Model.import_preset(path)
        if not received.ok:
            log_error(received.error)
            return ERR_INVALID_DATA
        assign_values(received.values)
        return OK
    refresh()
    if info.is_empty():
        return ERR_INVALID_DATA
    if action==EXPORT:
        return Model.export_preset(path,info.values)
    if action not in [RESOURCE,PROJECT] or not path.begins_with("res://") or path.get_extension()!="tres":
        return ERR_INVALID_PARAMETER
    var saved := Model.make_profile(info.values)
    var error := ResourceSaver.save(saved,path)
    if error!=OK:
        return error
    EditorInterface.get_resource_filesystem().update_file(path)
    if ResourceLoader.has_cached(path):
        ResourceLoader.load(path,"",ResourceLoader.CACHE_MODE_REPLACE)
    if action==PROJECT:
        var previous = ProjectSettings.get_setting(Model.PROJECT,"")
        ProjectSettings.set_setting(Model.PROJECT,path)
        error = ProjectSettings.save()
        if error!=OK:
            ProjectSettings.set_setting(Model.PROJECT,previous)
    return error

func log_error(message: String):
    var path := "user://gamma-editor.log"
    var output := FileAccess.open(path,FileAccess.READ_WRITE if FileAccess.file_exists(path) else FileAccess.WRITE)
    if output:
        output.seek_end()
        output.store_line(Time.get_datetime_string_from_system()+"  "+message)
        output.close()

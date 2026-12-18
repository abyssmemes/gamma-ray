@tool
extends EditorInspectorPlugin

const Blueprints = preload("res://addons/gamma_core/blueprint_factory.gd")
const Stream = preload("res://addons/gamma_core/terrain_stream.gd")
const Area = preload("res://addons/gamma_core/patrol_area.gd")
const World = preload("res://addons/gamma_core/horizon_world.gd")
signal bake_requested(world: Node3D)
signal export_requested
const Component = preload("res://addons/gamma_core/environment_node.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
const Form = preload("res://addons/gamma_core/profile_panel.gd")
var history: EditorUndoRedoManager

func _can_handle(object: Object) -> bool:
    return object.get_script()==Blueprints.Skeletal or object.get_script()==Blueprints.Weapon or object.get_script()==Blueprints.Player or object.get_script()==Blueprints.Bag or object.get_script()==Blueprints.Routes or object.get_script()==Blueprints.R4 or object is Stream or object is Component or object is Profile or object is World or object is Area

func _graph_button(host: Node, label: String, title: String):
    var button := Button.new()
    button.text = label
    button.icon = EditorInterface.get_editor_theme().get_icon("GraphEdit","EditorIcons")
    button.pressed.connect(Blueprints.choose_file.bind(host,title,history))
    add_custom_control(button)

func _parse_begin(object: Object):
    if object.get_script()==Blueprints.Skeletal:
        var save:=Button.new()
        save.text="Сохранить модель как сцену…"
        save.pressed.connect(_save_model.bind(object))
        add_custom_control(save)
        if Blueprints.language():
            _graph_button(object,"Блюпринт анимации…","Gamma Animation")
        return
    if object.get_script()==Blueprints.Weapon:
        if Blueprints.language():
            _graph_button(object,"Блюпринт оружия…","Gamma Weapon")
        return
    if object.get_script()==Blueprints.Player:
        if Blueprints.language():
            _graph_button(object,"Блюпринт персонажа…","Gamma Player")
        return
    if object.get_script()==Blueprints.Bag:
        if Blueprints.language():
            _graph_button(object,"Блюпринт инвентаря…","Gamma Inventory")
        return
    if object.get_script()==Blueprints.Routes:
        if Blueprints.language():
            _graph_button(object,"Блюпринт маршрута A-Life…","Gamma Routes")
        return
    if object.get_script()==Blueprints.R4:
        if Blueprints.language():
            _graph_button(object,"Блюпринт симуляции…","Gamma Simulation")
            _graph_button(object,"Блюпринт физики предметов…","Gamma Dynamics")
            _graph_button(object,"Блюпринт оптики…","Gamma Optics")
            _graph_button(object,"Блюпринт дыма и пыли…","Gamma Air")
            _graph_button(object,"Блюпринт встречи…","Gamma Stalker")
            _graph_button(object,"Блюпринт диалога…","Gamma Dialogue")
            _graph_button(object,"Блюпринт отряда…","Gamma Rangers")
            _graph_button(object,"Блюпринт предмета…","Gamma R4")
            _graph_button(object,"Блюпринт блокпоста…","Gamma Outpost")
        return
    if object is Component and Blueprints.language():
        _graph_button(object,"Блюпринт погоды…","Gamma Atmosphere")
        _graph_button(object,"Блюпринт блокпоста…","Gamma Outpost")
    if object is Stream:
        var pick := Button.new()
        pick.text = "Настроить по региону Terrain3D…"
        pick.pressed.connect(func(): choose_region(object,pick))
        add_custom_control(pick)
        return
    if object is Area:
        var fit := Button.new()
        fit.text = "По границам региона"
        fit.pressed.connect(func(): fit_region(object))
        add_custom_control(fit)
        var save := Button.new()
        save.text = "Экспорт правил патруля…"
        save.pressed.connect(func(): export_requested.emit())
        add_custom_control(save)
        return
    if object is World:
        var bake := Button.new()
        bake.text = "Собрать рельеф Terrain3D…"
        bake.pressed.connect(func(): bake_requested.emit(object))
        add_custom_control(bake)
        return
    var form := Form.new()
    form.target = object
    form.history = history
    add_custom_control(form)

func choose_region(stream: Stream, parent: Button):
    var dialog := EditorFileDialog.new()
    dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_FILE
    dialog.access = EditorFileDialog.ACCESS_RESOURCES
    dialog.title = "Выберите регион Terrain3D"
    dialog.add_filter("terrain3d*.res","Terrain3D")
    parent.add_child(dialog)
    dialog.file_selected.connect(func(path: String):
        dialog.queue_free()
        if not is_instance_valid(stream):
            return
        var values := stream.source_settings(path)
        if values.is_empty():
            push_error("Expected Terrain3D region")
            return
        history.create_action("Gamma Ray · каталог регионов",UndoRedo.MERGE_DISABLE,stream)
        for prop in values:
            history.add_do_property(stream,prop,values[prop])
            history.add_undo_property(stream,prop,stream.get(prop))
        history.commit_action())
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func fit_region(area: Node3D):
    var box: Dictionary = area.region_box()
    if box.is_empty():
        return
    history.create_action("Gamma Ray · регион патруля",UndoRedo.MERGE_DISABLE,area)
    history.add_do_property(area,"global_position",box.position)
    history.add_do_property(area,"size_m",box.size)
    history.add_undo_property(area,"global_position",area.global_position)
    history.add_undo_property(area,"size_m",area.size_m)
    history.commit_action()

func _save_model(model:Node):
    var packed:PackedScene=model.pack_model()
    if not packed:
        push_warning("Load a model before saving its scene.")
        return
    var dialog:=EditorFileDialog.new()
    dialog.access=EditorFileDialog.ACCESS_RESOURCES
    dialog.file_mode=EditorFileDialog.FILE_MODE_SAVE_FILE
    dialog.title="Сохранить модель как сцену"
    dialog.add_filter("*.scn","PackedScene")
    dialog.current_dir="res://"
    dialog.current_file=model.name.to_snake_case()+".scn"
    EditorInterface.get_base_control().add_child(dialog)
    dialog.canceled.connect(dialog.queue_free)
    dialog.file_selected.connect(func(path:String):
        dialog.queue_free()
        if not path.ends_with(".scn") or ResourceSaver.save(packed,path,ResourceSaver.FLAG_COMPRESS)!=OK:
            push_error("Cannot save the model scene.")
            return
        EditorInterface.get_resource_filesystem().update_file(path))
    dialog.popup_file_dialog()

@tool
extends EditorInspectorPlugin

const Area = preload("res://addons/gamma_core/patrol_area.gd")
const World = preload("res://addons/gamma_core/horizon_world.gd")
signal bake_requested(world: Node3D)
signal export_requested
const Component = preload("res://addons/gamma_core/environment_node.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
const Form = preload("res://addons/gamma_core/profile_panel.gd")
var history: EditorUndoRedoManager

func _can_handle(object: Object) -> bool:
    return object is Component or object is Profile or object is World or object is Area

func _parse_begin(object: Object):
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

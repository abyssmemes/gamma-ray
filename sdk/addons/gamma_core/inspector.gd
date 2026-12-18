@tool
extends EditorInspectorPlugin

const Component = preload("res://addons/gamma_core/environment_node.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
const Form = preload("res://addons/gamma_core/profile_panel.gd")
var history: EditorUndoRedoManager

func _can_handle(object: Object) -> bool:
    return object is Component or object is Profile

func _parse_begin(object: Object):
    var form := Form.new()
    form.target = object
    form.history = history
    add_custom_control(form)

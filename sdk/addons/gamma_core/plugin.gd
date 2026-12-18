@tool
extends EditorPlugin

const Model = preload("res://addons/gamma_core/environment.gd")
const Component = preload("res://addons/gamma_core/environment_node.gd")
var inspector := preload("res://addons/gamma_core/inspector.gd").new()
var add := Button.new()
var shading: RefCounted
var sdk := false
var interval := 0.0
var caption := ""

func _enter_tree():
    sdk = ProjectSettings.get_setting("application/config/name")=="Gamma-Ray SDK"
    if not ProjectSettings.has_setting(Model.PROJECT):
        ProjectSettings.set_setting(Model.PROJECT,"")
    ProjectSettings.set_initial_value(Model.PROJECT,"")
    ProjectSettings.add_property_info({"name":Model.PROJECT,"type":TYPE_STRING,"hint":PROPERTY_HINT_FILE,"hint_string":"*.tres"})
    if not ProjectSettings.get_setting("gamma_ray/editor/custom_viewport",false):
        shading = preload("res://addons/gamma_core/viewport.gd").new()
        shading.setup()
        add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
    inspector.history = get_undo_redo()
    add_inspector_plugin(inspector)
    add.text = "Окружение"
    add.flat = true
    add.icon = EditorInterface.get_editor_theme().get_icon("WorldEnvironment","EditorIcons")
    add.pressed.connect(add_environment)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,add)
    if sdk and DisplayServer.get_name()!="headless":
        DisplayServer.set_native_icon(ProjectSettings.globalize_path("res://branding/gamma-ray.ico"))
    set_process(true)

func _exit_tree():
    set_process(false)
    if shading:
        shading.stop()
        remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
        shading.menu.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,add)
    add.queue_free()
    remove_inspector_plugin(inspector)

func _process(delta: float):
    if shading and DisplayServer.get_name()!="headless":
        shading.tick(EditorInterface.get_edited_scene_root(),shading.menu.get_parent().is_visible_in_tree())
    interval -= delta
    if interval>0:
        return
    interval = 0.3
    var root := EditorInterface.get_edited_scene_root()
    add.disabled = not root is Node3D
    if sdk and DisplayServer.get_name()!="headless":
        var name_text := "Gamma-Ray SDK"
        if root:
            name_text += "   /   "+(root.name if root.scene_file_path.is_empty() else root.scene_file_path.get_file())
            if EditorInterface.get_unsaved_scenes().has(root.scene_file_path):
                name_text += " *"
        if caption!=name_text:
            DisplayServer.window_set_title(name_text)
            caption = name_text

func add_environment():
    var root := EditorInterface.get_edited_scene_root()
    if not root is Node3D:
        return
    var node := Model.component(root)
    if not node:
        node = Component.new()
        node.name = "GammaEnvironment"
        var history := get_undo_redo()
        history.create_action("Добавить окружение Gamma-Ray",UndoRedo.MERGE_DISABLE,root)
        history.add_do_method(root,"add_child",node,true)
        history.add_do_property(node,"owner",root)
        history.add_do_reference(node)
        history.add_undo_method(root,"remove_child",node)
        history.commit_action()
    var selection := EditorInterface.get_selection()
    selection.clear()
    selection.add_node(node)
    EditorInterface.inspect_object(node)

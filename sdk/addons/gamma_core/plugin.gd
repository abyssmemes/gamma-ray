@tool
extends EditorPlugin

const Model = preload("res://addons/gamma_core/environment.gd")
const Component = preload("res://addons/gamma_core/environment_node.gd")
var player_export := preload("res://addons/gamma_core/player_export.gd").new()
var inspector := preload("res://addons/gamma_core/inspector.gd").new()
var gizmo := preload("res://addons/gamma_core/patrol_gizmo.gd").new()
var add := Button.new()
var baker := preload("res://addons/gamma_core/terrain_baker.gd").new()
var shading: RefCounted
var sdk := false
var interval := 0.0
var caption := ""
var launcher := ""
const NEW_PROJECT := "Новый проект Gamma Ray…"
const OPEN_PROJECT := "Открыть проект Gamma Ray…"

func _enter_tree():
    add_export_plugin(player_export)
    sdk = not ProjectSettings.get_setting("gamma_ray/editor/custom_viewport",false)
    if not ProjectSettings.has_setting(Model.PROJECT):
        ProjectSettings.set_setting(Model.PROJECT,"")
    ProjectSettings.set_initial_value(Model.PROJECT,"")
    ProjectSettings.add_property_info({"name":Model.PROJECT,"type":TYPE_STRING,"hint":PROPERTY_HINT_FILE,"hint_string":"*.tres"})
    if not ProjectSettings.get_setting("gamma_ray/editor/custom_viewport",false):
        shading = preload("res://addons/gamma_core/viewport.gd").new()
        shading.setup()
        add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
        add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.camera_menu)
    inspector.history = get_undo_redo()
    inspector.bake_requested.connect(select_terrain)
    inspector.export_requested.connect(export_patrol)
    add_node_3d_gizmo_plugin(gizmo)
    add_inspector_plugin(inspector)
    add.text = "Окружение"
    add.flat = true
    add.icon = EditorInterface.get_editor_theme().get_icon("WorldEnvironment","EditorIcons")
    add.pressed.connect(add_environment)
    add_control_to_container(CONTAINER_SPATIAL_EDITOR_MENU,add)
    if sdk and DisplayServer.get_name()!="headless":
        DisplayServer.set_native_icon(ProjectSettings.globalize_path("res://branding/gamma-ray.ico"))
    if DisplayServer.get_name()!="headless":
        var exe := OS.get_executable_path().get_base_dir().path_join("../Gamma Ray Editor.exe").simplify_path()
        if FileAccess.file_exists(exe):
            launcher = exe
            add_tool_menu_item(NEW_PROJECT,choose_project.bind(true))
            add_tool_menu_item(OPEN_PROJECT,choose_project.bind(false))
    set_process(true)

func _exit_tree():
    remove_export_plugin(player_export)
    set_process(false)
    if not launcher.is_empty():
        remove_tool_menu_item(NEW_PROJECT)
        remove_tool_menu_item(OPEN_PROJECT)
    baker.close()
    if shading:
        shading.stop()
        remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.menu)
        remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,shading.camera_menu)
        shading.camera_menu.queue_free()
        shading.menu.queue_free()
    remove_control_from_container(CONTAINER_SPATIAL_EDITOR_MENU,add)
    add.queue_free()
    remove_node_3d_gizmo_plugin(gizmo)
    remove_inspector_plugin(inspector)

func _process(delta: float):
    if shading and DisplayServer.get_name()!="headless":
        shading.tick(EditorInterface.get_edited_scene_root(),shading.menu.get_parent().is_visible_in_tree())
    if baker.worker.is_started() and not baker.worker.is_alive():
        finish_bake()
    interval -= delta
    if interval>0:
        return
    interval = 0.3
    var root := EditorInterface.get_edited_scene_root()
    add.disabled = not root is Node3D
    if sdk and DisplayServer.get_name()!="headless":
        var name_text := "Gamma Ray Editor"
        if root:
            name_text += "   /   "+(root.name if root.scene_file_path.is_empty() else root.scene_file_path.get_file())
            if EditorInterface.get_unsaved_scenes().has(root.scene_file_path):
                name_text += " *"
        if caption!=name_text:
            DisplayServer.window_set_title(name_text)
            caption = name_text

func choose_project(create: bool):
    var dialog := EditorFileDialog.new()
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
    dialog.file_mode = EditorFileDialog.FILE_MODE_OPEN_DIR if create else EditorFileDialog.FILE_MODE_OPEN_FILE
    dialog.title = "Выберите пустую папку проекта" if create else "Открыть проект Gamma Ray"
    if not create:
        dialog.add_filter("project.godot","Gamma Ray Engine")
    add_child(dialog)
    dialog.current_dir = launcher.get_base_dir().path_join("Projects")
    var choose := func(path: String):
        OS.create_process(launcher,PackedStringArray(["--new" if create else "--project",path]))
        dialog.queue_free()
    dialog.dir_selected.connect(choose)
    dialog.file_selected.connect(choose)
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func export_patrol():
    var root := EditorInterface.get_edited_scene_root() as Node3D
    if not root:
        return
    var frame := root.get_node_or_null("Survey") as Node3D
    var result := preload("res://addons/gamma_core/patrol_blueprint.gd").compile(root,frame if frame else root)
    if not result.ok:
        baker.log_message(result.error)
        return
    var dialog := EditorFileDialog.new()
    dialog.file_mode = EditorFileDialog.FILE_MODE_SAVE_FILE
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
    dialog.add_filter("*.grbp","Gamma Ray Engine")
    dialog.current_file = "patrol.grbp"
    dialog.title = "Сохранить правила патруля"
    add_child(dialog)
    dialog.file_selected.connect(func(path: String):
        var tmp := path+"."+str(OS.get_process_id())+".tmp"
        var file := FileAccess.open(tmp,FileAccess.WRITE)
        if file:
            file.store_string(result.code)
            file.flush()
            var error := file.get_error()
            file.close()
            if error!=OK or DirAccess.rename_absolute(tmp,path)!=OK:
                DirAccess.remove_absolute(tmp)
                baker.log_message("Failed to publish GRBP1")
        else:
            baker.log_message("Failed to open GRBP1")
        dialog.queue_free())
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func select_terrain(world: Node3D):
    if baker.worker.is_started():
        return
    if not world.terrain_source or not world.terrain_source.is_class("Terrain3D"):
        baker.log_message("Assign a Terrain3D node to Terrain Source")
        return
    var dialog := EditorFileDialog.new()
    dialog.file_mode = EditorFileDialog.FILE_MODE_SAVE_FILE
    dialog.access = EditorFileDialog.ACCESS_FILESYSTEM
    dialog.add_filter("*.grh","Gamma Ray Engine")
    dialog.current_file = "terrain.grh"
    dialog.title = "Сохранить рельеф"
    add_child(dialog)
    dialog.file_selected.connect(func(path: String):
        if is_instance_valid(world) and world.is_inside_tree():
            var error := baker.begin(world,world.terrain_source,path)
            if error!=OK:
                baker.log_message(error_string(error))
        dialog.queue_free())
    dialog.canceled.connect(dialog.queue_free)
    dialog.popup_file_dialog()

func finish_bake():
    var result = baker.worker.wait_to_finish()
    baker.log_message(JSON.stringify(result))
    var world := baker.target
    baker.target = null
    if not result is Dictionary or result.has("error") or not is_instance_valid(world) or not world.is_inside_tree():
        return
    if world.terrain!=baker.path or world.generated_geometry!=result.instances.path:
        var history := get_undo_redo()
        history.create_action("Gamma Ray · рельеф",UndoRedo.MERGE_DISABLE,world)
        history.add_do_property(world,"terrain",baker.path)
        history.add_undo_property(world,"terrain",world.terrain)
        history.add_do_property(world,"generated_geometry",result.instances.path)
        history.add_undo_property(world,"generated_geometry",world.generated_geometry)
        history.commit_action()

func add_environment():
    var root := EditorInterface.get_edited_scene_root()
    if not root is Node3D:
        return
    var node := Model.component(root)
    if not node:
        node = Component.new()
        node.name = "GammaEnvironment"
        var history := get_undo_redo()
        history.create_action("Добавить окружение Gamma Ray",UndoRedo.MERGE_DISABLE,root)
        history.add_do_method(root,"add_child",node,true)
        history.add_do_property(node,"owner",root)
        history.add_do_reference(node)
        history.add_undo_method(root,"remove_child",node)
        history.commit_action()
    var selection := EditorInterface.get_selection()
    selection.clear()
    selection.add_node(node)
    EditorInterface.inspect_object(node)

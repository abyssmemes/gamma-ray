@tool
extends RefCounted

# Use Orchestrator's built-in templates to keep creation from the inspector
# and the native Attach Script dialog on the same graph format.
const Climate = preload("res://addons/gamma_core/environment_node.gd")
const R4 = preload("res://addons/gamma_core/r4_world.gd")
const Spawn = preload("res://addons/gamma_core/r4_spawn.gd")
const Binding = preload("res://addons/gamma_core/r4_object.gd")
const Gameplay = preload("res://addons/gamma_core/r4_gameplay.gd")
const Air = preload("res://addons/gamma_core/r4_air.gd")
const Emitter = preload("res://addons/gamma_core/air_emitter.gd")
const Squad = preload("res://addons/gamma_core/r4_squad.gd")
const Dialogue = preload("res://addons/gamma_core/dialogue.gd")
const Save = preload("res://addons/gamma_core/r4_save.gd")
const Progress = preload("res://addons/gamma_core/progress.gd")
const Skeletal = preload("res://addons/gamma_core/skeletal_model.gd")
const Weapon = preload("res://addons/gamma_core/weapon.gd")
const Player = preload("res://addons/gamma_core/player.gd")
const Bag = preload("res://addons/gamma_core/inventory.gd")
const Routes = preload("res://addons/gamma_core/life_routes.gd")
const Patrol = preload("res://addons/gamma_core/district_patrol.gd")

static func language() -> ScriptLanguage:
    for i in Engine.get_script_language_count():
        var lang := Engine.get_script_language(i)
        if lang.has_method("get_blueprint_templates") and lang.has_method("make_blueprint"):
            return lang
    return null

static func _unique(parent: Node, base: String) -> String:
    var result := base
    var index := 1
    while parent.has_node(NodePath(result)):
        index += 1
        result = base+str(index)
    return result

static func _add(history: EditorUndoRedoManager, parent: Node, node: Node, root: Node):
    history.add_do_method(parent,"add_child",node,true)
    history.add_do_property(node,"owner",root)
    history.add_do_reference(node)
    history.add_undo_method(parent,"remove_child",node)

static func _add_link(history: EditorUndoRedoManager, host: Node, root: Node, anchor: Node, commander: bool):
    var link := Node3D.new()
    link.name = _unique(host,"CommanderLink" if commander else "StalkerLink")
    link.set_script(Binding)
    link.set("source",2 if commander else 1)
    _add(history,host,link,root)
    history.add_do_property(link,"squad" if commander else "marker",anchor)

static func _marker(stalker: bool) -> Node:
    var marker := Marker3D.new()
    marker.set_script(Spawn)
    marker.set("auto_spawn",false)
    marker.set("section","sim_default_stalker_1" if stalker else "bandage")
    marker.set("level_name","zaton")
    marker.position = Vector3(258.04 if stalker else 256.24,20.01,-550.824)
    return marker

static func create(host: Node, title: String, path: String, history: EditorUndoRedoManager) -> Script:
    if not Engine.is_editor_hint() or not is_instance_valid(host) or not host.is_inside_tree() or not history:
        return null
    var root := EditorInterface.get_edited_scene_root()
    if not root or (host!=root and host.owner!=root):
        return null
    if not path.begins_with("res://") or path.simplify_path()!=path or path.get_extension()!="torch" or FileAccess.file_exists(path):
        return null
    var lang := language()
    if not lang:
        return null
    var content := ""
    for t in lang.get_blueprint_templates("Node"):
        if t.name==title:
            content = t.content
            break
    if content.is_empty():
        return null
    var names := {}
    match title:
        "Gamma Outpost","Gamma Atmosphere":
            if host.get_script()==R4 and title=="Gamma Outpost":
                names = {"Progress":"","Trigger":"","Patrol":"","Weather":"","PlayerLink":""}
            elif host.get_script()!=Climate:
                return null
            elif title=="Gamma Outpost":
                content = content.replace('"../Weather"','".."')
                names = {"Progress":"","Trigger":"","Patrol":""}
        "Gamma Animation":
            if host.get_script()!=Skeletal:return null
        "Gamma Weapon":
            if host.get_script()!=Weapon:return null
        "Gamma Player":
            if host.get_script()!=Player:return null
        "Gamma Inventory":
            if host.get_script()!=Bag:return null
        "Gamma Routes":
            if host.get_script()!=Routes:return null
        "Gamma Optics","Gamma Simulation","Gamma Dynamics":
            if host.get_script()!=R4:
                return null
        "Gamma Air":
            if host.get_script()!=R4:
                return null
            names = {"Emitter":""}
        "Gamma Rangers":
            if host.get_script()!=R4:
                return null
            names = {"Rangers":""}
        "Gamma R4","Gamma Stalker","Gamma Dialogue":
            if host.get_script()!=R4:
                return null
            names = {"Stalker":"","Gameplay":""} if title!="Gamma R4" else {"Supply":""}
            if title=="Gamma Dialogue":
                names.Dialogue = ""
        _:
            return null
    var weather: Node
    if names.has("Weather"):
        weather = Climate.Model.component(root)
        if weather and weather.get("r4_world")!=null and weather.get("r4_world")!=host:
            return null
    var conversation_memory: Node
    if names.has("Progress"):
        for sibling in host.get_children():
            if sibling.get_script()==Progress and sibling.get_meta(&"gre_conversation",false) and not sibling.get("patrol"):
                conversation_memory = sibling
                break
    for key in names:
        names[key] = str(host.get_path_to(weather)) if key=="Weather" and weather else _unique(host,key)
        if key=="Progress" and conversation_memory:
            names[key] = str(conversation_memory.name)
        content = content.replace('"../'+key+'"','"../'+names[key]+'"')
    var graph: Script = lang.make_blueprint(content,"Rules","Node")
    if not graph or ResourceSaver.save(graph,path)!=OK:
        return null
    graph = ResourceLoader.load(path,"",ResourceLoader.CACHE_MODE_REPLACE)
    # Non-tool scripts can only instantiate in play mode.
    if not graph or not graph.is_class("OScript"):
        return null
    var logic := Node.new()
    logic.name = _unique(host,title.replace(" ","")+"Rules")
    logic.set_script(graph)
    history.create_action("Добавить "+title,UndoRedo.MERGE_DISABLE,host)
    if title=="Gamma Outpost":
        var area := Area3D.new()
        area.name = names.Trigger
        if host.get_script()==R4:
            if not weather:
                weather = Climate.new()
                weather.name = names.Weather
                _add(history,host,weather,root)
            history.add_do_property(weather,"r4_world",host)
            history.add_undo_property(weather,"r4_world",weather.get("r4_world"))
            var binding := Node3D.new()
            binding.name = names.PlayerLink
            binding.set_script(Binding)
            binding.set("trigger_layer",1<<19)
            area.collision_mask = 1<<19
            area.position = Vector3(255.08,20.65,-547.42)
            _add(history,host,binding,root)
        var collider := CollisionShape3D.new()
        collider.name = "Bounds"
        var box := BoxShape3D.new()
        box.size = Vector3(4,3,4)
        collider.shape = box
        var patrol := Path3D.new()
        patrol.name = names.Patrol
        if host.get_script()==R4:
            patrol.position = area.position-Vector3.UP*0.85
        patrol.curve = Curve3D.new()
        patrol.curve.add_point(Vector3.ZERO)
        patrol.curve.add_point(Vector3(0,0,240))
        patrol.set_script(Patrol)
        patrol.set("gates_m",Vector2(80,160))
        patrol.set("closed",1)
        var progress: Node = conversation_memory
        _add(history,host,patrol,root)
        if not progress:
            progress = Node.new()
            progress.name = names.Progress
            progress.set_script(Progress)
            _add(history,host,progress,root)
        history.add_do_property(progress,"patrol",patrol)
        if conversation_memory:
            history.add_undo_property(progress,"patrol",progress.get("patrol"))
        _add(history,host,area,root)
        _add(history,area,collider,root)
        if host.get_script()==R4:
            var saves := Node.new()
            saves.name = _unique(host,"WorldSave")
            saves.set_script(Save)
            _add(history,host,saves,root)
            history.add_do_property(saves,"progress",progress)
    elif title=="Gamma Air":
        var air: Node
        for sibling in host.get_children():
            if sibling.get_script()==Air:
                air = sibling
                break
        if not air:
            air = Node.new()
            air.name = _unique(host,"Air")
            air.set_script(Air)
            _add(history,host,air,root)
        var emitter := Marker3D.new()
        emitter.name = names.Emitter
        emitter.position = Vector3(255.92,21.35,-547.25)
        emitter.set_script(Emitter)
        _add(history,host,emitter,root)
        history.add_do_property(emitter,"air",air)
    elif title=="Gamma Rangers":
        var squad := Node.new()
        squad.name = names.Rangers
        squad.set_script(Squad)
        squad.set("waypoints",PackedStringArray(["zat_sim_12","zat_sim_13"]))
        squad.set("loop_route",true)
        _add(history,host,squad,root)
        _add_link(history,host,root,squad,true)
    elif title in ["Gamma R4","Gamma Stalker","Gamma Dialogue"]:
        var stalker := title!="Gamma R4"
        if title=="Gamma Dialogue":
            var dialogue := CanvasLayer.new()
            dialogue.name = names.Dialogue
            dialogue.set_script(Dialogue)
            var memory: Node
            for sibling in host.get_children():
                if sibling.get_script()==Progress:
                    memory = sibling
                    break
            if not memory:
                memory = Node.new()
                memory.name = _unique(host,"Progress")
                memory.set_script(Progress)
                memory.set_meta(&"gre_conversation",true)
                _add(history,host,memory,root)
            dialogue.set("character_key",names.Stalker)
            dialogue.set("topic","medkit")
            dialogue.set("follow_up",PackedStringArray(["Аптечка пригодилась?","Передумал насчёт аптечки?"]))
            dialogue.set("trust_changes",PackedInt32Array([1,0]))
            _add(history,host,dialogue,root)
            history.add_do_property(dialogue,"progress",memory)
        var marker := _marker(stalker)
        if title=="Gamma Dialogue":
            marker.position = Vector3(255.4,20.01,-548.4)
        marker.name = names.Stalker if stalker else names.Supply
        _add(history,host,marker,root)
        if stalker:
            _add_link(history,host,root,marker,false)
            var game := Node.new()
            game.name = names.Gameplay
            game.set_script(Gameplay)
            _add(history,host,game,root)
    _add(history,host,logic,root)
    history.commit_action()
    EditorInterface.get_resource_filesystem().update_file(path)
    return graph

static func choose_file(host: Node, title: String, history: EditorUndoRedoManager):
    var window := EditorFileDialog.new()
    window.access = EditorFileDialog.ACCESS_RESOURCES
    window.file_mode = EditorFileDialog.FILE_MODE_SAVE_FILE
    window.add_filter("*.torch","OScript")
    window.title = "Создать блюпринт · "+title
    window.current_dir = "res://"
    var base := title.to_snake_case()
    var filename := base+".torch"
    var suffix := 1
    while FileAccess.file_exists("res://"+filename):
        suffix += 1
        filename = base+"_"+str(suffix)+".torch"
    window.current_file = filename
    EditorInterface.get_base_control().add_child(window)
    window.canceled.connect(window.queue_free)
    window.file_selected.connect(func(path: String):
        window.queue_free()
        if not is_instance_valid(host):
            return
        var graph := create(host,title,path,history)
        if graph:
            EditorInterface.edit_resource(graph)
        else:
            push_error("Cannot create the blueprint. Choose a new .torch file in the current project."))
    window.popup_file_dialog()

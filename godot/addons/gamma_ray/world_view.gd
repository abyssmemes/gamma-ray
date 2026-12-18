@tool
extends RefCounted

const PATH := "res://worlds/marsh.scn"
const ROUTE := "res://worlds/yanov.tscn"
const MODEL = preload("res://addons/gamma_ray/environment.gd")
var active: Node3D
var parent: Node3D
var revision := ""

func detach():
    if is_instance_valid(active):
        # This is a transient viewport instance. Never serialize it into Yanov.
        active.queue_free()
    active = null
    if is_instance_valid(parent):
        parent.remove_from_group(&"_gamma_external_lighting")
    parent = null
    revision = ""

func open_assets():
    if FileAccess.file_exists(PATH):
        EditorInterface.open_scene_from_path(PATH)
        EditorInterface.set_main_screen_editor("3D")

func update(root: Node, in_3d: bool):
    if is_instance_valid(active) and parent!=root:
        detach()
    if not in_3d or not root is Node3D or root.scene_file_path!=ROUTE:
        return
    if not is_instance_valid(active):
        if not FileAccess.file_exists(PATH):
            return
        var packed := ResourceLoader.load(PATH,"PackedScene") as PackedScene
        if not packed:
            return
        var stage := packed.instantiate() as Node3D
        if not stage:
            return
        parent = root
        parent.add_to_group(&"_gamma_external_lighting")
        active = stage
        var anchor: Vector3 = active.get_meta("gamma_origin",Vector3.ZERO)
        # Survey carries the local offset. Never move the authored scene root.
        active.position = root.get_node("Survey").position+anchor if root.has_node("Survey") else anchor
        root.add_child(active,false,Node.INTERNAL_MODE_BACK)
        var view := active.get_node_or_null("Boardwalk")
        if view:
            view.queue_free()
        var world := active.get_node_or_null("Atmosphere") as WorldEnvironment
        if world:
            world.environment = world.environment.duplicate()
        revision = ""
    var info := MODEL.inspect(root)
    if not info.ok or revision==info.revision:
        return
    revision = info.revision
    var values: Dictionary = info.values
    preload("res://addons/gamma_core/lighting.gd").apply(active,values)

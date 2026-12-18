@tool
extends "res://addons/gamma_core/viewport.gd"

const RouteModel = preload("res://addons/gamma_ray/environment.gd")
const Placements = preload("res://addons/gamma_ray/placements.gd")
const Log = preload("res://addons/gamma_ray/editor_log.gd")

func world_anchor(root: Node3D) -> Node3D:
    if root.scene_file_path=="res://worlds/yanov.tscn":
        return root.get_node_or_null("Survey") as Node3D
    return super.world_anchor(root)

func files(world: Node3D) -> PackedStringArray:
    if world is World:
        return super.files(world)
    if ClassDB.class_exists("GammaWorldRuntime"):
        var base := ProjectSettings.globalize_path(RouteModel.DEMO).get_base_dir().simplify_path()
        return PackedStringArray([base.path_join("scenes/marsh.grm"),base.path_join("terrain/basin.grh")])
    return PackedStringArray(["",""])

func output_dir() -> String:
    return Model.DIRECTORY

func prepare(path: String) -> Dictionary:
    if anchor is World:
        return super.prepare(path)
    return Placements.export_to(path)

func renderer() -> String:
    return RouteModel.DEMO

func fail(reason: String):
    Log.write(reason)
    stop()
    menu.select(NATIVE)

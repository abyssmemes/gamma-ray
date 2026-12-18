@tool
extends Node3D
class_name GammaHorizonWorld

@export_global_file("*.grm") var geometry: String
@export_global_file("*.grh") var terrain: String

func _enter_tree():
    add_to_group(&"_gamma_worlds")

func package_files() -> PackedStringArray:
    var files := PackedStringArray()
    for path in [geometry,terrain]:
        if path.is_empty() or not FileAccess.file_exists(path):
            return PackedStringArray()
        files.append(ProjectSettings.globalize_path(path).simplify_path())
    return files

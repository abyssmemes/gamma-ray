@tool
extends EditorExportPlugin

const XR := "gamma_ray/include_r4"

func _get_name() -> String:
    return "GammaRayPlayer"

func _get_export_options(platform: EditorExportPlatform) -> Array[Dictionary]:
    if platform.get_os_name()!="Windows":
        return []
    return [{"option":{"name":XR,"type":TYPE_BOOL},"default_value":false}]

func _export_begin(features: PackedStringArray, _debug: bool, _path: String, _flags: int):
    if not features.has("windows") or not features.has("x86_64") or not get_option(XR):
        return
    var dir := OS.get_executable_path().get_base_dir().path_join("GammaXR")
    if not FileAccess.file_exists(dir.path_join("GammaXR.dll")):
        get_export_platform().add_message(EditorExportPlatform.EXPORT_MESSAGE_ERROR,"Gamma Ray","R4 libraries unavailable")
        return
    for file in DirAccess.get_files_at(dir):
        if file.get_extension().to_lower()=="dll":
            add_shared_object(dir.path_join(file),PackedStringArray(["windows","x86_64"]),"GammaXR")

func _export_file(path: String, _type: String, _features: PackedStringArray):
    if path.begins_with("res://addons/gamma_core/") and path.get_file() in [
        "blueprint_factory.gd","inspector.gd","plugin.gd","player_export.gd","patrol_gizmo.gd","terrain_baker.gd","profile_panel.gd"]:
        skip()

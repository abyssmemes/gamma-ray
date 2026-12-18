@tool
extends RefCounted

static var last := ""
static func write(line: String):
    if last==line:
        return
    last = line
    var dir := ProjectSettings.globalize_path("res://../.build/godot-bridge").simplify_path()
    DirAccess.make_dir_recursive_absolute(dir)
    var path := dir.path_join("editor.log")
    var sink := FileAccess.open(path,FileAccess.READ_WRITE if FileAccess.file_exists(path) else FileAccess.WRITE)
    if sink:
        sink.seek_end()
        sink.store_line(Time.get_datetime_string_from_system()+"  "+line)
        sink.close()

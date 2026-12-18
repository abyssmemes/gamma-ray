extends StaticBody3D
class_name GammaXRayCollision

# Local X-Ray CFORM coordinates become Godot coordinates with Z reversed.
# The body transform places the region in the larger world.
signal window_changed(cell: Vector2i)
@export_global_file("*.cform") var level_file := ""
@export var target: Node3D
var source_faces := 0
var attributes := PackedInt32Array()
var _reader: RefCounted
var _worker := Thread.new()
var _previous := Vector2i(2147483647,2147483647)
var _shape: CollisionShape3D

func _ready():
    if not ClassDB.class_exists("GammaXRayLevel") or not FileAccess.file_exists(level_file):
        set_physics_process(false)
        push_error("GammaXRayLevel requires GRE and a local CFORM file")
        return
    _reader = ClassDB.instantiate("GammaXRayLevel")
    _shape = CollisionShape3D.new()
    add_child(_shape,false,Node.INTERNAL_MODE_BACK)

static func read_window(reader: RefCounted, path: String, cell: Vector2i) -> Dictionary:
    var count: int = reader.open(path) if not path.is_empty() else 0
    if not path.is_empty() and count<=0:
        return {}
    var data: Dictionary = reader.window(cell)
    if data.is_empty():
        return {}
    data.cell = cell
    data.count = count
    return data

func _physics_process(_delta: float):
    if _worker.is_alive():
        return
    var focus := target if is_instance_valid(target) else get_viewport().get_camera_3d()
    if not focus or not focus.is_inside_tree():
        return
    var p := to_local(focus.global_position)
    var cell := Vector2i(floori(p.x/32),floori(p.z/32))
    if _worker.is_started():
        var data: Dictionary = _worker.wait_to_finish()
        if data.is_empty():
            set_physics_process(false)
            push_error("Invalid CFORM or excessive collision density")
            return
        if data.count:
            source_faces = data.count
        if cell==data.cell:
            var faces: PackedVector3Array = data.vertices
            if faces.is_empty():
                _shape.shape = null
            else:
                var collision := ConcavePolygonShape3D.new()
                collision.backface_collision = true
                collision.set_faces(faces)
                _shape.shape = collision
            attributes = data.flags
            _previous = cell
            window_changed.emit(cell)
    if _previous!=cell:
        var path := ProjectSettings.globalize_path(level_file) if not source_faces else ""
        if _worker.start(read_window.bind(_reader,path,cell))!=OK:
            set_physics_process(false)
            push_error("Cannot start CFORM reader")

func can_retire() -> bool:
    return not _worker.is_alive()

func _exit_tree():
    if _worker.is_started():
        _worker.wait_to_finish()
    _reader = null

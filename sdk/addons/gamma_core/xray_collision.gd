extends StaticBody3D
class_name GammaXRayCollision

# Local X-Ray CFORM coordinates become Godot coordinates with Z reversed.
# The body transform places the region in the larger world.
signal read_failed
var database:RefCounted
var archive_id := ""
var archive_bounds: AABB
signal window_changed(cell: Vector2i)
@export_global_file("*.cform") var level_file := ""
@export var target: Node3D
var source_faces := 0
var attributes := PackedInt32Array()
var _reader: RefCounted
var _worker := Thread.new()
var _previous := Vector2i(2147483647,2147483647)
var _shape: CollisionShape3D
var _registry: GammaWorld3D
var _live: RefCounted
var _live_cell := Vector3i(2147483647,0,0)
signal live_window_changed(cell: Vector3i, faces: int)

func _ready():
    _registry = GammaWorld3D.find_world(self)
    if not _live and (not ClassDB.class_exists("GammaXRayLevel") or (archive_id.is_empty() and not FileAccess.file_exists(level_file))):
        set_physics_process(false)
        push_error("GammaXRayLevel requires GRE and a local CFORM file")
        return
    if not _live:
        _reader = ClassDB.instantiate("GammaXRayLevel")
    _shape = CollisionShape3D.new()
    add_child(_shape,false,Node.INTERNAL_MODE_BACK)

static func mount_available() -> bool:
    var exe := OS.get_environment("GAMMA_XR_READER")
    var fs := OS.get_environment("GAMMA_XR_MOUNT")
    return exe.is_absolute_path() and fs.is_absolute_path() and FileAccess.file_exists(exe) and FileAccess.file_exists(fs) and not fs.contains(" ") and fs.length()<240

# The workspace launcher selects the trusted build and isolated VFS. A project
# layout never provides a command, executable, archive path or working directory.
static func _read_archive(id: String, bounds: AABB) -> PackedByteArray:
    if not mount_available() or not RegEx.create_from_string("^[a-z][a-z0-9_]{0,62}$").search(id):
        return PackedByteArray()
    var args := PackedStringArray(["-gamma_smoke","-gamma_nature","-nolog","-fsltx",OS.get_environment("GAMMA_XR_MOUNT")])
    var proc := OS.execute_with_pipe(OS.get_environment("GAMMA_XR_READER"),args,false)
    if proc.is_empty():
        return PackedByteArray()
    var pipe: FileAccess = proc.stdio
    if not pipe.store_buffer(("|collision|"+id).to_ascii_buffer()):
        return PackedByteArray()
    var bytes := PackedByteArray()
    var deadline := Time.get_ticks_msec()+30000
    var size := 0
    while Time.get_ticks_msec()<deadline:
        var chunk := pipe.get_buffer(4-bytes.size() if not size else mini(65536,size-bytes.size()))
        if chunk.is_empty():
            if not OS.is_process_running(proc.pid):
                break
            OS.delay_usec(500)
            continue
        bytes.append_array(chunk)
        if not size and bytes.size()==4:
            size = bytes.decode_u32(0)
            if size<36 or size>512*1024*1024:
                break
            bytes.clear()
        elif size and bytes.size()==size:
            var lo := Vector3(bytes.decode_float(12),bytes.decode_float(16),-bytes.decode_float(32))
            var hi := Vector3(bytes.decode_float(24),bytes.decode_float(28),-bytes.decode_float(20))
            if lo.distance_to(bounds.position)<0.02 and hi.distance_to(bounds.end)<0.02:
                return bytes
            break
    return PackedByteArray()

static func read_window(reader: RefCounted, path: String, cell: Vector2i, id: String, bounds: AABB, db:RefCounted=null) -> Dictionary:
    var count := 0
    if not id.is_empty():
        var bytes:PackedByteArray=db.read_file("levels/"+id+"/level.cform",512<<20) if db else _read_archive(id,bounds)
        if bytes.is_empty():return {}
        count = reader.open_memory(bytes)
    elif path.begins_with("res://"):
        var file := FileAccess.open(path, FileAccess.READ)
        if not file or file.get_length()<36 or file.get_length()>512*1024*1024:
            return {}
        count = reader.open_memory(file.get_buffer(file.get_length()))
    elif not path.is_empty():
        count = reader.open(path)
    if (not path.is_empty() or not id.is_empty()) and count<=0:
        return {}
    var data: Dictionary = reader.window(cell)
    if data.is_empty():
        return {}
    data.cell = cell
    data.count = count
    return data

func _install_window(data: Dictionary):
    var faces: PackedVector3Array = data.vertices
    if faces.is_empty():
        _shape.shape = null
    else:
        var collision := ConcavePolygonShape3D.new()
        collision.backface_collision = true
        collision.set_faces(faces)
        _shape.shape = collision
    attributes = data.flags

func attach_runtime(source: RefCounted) -> bool:
    if is_inside_tree() or not source or not source.has_method("collision_window"):
        return false
    _live = source
    set_physics_process(false)
    return true

func sync_runtime(point: Vector3):
    if not _live or not _shape or not point.is_finite():
        return
    var cell := Vector3i((to_local(point)/16.0).floor())
    if cell==_live_cell:
        return
    # Keep overlapping geometry during a normal crossing, never a stale
    # collider from a previous location after a teleport.
    if _shape.shape and not covers_point(point):
        _shape.shape=null
        attributes.clear()
        _live_cell=Vector3i(2147483647,0,0)
    var data: Dictionary = _live.collision_window(cell,true)
    if data.is_empty() or data.cell!=cell:
        return
    _live_cell=cell
    if data.has("overflow"):
        _shape.shape=null
        attributes.clear()
        read_failed.emit()
        return
    _install_window(data)
    live_window_changed.emit(cell,attributes.size())

func _physics_process(_delta: float):
    if _live or _worker.is_alive():
        return
    var focus := target if is_instance_valid(target) else (_registry.get_observer() if is_instance_valid(_registry) else get_viewport().get_camera_3d())
    if not focus or not focus.is_inside_tree():
        return
    var p := to_local(focus.global_position)
    var cell := Vector2i(floori(p.x/32),floori(p.z/32))
    if _worker.is_started():
        var data: Dictionary = _worker.wait_to_finish()
        if data.is_empty():
            set_physics_process(false)
            read_failed.emit()
            push_error("Invalid CFORM or excessive collision density")
            return
        if data.count:
            source_faces = data.count
        if cell==data.cell:
            _install_window(data)
            _previous = cell
            if is_instance_valid(_registry) and _registry.has_method("set_level_window"):
                _registry.call("set_level_window",self,_reader,cell)
            window_changed.emit(cell)
    if _previous!=cell:
        var path := level_file if not source_faces and archive_id.is_empty() else ""
        if path.begins_with("user://"):
            path = ProjectSettings.globalize_path(path)
        var id := archive_id if not source_faces else ""
        if _worker.start(read_window.bind(_reader,path,cell,id,archive_bounds,database))!=OK:
            read_failed.emit()
            set_physics_process(false)
            push_error("Cannot start CFORM reader")

func covers_point(world_point: Vector3) -> bool:
    if not _shape or not _shape.shape:
        return false
    var p := to_local(world_point)
    if _live:
        var offset := (p-(Vector3(_live_cell)*16.0+Vector3.ONE*8)).abs()
        return offset.x<24.0 and offset.y<24.0 and offset.z<24.0
    return absi(floori(p.x/32)-_previous.x)<=1 and absi(floori(p.z/32)-_previous.y)<=1

func can_retire() -> bool:
    return not _worker.is_alive()

func _exit_tree():
    if _reader and is_instance_valid(_registry) and _registry.has_method("set_level_window"):
        _registry.call("set_level_window",self,null,Vector2i.ZERO)
    if _live:
        _live.collision_window(Vector3i.ZERO,false)
        _live=null
    if _worker.is_started():
        _worker.wait_to_finish()
    _reader = null

func face_material(face_index: int) -> int:
    return attributes[face_index]&0x3fff if face_index>=0 and face_index<attributes.size() else -1

func face_sector(face_index: int) -> int:
    return (attributes[face_index]>>16)&0xffff if face_index>=0 and face_index<attributes.size() else -1

func gamma_face_flags(face_index: int) -> int:
    return (attributes[face_index]&0xffffffff) if face_index>=0 and face_index<attributes.size() else -1

func gamma_collision_ready(point: Vector3) -> bool:
    if _live:
        return _shape!=null and _shape.shape!=null and _live_cell==Vector3i((to_local(point)/16.0).floor())
    var local:=to_local(point)
    return absi(floori(local.x/32)-_previous.x)<=1 and absi(floori(local.z/32)-_previous.y)<=1

extends Node3D
class_name GammaR4Geometry3D

## MeshInstance3D surfaces on the GRE Direct3D 12 queue.
## Physics bodies keep their original scene hierarchy and solver.
@export var source: Node3D
## Optional. Send all surfaces to this world's native R4 pass instead of a separate viewport layer.
@export var game_world: GammaR4World
## Unpacked static X-Ray level. The level and level.geom files are read directly by GRE.
@export_dir var level_directory: String
## Installation containing levels, resources and patches. Shared by geometry and Jolt.
@export_global_dir var archive_root:String
## Level folder inside the archives. Leave level_directory empty to use archived geometry.
@export var archive_level:String
## Optional shared DDS texture directory. Per-level textures take priority.
@export_dir var texture_directory: String
## Stream the level.cform around the target, world observer or current camera.
@export var level_collision:=false
@export var collision_target:Node3D
@export_flags_3d_physics var level_collision_layer:=1
@export var camera: Camera3D
@export var sunlight: DirectionalLight3D
@export var auto_start := true
## Follow meshes under RigidBody3D, CharacterBody3D and AnimatableBody3D automatically.
@export var follow_physics:=true
## Additional meshes moved by graphs or animation. Keep scale and topology fixed.
@export var moving_meshes:Array[MeshInstance3D]=[]
@export_group("Atmosphere")
@export var sun_direction := Vector3(0.3,0.8,0.4)
@export var sunlight_color := Color(1.0,0.94,0.87)
@export var ambient := Color(0.25,0.29,0.34)
@export var haze := Color(0.39,0.43,0.47)
@export_range(0.0,0.1,0.0001) var fog := 0.001
@export_range(0.0,1.0,0.01) var wetness := 0.0
@export_group("Frame")
@export_range(1,20000,1,"suffix:m") var distance := 800
@export_range(1.0,16.0,0.1) var hdr_peak := 1.0
## Ground plants from level.details in metres. In shared mode configure the game world instead.
@export_range(0,56,1,"suffix:m") var ground_cover_distance:=36
@export var ray_tracing := false
@export_range(0.0,500.0,0.1,"suffix:m") var focus := 0.0
@export_range(0.0,1.0,0.01) var aperture := 0.0
signal collision_window_ready(cell:Vector2i)
signal started
signal stopped
signal failed(reason: String)
var _level_body:GammaXRayCollision
var _runtime: Object
var _owner_world:GammaR4World
var _shared:=false
var _revision:=0
var _in_frame:=false
var _surface: MeshInstance3D
var _originals: Array[MeshInstance3D] = []
var _layer_masks:Dictionary={}
var _frame: Dictionary
var _elapsed := 0.0

func _ready():
    if auto_start:
        rebuild.call_deferred()

func _exit_tree():
    stop()

func get_level_collision() -> GammaXRayCollision:
    return _level_body

## Start a local level from a graph. Wait for collision_window_ready before enabling movement.
func open_static_level(directory:String, textures:String="", with_collision:bool=false) -> bool:
    if directory.is_empty() or is_instance_valid(game_world):return false
    for name in ["level","level.geom"]:
        if not FileAccess.file_exists(directory.path_join(name)):return false
    if with_collision and not FileAccess.file_exists(directory.path_join("level.cform")):return false
    level_directory=directory
    texture_directory=textures
    level_collision=with_collision
    return rebuild()

## Open a level from local DB files without the game runtime.
func open_archive_level(root:String, id:String, with_collision:bool=false) -> bool:
    if not root.is_absolute_path() or not id.is_valid_ascii_identifier() or is_instance_valid(game_world):
        return false
    level_directory=""
    archive_root=root
    archive_level=id
    level_collision=with_collision
    return rebuild()

func is_active() -> bool:
    return _runtime != null and (_in_frame if _shared else is_instance_valid(_surface))

func frame_data() -> Dictionary:
    return _frame.duplicate()

func _restore_layers():
    for item in _originals:
        if not is_instance_valid(item):continue
        var id:=item.get_instance_id()
        if _layer_masks.has(id):
            if item.layers==0:item.layers=_layer_masks[id]
        elif not _shared:
            item.show()
    _layer_masks.clear()

func _presented(revision:int):
    var visible_now:=revision==_revision and _revision!=0
    if _in_frame==visible_now:return
    _in_frame=visible_now
    if visible_now:
        for item in _originals:
            if not is_instance_valid(item):continue
            _layer_masks[item.get_instance_id()]=item.layers
            item.layers=0
        started.emit()
    else:
        _restore_layers()
        stopped.emit()

func stop():
    var was_running := not _layer_masks.is_empty() or is_active()
    if is_instance_valid(_surface):
        _surface.hide()
        _surface.queue_free()
    _surface = null
    if is_instance_valid(_level_body):
        _level_body.collision_layer=0
        _level_body.collision_mask=0
        _level_body.set_physics_process(false)
        _level_body.queue_free()
    _level_body=null
    if was_running:_restore_layers()
    _originals.clear()
    _frame.clear()
    if _shared:
        if is_instance_valid(_owner_world):
            if _owner_world.geometry_presented.is_connected(_presented):_owner_world.geometry_presented.disconnect(_presented)
            if _owner_world.stopped.is_connected(stop):_owner_world.stopped.disconnect(stop)
        if _runtime:_runtime.end_level_geometry()
    elif _runtime:
        _runtime.stop()
    _runtime=null
    _owner_world=null
    _shared=false
    _revision=0
    _in_frame=false
    if was_running:
        stopped.emit()

func _reject(reason: String) -> bool:
    stop()
    failed.emit(reason)
    return false

func _tracks(item:MeshInstance3D) -> bool:
    if moving_meshes.has(item):return true
    if follow_physics:
        var parent:=item.get_parent_node_3d()
        while parent:
            if parent is RigidBody3D or parent is CharacterBody3D or parent is AnimatableBody3D:return true
            parent=parent.get_parent_node_3d()
    return false

func rebuild() -> bool:
    stop()
    var loose:=not level_directory.is_empty()
    var has_level:=loose or not archive_root.is_empty()
    var database:RefCounted
    var id:=level_directory.trim_suffix("/").get_file() if loose else archive_level
    if has_level and is_instance_valid(game_world):return _reject("level_and_game_world")
    if not is_inside_tree() or (not has_level and not is_instance_valid(source)):
        return _reject("source")
    if is_instance_valid(source) and (not source.is_inside_tree() or source.get_viewport()!=get_viewport()):
        return _reject("source")
    if not ClassDB.class_exists(&"GammaR4Runtime") or not ClassDB.class_has_method(&"GammaR4Runtime",&"begin_geometry"):
        return _reject("runtime")
    if is_instance_valid(game_world):
        if not game_world.runtime or game_world.get_viewport()!=get_viewport():
            return _reject("world")
        if not game_world.runtime.begin_level_geometry(game_world):
            return _reject("device_or_busy")
        _runtime=game_world.runtime
        _owner_world=game_world
        _shared=true
    else:
        _runtime = ClassDB.instantiate(&"GammaR4Runtime")
        if not _runtime.begin_geometry():
            return _reject("device_or_busy")
    if not archive_root.is_empty():
        if not ClassDB.class_exists(&"GammaXRayDatabase") or not id.is_valid_ascii_identifier():
            return _reject("archive")
        database=ClassDB.instantiate(&"GammaXRayDatabase")
        if not database.mount(archive_root):return _reject("archive_mount")
    var collision_file:=level_directory.path_join("level.cform") if loose else ""
    if has_level and level_collision:
        if loose and not FileAccess.file_exists(collision_file):return _reject("level_collision")
        if not loose and not database.has_file("levels/"+id+"/level.cform"):return _reject("level_collision")
    if has_level and not _runtime.load_geometry_level(level_directory,texture_directory,global_transform,database,id):
        return _reject("level_data")
    var nodes:Array=source.find_children("*","MeshInstance3D",true,false) if is_instance_valid(source) else []
    if source is MeshInstance3D:
        nodes.push_front(source)
    for node in nodes:
        var item := node as MeshInstance3D
        if not item.is_visible_in_tree() or not item.mesh or item.mesh.get_surface_count()==0:
            continue
        if item.get_blend_shape_count() or item.global_basis.determinant()==0:
            return _reject("static_mesh_required")
        var moving:=_shared or _tracks(item)
        for i in item.mesh.get_surface_count():
            if not _upload(item,i):
                return _reject("surface")
            if moving and not item.skin and not _runtime.track_geometry(item):
                return _reject("rigid_transform")
        _originals.push_back(item)
    if _originals.is_empty() and not has_level:
        return _reject("empty")
    if _shared:
        _revision=_runtime.commit_level_geometry()
        if not _revision:return _reject("submission")
        _owner_world.geometry_presented.connect(_presented)
        _owner_world.stopped.connect(stop)
        return true
    if has_level and level_collision:
        _level_body=GammaXRayCollision.new()
        _level_body.level_file=collision_file
        if not loose:
            _level_body.database=database
            _level_body.archive_id=id
        _level_body.target=collision_target
        _level_body.collision_layer=level_collision_layer
        _level_body.top_level=true
        _level_body.transform=global_transform
        _level_body.window_changed.connect(collision_window_ready.emit)
        _level_body.read_failed.connect(func():failed.emit("level_collision_read"))
        add_child(_level_body,false,Node.INTERNAL_MODE_BACK)
    return draw()

func _upload(item: MeshInstance3D, index: int) -> bool:
    var mesh := item.mesh
    if mesh is ArrayMesh and mesh.surface_get_primitive_type(index)!=Mesh.PRIMITIVE_TRIANGLES:
        return false
    var mat := item.get_active_material(index)
    if mat and not mat is BaseMaterial3D:
        return false
    var albedo := mat as BaseMaterial3D
    var kind := 0
    var image: Image
    var tint := Color.WHITE
    if albedo:
        tint = albedo.albedo_color
        if albedo.albedo_texture:
            image = albedo.albedo_texture.get_image()
            if not image or image.is_empty() or image.get_width()>4096 or image.get_height()>4096:
                return false
            if image.is_compressed() and image.decompress()!=OK:
                return false
            image.clear_mipmaps()
            image.convert(Image.FORMAT_RGBA8)
        if albedo.transparency!=BaseMaterial3D.TRANSPARENCY_DISABLED:
            kind = 1 if albedo.transparency in [BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR,BaseMaterial3D.TRANSPARENCY_ALPHA_HASH] else 2
    if not image:
        image = Image.create(4,4,false,Image.FORMAT_RGBA8)
        image.fill(tint)
    elif tint!=Color.WHITE:
        image = Image.create_from_data(image.get_width(),image.get_height(),false,Image.FORMAT_RGBA8,_multiply(image.get_data(),tint))
    var arrays := mesh.surface_get_arrays(index)
    if arrays.size()!=Mesh.ARRAY_MAX or arrays[Mesh.ARRAY_VERTEX]==null or arrays[Mesh.ARRAY_NORMAL]==null:
        return false
    if item.skin:
        if kind==2 or arrays[Mesh.ARRAY_BONES]==null or arrays[Mesh.ARRAY_WEIGHTS]==null or arrays[Mesh.ARRAY_INDEX]==null or arrays[Mesh.ARRAY_TEX_UV]==null:return false
        return _runtime.add_skinned_geometry(item,arrays,image.get_data(),image.get_size())
    var vertices: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
    var normals: PackedVector3Array = arrays[Mesh.ARRAY_NORMAL]
    var uv := PackedVector2Array()
    var indices := PackedInt32Array()
    if arrays[Mesh.ARRAY_TEX_UV]!=null:uv=arrays[Mesh.ARRAY_TEX_UV]
    if arrays[Mesh.ARRAY_INDEX]!=null:indices=arrays[Mesh.ARRAY_INDEX]
    var count := vertices.size() if indices.is_empty() else indices.size()
    if count==0 or count>6000000 or count%3 or normals.size()!=vertices.size() or (uv.size() and uv.size()!=vertices.size()):
        return false
    var xf := item.global_transform
    var nm := xf.basis.inverse().transposed()
    var packed := PackedFloat32Array()
    packed.resize(count*8)
    for j in count:
        var k := j if indices.is_empty() else indices[j]
        if k<0 or k>=vertices.size():return false
        var v := xf*vertices[k]
        var n := (nm*normals[k]).normalized()
        var t := uv[k] if uv.size() else Vector2.ZERO
        var offset := j*8
        packed[offset]=v.x
        packed[offset+1]=v.y
        packed[offset+2]=v.z
        packed[offset+3]=n.x
        packed[offset+4]=n.y
        packed[offset+5]=n.z
        packed[offset+6]=t.x
        packed[offset+7]=t.y
    return _runtime.add_geometry(packed,image.get_data(),image.get_size(),kind)

func _multiply(pixels: PackedByteArray,tint: Color) -> PackedByteArray:
    for i in pixels.size():
        pixels[i]=clampi(roundi(pixels[i]*tint[i%4]),0,255)
    return pixels

func draw() -> bool:
    if not _runtime or _shared:return false
    var cam := camera if is_instance_valid(camera) else get_viewport().get_camera_3d()
    if not cam or not cam.is_current() or cam.get_viewport()!=get_viewport() or cam.projection!=Camera3D.PROJECTION_PERSPECTIVE or cam.frustum_offset!=Vector2.ZERO:
        return _reject("perspective_camera")
    var size := Vector2i(get_viewport().get_visible_rect().size)
    if size.x<=0 or size.y<=0:return true
    var angle := cam.fov
    if cam.keep_aspect==Camera3D.KEEP_WIDTH:
        angle=rad_to_deg(2*atan(tan(deg_to_rad(angle)*0.5)*size.y/size.x))
    var sun := sun_direction.normalized()
    var color := sunlight_color
    if is_instance_valid(sunlight):
        sun = sunlight.global_basis.z.normalized()
        color = sunlight.light_color*(sunlight.light_energy if sunlight.is_visible_in_tree() else 0.0)
    if not _runtime.set_ground_cover_distance(ground_cover_distance):return _reject("ground_cover_distance")
    var result: Dictionary = _runtime.draw_geometry(cam.get_camera_transform().orthonormalized(),angle,size,sun,color,ambient,haze,fog,wetness,_elapsed,distance,hdr_peak,ray_tracing,focus,aperture)
    if result.is_empty():return _reject("render")
    if result.get("pending",false):return true
    var first := not is_active()
    _frame = result
    _surface = GammaHorizonWorld.present_layers(self,_surface,result)
    if first:
        for item in _originals:
            if not is_instance_valid(item):continue
            # Hiding an ancestor would also hide its camera, child meshes and tracked bodies.
            if item.skin or _tracks(item) or item.get_child_count()>0:
                _layer_masks[item.get_instance_id()]=item.layers
                item.layers=0
            else:item.hide()
        started.emit()
    return true

func _process(delta: float):
    if _runtime and not _shared:
        _elapsed += delta
        draw()

func configure_ground_cover(metres:int) -> bool:
    if metres<0 or metres>56:return false
    if is_instance_valid(game_world):return game_world.configure_ground_cover(metres)
    ground_cover_distance=metres
    return true

func ground_cover_draws() -> int:
    if is_instance_valid(game_world):return game_world.ground_cover_draws()
    return _frame.get("cover_draws",0)

func ground_cover_instances() -> int:
    if is_instance_valid(game_world):return game_world.ground_cover_instances()
    return _frame.get("cover_instances",0)

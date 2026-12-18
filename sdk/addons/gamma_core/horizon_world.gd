@tool
extends Node3D
class_name GammaHorizonWorld

@export var terrain_source: Node3D
@export var include_instances := true
@export_storage var generated_geometry := ""
@export_global_file("*.grm") var geometry: String
@export_global_file("*.grh") var terrain: String

@export_group("Horizon")
@export var render_in_game := false
@export var terrain_collision := true
@export var collision_target: Node3D
@export_flags_3d_physics var collision_layer := 1
signal ground_ready(center: Vector3)
const Model = preload("res://addons/gamma_core/environment.gd")
var _view: RefCounted
var _frame: ImageTexture
var _layer: CanvasLayer
var _owns_view := false
var _assets := PackedStringArray()
var _directory := ""
var _revision := ""
var _video := PackedByteArray()
var _refresh_at := 0
var _ground: RefCounted
var _body: StaticBody3D
var _collider: CollisionShape3D

func _ready():
    set_process(false)
    set_physics_process(false)
    if not Engine.is_editor_hint() and render_in_game and DisplayServer.get_name()!="headless" and ClassDB.class_exists("GammaWorldRuntime"):
        _assets = package_files()
        set_process(_assets.size()==2)
    if Engine.is_editor_hint() or not terrain_collision or terrain.is_empty() or not ClassDB.class_exists("GammaWorldRuntime"):
        return
    if not global_basis.get_scale().is_equal_approx(Vector3.ONE):
        push_error("Horizon physics requires unit scale")
        return
    _ground = ClassDB.instantiate("GammaWorldRuntime")
    if not _ground.open_ground(ProjectSettings.globalize_path(terrain)):
        push_error("Cannot load Horizon collision data")
        _ground = null
        return
    _body = StaticBody3D.new()
    _body.collision_layer = collision_layer
    _collider = CollisionShape3D.new()
    _body.add_child(_collider)
    add_child(_body,false,Node.INTERNAL_MODE_BACK)
    set_physics_process(true)

func _physics_process(_delta: float):
    var focus := collision_target if is_instance_valid(collision_target) else get_viewport().get_camera_3d()
    if not focus or not focus.is_inside_tree():
        return
    var data: PackedFloat32Array = _ground.ground_window(to_local(focus.global_position))
    if data.is_empty():
        return
    if data.size()!=2+97*97:
        _collider.disabled = true
        return
    var shape := HeightMapShape3D.new()
    shape.map_width = 97
    shape.map_depth = 97
    var heights := data.slice(2)
    # One uniform scale keeps horizontal 2 m samples and world height in metres.
    for i in heights.size():
        heights[i] *= 0.5
    shape.map_data = heights
    _collider.shape = shape
    _collider.scale = Vector3.ONE*2.0
    _body.position = Vector3(data[0],0,data[1])
    _collider.disabled = false
    ground_ready.emit(_body.global_position)

static func camera_request(survey: Node3D, pose: Transform3D, lens: float, session: int) -> PackedByteArray:
    var tr := survey.global_transform.affine_inverse()*pose
    var p := tr.origin
    if not tr.is_finite() or absf(p.x)>=8190 or absf(p.z)>=8190 or absf(p.y)>=15000:
        return PackedByteArray()
    var basis := tr.basis.orthonormalized()
    var forward := -basis.z
    var yaw := atan2(forward.x,-forward.z)
    var pitch := asin(clampf(forward.y,-1,1))
    var roll := atan2(basis.x.y,basis.y.y)
    if absf(forward.y)>0.999999:
        yaw = atan2(basis.x.z,basis.x.x)
        roll = 0
    if not is_finite(lens) or lens<=0.001 or lens>=50:
        return PackedByteArray()
    var data := PackedFloat32Array([0,p.x,p.y,-p.z,yaw,pitch,roll,lens]).to_byte_array()
    data.encode_u32(0,session)
    return data

func _process(_delta: float):
    var camera := get_viewport().get_camera_3d()
    if not camera or camera.projection!=Camera3D.PROJECTION_PERSPECTIVE:
        _close_view()
        return
    var proj := camera.get_camera_projection()
    var lens := maxf(1.0/absf(proj.y.y),0.5625/absf(proj.x.x))
    var pose := camera_request(self,camera.get_camera_transform(),lens,1)
    if pose.is_empty():
        _close_view()
        return
    var now := Time.get_ticks_msec()
    if now>=_refresh_at or not _view:
        _refresh_at = now+250
        var info := Model.inspect(get_tree().current_scene if get_tree().current_scene else self)
        if not info.ok:
            _fail_view(info.error)
            return
        if info.revision!=_revision:
            var settings := Model.bytes(info.values,"video")
            if settings!=_video:
                _close_view()
            var result := Model.publish(info,"game-"+str(OS.get_process_id()),"user://horizon")
            if not result.ok:
                _fail_view(result.error)
                return
            _video = settings
            _directory = result.directory
            _revision = info.revision
    if not _view:
        _view = ClassDB.instantiate("GammaWorldRuntime")
        if not _view.start(_directory,"" if _assets[0]=="-" else _assets[0],_assets[1],pose):
            _fail_view("Cannot start Horizon runtime")
            return
    var pixels: PackedByteArray = _view.exchange(pose)
    if not _view.active():
        _fail_view("Horizon stopped")
        return
    if pixels.is_empty():
        return
    var image := Image.create_from_data(1280,720,false,Image.FORMAT_RGBA8,pixels)
    if not _frame:
        _frame = ImageTexture.create_from_image(image)
        _layer = CanvasLayer.new()
        _layer.layer = -1
        add_child(_layer,false,Node.INTERNAL_MODE_BACK)
        var screen := TextureRect.new()
        screen.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
        screen.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
        screen.mouse_filter = Control.MOUSE_FILTER_IGNORE
        _layer.add_child(screen)
        screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
        screen.texture = _frame
        _owns_view = not get_viewport().disable_3d
        get_viewport().disable_3d = true
    else:
        _frame.update(image)

func _fail_view(message: String):
    push_error(message)
    _close_view()
    set_process(false)

func _close_view():
    if _view:
        _view.stop()
        _view = null
    if _owns_view:
        get_viewport().disable_3d = false
        _owns_view = false
    if is_instance_valid(_layer):
        _layer.queue_free()
    _layer = null
    _frame = null

func _exit_tree():
    _close_view()
    if _ground:
        _ground.stop()
        _ground = null

func _enter_tree():
    add_to_group(&"_gamma_worlds")

func package_files() -> PackedStringArray:
    var files := PackedStringArray()
    var models := generated_geometry if include_instances and geometry.is_empty() else geometry
    for path in [models,terrain]:
        if files.is_empty() and models.is_empty():
            files.append("-")
            continue
        if path.is_empty() or not FileAccess.file_exists(path):
            return PackedStringArray()
        files.append(ProjectSettings.globalize_path(path).simplify_path())
    return files

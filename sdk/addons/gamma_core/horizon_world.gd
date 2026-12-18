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
signal view_started
signal view_stopped
signal view_failed(reason: String)
const Model = preload("res://addons/gamma_core/environment.gd")
var _view: RefCounted
var _frame: ImageTexture
var _surface: MeshInstance3D
var _depth: ImageTexture
const COMPOSITE = """
shader_type spatial;
render_mode unshaded, fog_disabled, cull_disabled, shadows_disabled;
uniform sampler2D horizon_color : source_color, filter_linear, repeat_disable;
uniform bool linear_depth = false;
uniform bool depth_in_alpha = false;
uniform sampler2D horizon_z : filter_nearest, repeat_disable;
void vertex() {
    POSITION = vec4(VERTEX.xy, 1.0, 1.0);
}
void fragment() {
    float aspect = VIEWPORT_SIZE.x / VIEWPORT_SIZE.y;
    ivec2 dims = textureSize(horizon_color,0);
    float source_aspect = float(dims.x) / float(dims.y);
    vec2 crop = min(vec2(1.0),vec2(aspect/source_aspect,source_aspect/aspect));
    vec2 uv = (SCREEN_UV - 0.5) * crop + 0.5;
    ALBEDO = texture(horizon_color,uv).rgb;
    // Horizon stores reversed infinite Z with a 15 cm near plane.
    // Reproject to the actual GRE camera, including GLES clip space.
    vec4 source_z = texture(horizon_z,uv);
    float z = depth_in_alpha ? source_z.a : source_z.r;
    if (linear_depth) z = z > 0.01 && z < 65000.0 ? 0.15/z : 0.0;
    vec4 clip = PROJECTION_MATRIX * vec4(0.0,0.0,-0.15,max(z,0.0));
    float d = (clip.z/clip.w - CLIP_SPACE_FAR)/(1.0 - CLIP_SPACE_FAR);
    DEPTH = clamp(d,0.0000001,1.0);
}
"""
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
    var layers: Dictionary = _view.exchange_layers(pose)
    if not _view.active():
        _fail_view("Horizon stopped")
        return
    if layers.is_empty():
        return
    var first_frame := not is_instance_valid(_surface)
    _surface = present_layers(self,_surface,layers)
    _frame = _surface.get_meta(&"gamma_color")
    _depth = _surface.get_meta(&"gamma_z_texture")
    if first_frame:
        view_started.emit()

static func present_layers(host: Node, surface: MeshInstance3D, layers: Dictionary) -> MeshInstance3D:
    var linear: bool = layers.get("linear_depth",false)
    var size: Vector2i = layers.size
    var color_size := size if linear else Vector2i(1280,720)
    var format := Image.FORMAT_RGBAH if layers.get("rgba16f",false) else Image.FORMAT_RGBA8
    var gpu := layers.has("gpu_color") and layers.has("gpu_depth")
    if is_instance_valid(surface):
        var old: Texture2D=surface.get_meta(&"gamma_color")
        if gpu and old==layers.gpu_color and surface.get_meta(&"gamma_z_texture")==layers.gpu_depth:
            return surface
        if gpu or old is Texture2DRD:
            surface.hide()
            surface.queue_free()
            surface=null
    var image := null if gpu else Image.create_from_data(color_size.x,color_size.y,false,format,layers.color)
    var z := null if gpu else Image.create_from_data(size.x,size.y,false,Image.FORMAT_RH if linear else Image.FORMAT_RF,layers.depth)
    var color_texture: Texture2D
    var z_texture: Texture2D
    if not is_instance_valid(surface):
        surface = MeshInstance3D.new()
        color_texture = layers.gpu_color if gpu else ImageTexture.create_from_image(image)
        z_texture = layers.gpu_depth if gpu else ImageTexture.create_from_image(z)
        var shader := Shader.new()
        shader.code = COMPOSITE
        var material := ShaderMaterial.new()
        material.shader = shader
        material.set_shader_parameter("horizon_color",color_texture)
        material.set_shader_parameter("horizon_z",z_texture)
        material.set_shader_parameter("linear_depth",linear)
        material.set_shader_parameter("depth_in_alpha",gpu)
        var quad := QuadMesh.new()
        quad.size = Vector2(2,2)
        quad.material = material
        surface.mesh = quad
        surface.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
        surface.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
        surface.ignore_occlusion_culling = true
        surface.extra_cull_margin = 16384
        surface.set_meta(&"gamma_color",color_texture)
        surface.set_meta(&"gamma_z_texture",z_texture)
        host.add_child(surface,false,Node.INTERNAL_MODE_BACK)
    else:
        color_texture = surface.get_meta(&"gamma_color")
        z_texture = surface.get_meta(&"gamma_z_texture")
        if color_texture.get_size()!=Vector2(color_size) or color_texture.get_meta(&"gamma_format",Image.FORMAT_RGBA8)!=format:
            color_texture.set_image(image)
        else:
            color_texture.update(image)
        if z_texture.get_size()!=Vector2(size):
            z_texture.set_image(z)
        else:
            z_texture.update(z)
    color_texture.set_meta(&"gamma_format",format)
    return surface

func _fail_view(message: String):
    push_error(message)
    _close_view()
    set_process(false)
    view_failed.emit(message)

func _close_view():
    var had_frame := is_instance_valid(_surface)
    if _view:
        _view.stop()
        _view = null
    if is_instance_valid(_surface):
        _surface.queue_free()
    _surface = null
    _depth = null
    _frame = null
    if had_frame and is_inside_tree():
        view_stopped.emit()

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

func start_view() -> bool:
    if Engine.is_editor_hint() or not is_inside_tree() or DisplayServer.get_name()=="headless" or not ClassDB.class_exists("GammaWorldRuntime"):
        return false
    var files := package_files()
    if files.size()!=2:
        return false
    if files!=_assets:
        _close_view()
    _assets = files
    render_in_game = true
    set_process(true)
    return true

func stop_view() -> void:
    if not Engine.is_editor_hint():
        render_in_game = false
        set_process(false)
        _close_view()

func view_ready() -> bool:
    return is_instance_valid(_surface) and _frame!=null

func follow_ground(observer: Node3D) -> bool:
    collision_target = observer
    return _ground!=null

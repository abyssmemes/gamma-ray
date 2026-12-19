extends Node3D
class_name GammaR4World

## A single native X-Ray session inside the GRE game process.
## Use only trusted local projects. Lua runs in the live xrGame VM.
signal world_ready
## Revision of the editor meshes present in the most recent R4 output. Zero restores GRE rendering.
signal geometry_presented(revision:int)
var _geometry_revision:=0
signal loading_started
signal loading_progress(fraction:float)
signal loading_finished
## Optional GRE canvas controls. Leave empty for a world without a loading overlay.
@export var loading_screen:Control
@export var loading_bar:Range
var _loading:=false
var _load_cycle:=0
var _load_fraction:=-1.0
signal simulation_advanced(tick: int, frame: int, time_ms: int)
signal script_event(topic: String, payload: String)
var last_step: Dictionary = {}
signal resident_changed(id: int, record: Dictionary)
signal resident_removed(id: int)
var _watched: Dictionary={}
signal collision_changed(cell: Vector3i, faces: int)
signal collision_unavailable
@export_enum("In GammaWorld3D", "Always", "Off") var static_collision := 0
@export_flags_3d_physics var static_layer := 1
## Opt in to transferring nearby unparented props into the local physics space.
@export_range(0,256,1) var scene_body_limit := 0
@export_range(1.0,12.0,0.5,"suffix:m") var scene_body_radius := 8.0
@export_flags_3d_physics var scene_body_layer := 2
@export_flags_3d_physics var scene_body_mask := 2
## Allow the player to pull nearby props in the local Jolt space.
@export var player_grab_enabled:=true
@export_range(0.5,4.0,0.05,"suffix:m") var grab_reach:=2.5
@export_range(0.3,3.0,0.05,"suffix:m") var grab_hold_distance:=1.25
@export_range(1.0,250.0,1.0,"suffix:kg") var grab_mass_limit:=40.0
@export_range(10.0,3000.0,10.0,"suffix:N") var grab_force_limit:=750.0
signal body_grabbed(id:int, prop:RigidBody3D)
signal body_dropped(id:int)
var _held:RigidBody3D
var _held_id:=-1
var _grip_created:=false
var _grip_attached:=false
## Transfer only while the local collision window covers the actor or skeleton.
@export_enum("Manual", "Player", "Characters", "Characters and rigs") var motion_policy := 3
## Initial step limit for each newly adopted character. Zero disables assisted stepping.
@export_range(0.0,0.6,0.01,"suffix:m") var character_step_height:=0.32
## Override the player's requested stance. Standing requires overhead clearance.
@export_enum("Input:-1","Stand:0","Crouch:1","Low crouch:2") var player_stance_override:int=-1
signal player_stance_changed(stance:int)
## A contact with a mapped floor changed or was lost (-1).
signal floor_material_changed(id:int, material:int)
var _last_stance:=-1
var _sent_stance:=-1
@export_range(1,64,1) var motion_limit := 12
@export_range(1.0,12.0,0.5,"suffix:m") var motion_radius := 10.0
@export_flags_3d_physics var motion_layer := 4
@export_flags_3d_physics var motion_mask := 6
signal motion_entered(id:int, body:Node3D)
signal motion_left(id:int)
signal relocation_resolved(id:int, destination:Vector3, accepted:bool)
signal character_impact(id:int, speed:float, power:float, point:Vector3, normal:Vector3)
signal rig_fractured(id:int, joint_index:int, force:float, torque:float)
var _managed_motion: Dictionary={}
var _motion_ids: Array=[]
var _motion_index:=0
var _local_bodies: Dictionary={}
var _candidates: Array=[]
var _cursor:=0
## Freeze the static shapes under this node into the matching X-Ray level at startup.
@export var shared_static_root: Node3D
@export var shared_level := ""
var _collision: GammaXRayCollision
var _world_root: GammaWorld3D
signal world_restored(slot: int)
signal resume_failed(slot: int, reason: String)
var _resume_owner: Node
var _resuming := false
var _restored_slot := -1
var _markers: Array[WeakRef] = []
var _squads: Array[WeakRef] = []
var _air: Node
var _trading := {}
signal object_entered(id: int, section: String)
signal object_left(id: int)
signal reply(token: int, result: Dictionary)
signal alife_resolved(token: int, id: int, section: String, position: Vector3, online: bool, graph: int, cell: int, parent: int)
signal alife_failed(token: int, id: int, status: int)
signal stopped
var _lookups := {}

const Horizon = preload("res://addons/gamma_core/horizon_world.gd")
const Model = preload("res://addons/gamma_core/environment.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
@export var scene_camera: Camera3D
@export_global_file("*.ltx") var filesystem := ""
@export var take_input := true
@export var capture_mouse := true
@export_range(1,30,1,"suffix:Hz") var object_updates := 10
@export_group("Lighting")
@export var weather: Profile
@export_range(0,4,0.01) var sunlight := 1.0
@export_range(0,4,0.01) var fog_density := 1.0
@export_color_no_alpha var sun_tint := Color.WHITE
@export_color_no_alpha var ambient_tint := Color.WHITE
@export_color_no_alpha var fog_tint := Color.WHITE
@export_group("Horizon")
@export_enum("Environment", "Override", "Off") var post_mode := 0
@export_range(0,3) var post_quality := 2
@export var color_grading := true
@export var bloom := true
@export var contact_shading := true
@export var temporal_filter := true
@export_range(0,100,1,"suffix:%") var aim_edge_blur := 65
@export var hdr_lighting := true
@export var wet_reflections := true
@export var direct12_compute := false
## Use the game camera on the GRE graphics queue by default with D3D12.
## Disable explicitly to retain the original R4 scene and interface passes.
@export var native_level:bool=RenderingServer.get_current_rendering_driver_name()=="d3d12"
@export var display_hdr := false
signal display_output(hdr_active: bool, max_linear: float)
var _hdr_window: Window
var _hdr_previous := false
var _last_peak := -1
## Ground plants from level.details in metres. Zero disables drawing.
@export_range(0,56,1,"suffix:m") var ground_cover_distance:=36
var _last_cover:=-1
@export var native_transparency := true
@export var native_characters := true
@export var native_hands := true
@export_range(10,400,1,"suffix:m") var character_distance := 120
@export var trace_characters := true
signal native_skins(world_parts: int, first_person_parts: int, palette_bones: int, ray_triangles: int)
@export_range(60,1500,1,"suffix:m") var native_distance := 550
@export_enum("256","512","1024","2048") var native_texture_size := 1
signal native_frame(frames: int, opaque: int, transparent: int, triangles: int, textures: int, delivered: int, error: int)
@export var ray_shadows := false
@export var ray_reflections := false
@export var ray_bounce := false
@export var ray_fog := false
@export var reflection_probe := true
@export var water_reflections := true
signal water_reflections_active(enabled: bool)
@export var second_bounce := false
@export_range(0,95,1,"suffix:%") var light_history := 72
signal light_transport(probe: bool, two_bounces: bool, accumulated: bool, hdr_bloom: bool)
signal light_passes(probe_draws: int, resolves: int)
signal lighting_path(hdr: bool, reflections: bool, dx12: bool, shadows: bool, mirrors: bool, bounce: bool, fog: bool)
signal lighting_report(active_flags: int, triangles: int, rebuilds: int, dispatches: int, fallback: int)
@export_enum("Off", "Auto", "Manual") var lens_mode := 1
@export_enum("Gameplay", "Inspection", "Cinematic") var focus_style := 0
signal lens_state(weapon_mask: bool, aiming: float, movement: float)
var _subject: WeakRef
var _subject_offset := Vector3.ZERO
var _subject_smoothing := 0.12
@export_range(0.22,500,0.01,"suffix:m") var focus_distance := 2.0
@export_range(1,24,1,"suffix:px") var aperture_radius := 16
signal horizon_applied(revision: int, active_mask: int, size: Vector2i)
signal horizon_state(requested: int, applied: int, active_mask: int, frames: int, size: Vector2i, status: int, accumulated: int)
signal horizon_failed(reason: String)
signal atmosphere_state(cloud_dome: bool, cloud_shadows: bool, multiple_scattering: bool)
var _post_sent := PackedInt32Array()
var _post_waiting := 0
var _post_check := false
var _post_start := 0
var _post_poll := 0
@export_group("Lua")
@export_file("*.lua","*.script") var on_start := ""
@export_multiline var startup_lua := ""
signal startup_finished(result: Dictionary)
var _startup_token := 0
var _placements: Array[WeakRef] = []
var _placement_cursor := 0
var _placement_replies := {}

func _queue_placement(marker: Marker3D):
    _placements.append(weakref(marker))

# Leave command slots for gameplay, scripts and server queries. Retry only
# requests which were never accepted by the native command queue.
func _submit_placements():
    if current.is_empty():
        return
    for i in 4:
        if _placement_cursor == _placements.size():
            _placements.clear()
            _placement_cursor = 0
            return
        if _placement_replies.size()>=8:
            return
        var ref := _placements[_placement_cursor]
        var marker = ref.get_ref()
        if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==self:
            var token: int = execute_lua(marker._command)
            if not token:
                return
            _placement_replies[token] = ref
            marker._token = token
        _placement_cursor += 1

var runtime: RefCounted
var texture: Texture2D
var current := {}
var _eye := Vector3.ZERO
var _forward := Vector3.ZERO
var objects := {}
var _screen: TextureRect
var _surface: MeshInstance3D
var _last_profile := PackedByteArray()
var _shadow_setting := -1
var _weather_tick := 0.0
var _elapsed := 0.0
var _keys := PackedByteArray()
var _buttons := 0
var _motion := Vector2.ZERO
var _wheel := 0
var _captured := false
var _prior_mouse := Input.MOUSE_MODE_VISIBLE
var _focused := true
const SCANS = {
    KEY_ESCAPE:1,KEY_1:2,KEY_2:3,KEY_3:4,KEY_4:5,KEY_5:6,KEY_6:7,KEY_7:8,KEY_8:9,KEY_9:10,KEY_0:11,
    KEY_BACKSPACE:14,KEY_TAB:15,KEY_Q:16,KEY_W:17,KEY_E:18,KEY_R:19,KEY_T:20,KEY_Y:21,KEY_U:22,
    KEY_I:23,KEY_O:24,KEY_P:25,KEY_ENTER:28,KEY_CTRL:29,KEY_A:30,KEY_S:31,KEY_D:32,KEY_F:33,
    KEY_G:34,KEY_H:35,KEY_J:36,KEY_K:37,KEY_L:38,KEY_SHIFT:42,KEY_Z:44,KEY_X:45,KEY_C:46,
    KEY_V:47,KEY_B:48,KEY_N:49,KEY_M:50,KEY_ALT:56,KEY_SPACE:57,KEY_CAPSLOCK:58,
    KEY_F1:59,KEY_F2:60,KEY_F3:61,KEY_F4:62,KEY_F5:63,KEY_F6:64,KEY_F7:65,KEY_F8:66,KEY_F9:67,
    KEY_F10:68,KEY_F11:87,KEY_F12:88,KEY_UP:200,KEY_LEFT:203,KEY_RIGHT:205,KEY_DOWN:208
}

func _gather_shared(node: Node, triangles: PackedVector3Array) -> bool:
    if node is CollisionShape3D and node.get_parent() is StaticBody3D and not node.disabled:
        var transform_to_level: Transform3D = global_transform.affine_inverse()*node.global_transform
        var vertices: PackedVector3Array
        if node.shape is BoxShape3D:
            var mesh := BoxMesh.new()
            mesh.size=node.shape.size
            vertices=mesh.get_faces()
        elif node.shape is ConcavePolygonShape3D:
            vertices=node.shape.get_faces()
        else:
            return false
        if vertices.is_empty() or vertices.size()%3 or triangles.size()+vertices.size()>65536*3:
            return false
        # Godot uses clockwise front faces. Reflection in Z changes winding
        # once more when X-Ray reads the points. Account for mirrored nodes.
        var mirror := transform_to_level.basis.determinant()<0
        for i in range(0,vertices.size(),3):
            triangles.append(transform_to_level * vertices[i])
            triangles.append(transform_to_level * vertices[i+(2 if mirror else 1)])
            triangles.append(transform_to_level * vertices[i+(1 if mirror else 2)])
    for child in node.get_children():
        if not _gather_shared(child,triangles):
            return false
    return true

func _ready():
    _world_root=GammaWorld3D.find_world(self)
    _keys.resize(256)
    set_process(false)
    if filesystem.is_empty():
        var local := OS.get_executable_path().get_base_dir().path_join("GammaXR/local.txt")
        if FileAccess.file_exists(local):
            filesystem = FileAccess.get_file_as_string(local).strip_edges()
    if not ClassDB.class_exists("GammaR4Runtime") or not FileAccess.file_exists(filesystem):
        push_error("Missing GRE R4 runtime or X-Ray filesystem configuration")
        return
    runtime = ClassDB.instantiate("GammaR4Runtime")
    var path := ProjectSettings.globalize_path(filesystem)
    var error: int
    if shared_static_root:
        var triangles:=PackedVector3Array()
        if shared_level.is_empty() or not shared_static_root.is_inside_tree() or not _gather_shared(shared_static_root,triangles) or triangles.is_empty():
            push_error("Invalid shared level or static geometry")
            runtime=null
            return
        error=runtime.start_shared(path,shared_level,triangles)
    else:
        error=runtime.start(path)
    if error:
        runtime = null
        push_error("R4 startup failed (%d)" % error)
        return
    _last_cover=-1
    runtime.set_depth(is_instance_valid(scene_camera))
    _apply_weather()
    var layer := CanvasLayer.new()
    layer.layer = -1
    add_child(layer,false,Node.INTERNAL_MODE_BACK)
    _screen = TextureRect.new()
    _screen.mouse_filter = Control.MOUSE_FILTER_IGNORE
    _screen.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
    _screen.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
    layer.add_child(_screen)
    _screen.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
    _prior_mouse = Input.mouse_mode
    set_process(true)
    _begin_loading()

func _begin_loading():
    _loading=true
    _load_fraction=-1.0
    if is_instance_valid(loading_screen):loading_screen.show()
    loading_started.emit()
    if runtime:_set_progress(0.0)

func _set_progress(value:float):
    if value<=_load_fraction:return
    _load_fraction=value
    if is_instance_valid(loading_bar):
        loading_bar.set_value_no_signal(lerpf(loading_bar.min_value,loading_bar.max_value,value))
    loading_progress.emit(value)

func _update_loading():
    var cycle:int=last_step.load_cycle
    if cycle!=_load_cycle:
        _load_cycle=cycle
        if not _loading:_begin_loading()
    if not _loading or not runtime:return
    if last_step.loading or not last_step.ready:
        if last_step.load_total>0:
            _set_progress(clampf(float(last_step.load_stage)/last_step.load_total,0.0,.99))
        return
    _set_progress(1.0)
    if not runtime:return
    _loading=false
    if is_instance_valid(loading_screen):loading_screen.hide()
    loading_finished.emit()

func is_loading() -> bool:
    return _loading

func load_fraction() -> float:
    return maxf(0.0,_load_fraction)

func _release():
    _keys.fill(0)
    _buttons = 0
    _motion = Vector2.ZERO
    _wheel = 0
    if _captured:
        Input.mouse_mode = _prior_mouse
        _captured = false
    if runtime:
        runtime.send_input(_keys,0,Vector2i.ZERO,0)

func _notification(what: int):
    if what==NOTIFICATION_APPLICATION_FOCUS_OUT:
        _focused = false
        _release()
    elif what==NOTIFICATION_APPLICATION_FOCUS_IN:
        _focused = true

func _input(event: InputEvent):
    if not runtime or not take_input or not _focused or _resuming:
        return
    if event is InputEventKey and not event.echo:
        var scan: int = SCANS.get(event.physical_keycode,0)
        if scan:
            _keys[scan] = int(event.pressed)
    elif event is InputEventMouseMotion:
        _motion += event.screen_relative
    elif event is InputEventMouseButton:
        if event.button_index>=1 and event.button_index<=3:
            var bit: int = 1<<(event.button_index-1)
            _buttons = _buttons|bit if event.pressed else _buttons&~bit
        elif event.pressed:
            if event.button_index==MOUSE_BUTTON_WHEEL_UP:
                _wheel += 120
            if event.button_index==MOUSE_BUTTON_WHEEL_DOWN:
                _wheel -= 120

func execute_lua(code: String) -> int:
    return runtime.execute_lua(code) if runtime else 0

func query_alife(id: int) -> int:
    var token: int = runtime.query_alife(id) if runtime else 0
    if token:
        _lookups[token] = id
    return token

## These methods expose named pins to Orchestrator and other scene scripting languages.
func set_sun_and_fog(sun_factor: float, fog_factor: float) -> void:
    if is_finite(sun_factor) and is_finite(fog_factor):
        sunlight = clampf(sun_factor,0,4)
        fog_density = clampf(fog_factor,0,4)

func set_weather_value(parameter: String, value: int) -> bool:
    if not Model.initialize() or not Model.fields.has(parameter):
        return false
    var settings := Model.profile_values(weather).duplicate() if weather else Model.defaults()
    settings[parameter] = value
    if not Model.validate(settings).is_empty():
        return false
    weather = Model.make_profile(settings)
    return true

func change_weather(profile: Profile) -> void:
    weather = profile
    _weather_tick = 1.0

func inspect_alife(id: int) -> void:
    if not query_alife(id):
        alife_failed.emit(0,id,-1)

func _refresh():
    var snapshot: Dictionary = runtime.snapshot(true)
    if snapshot.is_empty() or snapshot.population==0 or current.get("frame",0)==snapshot.frame:
        return
    var initial := current.is_empty()
    current = snapshot
    if initial and is_instance_valid(_air) and not _air.rooms.is_empty():
        _air.apply_layout()
    if initial and _resuming:
        if is_instance_valid(_resume_owner):
            _resume_owner._resume()
        else:
            _end_resume(-1,"Resume node was removed")
        return
    if _resuming:
        return
    var next := {}
    for i in snapshot.ids.size():
        var id: int = snapshot.ids[i]
        next[id] = {"section":snapshot.sections[i],"position":snapshot.positions[i]}
    var old := objects
    objects = next
    for id in old:
        if not next.has(id) or next[id].section!=old[id].section:
            object_left.emit(id)
    for id in next:
        if not old.has(id) or old[id].section!=next[id].section:
            object_entered.emit(id,next[id].section)
    if _restored_slot>=0:
        var slot := _restored_slot
        _restored_slot = -1
        world_restored.emit(slot)
    elif initial:
        if not on_start.is_empty() or not startup_lua.is_empty():
            var source := FileAccess.get_file_as_string(on_start) if not on_start.is_empty() else startup_lua
            _startup_token = execute_lua(source)
            if not _startup_token:
                push_error("Unable to queue the R4 startup script")
        world_ready.emit()

func _apply_weather():
    var profile := PackedByteArray()
    if weather:
        if not Model.initialize():
            return
        var values := Model.profile_values(weather)
        if not Model.validate(values).is_empty():
            return
        profile = Model.bytes(values,"weather")
    var shadow_setting := 1
    if weather and weather.parameters.has("Shadows"):
        shadow_setting = int(weather.parameters.Shadows!=0)
    if not current.is_empty() and shadow_setting!=_shadow_setting and execute_lua("return gre_r4_lights(%s)"%str(shadow_setting==1)):
        _shadow_setting = shadow_setting
    if profile!=_last_profile and runtime.set_weather(profile):
        _last_profile = profile

func is_compositing_frame() -> bool:
    return is_instance_valid(_surface) and not _surface.is_queued_for_deletion()

func configure_display_hdr(request_hdr: bool) -> void:
    display_hdr = request_hdr

func _restore_output():
    if is_instance_valid(_hdr_window):
        _hdr_window.hdr_output_requested = _hdr_previous
    _hdr_window = null

func _display_peak() -> int:
    if not is_inside_tree() or Engine.is_editor_hint() or DisplayServer.get_name()=="headless":
        return 0
    var window := get_window()
    if _hdr_window!=window:
        _restore_output()
    if not display_hdr or not native_level or post_mode==2 or not window:
        _restore_output()
        return 0
    if not _hdr_window:
        _hdr_window = window
        _hdr_previous = window.hdr_output_requested
        window.hdr_output_requested = true
    var id := window.get_window_id()
    if id<0 or not DisplayServer.window_is_hdr_output_enabled(id):
        return 0
    if get_viewport()!=window and not get_viewport().use_hdr_2d:
        return 0
    var peak := floori(16.0*DisplayServer.window_get_output_max_linear_value(id))
    return mini(peak,511) if peak>16 else 0

func _present(frame: Dictionary):
    var revision:int=frame.get("scene_revision",0)
    if revision!=_geometry_revision:
        _geometry_revision=revision
        geometry_presented.emit(revision)
        if not runtime:return
    _eye = frame.position
    _forward = frame.forward
    var composite: bool = is_instance_valid(scene_camera) and (frame.has("depth") or frame.has("gpu_depth")) and not current.is_empty() and frame.lens>0.01
    if composite and frame.forward.length_squared()>0.1 and frame.up.cross(frame.forward).length_squared()>0.01:
        var size: Vector2i = frame.size
        var screen_size := get_viewport().get_visible_rect().size
        var aspect := screen_size.aspect()
        var crop := minf(1.0,float(size.x)/size.y/maxf(aspect,0.001))
        scene_camera.keep_aspect = Camera3D.KEEP_HEIGHT
        scene_camera.projection = Camera3D.PROJECTION_PERSPECTIVE
        scene_camera.fov = clampf(rad_to_deg(2.0*atan(crop/frame.lens)),1,179)
        scene_camera.look_at_from_position(to_global(frame.position),to_global(frame.position+frame.forward),global_basis*frame.up)
        if not scene_camera.current:
            scene_camera.make_current()
        frame.linear_depth = true
        _surface = Horizon.present_layers(self,_surface,frame)
        texture = _surface.get_meta(&"gamma_color")
        _screen.hide()
        return
    if is_instance_valid(_surface):
        _surface.queue_free()
        _surface = null
        texture = null
    _screen.show()
    var format := Image.FORMAT_RGBAH if frame.get("rgba16f",false) else Image.FORMAT_RGBA8
    if frame.has("gpu_color"):
        texture=frame.gpu_color
        _screen.texture=texture
        texture.set_meta(&"gamma_format",format)
        return
    var img := Image.create_from_data(frame.size.x,frame.size.y,false,format,frame.color)
    if not texture or texture is Texture2DRD:
        texture = ImageTexture.create_from_image(img)
        _screen.texture = texture
    elif texture.get_size()!=Vector2(frame.size) or texture.get_meta(&"gamma_format",Image.FORMAT_RGBA8)!=format:
        texture.set_image(img)
    else:
        texture.update(img)
    texture.set_meta(&"gamma_format",format)

func _process(delta: float):
    if not runtime.active():
        shutdown()
        return
    if not current.is_empty() and not _resuming:
        if _subject:
            _follow_subject(delta)
        _update_post()
        if not runtime:return
    _weather_tick += delta
    if _weather_tick>=0.25:
        _weather_tick = 0
        _apply_weather()
    runtime.set_depth(is_instance_valid(scene_camera))
    runtime.set_lighting(sunlight,fog_density)
    runtime.set_tint(sun_tint,ambient_tint,fog_tint)
    if take_input and _focused and not _resuming:
        if capture_mouse and not _captured and DisplayServer.get_name()!="headless":
            Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
            _captured = true
        if not capture_mouse and _captured:
            _release()
        var d := Vector2i(_motion)
        _motion -= Vector2(d)
        runtime.send_input(_keys,_buttons,d,_wheel)
        _wheel = 0
    else:
        _release()
    var frame: Dictionary = runtime.capture()
    # Drain warm-up surfaces without displaying the rotating precache camera.
    if not frame.is_empty() and not _resuming and not _loading:
        _present(frame)
    for i in 32:
        var result: Dictionary = runtime.poll()
        if result.is_empty():
            break
        if _placement_replies.has(result.token):
            var marker = _placement_replies[result.token].get_ref()
            _placement_replies.erase(result.token)
            if is_instance_valid(marker):
                marker._reply(result.token,result)
            if not runtime:
                return
        if _startup_token==result.token:
            _startup_token = 0
            startup_finished.emit(result)
            if not runtime:
                return
        if _lookups.has(result.token):
            var requested: int = _lookups[result.token]
            _lookups.erase(result.token)
            if result.status==0:
                alife_resolved.emit(result.token,result.id,result.text,result.position,result.online,result.graph,result.node,result.parent)
            else:
                alife_failed.emit(result.token,requested,result.status)
            if not runtime:
                return
        reply.emit(result.token,result)
        if not runtime:
            return
    if not _resuming:
        _submit_placements()
    _elapsed += delta
    if _elapsed>=1.0/object_updates:
        _elapsed = 0
        _refresh()

func _drop_collision():
    if is_instance_valid(_collision):
        remove_child(_collision)
        _collision.queue_free()
    _collision=null

func get_static_collision() -> GammaXRayCollision:
    return _collision

func configure_static_collision(mode: int, layer: int) -> bool:
    if mode<0 or mode>2 or layer<0 or layer>0xffffffff:
        return false
    static_collision=mode
    static_layer=layer
    return true

## Server IDs are sparse. Continue at last.id + 1 until a short page.
func alife_page(first: int, limit: int = 64) -> Array:
    if not runtime or _resuming:
        return []
    var rows: Array = runtime.alife_page(first,limit)
    for row in rows:
        row.position=to_global(row.position)
    return rows

func watch_alife(id: int, enabled: bool = true) -> bool:
    if id<0 or id>=65535:return false
    if not enabled:
        _watched.erase(id)
        return true
    if not _watched.has(id):
        if _watched.size()>=64:return false
        _watched[id]={}
    return true

func _update_watches():
    for id in _watched.keys():
        if not runtime or _resuming:return
        if not _watched.has(id):continue
        var next:=alife_record(id)
        var previous: Dictionary=_watched[id]
        if next==previous:continue
        _watched[id]=next
        if next.is_empty():
            resident_removed.emit(id)
        else:
            resident_changed.emit(id,next.duplicate())

func alife_record(id: int) -> Dictionary:
    var page := alife_page(id,1)
    return page[0] if page.size() and page[0].id==id else {}

## Call on the main thread between steps. The asynchronous execute_lua
## queue is still available for scripts that must run inside CLevel::OnFrame.
func invoke_lua(source: String) -> Dictionary:
    return runtime.invoke_lua(source) if runtime and not _resuming else {}

## Eligible movable shells are integrated by the scene's PhysicsServer3D.
## Releasing the body hands the current pose and velocities back to xrGame.
## Live xrGame components, including inventory children absent from the visual list.
## Positions are level local. Use alife_record for offline objects.
func read_entity(id: int, first: int=0) -> GammaGameEntity:
    if not runtime or _resuming or id<0 or id>=65535 or first<0 or first>=65535:
        return null
    return runtime.read_entity(id,first)

## Move a character or an articulated shell into the physics space of this world.
func inspect_motion(id: int, rig: bool=false) -> Dictionary:
    if not runtime or _resuming:return {}
    var state: Dictionary=runtime.inspect_motion(id,rig)
    if not state.is_empty():
        state.position=to_global(state.position)
        if state.has("velocity"):state.velocity=global_basis*state.velocity
    return state

func get_motion(id: int) -> Node3D:
    return runtime.get_motion(id) if runtime else null

func adopt_character(id: int, layer: int=4, mask: int=7) -> CharacterBody3D:
    return _adopt_motion(id,false,layer,mask) as CharacterBody3D

func adopt_rig(id: int, layer: int=4, mask: int=7) -> Node3D:
    return _adopt_motion(id,true,layer,mask)

func _adopt_motion(id: int, rig: bool, layer: int, mask: int) -> Node3D:
    if not runtime or _resuming or layer<0 or layer>0xffffffff or mask<0 or mask>0xffffffff:
        return null
    var body: Node3D=runtime.adopt_motion(id,self,rig,layer,mask)
    if body and not rig and not set_step_height(id,character_step_height):
        runtime.release_motion(id)
        return null
    if body and id==0 and not rig:
        _sent_stance=-1
        _last_stance=-1
        _sync_stance()
    if body and is_instance_valid(_world_root):
        var key:=StringName("%s/motion/%d"%[_world_root.get_path_to(self),id])
        if not _world_root.track_entity(key,body):
            runtime.release_motion(id)
            return null
    return body

## Joint indices follow inspect_motion(id, true).joints, not bone IDs.
func rig_joint(id:int, index:int) -> Joint3D:
    if index<0 or index>=32:return null
    var holder:=get_motion(id)
    if not holder or holder.is_queued_for_deletion():return null
    return holder.get_node_or_null("Joint_%d"%index) as Joint3D

## Speed in m/s for a guide or rad/s for a rotary actuator. Zero effort releases the motor.
func drive_joint(id:int, index:int, axis:int, speed:float, effort:float) -> bool:
    if not runtime or _resuming:return false
    var joint:=rig_joint(id,index)
    if not joint:return false
    var guide:bool=joint is Generic6DOFJoint3D and joint.get_meta(&"gamma_guide",false)==true
    if guide and axis!=0:return false
    return GammaR4Runtime.set_joint_drive(joint,axis,speed,effort,guide)

func rig_bone(id: int, bone_id: int) -> RigidBody3D:
    var holder:=get_motion(id)
    return holder.get_node_or_null("Bone_%d"%bone_id) as RigidBody3D if holder and bone_id>=0 else null

## Override horizontal intent for one tick. Without an override the GRE body follows xrGame input.
func drive_character(id: int, velocity: Vector3, jump: bool=false, jump_speed: float=5.0) -> bool:
    if not runtime or _resuming or not velocity.is_finite():return false
    velocity.y=0
    return runtime.drive_character(id,velocity,jump,jump_speed)

## Preview the current capsule path in a physics tick. Empty if unavailable.
## The result has "position" in world coordinates and a "clear" flag.
func sweep_character(id:int, destination:Vector3) -> Dictionary:
    if not runtime or _resuming or not destination.is_finite():return {}
    if _managed_motion.has(id) and (not is_instance_valid(_collision) or not _covers_body(destination,3.0)):return {}
    return runtime.sweep_character(id,destination)

## Apply a world-space impulse in newton-seconds on the next Jolt tick.
func apply_character_impulse(id:int, impulse:Vector3) -> bool:
    return runtime!=null and not _resuming and runtime.apply_character_impulse(id,impulse)

## Toggle the gravity contribution for one managed character. Momentum is preserved.
func set_character_gravity(id:int, enabled:bool) -> bool:
    return runtime!=null and not _resuming and id>=0 and id<65535 and runtime.set_character_gravity(id,enabled)

## Returns 1 when gravity is enabled, 0 when disabled, -1 without a managed character.
func character_gravity(id:int) -> int:
    return runtime.character_gravity(id) if runtime and not _resuming and id>=0 and id<65535 else -1

## Set a fallback for a GRE physics body without mapped faces. -1 clears the override.
func set_step_material(index:int, surface:PhysicsBody3D) -> bool:
    if index< -1 or index>0x3fff or not is_instance_valid(surface) or surface.is_queued_for_deletion():return false
    if index<0:
        if surface.has_meta(&"gamma_step_material"):surface.remove_meta(&"gamma_step_material")
    else:
        surface.set_meta(&"gamma_step_material",index)
    return true

## Runtime material index of the current Jolt support, or -1 without a mapped surface.
func floor_material(id:int) -> int:
    return runtime.floor_material(id) if runtime and not _resuming and id>=0 and id<65535 else -1

func player_stance() -> int:
    return runtime.player_stance() if runtime and not _resuming else -1

## Hold a posture until the next command. Pass -1 to restore input control.
func set_player_stance(stance:int) -> bool:
    if stance < -1 or stance>2 or not runtime or _resuming:return false
    if not runtime.set_player_stance(stance):return false
    player_stance_override=stance
    _sent_stance=stance
    return true

func _sync_stance():
    if _sent_stance!=player_stance_override and player_stance()>=0:
        set_player_stance(player_stance_override)

## Queue a change in world coordinates for a GRE-controlled capsule.
## Await relocation_resolved for the overlap test and the actual result.
func request_relocation(id:int, destination:Vector3) -> bool:
    if not runtime or _resuming or not destination.is_finite():return false
    if _managed_motion.has(id) and (not is_instance_valid(_collision) or not _covers_body(destination,3.0)):return false
    return runtime.request_relocation(id,destination)

func request_relocation_to(id:int, marker:Node3D) -> bool:
    if not is_instance_valid(marker) or not marker.is_inside_tree() or marker.is_queued_for_deletion():return false
    return marker.get_world_3d()==get_world_3d() and request_relocation(id,marker.global_position)

func set_step_height(id:int, meters:float) -> bool:
    return runtime!=null and not _resuming and runtime.set_step_height(id,meters)

func set_impact_damage(id:int, scale:float) -> bool:
    return runtime!=null and not _resuming and runtime.set_impact_damage(id,scale)

func release_motion(id: int) -> bool:
    if not runtime or _resuming:return false
    var node:=get_motion(id)
    var ok:bool=runtime.release_motion(id)
    _untrack_retired(node,"motion",id)
    return ok

func inspect_body(id: int) -> Dictionary:
    if not runtime or _resuming:return {}
    var info: Dictionary=runtime.inspect_body(id)
    if not info.is_empty():
        info.transform=global_transform*info.transform
        info.linear_velocity=global_basis*info.linear_velocity
        info.angular_velocity=global_basis*info.angular_velocity
    return info

## Grab a nearby single-body prop. The actual contact is checked at the next physics tick.
func grab_body(id:int) -> bool:
    if not runtime or _resuming or not player_grab_enabled or id<=0 or id>=65535 or runtime.player_grip()!=-1:return false
    return runtime.set_player_grip(id)

func held_body() -> int:
    return _held_id if _grip_attached and is_instance_valid(_held) and not _held.is_queued_for_deletion() else -1

func drop_body() -> bool:
    if not runtime or _resuming or (runtime.player_grip()<0 and _held_id<0):return false
    runtime.set_player_grip(-1)
    _end_grip()
    return true

func _end_grip():
    var id:=_held_id
    var notify:=_grip_attached
    _grip_attached=false
    var owned:=_grip_created and is_instance_valid(_held) and get_body(id)==_held
    _held=null
    _held_id=-1
    _grip_created=false
    if owned:release_body(id)
    if notify:body_dropped.emit(id)

func _start_grip(id:int,eye:Vector3) -> bool:
    var existing:=get_body(id)
    var point:Vector3
    var mass:float
    if existing:
        point=existing.global_position
        mass=existing.mass
    else:
        if not scene_body_layer or not static_layer:return false
        var info:=inspect_body(id)
        if info.is_empty():return false
        point=info.transform.origin
        mass=info.mass
        if not _covers_body(point,info.size.length()*.5+info.center.length()+.5):return false
    if mass>grab_mass_limit or eye.distance_to(point)>grab_reach:return false
    var prop:=existing if existing else adopt_body(id,scene_body_layer,scene_body_mask|static_layer)
    if not prop:return false
    if prop.freeze:
        if not existing:release_body(id)
        return false
    _held=prop
    _held_id=id
    _grip_created=not existing
    return true

func _sync_grip(delta:float):
    var wanted:int=runtime.player_grip()
    if _held_id>=0 and wanted!=_held_id:
        _end_grip()
        if not runtime or _resuming:return
        wanted=runtime.player_grip()
    if wanted<0:return
    var player:=get_motion(0) as CharacterBody3D
    var eye:=eye_position()
    var direction:=look_direction()
    if not is_finite(grab_reach) or not is_finite(grab_force_limit) or not is_finite(grab_hold_distance) or not is_finite(grab_mass_limit) or grab_force_limit<=0 or grab_hold_distance<=0:
        drop_body()
        return
    if not player_grab_enabled or not player or not eye.is_finite() or direction.is_zero_approx() or eye.distance_to(player.global_position)>2.6:
        drop_body()
        return
    var fresh:=_held_id<0
    if fresh and not _start_grip(wanted,eye):
        drop_body()
        return
    if not is_instance_valid(_held) or _held.is_queued_for_deletion() or get_body(wanted)!=_held or _held.freeze or _held.mass>grab_mass_limit:
        drop_body()
        return
    var center:=_held.to_global(_held.center_of_mass)
    if center.distance_to(eye)>grab_reach+.5 or not _covers_body(center,.5):
        drop_body()
        return
    var ray:=PhysicsRayQueryParameters3D.create(eye,center,static_layer|scene_body_mask,[player.get_rid(),_held.get_rid()])
    if not get_world_3d().direct_space_state.intersect_ray(ray).is_empty():
        drop_body()
        return
    # Implicit spring, bounded force. Keep collision response and angular motion in Jolt.
    var offset:=eye+direction*minf(grab_hold_distance,grab_reach)-center
    var rate:=minf(14.0,.45/maxf(.001,delta))
    var acceleration:=(offset*rate*rate+(player.velocity-_held.linear_velocity)*(2.0*rate))/pow(1.0+delta*rate,2)
    _held.sleeping=false
    _held.apply_central_force((acceleration*_held.mass).limit_length(grab_force_limit))
    if fresh:
        _grip_attached=true
        body_grabbed.emit(wanted,_held)

func get_body(id: int) -> RigidBody3D:
    return runtime.get_body(id) if runtime else null

func adopt_body(id: int, layer: int=1, mask: int=1) -> RigidBody3D:
    if not runtime or _resuming or layer<0 or layer>0xffffffff or mask<0 or mask>0xffffffff:
        return null
    var node: RigidBody3D=runtime.adopt_body(id,self,layer,mask)
    if node and is_instance_valid(_world_root):
        var key:=StringName("%s/physics/%d"%[_world_root.get_path_to(self),id])
        if not _world_root.track_entity(key,node):
            runtime.release_body(id)
            return null
    return node

func release_body(id: int) -> bool:
    if not runtime:return false
    var node:=get_body(id)
    var ok:bool=runtime.release_body(id)
    _untrack_retired(node,"physics",id)
    return ok

# Native owners queue deletion. Release the registry key now so a new body
# can claim the same entity in this tick without waiting for tree_exiting.
func _untrack_retired(node:Node3D,group:String,id:int):
    if is_instance_valid(node) and node.is_queued_for_deletion() and is_instance_valid(_world_root):
        var key:=StringName("%s/%s/%d"%[_world_root.get_path_to(self),group,id])
        _world_root.release_entity(key,node)

func physics_body(id: int, impulse: Vector3 = Vector3.ZERO) -> Dictionary:
    if not runtime or _resuming or not impulse.is_finite():
        return {}
    var body:=get_body(id)
    if body:
        if impulse.length_squared()>10000.0*10000.0:return {}
        # The backend may still be installing shapes on the adoption tick.
        # Apply the central impulse from the authoritative mass even then.
        if not impulse.is_zero_approx():
            body.sleeping=false
            body.linear_velocity+=impulse/body.mass
        return {"mass":body.mass,"velocity":body.linear_velocity,"scene_body":true}
    var axes := global_basis.orthonormalized()
    var state: Dictionary=runtime.physics_body(id,axes.transposed()*impulse)
    if not state.is_empty():
        state.velocity=axes*state.velocity
    return state

func _physics_process(delta: float):
    if runtime and delta>0:
        if _last_cover!=ground_cover_distance and runtime.set_ground_cover_distance(ground_cover_distance):
            _last_cover=ground_cover_distance
        _sync_stance()
        last_step=runtime.step(delta)
        if not runtime.active():
            shutdown()
            return
        if not last_step.is_empty():
            # R4 registers its controls while loading, before xrGame publishes
            # a Lua service. Prime the renderer at the first safe fiber yield.
            if not last_step.render_ready:
                _post_sent.clear()
                _post_waiting=0
            elif _post_sent.is_empty():
                _update_post(true)
                if not runtime:return
            _update_loading()
            if not runtime:return
        if not last_step.is_empty() and last_step.ready and not _resuming:
            var stance:=player_stance()
            if stance!=_last_stance:
                _last_stance=stance
                if stance>=0:player_stance_changed.emit(stance)
                if not runtime or _resuming:return
            for event in runtime.take_motion_events():
                if event.has("floor_material"):
                    floor_material_changed.emit(event.id,event.floor_material)
                elif event.has("destination"):
                    relocation_resolved.emit(event.id,event.destination,event.accepted)
                elif event.has("joint"):
                    rig_fractured.emit(event.id,event.joint,event.force,event.torque)
                else:
                    character_impact.emit(event.id,event.speed,event.power,event.point,event.normal)
                if not runtime or _resuming:return
            simulation_advanced.emit(last_step.tick,last_step.frame,last_step.time_ms)
            _update_watches()
            for i in 128:
                if not runtime or _resuming:
                    break
                var message: Dictionary=runtime.pop_event()
                if message.is_empty():
                    break
                script_event.emit(message.name,message.data)
    var enabled := static_collision==1 or (static_collision==0 and is_instance_valid(_world_root))
    if not enabled or not runtime or current.is_empty() or _resuming:
        if not _resuming:
            if _held_id>=0 or (runtime and runtime.player_grip()>=0):drop_body()
            release_local_motion()
            release_local_bodies()
        _drop_collision()
        return
    if not is_instance_valid(_collision):
        _collision=GammaXRayCollision.new()
        if not _collision.attach_runtime(runtime):
            _collision.free()
            _collision=null
            return
        _collision.name="StaticGeometry"
        _collision.collision_layer=static_layer
        _collision.live_window_changed.connect(func(cell,faces):collision_changed.emit(cell,faces))
        _collision.read_failed.connect(func():collision_unavailable.emit())
        add_child(_collision,false,Node.INTERNAL_MODE_BACK)
        if is_instance_valid(_world_root):
            _world_root.track_entity(StringName("%s/cform"%_world_root.get_path_to(self)),_collision)
    _collision.collision_layer=static_layer
    var focus := _world_root.get_observer() if is_instance_valid(_world_root) else null
    var eye:=focus.global_position if focus else to_global(_eye)
    _collision.sync_runtime(eye)
    if motion_policy or not _managed_motion.is_empty():
        _update_motion(eye)
    # Give an explicit grab priority over the rotating proximity scan.
    if runtime and not _resuming:_sync_grip(delta)
    if runtime and not _resuming and (scene_body_limit or not _local_bodies.is_empty()):
        _update_local_bodies(eye,delta)

func configure_motion(policy:int, limit:int, radius:float, layer:int, mask:int) -> bool:
    if policy<0 or policy>3 or limit<1 or limit>64 or not is_finite(radius) or radius<1 or radius>12:
        return false
    if layer<=0 or layer>0xffffffff or mask<0 or mask>0xffffffff:return false
    motion_policy=policy
    motion_limit=limit
    motion_radius=radius
    motion_layer=layer
    motion_mask=mask
    if not policy:release_local_motion()
    return true

func _return_motion(id:int):
    var body:Node3D=get_motion(id)
    var previous:Dictionary=_managed_motion[id]
    _managed_motion.erase(id)
    if body and previous.instance==body.get_instance_id():
        release_motion(id)
    motion_left.emit(id)

func release_local_motion():
    for id in _managed_motion.keys():
        if _managed_motion.has(id):_return_motion(id)
    _motion_ids.clear()
    _motion_index=0

func _near_motion(id:int,eye:Vector3) -> bool:
    if not objects.has(id) or get_motion(id) or get_body(id):return false
    var point:=to_global(objects[id].position)
    if point.distance_to(eye)>motion_radius or not _covers_body(point,3.0):return false
    var data:=read_entity(id)
    if not data or data.parent_id()!=-1:return false
    var rig:=not (data.is_living() and data.alive())
    if rig and (motion_policy!=3 or not data.has_shell()):return false
    var mask:=motion_mask|static_layer
    var body:=_adopt_motion(id,rig,motion_layer,mask)
    if not body:return false
    _managed_motion[id]={"instance":body.get_instance_id(),"rig":rig,"layer":motion_layer,"mask":mask}
    motion_entered.emit(id,body)
    return true

func _update_motion(eye:Vector3):
    var enabled:=motion_policy>0 and motion_layer!=0 and static_layer!=0
    for id in _managed_motion.keys():
        if not _managed_motion.has(id):continue
        var body:=get_motion(id)
        var old:Dictionary=_managed_motion[id]
        var keep:bool=enabled and body!=null and body.get_instance_id()==old.instance and objects.has(id)
        keep=keep and (id==0 or motion_policy>=2) and (not old.rig or motion_policy==3)
        keep=keep and old.layer==motion_layer and old.mask==(motion_mask|static_layer)
        if keep:
            var point:=to_global(objects[id].position) if old.rig else body.global_position
            keep=point.distance_to(eye)<motion_radius+2.0 and _covers_body(point,3.0)
        if not keep or (id!=0 and _managed_motion.size()>motion_limit):_return_motion(id)
    if not enabled or not is_instance_valid(_collision) or not _collision.gamma_collision_ready(eye):return
    if _managed_motion.size()<motion_limit:_near_motion(0,eye)
    if motion_policy<2 or _managed_motion.size()>=motion_limit:return
    if _motion_index>=_motion_ids.size():
        _motion_ids=objects.keys()
        _motion_index=0
    for i in 32:
        if _motion_index>=_motion_ids.size():break
        var id:int=_motion_ids[_motion_index]
        _motion_index+=1
        if id!=0 and _near_motion(id,eye):break

func configure_scene_bodies(limit: int, radius: float, layer: int, mask: int) -> bool:
    if limit<0 or limit>256 or not is_finite(radius) or radius<1.0 or radius>12.0:
        return false
    if layer<1 or layer>0xffffffff or mask<0 or mask>0xffffffff:return false
    scene_body_limit=limit
    scene_body_radius=radius
    scene_body_layer=layer
    scene_body_mask=mask
    if limit==0:release_local_bodies()
    return true

func local_body_count() -> int:
    return _local_bodies.size()

func release_local_bodies():
    for id in _local_bodies.keys():
        if get_body(id)==_local_bodies[id].node:release_body(id)
    _local_bodies.clear()
    _candidates.clear()
    _cursor=0

func _covers_body(point: Vector3, radius: float) -> bool:
    var margin:=Vector3.ONE*radius
    return _collision.covers_point(point-margin) and _collision.covers_point(point+margin)

func _update_local_bodies(eye: Vector3, delta: float):
    var limit:=clampi(scene_body_limit,0,256) if scene_body_layer and static_layer else 0
    var radius:=clampf(scene_body_radius,1.0,12.0)
    # Release with hysteresis and a velocity margin before the static window moves.
    for id in _local_bodies.keys():
        var body:=get_body(id)
        if not body or body!=_local_bodies[id].node:
            _local_bodies.erase(id)
            continue
        var margin:float=_local_bodies[id].margin+body.linear_velocity.length()*delta*2.0
        if _local_bodies.size()>limit or body.global_position.distance_to(eye)>radius+2.0 or not _covers_body(body.global_position,margin):
            release_body(id)
            _local_bodies.erase(id)
        else:
            body.collision_layer=scene_body_layer
            body.collision_mask=scene_body_mask|static_layer
    if _local_bodies.size()>=limit or not _collision.gamma_collision_ready(eye):return
    if _cursor>=_candidates.size():
        _candidates=objects.keys()
        _cursor=0
    var acquired:=0
    # Bound both inspection and shape creation per tick. Manual ownership is independent.
    for i in 32:
        if _cursor>=_candidates.size() or _local_bodies.size()>=limit or acquired>=2:break
        var id:int=_candidates[_cursor]
        _cursor+=1
        if not objects.has(id) or get_body(id) or to_global(objects[id].position).distance_to(eye)>radius:continue
        var info:=inspect_body(id)
        if info.is_empty():continue
        var margin:float=info.size.length()*0.5+info.center.length()+0.5
        if not _covers_body(info.transform.origin,margin+info.linear_velocity.length()*delta*2.0):continue
        var body:=adopt_body(id,scene_body_layer,scene_body_mask|static_layer)
        if body:
            _local_bodies[id]={"node":body,"margin":margin}
            acquired+=1

func shutdown():
    _end_grip()
    _geometry_revision=0
    if _loading and is_instance_valid(loading_screen):loading_screen.hide()
    _loading=false
    _load_cycle=0
    _load_fraction=-1.0
    release_local_motion()
    release_local_bodies()
    _watched.clear()
    last_step={}
    _drop_collision()
    _restore_output()
    set_process(false)
    if runtime:
        _release()
        runtime.stop()
        runtime = null
        if is_instance_valid(_surface):
            _surface.queue_free()
            _surface = null
        if is_instance_valid(_screen):
            _screen.texture = null
        texture = null
        current = {}
        _eye = Vector3.ZERO
        _forward = Vector3.ZERO
        objects = {}
        _lookups.clear()
        _trading.clear()
        _placement_replies.clear()
        _placements.clear()
        _placement_cursor = 0
        stopped.emit()

func _exit_tree():
    shutdown()

# Coordinates exposed by these helpers are in GRE world space.
func has_active_object(id: int) -> bool:
    return objects.has(id)

func active_object_position(id: int) -> Vector3:
    return to_global(objects[id].position) if objects.has(id) else Vector3.INF

func active_object_section(id: int) -> String:
    return objects[id].section if objects.has(id) else ""

func nearby_objects(origin: Vector3, radius_m: float, section_filter: String) -> PackedInt32Array:
    var ids := PackedInt32Array()
    if not origin.is_finite() or not is_finite(radius_m) or radius_m<0:
        return ids
    for id in objects:
        var item: Dictionary = objects[id]
        if not section_filter.is_empty() and not item.section.matchn(section_filter):
            continue
        if origin.distance_squared_to(to_global(item.position))<=radius_m*radius_m:
            ids.append(id)
    return ids

func nearest_object(origin: Vector3, radius_m: float, section_filter: String) -> int:
    var best := -1
    var distance := INF
    for id in nearby_objects(origin,radius_m,section_filter):
        var d := origin.distance_squared_to(active_object_position(id))
        if d<distance or (d==distance and id<best):
            best = id
            distance = d
    return best

func set_player_input(active: bool, lock_pointer: bool) -> void:
    take_input = active
    capture_mouse = lock_pointer
    if runtime and not active:
        _release()

func set_light_colors(direct: Color, ambient: Color, fog: Color) -> void:
    sun_tint = direct
    ambient_tint = ambient
    fog_tint = fog

func eye_position() -> Vector3:
    return to_global(_eye) if not current.is_empty() else Vector3.INF

func look_direction() -> Vector3:
    return (global_basis*_forward).normalized() if not current.is_empty() else Vector3.ZERO

func is_looking_at(point: Vector3, max_distance: float, half_angle_degrees: float) -> bool:
    if current.is_empty() or not point.is_finite() or not is_finite(max_distance) or max_distance<=0 or half_angle_degrees<0 or half_angle_degrees>180:
        return false
    var delta := point-eye_position()
    var direction := look_direction()
    return direction!=Vector3.ZERO and delta.length_squared()<=max_distance*max_distance and direction.dot(delta.normalized())>=cos(deg_to_rad(half_angle_degrees))

func _register_resume(owner_node: Node) -> bool:
    if not current.is_empty() or is_instance_valid(_resume_owner):
        return false
    _resume_owner = owner_node
    _resuming = true
    return true

func _end_resume(slot: int, reason: String):
    if not _resuming:
        return
    _resuming = false
    _resume_owner = null
    if not reason.is_empty():
        resume_failed.emit(slot,reason)
        if runtime:
            shutdown()
        return
    _restored_slot = slot
    _elapsed = 1.0

func _marker_snapshot() -> Dictionary:
    var markers := {}
    for ref in _markers:
        var marker = ref.get_ref()
        if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==self:
            markers[str(get_path_to(marker))] = [marker.section,marker.spawned_id]
    return markers

func _restore_markers(saved: Dictionary):
    for ref in _markers:
        var marker = ref.get_ref()
        if is_instance_valid(marker) and marker.is_inside_tree() and marker.world==self:
            var state = saved.get(str(get_path_to(marker)),[])
            if state is Array and state.size()==2 and state[0]==marker.section and state[1] is int and state[1]>=-1 and state[1]<65535:
                marker._rebind(state[1])

func _squad_nodes() -> Dictionary:
    var nodes := {}
    for ref in _squads:
        var node = ref.get_ref()
        if is_instance_valid(node) and node.is_inside_tree() and node.world==self:
            nodes[str(get_path_to(node))] = node
    return nodes

## Settings are sent only when the effective configuration changes. Sending
## is separate from acknowledgement by the render thread.
func configure_horizon(quality: int, grade: bool, glow: bool, contacts: bool, temporal: bool) -> bool:
    if quality<0 or quality>3:
        return false
    post_mode = 1
    post_quality = quality
    color_grading = grade
    bloom = glow
    contact_shading = contacts
    temporal_filter = temporal
    return true

func configure_lens(mode: int, metres: float, pixels: int) -> bool:
    if mode<0 or mode>2 or not is_finite(metres) or metres<0.22 or metres>500 or pixels<1 or pixels>24:
        return false
    if post_mode==0 and weather and Model.initialize():
        var v := Model.profile_values(weather)
        if Model.validate(v).is_empty():
            configure_horizon(v.Effects,true,v.Bloom>0,v.Contacts!=0,v.TAA!=0)
    post_mode = 1
    _subject = null
    lens_mode = mode
    focus_distance = metres
    aperture_radius = pixels
    return true

func focus_on_point(point: Vector3, pixels: int) -> bool:
    if current.is_empty() or not point.is_finite() or look_direction().is_zero_approx():
        return false
    var distance := (point-eye_position()).dot(look_direction())/global_basis.z.length()
    return configure_lens(2,distance,pixels)

func set_focus_style(style: int) -> bool:
    if style<0 or style>2:
        return false
    focus_style = style
    return true

func track_focus(subject: Node3D, local_offset: Vector3, seconds: float, pixels: int) -> bool:
    if not is_instance_valid(subject) or not subject.is_inside_tree() or not local_offset.is_finite() or not is_finite(seconds) or seconds<0 or seconds>5:
        return false
    if not focus_on_point(subject.to_global(local_offset),pixels):
        return false
    _subject = weakref(subject)
    _subject_offset = local_offset
    _subject_smoothing = seconds
    return true

func _follow_subject(delta: float):
    var target := _subject.get_ref() as Node3D
    if not is_instance_valid(target) or not target.is_inside_tree() or not target.is_visible_in_tree():
        _subject = null
        lens_mode = 1
        return
    var z := (target.to_global(_subject_offset)-eye_position()).dot(look_direction())/global_basis.z.length()
    if not is_finite(z) or z<0.22 or z>500:
        _subject = null
        lens_mode = 1
        return
    # Interpolate dioptres to avoid large focus jumps near the camera.
    var weight := 1.0 if _subject_smoothing==0 else 1.0-exp(-delta/_subject_smoothing)
    focus_distance = 1.0/lerpf(1.0/maxf(0.22,focus_distance),1.0/z,weight)

func use_environment_post(enabled: bool) -> void:
    _subject = null
    post_mode = 0 if enabled else 2

func configure_aim_blur(percent: int) -> bool:
    if percent<0 or percent>100:
        return false
    aim_edge_blur = percent
    return true

func configure_native_frame(enabled: bool, transparency: bool, distance_m: int, texture_size: int) -> bool:
    if distance_m<60 or distance_m>1500 or texture_size<0 or texture_size>3:
        return false
    native_level = enabled
    native_transparency = transparency
    native_distance = distance_m
    native_texture_size = texture_size
    return true

func configure_native_characters(characters: bool, hands: bool, distance_m: int, ray_geometry: bool = true) -> bool:
    if distance_m<10 or distance_m>400:
        return false
    native_characters = characters
    native_hands = hands
    character_distance = distance_m
    trace_characters = ray_geometry
    return true

func set_water_reflections(enabled: bool) -> void:
    water_reflections = enabled

func configure_light_transport(probe: bool, two_bounces: bool, history_percent: int) -> bool:
    if history_percent<0 or history_percent>95:
        return false
    reflection_probe = probe
    second_bounce = two_bounces
    light_history = history_percent
    return true

func configure_render_path(hdr: bool, reflections: bool, dx12: bool, shadows: bool, mirrors: bool, bounce: bool, fog: bool) -> bool:
    if (not dx12 and (shadows or mirrors or bounce or fog)) or (mirrors and not reflections):
        return false
    if post_mode!=1:
        if weather and Model.initialize() and Model.validate(Model.profile_values(weather)).is_empty():
            var v := Model.profile_values(weather)
            configure_horizon(v.Effects,true,v.Bloom>0,v.Contacts!=0,v.TAA!=0)
            lens_mode = 1 if v.Autofocus else 0
        post_mode = 1
    hdr_lighting = hdr
    wet_reflections = reflections
    direct12_compute = dx12
    ray_shadows = shadows
    ray_reflections = mirrors
    ray_bounce = bounce
    ray_fog = fog
    return true

func request_horizon_state() -> bool:
    if not runtime or current.is_empty():
        return false
    _post_check = true
    return true

func _post_key() -> PackedInt32Array:
    var mask := 0
    var quality := post_quality
    var cm := 0
    var atmosphere := 0
    if weather and Model.initialize():
        var v := Model.profile_values(weather)
        if Model.validate(v).is_empty():
            atmosphere = (0 if v.Clouds else 32) | (0 if v.MultipleScatter else 64)
            if post_mode==0:
                quality = int(v.Effects)
                mask = 1 | (2 if v.Bloom>0 else 0) | (4 if v.Autofocus else 0) | (8 if v.Contacts else 0) | (16 if v.TAA else 0)
                if v.Reflections>0:
                    mask |= 256
                if hdr_lighting:
                    mask |= 128
                if direct12_compute:
                    mask |= 512
                    if v.Shadows==2:
                        mask |= 1024 | (int(v.RayReflection!=0 and v.Reflections>0)<<11) | (int(v.RayGI!=0)<<12) | (int(v.RayFog!=0)<<13)
    if post_mode==1:
        mask = int(color_grading) | (int(bloom)<<1) | (int(lens_mode!=0)<<2) | (int(contact_shading)<<3) | (int(temporal_filter)<<4)
        mask |= (int(hdr_lighting)<<7) | (int(wet_reflections)<<8)
        if direct12_compute:
            mask |= 512 | (int(ray_shadows)<<10) | (int(ray_reflections and wet_reflections)<<11) | (int(ray_bounce)<<12) | (int(ray_fog)<<13)
        if lens_mode==2:
            cm = roundi(focus_distance*100)
    var output := aperture_radius
    var peak := _display_peak()
    if _last_peak!=peak:
        _last_peak = peak
        display_output.emit(peak>0,maxf(1.0,peak/16.0))
    if native_level and post_mode!=2:
        output |= peak<<22
        quality |= (int(not native_characters)<<4) | (int(not native_hands)<<5) | (character_distance<<6) | (int(not trace_characters)<<15)
        mask |= 512
        if post_mode==0 and not weather:
            mask |= 1|2|128|256
        if post_mode==1:
            mask |= (int(ray_shadows)<<10) | (int(ray_reflections and wet_reflections)<<11) | (int(ray_bounce)<<12) | (int(ray_fog)<<13)
        output |= (int(native_transparency)<<8) | (native_texture_size<<9) | (native_distance<<11)
    if mask&512:
        if reflection_probe and (mask&(256|4096)):
            mask |= 16384
        if second_bounce and (mask&4096):
            mask |= 32768
        if water_reflections and (mask&256) and (native_level or (mask&(16384|2048))):
            mask |= 1<<30
        mask |= clampi(light_history,0,95)<<23
    if mask&4:
        mask |= aim_edge_blur<<16
    mask |= atmosphere
    if mask==0 or OS.get_cmdline_args().has("--gre-basic-r4") or OS.get_cmdline_user_args().has("--gre-basic-r4"):
        return PackedInt32Array([0,0,0,0])
    return PackedInt32Array([mask,quality | (focus_style<<2),cm,output])

func _update_post(prime:bool=false):
    if not last_step.get("render_ready",false):return
    var now:=Time.get_ticks_msec()
    if not prime and now<_post_poll and not _post_check:return
    _post_poll=now+(16 if _subject else 75)
    var key:=_post_key()
    if not runtime:return
    var changed:=key!=_post_sent
    if not changed and not _post_check and not _post_waiting:return
    var fields:PackedInt32Array=runtime.horizon_options(key if changed else PackedInt32Array())
    if fields.size()!=33:
        _post_waiting=0
        _post_check=false
        horizon_failed.emit("R4 rejected the render profile")
        return
    if changed:
        _post_sent=key
        _post_waiting=fields[0]
        _post_start=0 if prime else now
    if prime:return
    _post_check=false
    if _post_start==0:_post_start=now
    if _post_waiting and fields[1]!=_post_waiting and now-_post_start>6000:
        _post_waiting=0
        horizon_failed.emit("Horizon render acknowledgement timed out")
        return
    native_skins.emit(fields[29],fields[30],fields[31],fields[32])
    native_frame.emit(fields[22],fields[23],fields[24],fields[25],fields[26],fields[27],fields[28])
    var requested := fields[0]
    var applied := fields[1]
    var mask := fields[2]
    var size := Vector2i(fields[4],fields[5])
    var status := fields[6]
    if not changed and _post_waiting and status<0:
        _post_waiting = 0
        horizon_failed.emit("R4 post pass failed (%d)"%status)
    if _post_waiting and applied==_post_waiting:
        _post_waiting = 0
        horizon_applied.emit(applied,mask,size)
    var active := fields[12]
    var transport := fields[20]
    water_reflections_active.emit(bool(transport&4))
    light_transport.emit(bool(transport&1),bool(transport&2),fields[19]!=0,fields[21]!=0)
    light_passes.emit(fields[17],fields[18])
    lighting_report.emit(active,fields[13],fields[14],fields[15],fields[16])
    lighting_path.emit(bool(active&128),bool(active&256),bool(active&512),bool(active&1024),bool(active&2048),bool(active&4096),bool(active&8192))
    lens_state.emit(fields[9]!=0,fields[10]*.001,fields[11]*.001)
    var sky := fields[8]
    atmosphere_state.emit(bool(sky&1),bool(sky&2),bool(sky&4))
    horizon_state.emit(requested,applied,mask,fields[3],size,status,fields[7])

func configure_ground_cover(metres:int) -> bool:
    if metres<0 or metres>56:return false
    ground_cover_distance=metres
    return true

func ground_cover_draws() -> int:
    return last_step.get("cover_draws",0)

func ground_cover_instances() -> int:
    return last_step.get("cover_instances",0)

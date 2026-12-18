@tool
extends Node3D
class_name GammaEnvironment

const Model = preload("res://addons/gamma_core/environment.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
const Lighting = preload("res://addons/gamma_core/lighting.gd")
const Weather = preload("res://addons/gamma_core/weather_particles.gd")

@export var preset: Profile
var _rig: Node3D
var _revision := ""
var _elapsed := 0.0
var _cooldown := 0.0

func _enter_tree():
    add_to_group(&"_gamma_environments")

func gamma_environment_profile() -> Profile:
    return preset

func _exit_tree():
    _release()

func _release():
    if is_instance_valid(_rig):
        _rig.queue_free()
    _rig = null
    _revision = ""

func _process(delta: float):
    _cooldown -= delta
    _elapsed += delta
    if _cooldown>0:
        return
    _cooldown = 0.15
    var root := owner if owner else self
    if not is_visible_in_tree() or Model.component(root)!=self:
        if _rig:
            _release()
        return
    # The mod supplies its own environment for its imported preview.
    if Engine.is_editor_hint() and root.is_in_group(&"_gamma_external_lighting"):
        if _rig:
            _release()
        return
    var info := Model.inspect(root)
    if not info.ok:
        return
    var changed: bool = info.revision!=_revision
    if changed:
        _elapsed = 0
        _revision = info.revision
    var v: Dictionary = info.values
    if not _rig:
        _rig = Node3D.new()
        _rig.name = "GammaLighting"
        _rig.set_meta("gamma_origin",Vector3.ZERO)
        add_child(_rig,false,Node.INTERNAL_MODE_BACK)
        var sun := DirectionalLight3D.new()
        sun.name = "Sun"
        _rig.add_child(sun)
        var sky := WorldEnvironment.new()
        sky.name = "Atmosphere"
        var env := Environment.new()
        env.background_mode = Environment.BG_COLOR
        env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
        env.ambient_light_color = Color(0.72,0.78,0.87)
        env.tonemap_mode = Environment.TONE_MAPPER_ACES
        # Respect an existing WorldEnvironment in the author's scene.
        if root.find_children("*","WorldEnvironment",true,true).is_empty():
            sky.environment = env
            _rig.add_child(sky)
        else:
            sky.free()
    if not changed and v.DayMinutes==0 and v.FrontSeconds==0:
        return
    if v.DayMinutes>0:
        v.StartHour = fmod(v.StartHour+_elapsed*0.4/v.DayMinutes,24.0)
    if v.FrontSeconds>0:
        var front := 0.5-0.5*cos(TAU*_elapsed/v.FrontSeconds)
        v.Rain = lerpf(v.Rain,v.RainPeak,front)
        v.Cloud = lerpf(v.Cloud,v.CloudPeak,front)
    Lighting.apply(_rig,v)
    Weather.apply(_rig,v)

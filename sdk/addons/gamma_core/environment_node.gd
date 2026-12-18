@tool
extends Node3D
class_name GammaEnvironment

const Model = preload("res://addons/gamma_core/environment.gd")
const Profile = preload("res://addons/gamma_core/environment_preset.gd")
const Lighting = preload("res://addons/gamma_core/lighting.gd")
const Weather = preload("res://addons/gamma_core/weather_particles.gd")

@export var preset: Profile
## Optional GammaR4World for its supported subset of weather and lighting.
@export var r4_world: Node
signal profile_changed(profile: Profile)
signal transition_finished
signal profile_rejected(reason: String)
var _from := {}
var _to := {}
var _duration := 0.0
var _progress := 0.0
var _last_step := 0.0
var _clock_key := Vector3i(-1,-1,-1)
var _rig: Node3D
var _revision := ""
var _elapsed := 0.0
var _cooldown := 0.0
var _compositing := false

func _enter_tree():
    add_to_group(&"_gamma_environments")
    if not Engine.is_editor_hint() and preset:
        _sync_r4()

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
    if not Engine.is_editor_hint() and not _to.is_empty():
        _transition_step(delta)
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
        var key := Vector3i(info.values.StartHour,info.values.DayMinutes,info.values.FrontSeconds)
        if key!=_clock_key:
            _elapsed = 0
            _clock_key = key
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
    var composite: bool = not Engine.is_editor_hint() and is_instance_valid(r4_world) and r4_world.has_method("is_compositing_frame") and r4_world.is_compositing_frame()
    changed = changed or composite!=_compositing
    _compositing = composite
    if not changed and v.DayMinutes==0 and v.FrontSeconds==0:
        return
    if v.DayMinutes>0:
        v.StartHour = fmod(v.StartHour+_elapsed*0.4/v.DayMinutes,24.0)
    if v.FrontSeconds>0:
        var front := 0.5-0.5*cos(TAU*_elapsed/v.FrontSeconds)
        v.Rain = lerpf(v.Rain,v.RainPeak,front)
        v.Cloud = lerpf(v.Cloud,v.CloudPeak,front)
    Lighting.apply(_rig,v)
    # R4 delivers display-referred colour even when depth is attached. Only
    # neutralise our generated rig. Never modify the author's environment.
    var atmosphere := _rig.get_node_or_null("Atmosphere") as WorldEnvironment
    if atmosphere and atmosphere.environment:
        var env := atmosphere.environment
        env.tonemap_mode = Environment.TONE_MAPPER_LINEAR if composite else Environment.TONE_MAPPER_ACES
        if composite:
            env.tonemap_exposure = 1.0
            env.adjustment_enabled = false
            env.glow_enabled = false
    Weather.apply(_rig,v)

# Blueprint actions use the same schema, ranges and option dependencies as the inspector.
func parameters() -> Dictionary:
    if not Model.initialize():
        return {}
    return Model.profile_values(preset).duplicate() if preset else Model.inherited(self)

func parameter_names() -> PackedStringArray:
    return PackedStringArray(parameters().keys())

func parameter_limits(parameter: String) -> Vector2i:
    if not Model.initialize() or not Model.fields.has(parameter):
        return Vector2i(1,0)
    var bounds: Array = Model.fields[parameter]
    return Vector2i(bounds[0],bounds[1])

func _sync_r4():
    if is_instance_valid(r4_world) and r4_world.has_method("change_weather"):
        r4_world.change_weather(preset)

func _commit(values: Dictionary):
    preset = Model.make_profile(values)
    _cooldown = 0
    _sync_r4()
    profile_changed.emit(preset)

func _reject(reason: String) -> bool:
    profile_rejected.emit(reason)
    return false

func apply_parameters(changes: Dictionary) -> bool:
    var base := parameters()
    if base.is_empty():
        return _reject("Missing environment")
    var edited := Model.edit_values(base,{"changes":changes})
    if not edited.ok:
        return _reject(edited.error)
    _to = {}
    _from = {}
    _commit(edited.values)
    return true

func select_weather(index: int, seconds: float) -> bool:
    if index<0 or index>=Model.PRESETS.size() or not Model.initialize():
        return _reject("Invalid weather")
    var result := Model.edit_values(parameters(),{"preset":index,"changes":{}})
    if not result.ok:
        return _reject(result.error)
    return transition_to(Model.make_profile(result.values),seconds)

func transition_to(profile: Profile, seconds: float) -> bool:
    if not profile or not Model.initialize() or not is_finite(seconds) or seconds<0:
        return _reject("Invalid transition")
    var goal := Model.profile_values(profile).duplicate()
    var problem := Model.validate(goal)
    if not problem.is_empty():
        return _reject(problem)
    Model.normalize(goal,goal)
    var base := parameters()
    if not Model.validate(base).is_empty():
        return _reject("Invalid starting profile")
    _from = base
    _to = goal
    _duration = seconds
    _progress = 0
    _last_step = 0
    if seconds==0:
        _transition_step(0)
    return true

func _transition_step(delta: float):
    _progress += delta
    if _progress>=_duration:
        var final_values := _to
        _to = {}
        _from = {}
        _commit(final_values)
        transition_finished.emit()
        return
    if _progress-_last_step<0.1:
        return
    _last_step = _progress
    var f := smoothstep(0.0,_duration,_progress)
    var v := _from.duplicate()
    # Video switches rebuild the Horizon view. Apply these only at the end.
    for row in Model.schema.weather:
        var key: String = row[0]
        if key in ["Quality","StartHour","DayMinutes","FrontSeconds"]:
            continue
        var value := lerpf(_from[key],_to[key],f)
        if key in ["Azimuth","Heading","BeamYaw","BandYaw"]:
            value = wrapf(_from[key]+wrapf(_to[key]-_from[key],-180,180)*f,-180,180)
        v[key] = roundi(value)
    _commit(v)

func save_profile(slot: int) -> bool:
    return slot>=0 and slot<=99 and Model.export_preset("user://gamma_profile_%d.json"%slot,parameters())==OK

func load_profile(slot: int, seconds: float) -> bool:
    if slot<0 or slot>99:
        return false
    var data := Model.import_preset("user://gamma_profile_%d.json"%slot)
    return data.ok and transition_to(Model.make_profile(data.values),seconds)

func configure_display(height: int, fullscreen: bool, fps_limit: int, vsync: bool, volume: int) -> bool:
    if not Model.initialize():
        return false
    return apply_parameters({"Resolution":Model.schema.rows.find(float(height)),"Fullscreen":int(fullscreen),
        "Limit":Model.schema.caps.find(float(fps_limit)),"Vsync":int(vsync),"Volume":volume})

func configure_lamp(slot: int, position_m: Vector3, range_m: float, tint: Color, energy: float, night_only: bool) -> bool:
    if slot<1 or slot>4 or energy<0 or not position_m.is_finite() or not is_finite(energy) or not is_finite(range_m):
        return _reject("Invalid lamp")
    var k := "Lamp" if slot==1 else "Lamp"+str(slot)
    return apply_parameters({k+"X":roundi(position_m.x*10),k+"Y":roundi(position_m.y*10),k+"Z":roundi(-position_m.z*10),
        k+"Range":roundi(range_m*10),k+"R":roundi(tint.r*100),k+"G":roundi(tint.g*100),k+"B":roundi(tint.b*100),
        k+"Power":roundi(energy*(-100 if night_only else 100))})

func configure_light_opening(position_m: Vector3, radius_m: float, tint: Color, intensity: int) -> bool:
    if not position_m.is_finite() or not is_finite(radius_m):
        return false
    return apply_parameters({"SkyX":roundi(position_m.x*10),"SkyY":roundi(position_m.y*10),"SkyZ":roundi(-position_m.z*10),
        "SkyRadius":roundi(radius_m*10),"SkyRed":roundi(tint.r*100),"SkyGreen":roundi(tint.g*100),"SkyBlue":roundi(tint.b*100),"SkyPower":intensity})

func configure_mist_volume(position_m: Vector3, yaw: int, tilt: int, width: int, length_m: float, density: int) -> bool:
    if not position_m.is_finite() or not is_finite(length_m):
        return false
    return apply_parameters({"BeamX":roundi(position_m.x*10),"BeamY":roundi(position_m.y*10),"BeamZ":roundi(-position_m.z*10),
        "BeamYaw":yaw,"BeamTilt":tilt,"BeamWidth":width,"BeamLength":roundi(length_m*10),"BeamPower":density})

func configure_sun(azimuth_degrees: int, elevation_degrees: int, direct_percent: int, ambient_percent: int, red: int, green: int, blue: int) -> bool:
    return apply_parameters({"Azimuth":azimuth_degrees,"Elevation":elevation_degrees,"Intensity":direct_percent,"Ambient":ambient_percent,"Red":red,"Green":green,"Blue":blue})

func configure_sky(cloud_cover: int, cloud_shadow: int, light_shafts: int, indirect_light: int) -> bool:
    return apply_parameters({"Cloud":cloud_cover,"CloudShade":cloud_shadow,"Shafts":light_shafts,"Bounce":indirect_light})

func configure_fog(density: int, distance_haze: int, height_m: int, falloff_m: int, low_mist: int, fog_red: int, fog_green: int, fog_blue: int) -> bool:
    return apply_parameters({"Mist":density,"Haze":distance_haze,"SeaLevel":height_m,"Falloff":falloff_m,"Bank":low_mist,"FogRed":fog_red,"FogGreen":fog_green,"FogBlue":fog_blue})

func configure_clock(start_hour: int, day_minutes: int, moon_power: int, night_sky: int) -> bool:
    return apply_parameters({"StartHour":start_hour,"DayMinutes":day_minutes,"MoonPower":moon_power,"NightSky":night_sky})

func configure_weather_front(front_seconds: int, rain_peak: int, cloud_peak: int) -> bool:
    return apply_parameters({"FrontSeconds":front_seconds,"RainPeak":rain_peak,"CloudPeak":cloud_peak})

func configure_wind(degrees: int, tenths_m_per_s: int, gusts: int, turbulence: int) -> bool:
    return apply_parameters({"Heading":degrees,"Speed":tenths_m_per_s,"Gusts":gusts,"Turbulence":turbulence})

func configure_precipitation(rain: int, drizzle: int, wetness: int, ripples: int) -> bool:
    return apply_parameters({"Rain":rain,"Drizzle":drizzle,"Wet":wetness,"Ripples":ripples})

func configure_particles(leaves: int, dust: int, pollen: int, air_impulse: int, particle_quality: int) -> bool:
    return apply_parameters({"Leaves":leaves,"Dust":dust,"Pollen":pollen,"Impulse":air_impulse,"Quality":particle_quality})

func configure_color_grade(hundredths_ev: int, contrast: int, saturation: int, bloom: int) -> bool:
    return apply_parameters({"Exposure":hundredths_ev,"Contrast":contrast,"Saturation":saturation,"Bloom":bloom})

func configure_horizon_glow(red: int, green: int, blue: int, azimuth: int, intensity: int) -> bool:
    return apply_parameters({"BandR":red,"BandG":green,"BandB":blue,"BandYaw":azimuth,"BandLight":intensity})

func configure_atmosphere_layers(volume_clouds: bool, multiple_scatter: bool) -> bool:
    return apply_parameters({"Clouds":int(volume_clouds),"MultipleScatter":int(multiple_scatter)})

func configure_image_quality(upscaler: int, quality: int, reflection_mode: int, clouds: bool, contact_shadows: bool, taa: bool, autofocus: bool, multiple_scattering: bool) -> bool:
    return apply_parameters({"Dynamic":upscaler,"Effects":quality,"Reflections":reflection_mode,"Clouds":int(clouds),"Contacts":int(contact_shadows),"TAA":int(taa),"Autofocus":int(autofocus),"MultipleScatter":int(multiple_scattering)})

func configure_shadows_and_rays(shadow_mode: int, rt_reflections: bool, rt_gi: bool, rt_fog: bool) -> bool:
    return apply_parameters({"Shadows":shadow_mode,"RayReflection":int(rt_reflections),"RayGI":int(rt_gi),"RayFog":int(rt_fog)})

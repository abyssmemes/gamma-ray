@tool
extends RefCounted

const PATH := "res://worlds/marsh.scn"
const ROUTE := "res://worlds/yanov.tscn"
const MODEL = preload("res://addons/gamma_ray/environment.gd")
var active: Node3D
var parent: Node3D
var revision := ""

func detach():
    if is_instance_valid(active):
        # This is a transient viewport instance. Never serialize it into Yanov.
        active.queue_free()
    active = null
    parent = null
    revision = ""

func open_assets():
    if FileAccess.file_exists(PATH):
        EditorInterface.open_scene_from_path(PATH)
        EditorInterface.set_main_screen_editor("3D")

func update(root: Node, in_3d: bool):
    if is_instance_valid(active) and parent!=root:
        detach()
    if not in_3d or not root is Node3D or root.scene_file_path!=ROUTE:
        return
    if not is_instance_valid(active):
        if not FileAccess.file_exists(PATH):
            return
        var packed := ResourceLoader.load(PATH,"PackedScene") as PackedScene
        if not packed:
            return
        var stage := packed.instantiate() as Node3D
        if not stage:
            return
        parent = root
        active = stage
        var anchor: Vector3 = active.get_meta("gamma_origin",Vector3.ZERO)
        # Survey carries the local offset. Never move the authored scene root.
        active.position = root.get_node("Survey").position+anchor if root.has_node("Survey") else anchor
        root.add_child(active,false,Node.INTERNAL_MODE_BACK)
        var view := active.get_node_or_null("Boardwalk")
        if view:
            view.queue_free()
        var world := active.get_node_or_null("Atmosphere") as WorldEnvironment
        if world:
            world.environment = world.environment.duplicate()
        revision = ""
    var info := MODEL.inspect(root)
    if not info.ok or revision==info.revision:
        return
    revision = info.revision
    var values: Dictionary = info.values
    var sun := active.get_node_or_null("Sun") as DirectionalLight3D
    var world := active.get_node_or_null("Atmosphere") as WorldEnvironment
    if not sun or not world:
        return
    var angle := deg_to_rad((float(values.StartHour)-6)*15)
    var elevation := sin(angle) if values.DayMinutes>0 else 1.0
    var night := elevation<0
    var intensity: float = values.MoonPower if night else values.Intensity
    var daylight := smoothstep(-0.18,0.23,elevation)
    var sky := lerpf(values.NightSky*0.01,1,daylight)
    sun.rotation_degrees = Vector3(-absf(elevation)*values.Elevation,values.Azimuth+(rad_to_deg(angle) if values.DayMinutes>0 else 0)+(180 if night else 0),0)
    sun.light_color = Color(0.48,0.67,1.0) if night else Color(values.Red*0.01,values.Green*0.01,values.Blue*0.01)
    sun.light_energy = intensity*0.015
    sun.shadow_enabled = values.Shadows>0
    var env := world.environment
    env.ambient_light_energy = values.Ambient*0.008*sky
    env.background_energy_multiplier = sky
    env.fog_enabled = values.Haze+values.Mist>0
    env.fog_light_color = Color(values.FogRed*0.01,values.FogGreen*0.01,values.FogBlue*0.01)
    env.fog_light_energy = sky
    env.fog_density = values.Haze*0.00004+values.Mist*0.00005
    env.fog_height = values.SeaLevel
    env.fog_height_density = 1.0/maxf(values.Falloff,5)
    env.tonemap_exposure = pow(2.0,values.Exposure/100.0)
    for i in 4:
        var key := "Lamp" + (str(i+1) if i>0 else "")
        var lamp := active.get_node_or_null("Lamp%d"%i) as OmniLight3D
        if not lamp:
            lamp = OmniLight3D.new()
            lamp.name = "Lamp%d"%i
            active.add_child(lamp)
        var power: float = values[key+"Power"]*0.01
        lamp.light_energy = power if power>=0 else -power*(1-daylight)
        lamp.omni_range = values[key+"Range"]*0.1
        lamp.light_color = Color(values[key+"R"]*0.01,values[key+"G"]*0.01,values[key+"B"]*0.01)
        lamp.position = Vector3(values[key+"X"],values[key+"Y"],-values[key+"Z"])*0.1-Vector3(active.get_meta("gamma_origin"))

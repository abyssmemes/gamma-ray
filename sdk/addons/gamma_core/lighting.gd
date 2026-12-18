@tool
extends RefCounted

static func apply(active: Node3D, values: Dictionary):
    var sun := active.get_node_or_null("Sun") as DirectionalLight3D
    var world := active.get_node_or_null("Atmosphere") as WorldEnvironment
    if not sun:
        return
    var angle := deg_to_rad((float(values.StartHour)-6)*15)
    var elevation := sin(angle) if values.DayMinutes>0 else 1.0
    var night := elevation<0
    var intensity: float = values.MoonPower if night else values.Intensity
    var daylight := smoothstep(-0.18,0.23,elevation)
    var sky := lerpf(values.NightSky*0.01,1,daylight)
    sun.rotation_degrees = Vector3(-absf(elevation)*values.Elevation,values.Azimuth+(rad_to_deg(angle) if values.DayMinutes>0 else 0)+(180 if night else 0),0)
    sun.light_color = Color(0.48,0.67,1.0) if night else Color(values.Red*0.01,values.Green*0.01,values.Blue*0.01)
    sun.light_energy = intensity*0.015*(1.0-0.45*values.Cloud*0.01)
    sun.shadow_enabled = values.Shadows>0
    var env := world.environment if world else null
    if env:
        apply_sky(env,values,sky)
    for i in 4:
        apply_lamp(active,values,i,daylight)

static func apply_sky(env: Environment, values: Dictionary, sky: float):
    if env.background_mode==Environment.BG_COLOR:
        env.background_color = Color(values.FogRed,values.FogGreen,values.FogBlue)*0.01
        env.background_color.a = 1.0
    env.ambient_light_energy = values.Ambient*0.008*sky
    env.background_energy_multiplier = sky
    env.fog_enabled = values.Haze+values.Mist>0
    env.fog_light_color = Color(values.FogRed*0.01,values.FogGreen*0.01,values.FogBlue*0.01)
    env.fog_light_energy = sky
    env.fog_density = values.Haze*0.00004+values.Mist*0.00005
    env.fog_height = values.SeaLevel
    env.fog_height_density = 1.0/maxf(values.Falloff,5)
    env.adjustment_enabled = true
    env.adjustment_contrast = values.Contrast*0.01
    env.adjustment_saturation = values.Saturation*0.01
    env.tonemap_exposure = pow(2.0,values.Exposure/100.0)
    env.glow_enabled = values.Bloom>0
    env.glow_intensity = values.Bloom*0.01

static func apply_lamp(active: Node3D, values: Dictionary, i: int, daylight: float):
    var key := "Lamp" + (str(i+1) if i>0 else "")
    var lamp := active.get_node_or_null("Lamp%d"%i) as OmniLight3D
    if not lamp:
        lamp = OmniLight3D.new()
        lamp.name = "Lamp%d"%i
        active.add_child(lamp,false,Node.INTERNAL_MODE_BACK)
    var power: float = values[key+"Power"]*0.01
    lamp.light_energy = power if power>=0 else -power*(1-daylight)
    lamp.omni_range = values[key+"Range"]*0.1
    lamp.light_color = Color(values[key+"R"]*0.01,values[key+"G"]*0.01,values[key+"B"]*0.01)
    lamp.position = Vector3(values[key+"X"],values[key+"Y"],-values[key+"Z"])*0.1-Vector3(active.get_meta("gamma_origin"))

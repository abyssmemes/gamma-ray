@tool
extends RefCounted

# Local emitters for the Godot renderer. Horizon owns its particle simulation.
static func apply(rig: Node3D, v: Dictionary):
    var angle := deg_to_rad(float(v.Heading))
    var drift: Vector3 = Vector3(sin(angle),0,-cos(angle))*v.Speed*0.1
    for entry in [["Rain",9.0,0.12,0.006,Color(0.72,0.86,1,0.32)],
                  ["Drizzle",4.5,0.055,0.004,Color(0.85,0.91,1,0.25)],
                  ["Leaves",1.3,0.09,0.045,Color(0.52,0.24,0.06,0.85)],
                  ["Dust",0.18,0.015,0.014,Color(0.85,0.78,0.61,0.34)],
                  ["Pollen",0.25,0.02,0.018,Color(1.0,0.92,0.52,0.60)]]:
        var key: String = entry[0]
        var drops := rig.get_node_or_null(key) as GPUParticles3D
        if v.Quality==0 or v[key]<=0:
            if drops:
                drops.emitting = false
            continue
        var rain := key=="Rain" or key=="Drizzle"
        if not drops:
            drops = GPUParticles3D.new()
            drops.name = key
            drops.visibility_aabb = AABB(Vector3(-24,-15,-24),Vector3(48,32,48))
            drops.lifetime = 1.6 if rain else 5.0
            drops.position.y = 7 if rain else 3
            drops.local_coords = true
            drops.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
            var mesh := QuadMesh.new()
            mesh.size = Vector2(entry[3],entry[2])
            var material := StandardMaterial3D.new()
            material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
            material.albedo_color = entry[4]
            material.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
            mesh.material = material
            drops.draw_pass_1 = mesh
            var motion := ParticleProcessMaterial.new()
            motion.emission_shape = ParticleProcessMaterial.EMISSION_SHAPE_BOX
            motion.emission_box_extents = Vector3(9,0.5 if rain else 3.5,9)
            motion.gravity = Vector3.ZERO
            motion.spread = 2 if rain else 23
            drops.process_material = motion
            rig.add_child(drops)
        var count: int = int(v.Quality)*(650 if rain else 80)
        if drops.amount!=count:
            drops.amount = count
        drops.emitting = true
        drops.amount_ratio = clampf(v[key]*0.01,0,1)
        var motion := drops.process_material as ParticleProcessMaterial
        var velocity: Vector3 = drift*(0.24 if rain else 0.38)+Vector3.DOWN*float(entry[1])
        motion.direction = velocity.normalized()
        motion.initial_velocity_min = velocity.length()*0.84
        motion.initial_velocity_max = velocity.length()*1.12

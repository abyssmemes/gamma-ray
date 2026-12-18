extends RefCounted

static func check(world:GammaR4World,body:CharacterBody3D,actor:GammaR4Object=null) -> bool:
    var collider:=body.get_child(0) as CollisionShape3D
    var capsule:=collider.shape as CapsuleShape3D
    if not capsule or world.set_step_height(0,-0.01) or world.set_step_height(0,0.61) or world.set_step_height(0,NAN):return false
    if not world.set_step_height(0,0.0):return false
    var origin:=body.global_position
    var bottom:float=collider.position.y-capsule.height*.5
    var platform:=StaticBody3D.new()
    platform.collision_layer=32
    platform.collision_mask=0
    platform.position=origin+Vector3.UP*bottom
    world.get_tree().root.add_child(platform)
    var ceiling:CollisionShape3D
    for entry in [[Vector3(7,.2,3),Vector3(0,-.1,0)],
                  [Vector3(3,.30,3),Vector3(2.5,.15,0)],
                  [Vector3(5,.2,3),Vector3(0,capsule.height+.19,0)]]:
        var shape:=BoxShape3D.new()
        shape.size=entry[0]
        var part:=CollisionShape3D.new()
        part.shape=shape
        part.position=entry[1]
        platform.add_child(part)
        ceiling=part
    var old_mask:=body.collision_mask
    body.collision_mask=32
    body.velocity=Vector3.ZERO
    for phase in 3:
        if phase==1:
            if actor:
                if not actor.set_step_height(.32):return false
            else:
                var graph:=Node.new()
                graph.set_script(load("res://step-test.torch"))
                world.add_child(graph)
        ceiling.disabled=phase!=1
        for i in 36:
            if not world.drive_character(0,Vector3.RIGHT*3.0):return false
            await world.get_tree().physics_frame
        var delta:=body.global_position-origin
        print("JOLT STEP ",phase," ",delta," floor ",body.is_on_floor())
        if phase<2 and (delta.x>.90 or delta.y>.10):return false
        if phase==2 and (delta.x<1.25 or absf(delta.y-.30)>.03 or not body.is_on_floor()):return false
    body.collision_mask=old_mask
    body.global_position=origin
    body.velocity=Vector3.ZERO
    platform.queue_free()
    await world.get_tree().physics_frame
    return true

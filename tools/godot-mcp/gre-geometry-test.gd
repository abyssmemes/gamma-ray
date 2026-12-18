extends Node

@onready var root:Window=get_tree().root

func quit(status:int):
    get_tree().quit(status)

func _ready():
    test.call_deferred()

func test():
    var view := Camera3D.new()
    root.add_child(view)
    view.current=true
    var group := Node3D.new()
    root.add_child(group)
    var box := MeshInstance3D.new()
    box.mesh=BoxMesh.new()
    box.position.z=-4
    var mat := StandardMaterial3D.new()
    mat.albedo_color=Color(0.95,0.1,0.05)
    box.material_override=mat
    group.add_child(box)
    var node:=GammaR4Geometry3D.new()
    node.source=group
    node.auto_start=false
    node.camera=view
    var rejected: Array[String]=[]
    node.failed.connect(func(reason):rejected.append(reason))
    root.add_child(node)
    await get_tree().process_frame
    if not node.rebuild():
        quit(1)
        return
    var ok := not box.visible
    var probe:=MeshInstance3D.new()
    probe.mesh=BoxMesh.new()
    var test_material:=StandardMaterial3D.new()
    test_material.shading_mode=BaseMaterial3D.SHADING_MODE_UNSHADED
    test_material.albedo_color=Color.GREEN
    probe.material_override=test_material
    probe.scale=Vector3.ONE*0.15
    root.add_child(probe)
    for peak in [1.0,4.0]:
        node.hdr_peak=peak
        node.ray_tracing=peak>1
        view.position.z=peak-1
        for i in 5:await RenderingServer.frame_post_draw
        var frame:=node.frame_data()
        if frame.is_empty():
            quit(2)
            return
        for z in [-3.7,-3.3]:
            probe.position.z=z
            for i in 4:await RenderingServer.frame_post_draw
            var color:=root.get_texture().get_image()
            if not color:
                quit(4)
                return
            var px:=color.get_pixelv(color.get_size()/2)
            print("R4 GRE D3D12 ",frame.size," peak ",peak," center ",px," probe ",z," triangles ",frame.triangles," DXR ",frame.ray_triangles)
            ok=ok and frame.triangles==12 and (px.r>px.g if z<-3.5 else px.g>0.8 and px.r<0.1) and frame.rgba16f==(peak>1)
    node.stop()
    ok=ok and box.visible
    var tex:=Image.create(8,8,false,Image.FORMAT_RGBA8)
    tex.fill(Color(0.08,0.1,0.95,0.7))
    mat.albedo_texture=ImageTexture.create_from_image(tex)
    mat.albedo_color=Color.WHITE
    mat.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA
    probe.hide()
    node.ray_tracing=false
    if not node.rebuild():
        quit(5)
        return
    for i in 5:await RenderingServer.frame_post_draw
    var composite:=root.get_texture().get_image()
    var c:=composite.get_pixelv(composite.get_size()/2)
    print("TEXTURED ALPHA ",c)
    ok=ok and c.b>c.r and node.frame_data().triangles==12
    node.stop()
    box.material_override=ShaderMaterial.new()
    ok=ok and not node.rebuild() and box.visible
    ok=ok and rejected==["surface"]
    # The rejection test restored a regular Godot box in front of the new camera.
    group.hide()
    if ok:ok=await check_motion(node,view)
    print("NATIVE GEOMETRY ",ok)
    quit(0 if ok else 3)

func check_motion(node:GammaR4Geometry3D,view:Camera3D) -> bool:
    view.position=Vector3.ZERO
    var group:=Node3D.new()
    root.add_child(group)
    var body:=RigidBody3D.new()
    body.gravity_scale=0
    body.linear_damp=0
    body.position=Vector3(10,0,-4)
    var shape:=CollisionShape3D.new()
    shape.shape=BoxShape3D.new()
    body.add_child(shape)
    var red:=MeshInstance3D.new()
    red.mesh=BoxMesh.new()
    red.scale=Vector3(1,.7,1)
    var mat:=StandardMaterial3D.new()
    mat.albedo_color=Color(1,.01,.01)
    red.material_override=mat
    body.add_child(red)
    group.add_child(body)
    node.source=group
    node.ray_tracing=true
    node.hdr_peak=1
    var starts:=[0]
    node.started.connect(func():starts[0]+=1)
    if not node.rebuild():return false
    for i in 5:await RenderingServer.frame_post_draw
    var off:=node.frame_data()
    print("RIGID OFF ",off.get("triangles",-1)," rays ",off.get("ray_triangles",-1))
    if off.is_empty() or off.triangles!=0 or red.layers!=0:return false
    body.linear_velocity=Vector3.LEFT*10
    for i in 80:
        await get_tree().physics_frame
        if body.position.x<.05:break
    body.linear_velocity=Vector3.ZERO
    body.rotation.y=.5
    for i in 6:await RenderingServer.frame_post_draw
    var on:=node.frame_data()
    var img:=root.get_texture().get_image()
    var center:=img.get_pixelv(img.get_size()/2)
    print("RIGID CENTER ",body.position," ",center," faces ",on.get("triangles",-1)," rays ",on.get("ray_triangles",-1))
    if on.is_empty() or on.triangles!=12 or center.r<=center.g+.15:return false
    if off.ray_triangles!=on.ray_triangles:return false
    for i in 8:await RenderingServer.frame_post_draw
    var stable:=node.frame_data()
    print("RIGID CACHE ",on.ray_builds," -> ",stable.ray_builds)
    if stable.ray_builds!=on.ray_builds:return false
    red.hide()
    for i in 5:await RenderingServer.frame_post_draw
    var hidden:=node.frame_data()
    if hidden.is_empty() or hidden.triangles!=0 or hidden.ray_triangles!=0:return false
    red.show()
    for i in 5:await RenderingServer.frame_post_draw
    if node.frame_data().triangles!=12:return false
    node.stop()
    if red.layers!=1 or starts[0]!=1:return false
    var fixed:=MeshInstance3D.new()
    fixed.mesh=BoxMesh.new()
    fixed.position=Vector3(1.5,0,-4)
    group.add_child(fixed)
    if not node.rebuild():return false
    for i in 5:await RenderingServer.frame_post_draw
    var mixed:=node.frame_data()
    body.queue_free()
    for i in 5:await RenderingServer.frame_post_draw
    var retired:=node.frame_data()
    print("RIGID RETIRE ",mixed.triangles," -> ",retired.triangles," rays ",mixed.ray_triangles," -> ",retired.ray_triangles)
    node.stop()
    if starts[0]!=2 or mixed.triangles!=24 or retired.triangles!=12 or not fixed.visible:return false
    if on.ray_triangles>0 and (on.ray_triangles!=12 or mixed.ray_triangles!=24 or retired.ray_triangles!=12):return false
    var glass:=StandardMaterial3D.new()
    glass.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA
    glass.albedo_color=Color(.1,.1,1,.7)
    fixed.material_override=glass
    fixed.layers=5
    node.moving_meshes.append(fixed)
    if not node.rebuild():return false
    fixed.position=Vector3(0,0,-4)
    for i in 6:await RenderingServer.frame_post_draw
    var alpha:=node.frame_data()
    var pixels:=root.get_texture().get_image()
    var blue:=pixels.get_pixelv(pixels.get_size()/2)
    print("RIGID ALPHA ",blue," faces ",alpha.triangles," rays ",alpha.ray_triangles)
    node.stop()
    return starts[0]==3 and fixed.layers==5 and blue.b>blue.r+.15 and alpha.triangles==12 and alpha.ray_triangles==0

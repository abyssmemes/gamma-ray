extends SceneTree

func _initialize():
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
    await process_frame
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
    print("NATIVE GEOMETRY ",ok)
    quit(0 if ok else 3)

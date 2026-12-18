extends SceneTree

# Import the local GRM3 Marsh build. Persist shared meshes once. All placements
# reference them, retaining the survey key and the per-group ordinal.
const ORIGIN := Vector3(-74,0,780)
const TARGET := "res://worlds/marsh.scn"
const SOURCE := "res://../out/Gamma-Ray-Marsh/scenes/marsh.grm"
var bytes: PackedByteArray
var materials: Array[StandardMaterial3D] = []
var meshes: Array[ArrayMesh] = []

func _initialize():
    call_deferred("run")

func run():
    var src := ProjectSettings.globalize_path(SOURCE).simplify_path()
    if not FileAccess.file_exists(src) or (FileAccess.file_exists(TARGET) and not OS.get_cmdline_user_args().has("--replace")):
        quit(2)
        return
    bytes = FileAccess.get_file_as_bytes(src)
    if not unpack():
        push_error("Invalid Marsh GRM3 or scene output")
        quit(1)
        return
    quit()

func xyz(offset: int) -> Vector3:
    return Vector3(bytes.decode_float(offset),bytes.decode_float(offset+4),-bytes.decode_float(offset+8))

func texture(w: int, h: int, offset: int, rgba: bool) -> ImageTexture:
    var image := Image.create_from_data(w,h,false,Image.FORMAT_RGBA8,bytes.slice(offset,offset+w*h*4))
    if not rgba:
        image.convert(Image.FORMAT_RGB8)
    image.generate_mipmaps()
    return ImageTexture.create_from_image(image)

func read_materials(offset: int) -> bool:
    if offset+4>bytes.size():
        return false
    var count := bytes.decode_u32(offset)
    offset += 4
    if count<1 or count>512:
        return false
    for i in count:
        if offset+32>bytes.size():
            return false
        var w := bytes.decode_u32(offset)
        var h := bytes.decode_u32(offset+4)
        var flags := bytes.decode_u32(offset+8)
        if w>2048 or h>2048 or (w==0)!=(h==0):
            return false
        var mat := StandardMaterial3D.new()
        mat.resource_name = "Marsh_%03d" % i
        mat.cull_mode = BaseMaterial3D.CULL_DISABLED
        mat.vertex_color_use_as_albedo = true
        mat.vertex_color_is_srgb = false
        mat.roughness = clampf(bytes.decode_float(offset+12),0.08,1)
        mat.metallic = clampf(bytes.decode_float(offset+16),0,1)
        var glow := Color(bytes.decode_float(offset+20),bytes.decode_float(offset+24),bytes.decode_float(offset+28))
        if glow.v>0:
            mat.emission_enabled = true
            mat.emission = glow
        offset += 32
        var first := true
        while w>0 and h>0:
            var plane := w*h*4
            var step := plane*(3 if flags&32 else 2)
            if offset+step>bytes.size():
                return false
            if first:
                if flags&1:
                    mat.albedo_texture = texture(w,h,offset,bool(flags&64))
                if flags&64:
                    mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
                    mat.alpha_scissor_threshold = 0.38
                if flags&2:
                    mat.normal_enabled = true
                    mat.normal_texture = texture(w,h,offset+plane,false)
                    mat.normal_scale = 0.75
                if flags&4:
                    mat.roughness_texture = texture(w,h,offset+plane,false)
                    mat.roughness_texture_channel = BaseMaterial3D.TEXTURE_CHANNEL_BLUE
                if flags&32:
                    mat.emission_texture = texture(w,h,offset+plane*2,false)
            offset += step
            first = false
            if w==1 and h==1:
                break
            w = maxi(1,w>>1)
            h = maxi(1,h>>1)
        materials.append(mat)
    return offset==bytes.size()

func mesh_at(offset: int, count: int) -> bool:
    var mesh := ArrayMesh.new()
    mesh.resource_name = "Marsh_%03d" % meshes.size()
    var end := offset+count*32
    while offset<end:
        var material := bytes.decode_u32(offset+28)
        if material>=materials.size():
            return false
        var pos := PackedVector3Array()
        var normals := PackedVector3Array()
        var uv := PackedVector2Array()
        var colors := PackedColorArray()
        while offset<end and bytes.decode_u32(offset+28)==material:
            var p := xyz(offset)
            if not p.is_finite():
                return false
            pos.append(p)
            normals.append(Vector3(bytes[offset+12]-127.5,bytes[offset+13]-127.5,127.5-bytes[offset+14]).normalized())
            colors.append(Color8(bytes[offset+16],bytes[offset+17],bytes[offset+18]))
            uv.append(Vector2(bytes.decode_float(offset+20),1-bytes.decode_float(offset+24)))
            offset += 32
        if pos.size()%3:
            return false
        var arrays := []
        arrays.resize(Mesh.ARRAY_MAX)
        arrays[Mesh.ARRAY_VERTEX] = pos
        arrays[Mesh.ARRAY_NORMAL] = normals
        arrays[Mesh.ARRAY_TEX_UV] = uv
        arrays[Mesh.ARRAY_COLOR] = colors
        var idx := PackedInt32Array()
        idx.resize(pos.size())
        for j in range(0,pos.size(),3):
            idx[j] = j
            idx[j+1] = j+2
            idx[j+2] = j+1
        arrays[Mesh.ARRAY_INDEX] = idx
        mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,arrays)
        mesh.surface_set_material(mesh.get_surface_count()-1,materials[material])
    meshes.append(mesh)
    return true

func unpack() -> bool:
    if bytes.size()<16 or bytes.slice(0,4).get_string_from_ascii()!="GRM3":
        return false
    var total := bytes.decode_u32(4)
    var cells := bytes.decode_u32(8)
    var instances := bytes.decode_u32(12)
    var start := 16+(total+cells)*36+instances*24
    if total<1 or total>4096 or cells<1 or cells>4096 or instances>100000 or start>bytes.size():
        return false
    var offset := start
    for i in total:
        var count := bytes.decode_u32(16+36*i+4)
        if count<3 or count%3 or count>196608:
            return false
        offset += count*32
    if not read_materials(offset):
        return false
    offset = start
    for i in total:
        var count := bytes.decode_u32(16+36*i+4)
        if not mesh_at(offset,count):
            return false
        offset += count*32
    var scene := Node3D.new()
    scene.name = "Marsh"
    scene.set_meta("gamma_origin",ORIGIN)
    scene.set_meta("gamma_source",FileAccess.get_sha256(ProjectSettings.globalize_path(SOURCE).simplify_path()))
    get_root().add_child(scene)
    offset = 16+total*36
    for i in cells:
        if offset+36>start:
            return false
        var key := bytes.decode_u32(offset)
        var n := bytes.decode_u32(offset+4)
        offset += 36
        if offset+n*24>start:
            return false
        var cell := Node3D.new()
        cell.name = "Cell_%d" % key
        scene.add_child(cell)
        cell.owner = scene
        for j in n:
            var id := bytes.decode_u32(offset)
            var position := xyz(offset+4)-ORIGIN
            var c := bytes.decode_float(offset+16)
            var s := bytes.decode_float(offset+20)
            if id>=total or not position.is_finite() or not is_finite(c+s) or c*c+s*s<1e-9:
                return false
            var item := MeshInstance3D.new()
            item.name = "Mesh_%02d_%04d" % [id,j]
            item.mesh = meshes[id]
            item.transform = Transform3D(Basis(Vector3(c,0,s),Vector3.UP*sqrt(c*c+s*s),Vector3(-s,0,c)),position)
            cell.add_child(item)
            item.owner = scene
            offset += 24
    if offset!=start:
        return false
    setup(scene)
    var packed := PackedScene.new()
    var ok := packed.pack(scene)==OK and ResourceSaver.save(packed,TARGET)==OK
    print("GRM3 ",total," meshes, ",materials.size()," materials, ",instances," placements, saved ",ok)
    scene.free()
    return ok

func setup(scene: Node3D):
    var world := WorldEnvironment.new()
    var env := Environment.new()
    world.name = "Atmosphere"
    env.background_mode = Environment.BG_COLOR
    env.background_color = Color("b8bf94")
    env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
    env.ambient_light_color = Color("acb5ba")
    env.ambient_light_energy = 0.52
    env.fog_enabled = true
    env.fog_density = 0.014
    env.fog_light_color = Color("829588")
    env.fog_sky_affect = 0.56
    env.fog_height = 1.4
    env.fog_height_density = 0.12
    world.environment = env
    var sun := DirectionalLight3D.new()
    sun.name = "Sun"
    sun.rotation_degrees = Vector3(-39,43,0)
    sun.light_color = Color("ffe5b5")
    sun.light_energy = 1.4
    sun.shadow_enabled = true
    sun.directional_shadow_max_distance = 48
    var water := MeshInstance3D.new()
    water.name = "Water"
    var surface := PlaneMesh.new()
    surface.size = Vector2(260,340)
    var material := StandardMaterial3D.new()
    material.albedo_color = Color("293832")
    material.roughness = 0.24
    surface.material = material
    water.mesh = surface
    var camera := Camera3D.new()
    camera.name = "Boardwalk"
    camera.position = Vector3(0,1.78,0)
    camera.rotation = Vector3(-0.115,-0.14,0)
    camera.fov = 67
    for child in [world,sun,water,camera]:
        scene.add_child(child)
        child.owner = scene

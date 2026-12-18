@tool
extends RefCounted

const SCENE := "res://worlds/marsh.scn"
const FILE := "placements.grx"

static func fail(reason: String) -> Dictionary:
    return {"ok":false,"error":"GRX1 · "+reason}

static func export_to(dir: String) -> Dictionary:
    var dst := dir.path_join(FILE)
    if not FileAccess.file_exists(SCENE):
        if FileAccess.file_exists(dst) and DirAccess.remove_absolute(dst)!=OK:
            return fail("stale placements")
        return {"ok":true,"count":0}
    var source := ProjectSettings.globalize_path("res://../out/Gamma-Ray-Marsh/scenes/marsh.grm").simplify_path()
    var stream := FileAccess.open(source,FileAccess.READ)
    if not stream or stream.get_32()!=0x334d5247:
        return fail("missing GRM3")
    var resource := ResourceLoader.load(SCENE,"PackedScene") as PackedScene
    if not resource:
        return fail("missing local scene")
    var scene := resource.instantiate() as Node3D
    if not scene:
        return fail("invalid root")
    var result := pack_scene(scene,stream,source)
    scene.free()
    if not result.ok:
        return result
    var tmp := dst+"."+str(OS.get_process_id())+".tmp"
    var file := FileAccess.open(tmp,FileAccess.WRITE)
    if not file:
        return fail("open")
    file.store_buffer(result.bytes)
    file.flush()
    var error := file.get_error()
    file.close()
    if error!=OK or DirAccess.rename_absolute(tmp,dst)!=OK:
        DirAccess.remove_absolute(tmp)
        return fail("write")
    result.erase("bytes")
    return result

static func pack_scene(scene: Node3D, stream: FileAccess, source: String) -> Dictionary:
    if scene.get_meta("gamma_source","")!=FileAccess.get_sha256(source):
        return fail("source content has changed")
    var origin: Vector3 = scene.get_meta("gamma_origin")
    var meshes := stream.get_32()
    var groups := stream.get_32()
    var total := stream.get_32()
    if meshes>4096 or groups>4096 or total>65536:
        return fail("invalid directory")
    var data := PackedByteArray()
    data.resize(16+groups*8+total*24)
    data.encode_u32(0,0x31585247)
    data.encode_u32(4,meshes)
    data.encode_u32(8,groups)
    data.encode_u32(12,total)
    stream.seek(16+meshes*36)
    var index := 16
    var edits := 0
    for i in groups:
        var key := stream.get_32()
        var count := stream.get_32()
        if key>=4096 or stream.get_32()!=0xffffffff or index+8+count*24>data.size():
            return fail("unsupported hierarchy")
        stream.seek(stream.get_position()+24)
        data.encode_u32(index,key)
        data.encode_u32(index+4,count)
        index += 8
        var cell := scene.get_node_or_null("Cell_%d"%key) as Node3D
        if not cell or cell.get_child_count()!=count:
            return fail("placement count changed")
        for j in count:
            var id := stream.get_32()
            var original := Vector3(stream.get_float(),stream.get_float(),stream.get_float())
            var rc := stream.get_float()
            var rs := stream.get_float()
            var item := cell.get_node_or_null("Mesh_%02d_%04d"%[id,j]) as MeshInstance3D
            if not item:
                return fail("placement identity changed")
            var tr := scene.transform*cell.transform*item.transform
            var p := tr.origin+origin
            p.z = -p.z
            var c := tr.basis.x.x
            var s := tr.basis.x.z
            var scale := sqrt(c*c+s*s)
            if not tr.is_finite() or scale<0.0001 or scale>1000:
                return fail("invalid transform")
            var allowed := Basis(Vector3(c,0,s),Vector3.UP*scale,Vector3(-s,0,c))
            if not tr.basis.is_equal_approx(allowed):
                return fail("only yaw and uniform scale supported")
            var low := Vector3((key%64)*256-8192,-10000,(key>>6)*256-8192)
            if p.x<low.x-256 or p.x>low.x+512 or p.z<low.z-256 or p.z>low.z+512 or absf(p.y)>9500:
                return fail("outside source region")
            if p.distance_to(original)<0.0001 and absf(c-rc)<0.000001 and absf(s-rs)<0.000001:
                p = original
                c = rc
                s = rs
            else:
                edits += 1
            data.encode_u32(index,id)
            for value in [p.x,p.y,p.z,c,s]:
                index += 4
                data.encode_float(index,value)
            index += 4
    if index!=data.size():
        return fail("incomplete directory")
    return {"ok":true,"count":edits,"bytes":data}

@tool
extends RefCounted

const Paint = preload("res://addons/gamma_core/terrain_paint.gd")
const MAX_VERTICES := 196608
const MAX_INSTANCES := 65536

# Terrain3D stores the transforms relative to the region corner, in metres.
# Read resources on the main thread. Packing never touches a scene object.
static func snapshot(source: Node3D, offset: Vector3, span: int) -> Dictionary:
    var meshes := {}
    var placements := []
    var locations: Array = source.data.get_region_locations()
    locations.sort()
    for loc: Vector2i in locations:
        var region = source.data.get_region(loc)
        var library: Dictionary = region.get_instances()
        var corner := offset+Vector3(loc.x*span,0,loc.y*span)
        var ids := library.keys()
        ids.sort()
        for id in ids:
            var asset = source.assets.get_mesh_asset(id)
            if not asset:
                return {"error":"Missing Terrain3D mesh %s"%id}
            if not asset.is_enabled():
                continue
            var cells: Dictionary = library[id]
            var keys := cells.keys()
            keys.sort()
            for key in keys:
                var items = cells[key][0]
                if items.is_empty():
                    continue
                if not meshes.has(id):
                    var data := capture_mesh(asset)
                    if data.has("error"):
                        return data
                    meshes[id] = data
                if placements.size()+items.size()>MAX_INSTANCES:
                    return {"error":"GRM3 supports up to 65536 placements per file"}
                for tr: Transform3D in items:
                    tr.origin += corner
                    placements.append([id,tr])
    return {"meshes":meshes,"placements":placements}

static func capture_mesh(asset: Resource) -> Dictionary:
    var mesh := asset.get_mesh(0) as Mesh
    if not mesh or not mesh.get_surface_count():
        return {"error":"Terrain3D mesh has no surfaces"}
    var surfaces := []
    var total := 0
    for i in mesh.get_surface_count():
        if mesh.surface_get_primitive_type(i)!=Mesh.PRIMITIVE_TRIANGLES:
            return {"error":"Expected triangle mesh"}
        var arrays := mesh.surface_get_arrays(i)
        var points: PackedVector3Array = arrays[Mesh.ARRAY_VERTEX]
        var indices: PackedInt32Array = arrays[Mesh.ARRAY_INDEX] if arrays[Mesh.ARRAY_INDEX]!=null else PackedInt32Array()
        var count := points.size() if indices.is_empty() else indices.size()
        total += count
        if not count or count%3 or total>MAX_VERTICES:
            return {"error":"Invalid Terrain3D mesh triangle count"}
        var mat := asset.get_material_override() as Material
        if not mat:
            mat = mesh.surface_get_material(i)
        if mat and not mat is BaseMaterial3D:
            return {"error":"Terrain3D mesh requires a standard material"}
        var texture: Image
        var albedo := Color.WHITE
        var roughness := 0.85
        var cutout := false
        if mat:
            albedo = mat.albedo_color
            roughness = mat.roughness
            if mat.albedo_texture:
                texture = Paint.rgba(mat.albedo_texture.get_image())
                if not texture:
                    return {"error":"Unreadable plant albedo"}
                cutout = mat.transparency!=BaseMaterial3D.TRANSPARENCY_DISABLED
        surfaces.append({"points":points,"indices":indices,"count":count,"normals":arrays[Mesh.ARRAY_NORMAL],
            "uv":arrays[Mesh.ARRAY_TEX_UV],"image":texture,"color":albedo,"cutout":cutout,"roughness":roughness})
    return {"surfaces":surfaces,"count":total}

static func material(surface: Dictionary) -> PackedByteArray:
    var img: Image = surface.image
    if not img:
        img = Image.create(1,1,false,Image.FORMAT_RGBA8)
        img.fill(Color.WHITE)
    var w := mini(512,nearest_po2(img.get_width()))
    var h := mini(512,nearest_po2(img.get_height()))
    if w!=img.get_width() or h!=img.get_height():
        img.resize(w,h,Image.INTERPOLATE_LANCZOS)
    var data := PackedByteArray()
    data.resize(32)
    data.encode_u32(0,w)
    data.encode_u32(4,h)
    # Albedo, optional cutout and vegetation sway. The same coverage feeds shadows.
    data.encode_u32(8,1|128|(64 if surface.cutout else 0))
    data.encode_float(12,surface.roughness)
    if w>1 or h>1:
        img.generate_mipmaps()
    var pixels := img.get_data()
    var start := 0
    while true:
        var bytes := w*h*4
        var base := pixels.slice(start,start+bytes)
        var aux := PackedByteArray()
        aux.resize(bytes)
        for x in range(0,bytes,4):
            if not surface.cutout:
                base[x+3] = 255
            aux.encode_u32(x,0xffff8080)
        data.append_array(base)
        data.append_array(aux)
        if w==1 and h==1:
            break
        start += bytes
        w = maxi(1,w>>1)
        h = maxi(1,h>>1)
    return data

static func vector(buf: PackedByteArray, at: int, p: Vector3):
    buf.encode_float(at,p.x)
    buf.encode_float(at+4,p.y)
    buf.encode_float(at+8,p.z)

static func geometry(mesh: Dictionary, materials: Array) -> Dictionary:
    var buf := PackedByteArray()
    buf.resize(mesh.count*32)
    var lo := Vector3.ONE*INF
    var hi := -lo
    var at := 0
    for surface in mesh.surfaces:
        var mat := materials.size()
        materials.append(material(surface))
        var pts: PackedVector3Array = surface.points
        var ids: PackedInt32Array = surface.indices
        var rgb: Color = surface.color
        for k in surface.count:
            # Reverse winding while switching from Godot -Z to Horizon +Z.
            var j: int = k if k%3==0 else (k+1 if k%3==1 else k-1)
            var i := j if ids.is_empty() else ids[j]
            var p := pts[i]*Vector3(1,1,-1)
            var uv: Vector2 = surface.uv[i] if surface.uv!=null else Vector2.ZERO
            var normal: Vector3 = surface.normals[i] if surface.normals!=null else Vector3.UP
            normal.z = -normal.z
            if not p.is_finite() or not normal.is_finite() or not uv.is_finite() or p.length()>256 or maxf(absf(uv.x),absf(uv.y))>65536:
                return {"error":"Unsupported plant vertex"}
            lo = lo.min(p)
            hi = hi.max(p)
            vector(buf,at,p)
            for axis in 3:
                buf[at+12+axis] = clampi(roundi((normal[axis]+1)*127.5),0,255)
                buf[at+16+axis] = clampi(roundi(rgb[axis]*255),0,255)
            buf.encode_float(at+20,uv.x)
            buf.encode_float(at+24,1-uv.y)
            buf.encode_u32(at+28,mat)
            at += 32
    return {"bytes":buf,"lo":lo,"hi":hi,"count":mesh.count,"runs":mesh.surfaces.size()}

static func entry(buf: PackedByteArray, at: int, id: int, count: int, other: int, lo: Vector3, hi: Vector3):
    buf.encode_u32(at,id)
    buf.encode_u32(at+4,count)
    buf.encode_u32(at+8,other)
    vector(buf,at+12,lo)
    vector(buf,at+24,hi)

static func pack(snapshot_data: Dictionary, file: String) -> Dictionary:
    var placements: Array = snapshot_data.placements
    if placements.is_empty():
        return {"path":"","count":0}
    var materials := []
    var meshes := []
    var lookup := {}
    for id in snapshot_data.meshes:
        var model := geometry(snapshot_data.meshes[id],materials)
        if model.has("error"):
            return model
        lookup[id] = meshes.size()
        meshes.append(model)
    var cells := {}
    for item in placements:
        var tr: Transform3D = item[1]
        var p := tr.origin*Vector3(1,1,-1)
        var c := tr.basis.x.x
        var s := tr.basis.x.z
        var scale := sqrt(c*c+s*s)
        var aligned := Basis(Vector3(c,0,s),Vector3.UP*scale,Vector3(-s,0,c))
        if not tr.is_finite() or scale<0.0001 or scale>1000 or not aligned.is_equal_approx(tr.basis):
            return {"error":"GRM3 requires yaw and uniform positive scale"}
        if p.x< -8192 or p.x>=8192 or p.z< -8192 or p.z>=8192 or absf(p.y)>10000:
            return {"error":"Instance outside Horizon extent"}
        var key := floori((p.z+8192)/256)*64+floori((p.x+8192)/256)
        if not cells.has(key):
            cells[key] = []
        cells[key].append([lookup[item[0]],p,c,s])
    if meshes.size()>4096 or materials.size()>4096 or cells.size()>4096:
        return {"error":"GRM3 directory exceeds engine limits"}
    var index := PackedByteArray()
    index.resize(16+36*(meshes.size()+cells.size())+24*placements.size())
    index.encode_u32(0,0x334d5247)
    index.encode_u32(4,meshes.size())
    index.encode_u32(8,cells.size())
    index.encode_u32(12,placements.size())
    var offset := 16
    for id in meshes.size():
        var model: Dictionary = meshes[id]
        entry(index,offset,id,model.count,model.runs,model.lo,model.hi)
        offset += 36
    var keys := cells.keys()
    keys.sort()
    for key in keys:
        # The native loader recomputes conservative group bounds from each placement.
        entry(index,offset,key,cells[key].size(),0xffffffff,Vector3.ZERO,Vector3.ZERO)
        offset += 36
        for row in cells[key]:
            index.encode_u32(offset,row[0])
            vector(index,offset+4,row[1])
            index.encode_float(offset+16,row[2])
            index.encode_float(offset+20,row[3])
            offset += 24
    var out := FileAccess.open(file,FileAccess.WRITE)
    if not out:
        return {"error":"Cannot create GRM3"}
    out.store_buffer(index)
    for mesh in meshes:
        out.store_buffer(mesh.bytes)
    out.store_32(materials.size())
    for bytes in materials:
        out.store_buffer(bytes)
    out.flush()
    var status := out.get_error()
    out.close()
    if status!=OK:
        return {"error":"Cannot write GRM3"}
    return {"path":file,"count":placements.size(),"meshes":meshes.size(),"groups":cells.size()}

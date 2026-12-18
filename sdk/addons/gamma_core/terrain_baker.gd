@tool
extends RefCounted

# Coordinates are integer metres in Horizon. Terrain3D rows advance along Godot +Z.
const Instances = preload("res://addons/gamma_core/terrain_instances.gd")
const Paint = preload("res://addons/gamma_core/terrain_paint.gd")
const HALF := 8192
const CELLS := 32
const WIDTH := 37
const COUNT := 87381
const START := 16+4*COUNT
var worker := Thread.new()
var target: Node
var path := ""
var cancelled := false
var lock := Mutex.new()

static func snapshot(world: Node3D, source: Node3D) -> Dictionary:
    if not source or not source.is_class("Terrain3D") or not source.data:
        return {"error":"Terrain3D required"}
    var tr := world.global_transform.affine_inverse()*source.global_transform
    var p := tr.origin
    var spacing: float = source.vertex_spacing
    var resolution: int = source.region_size
    if not tr.is_finite() or not tr.basis.is_equal_approx(Basis.IDENTITY):
        return {"error":"Use aligned axes and unit scale"}
    if spacing not in [0.25,0.5,1.0,2.0] or p.x!=roundf(p.x) or p.z!=roundf(p.z) or fmod(p.x,2)!=0 or fmod(p.z,2)!=0:
        return {"error":"Use 0.25, 0.5, 1 or 2 m spacing and align X/Z origin to 2 m"}
    var size := int(resolution*spacing)
    var palette := Paint.palette(source.assets)
    if palette.is_empty():
        return {"error":"Unsupported Terrain3D palette"}
    var maps := {}
    var origin := Vector2i(int(p.x),int(p.z))
    for loc: Vector2i in source.data.get_region_locations():
        var corner := origin+loc*size
        if corner.x < -HALF or corner.y < -HALF or corner.x+size>HALF or corner.y+size>HALF:
            return {"error":"Terrain exceeds the 16384 m Horizon extent"}
        var region = source.data.get_region(loc)
        var img: Image = region.get_height_map()
        if not img or img.get_format()!=Image.FORMAT_RF or img.get_size()!=Vector2i(resolution,resolution):
            return {"error":"Expected Terrain3D RF height map"}
        # Capture immutable image bytes on the main thread. No Godot nodes on the worker.
        var colors := Paint.rgba(region.get_active_color_map())
        var controls: Image = region.get_control_map()
        if not colors or colors.get_size()!=img.get_size() or not controls or controls.get_size()!=img.get_size() or controls.get_format()!=Image.FORMAT_RF:
            return {"error":"Invalid Terrain3D material maps"}
        maps[loc] = [img.get_data(),controls.get_data(),colors.get_data()]
    if maps.is_empty():
        return {"error":"Empty Terrain3D"}
    var foliage := Instances.snapshot(source,p,size) if world.include_instances else {"placements":[]}
    if foliage.has("error"):
        return foliage
    return {"instances":foliage,"palette":palette,"maps":maps,"size":size,"resolution":resolution,"origin":origin,"y":p.y,"spacing":spacing}

func begin(world: Node3D, source: Node3D, file: String) -> Error:
    if worker.is_started() or file.get_extension().to_lower()!="grh":
        return ERR_INVALID_PARAMETER
    var data := snapshot(world,source)
    if data.has("error"):
        log_message(data.error)
        return ERR_INVALID_DATA
    path = file
    target = world
    cancelled = false
    return worker.start(write.bind(data,file))

func close():
    if worker.is_started():
        lock.lock()
        cancelled = true
        lock.unlock()
        worker.wait_to_finish()

func log_message(message: String):
    var file := FileAccess.open("user://gamma-terrain.log",FileAccess.WRITE)
    if file:
        file.store_line(message)
        file.close()

func write(data: Dictionary, file: String) -> Dictionary:
    var tmp := file+"."+str(OS.get_process_id())+".tmp"
    var stream := FileAccess.open(tmp,FileAccess.WRITE)
    if not stream:
        return {"error":"Unable to create terrain file"}
    var cache := Paint.new()
    cache.open(file)
    var result := pack_pages(data,stream,cache)
    cache.file = null
    stream.flush()
    var status := stream.get_error()
    stream.close()
    if not result.has("error") and status==OK:
        # Publish immutable geometry first. A failed bake cannot replace a working pair.
        var companion := tmp+".grm"
        var objects := Instances.pack(data.instances,companion)
        if not objects.has("error") and objects.count:
            var hash := FileAccess.get_sha256(companion)
            var dst := file.get_basename()+"-plants-"+hash.substr(0,16)+".grm"
            if not hash.is_empty() and FileAccess.file_exists(dst) and FileAccess.get_sha256(dst)==hash:
                DirAccess.remove_absolute(companion)
                objects.path = dst
            elif hash.is_empty() or DirAccess.rename_absolute(companion,dst)!=OK:
                objects = {"error":"Cannot publish Terrain3D plants"}
            else:
                objects.path = dst
        if objects.has("error"):
            if FileAccess.file_exists(companion):
                DirAccess.remove_absolute(companion)
            result = objects
        elif DirAccess.rename_absolute(tmp,file)==OK:
            result.instances = objects
            return result
    DirAccess.remove_absolute(tmp)
    return {"error":result.get("error","Cannot publish terrain file. Close any reader and retry.")}

func pack_pages(data: Dictionary, stream: FileAccess, cache: RefCounted) -> Dictionary:
    var index := PackedByteArray()
    index.resize(START)
    index.encode_u32(0,Paint.MAGIC)
    index.encode_u32(4,8193)
    index.encode_u32(8,WIDTH)
    stream.store_buffer(index)
    stream.store_buffer(data.palette)
    var pages := 0
    var reused := 0
    var maps: Dictionary = data.maps
    var size: int = data.size
    var origin: Vector2i = data.origin
    var res: int = data.resolution
    var spacing: float = data.spacing
    var altitude: float = data.y
    var signature := var_to_bytes([Paint.MAGIC,2,origin,altitude,res,spacing,data.palette.decode_u32(0)])
    # A brush stroke invalidates the affected 64 m squares and their halo,
    # not every leaf of a large authoring region.
    var hashes := {}
    var block_size := mini(size,64)
    var block_res := int(block_size/spacing)
    for loc: Vector2i in maps:
        for j in range(0,res,block_res):
            for i in range(0,res,block_res):
                var tile := loc*(res/block_res)+Vector2i(i/block_res,j/block_res)
                var context := HashingContext.new()
                context.start(HashingContext.HASH_SHA256)
                context.update(var_to_bytes(tile))
                for channel: PackedByteArray in maps[loc]:
                    for row in range(j,j+block_res):
                        var start := 4*(row*res+i)
                        context.update(channel.slice(start,start+block_res*4))
                hashes[tile] = context.finish().slice(0,16)
    var locations := hashes.keys()
    locations.sort()
    for level in 9:
        var n := 1<<level
        var tile := 16384>>level
        var step := tile>>5
        var halo := 2*step
        var ids := {}
        for loc: Vector2i in locations:
            var corner := origin+loc*block_size
            # Mark tiles touched by this region, including the normal and parent halo.
            var x0 := maxi(0,(HALF+corner.x-halo-1)>> (14-level))
            var x1 := mini(n-1,(HALF+corner.x+block_size+halo)>> (14-level))
            var z0 := maxi(0,(HALF-corner.y-block_size-halo-1)>> (14-level))
            var z1 := mini(n-1,(HALF-corner.y+halo)>> (14-level))
            for z in range(z0,z1+1):
                for x in range(x0,x1+1):
                    var key := z*n+x
                    if not ids.has(key):
                        ids[key] = []
                    ids[key].append(hashes[loc])
        var sequence := ids.keys()
        sequence.sort()
        for id: int in sequence:
            lock.lock()
            var stop := cancelled
            lock.unlock()
            if stop:
                return {"error":"Cancelled"}
            var slot: int = (n*n-1)/3+id
            var key_hash := Paint.digest([signature,var_to_bytes(slot)]+ids[id])
            var cached: PackedByteArray = cache.reuse(slot,key_hash)
            if not cached.is_empty():
                reused += 1
                pages += 1
                index.encode_u32(16+4*slot,pages)
                stream.store_buffer(key_hash)
                stream.store_buffer(Paint.digest([cached]))
                stream.store_buffer(cached)
                if stream.get_error()!=OK:
                    return {"error":"Terrain copy failed"}
                continue
            var x0 := (id%n)*tile-HALF-halo-origin.x
            var z0 := HALF-(id>>level)*tile+halo-origin.y
            var block := PackedByteArray()
            block.resize(Paint.PAGE_BYTES)
            # Uncovered corners must not tint their painted neighbours black.
            for i in 33*33:
                block.encode_u32(Paint.HEIGHT_BYTES+8*i+4,0xffffffff)
            var present := false
            for row in WIDTH:
                var z := z0-row*step
                var rz := floori(float(z)/size)
                var j := int((z-rz*size)/spacing)*res
                for col in WIDTH:
                    var x := x0+col*step
                    var rx := floori(float(x)/size)
                    var key := Vector2i(rx,rz)
                    if not maps.has(key):
                        continue
                    var inputs: Array = maps[key]
                    var px := 4*(j+int((x-rx*size)/spacing))
                    var heights: PackedByteArray = inputs[0]
                    var h := heights.decode_float(px)+altitude
                    if row>=2 and row<=34 and col>=2 and col<=34:
                        var colors: PackedByteArray = inputs[2]
                        var tint := colors.decode_u32(px)
                        if data.palette.size()>4 or (tint&0xffffff)!=0xffffff:
                            var control: PackedByteArray = inputs[1]
                            var at := Paint.HEIGHT_BYTES+8*((row-2)*33+col-2)
                            block.encode_u32(at,control.decode_u32(px)|1)
                            block.encode_u32(at+4,tint)
                            present = true
                    if not is_finite(h) or absf(h)>10000.0:
                        return {"error":"Invalid height"}
                    if h!=0:
                        block.encode_float(4*(row*WIDTH+col),h)
                        present = true
            if present:
                pages += 1
                index.encode_u32(16+4*slot,pages)
                stream.store_buffer(key_hash)
                stream.store_buffer(Paint.digest([block]))
                stream.store_buffer(block)
                if stream.get_error()!=OK:
                    return {"error":"Terrain write failed"}
    index.encode_u32(12,pages)
    stream.seek(0)
    stream.store_buffer(index)
    return {"pages":pages,"regions":maps.size(),"reused":reused,"rebuilt":pages-reused}

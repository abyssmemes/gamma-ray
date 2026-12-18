@tool
extends RefCounted

# Coordinates are integer metres in Horizon. Terrain3D rows advance along Godot +Z.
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
        maps[loc] = img.get_data()
    if maps.is_empty():
        return {"error":"Empty Terrain3D"}
    return {"maps":maps,"size":size,"resolution":resolution,"origin":origin,"y":p.y,"spacing":spacing}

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
    var result := pack_pages(data,stream)
    stream.flush()
    var status := stream.get_error()
    stream.close()
    if not result.has("error") and status==OK and DirAccess.rename_absolute(tmp,file)==OK:
        return result
    DirAccess.remove_absolute(tmp)
    return {"error":result.get("error","Cannot publish terrain file. Close any reader and retry.")}

func pack_pages(data: Dictionary, stream: FileAccess) -> Dictionary:
    var index := PackedByteArray()
    index.resize(START)
    index.encode_u32(0,0x32485247)
    index.encode_u32(4,8193)
    index.encode_u32(8,WIDTH)
    stream.store_buffer(index)
    var pages := 0
    var maps: Dictionary = data.maps
    var size: int = data.size
    var origin: Vector2i = data.origin
    var res: int = data.resolution
    var spacing: float = data.spacing
    var altitude: float = data.y
    for level in 9:
        var n := 1<<level
        var tile := 16384>>level
        var step := tile>>5
        var halo := 2*step
        var ids := {}
        for loc: Vector2i in maps:
            var corner := origin+loc*size
            # Mark tiles touched by this region, including the normal and parent halo.
            var x0 := maxi(0,(HALF+corner.x-halo-1)>> (14-level))
            var x1 := mini(n-1,(HALF+corner.x+size+halo)>> (14-level))
            var z0 := maxi(0,(HALF-corner.y-size-halo-1)>> (14-level))
            var z1 := mini(n-1,(HALF-corner.y+halo)>> (14-level))
            for z in range(z0,z1+1):
                for x in range(x0,x1+1):
                    ids[z*n+x] = true
        var sequence := ids.keys()
        sequence.sort()
        for id: int in sequence:
            lock.lock()
            var stop := cancelled
            lock.unlock()
            if stop:
                return {"error":"Cancelled"}
            var x0 := (id%n)*tile-HALF-halo-origin.x
            var z0 := HALF-(id>>level)*tile+halo-origin.y
            var block := PackedByteArray()
            block.resize(WIDTH*WIDTH*4)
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
                    var heights: PackedByteArray = maps[key]
                    var h := heights.decode_float(4*(j+int((x-rx*size)/spacing)))+altitude
                    if not is_finite(h) or absf(h)>10000.0:
                        return {"error":"Invalid height"}
                    if h!=0:
                        block.encode_float(4*(row*WIDTH+col),h)
                        present = true
            if present:
                pages += 1
                index.encode_u32(16+4*(((n*n-1)/3)+id),pages)
                stream.store_buffer(block)
                if stream.get_error()!=OK:
                    return {"error":"Terrain write failed"}
    index.encode_u32(12,pages)
    stream.seek(0)
    stream.store_buffer(index)
    return {"pages":pages,"regions":maps.size()}

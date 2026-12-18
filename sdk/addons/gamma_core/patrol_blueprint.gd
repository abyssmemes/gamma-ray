@tool
extends RefCounted

const Area = preload("res://addons/gamma_core/patrol_area.gd")
const MAX_AREAS = 64

static func invalid(reason: String) -> Dictionary:
    return {"ok": false, "error": reason}

static func valid_id(id: String) -> bool:
    var re := RegEx.create_from_string("^[a-z][a-z0-9_]{0,31}$")
    return re.search(id) != null and not id.contains("\n")

static func compile(root: Node3D, frame: Node3D) -> Dictionary:
    if not frame.global_basis.is_equal_approx(Basis.IDENTITY):
        return invalid("Expected unscaled world axes")
    var seen := {}
    var list := []
    var instructions := PackedStringArray()
    for area in root.find_children("*", "Node3D", true, false):
        if not area is Area:
            continue
        var id: String = area.area_id
        if not valid_id(id) or seen.has(id):
            return invalid("Invalid or duplicate area ID: " + id)
        if area.owner != root:
            return invalid("Only saved, local area nodes are supported: " + id)
        if not area.global_transform.basis.is_equal_approx(Basis.IDENTITY):
            return invalid("Use size_m, rotation and scaling are unsupported: " + id)
        var p: Vector3 = frame.to_local(area.global_position)
        var size: Vector3 = area.size_m
        if not p.is_finite() or not size.is_finite() or size[size.min_axis_index()] < 0.002:
            return invalid("Invalid dimensions: " + id)
        if area.speed_percent < 10 or area.speed_percent > 250:
            return invalid("Speed must be 10..250: " + id)
        var engine := Vector3(p.x, p.y, -p.z)
        var lo := engine - size * 0.5
        var hi := engine + size * 0.5
        var bounds := []
        for coord in [lo.x, lo.y, lo.z, hi.x, hi.y, hi.z]:
            if absf(coord) > 50000:
                return invalid("Area outside supported bounds: " + id)
            bounds.append(roundi(float(coord) * 1000.0))
        for i in 3:
            if bounds[i] >= bounds[i+3]:
                return invalid("Degenerate box: " + id)
        var box := {"id":id, "center":[p.x,p.y,p.z], "size":[size.x,size.y,size.z],
            "bounds_mm":bounds, "speed":area.speed_percent, "connected":area.connected}
        seen[id] = box
        if seen.size() > MAX_AREAS:
            return invalid("Too many areas")
    var ids := seen.keys()
    ids.sort()
    for id in ids:
        var a: Dictionary = seen[id]
        list.append(a)
        if a.connected:
            var fields := PackedStringArray(["patrol_speed", id])
            for x in a.bounds_mm:
                fields.append(str(x))
            fields.append(str(a.speed))
            instructions.append(" ".join(fields))
    var code := "GRBP1 %d\n" % instructions.size()
    for line in instructions:
        code += line + "\n"
    code += "end\n"
    return {"ok":true,"areas":list,"code":code}

# Reuse one sampler per controller. Batch positions are local to the survey frame.
class Sampler:
    var ids := PackedStringArray([""])
    var packet := PackedByteArray()
    var code := PackedByteArray()
    var graph: RefCounted
    var native := false
    var areas: Array

    func _init(program: Dictionary):
        areas = program.areas
        for area in areas:
            if area.connected:
                ids.append(area.id)
        if ClassDB.class_exists("GammaPatrolGraph"):
            graph = ClassDB.instantiate("GammaPatrolGraph")
            native = graph.compile_rules(program.code)
            return
        code = program.code.to_utf8_buffer()
        native = ClassDB.class_exists("GammaRuntime") and ClassDB.class_has_method("GammaRuntime","patrol_sample")

    func batch(positions: PackedVector3Array) -> PackedByteArray:
        var count := positions.size()
        if not count or count>4096:
            return PackedByteArray()
        if not native:
            var data := PackedByteArray()
            for p in positions:
                var result := evaluate(areas,p)
                data.append(result.speed)
                data.append(ids.find(result.id))
            return data
        if graph:
            return graph.sample(positions)
        if packet.size()!=4+12*count+code.size():
            packet.resize(4+12*count)
            packet.encode_u32(0,count)
            packet.append_array(code)
        for i in count:
            var p := positions[i]
            packet.encode_float(4+12*i,p.x)
            packet.encode_float(8+12*i,p.y)
            packet.encode_float(12+12*i,p.z)
        return ClassDB.class_call_static("GammaRuntime","patrol_sample",packet)

    func sample(p: Vector3) -> Dictionary:
        if not native:
            return evaluate(areas,p)
        var result := batch(PackedVector3Array([p]))
        if result.size()!=2 or result[1]>=ids.size():
            return {}
        return {"speed":result[0],"id":ids[result[1]]}

    static func evaluate(boxes: Array, p: Vector3) -> Dictionary:
        if not p.is_finite() or p.abs()[p.abs().max_axis_index()]>50001.0:
            return {"speed":100,"id":""}
        var x := roundi(float(p.x)*1000.0)
        var y := roundi(float(p.y)*1000.0)
        var z := roundi(-float(p.z)*1000.0)
        var speed := 251
        var id := ""
        for box in boxes:
            if not box.connected or box.speed>=speed:
                continue
            var b: Array = box.bounds_mm
            if x>=b[0] and x<b[3] and y>=b[1] and y<b[4] and z>=b[2] and z<b[5]:
                speed = box.speed
                id = box.id
        return {"speed":100 if speed==251 else speed,"id":id}

static func evaluate(areas: Array, p: Vector3) -> Dictionary:
    return Sampler.evaluate(areas,p)

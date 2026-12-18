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

static func evaluate(areas: Array, p: Vector3) -> Dictionary:
    var x := roundi(float(p.x)*1000.0)
    var y := roundi(float(p.y)*1000.0)
    var z := roundi(-float(p.z)*1000.0)
    var speed := 251
    var id := ""
    for box in areas:
        if not box.connected or box.speed>=speed:
            continue
        var b: Array = box.bounds_mm
        if x>=b[0] and x<b[3] and y>=b[1] and y<b[4] and z>=b[2] and z<b[5]:
            speed = box.speed
            id = box.id
    return {"speed":100 if speed==251 else speed,"id":id}

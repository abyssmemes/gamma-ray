@tool
extends RefCounted

const SkyModel = preload("res://addons/gamma_ray/environment.gd")
const Area = preload("res://addons/gamma_ray/area.gd")
const Road = preload("res://addons/gamma_ray/route.gd")
const SCENE = "res://worlds/yanov.tscn"
const OUTPUT = "res://../.build/godot-bridge"
const MAX_AREAS = 64

static func invalid(reason: String) -> Dictionary:
    return {"ok": false, "error": reason}

static func valid_id(id: String) -> bool:
    var re := RegEx.create_from_string("^[a-z][a-z0-9_]{0,31}$")
    return re.search(id) != null and not id.contains("\n")

static func survey(root: Node) -> Node3D:
    return root.get_node("Survey") if root.has_node("Survey") else root

static func inspect_scene(root: Node) -> Dictionary:
    if not root is Node3D or root.scene_file_path != SCENE:
        return invalid("Open " + SCENE)
    var frame := survey(root)
    var road = frame.get_node_or_null("Road")
    if not road is Road or not frame.global_basis.is_equal_approx(Basis.IDENTITY) or not road.global_transform.is_equal_approx(frame.global_transform):
        return invalid("Маршрут Road должен быть в мировых координатах")
    if not road.result.get("ok",false):
        return invalid(road.result.get("error","Маршрут не загружен"))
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
    var guide: Dictionary = road.result
    var weather_hash := ""
    if root.get_meta(SkyModel.LINK,false):
        var environment := SkyModel.inspect(root)
        if not environment.ok:
            return environment
        weather_hash = SkyModel.digest(SkyModel.bytes(environment.values,"weather"))
    var revision: String = (JSON.stringify(list)+"|"+guide.hash+"|"+guide.source_hash+"|"+JSON.stringify(road.authoring.get("edits",{}))+"|"+JSON.stringify(root.get_meta(&"_gamma_environment_v1",{}))).sha256_text()
    return {"ok":true,"scene":SCENE,"areas":list,"code":code,"revision":(revision+weather_hash).sha256_text(),"weather_hash":weather_hash,
        "knots":guide.knots,"route_hash":guide.hash,"source_hash":guide.source_hash}

static func export_scene(root: Node) -> Dictionary:
    var info := inspect_scene(root)
    if not info.ok:
        return info
    var dir := ProjectSettings.globalize_path(OUTPUT).simplify_path()
    if DirAccess.make_dir_recursive_absolute(dir) != OK:
        return invalid("Cannot create export folder")
    var guide: Dictionary = survey(root).get_node("Road").result
    var files := {"gamma-patrol.grbp":info.code, "yanov.route":guide.text}
    # Publish the manifest last. The launcher verifies both staged files
    # against one manifest before handing the pair to R4.
    if info.weather_hash!="":
        var data := SkyModel.bytes(SkyModel.inspect(root).values,"weather")
        if write_atomic(dir.path_join("gamma-weather.grw"),data)!=OK:
            return invalid("Ошибка записи gamma-weather.grw")
    files["yanov.json"] = JSON.stringify({"version":1,"route":guide.hash,"rules":info.code.sha256_text(),"weather":info.weather_hash})
    for name in files:
        var error := write_atomic(dir.path_join(name),files[name])
        if error!=OK:
            return invalid("Ошибка записи "+name+" · "+error_string(error))
    info.output = dir.path_join("gamma-patrol.grbp")
    info.route_output = dir.path_join("yanov.route")
    return info

static func write_atomic(path: String, text: Variant) -> Error:
    var tmp := path + "." + str(OS.get_process_id()) + ".tmp"
    var out := FileAccess.open(tmp, FileAccess.WRITE)
    if not out:
        return FileAccess.get_open_error()
    if text is PackedByteArray:
        out.store_buffer(text)
    else:
        out.store_string(text)
    out.flush()
    var error := out.get_error()
    out.close()
    if error == OK:
        error = DirAccess.rename_absolute(tmp,path)
    if error != OK:
        DirAccess.remove_absolute(tmp)
    return error

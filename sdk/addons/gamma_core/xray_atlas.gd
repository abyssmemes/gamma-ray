extends Node3D
class_name GammaXRayAtlas

## Local GRU1 coordinates are reflected once at import. Each child reads
## its own X-Ray file in local space, including when the atlas is moved.
const Collision = preload("res://addons/gamma_core/xray_collision.gd")
const IDS = ["zaton","jupiter","pripyat","jupiter_underground","labx8"]

signal region_window(id: String, cell: Vector2i)
signal region_unloaded(id: String)
signal region_unavailable(id: String, reason: String)

@export_global_file("*.gru") var layout := ""
@export_global_dir var levels_directory := ""
@export var target: Node3D
@export_flags_3d_physics var collision_layer := 1
@export_range(0,256,1,"suffix:m") var prefetch := 80.0
@export_range(0,128,1,"suffix:m") var retention := 32.0
@export_range(0,5,0.1,"suffix:s") var lookahead := 1.5

var regions := {}
var loaded := {}
var unavailable := {}
var _links: Array[Dictionary] = []
var _last := Vector3.INF
var _retiring := {}

static func _point(parts: PackedStringArray, i: int) -> Vector3:
    return Vector3(parts[i].to_float(), parts[i+1].to_float(), -parts[i+2].to_float())

static func _bounds(a: Vector3, b: Vector3) -> AABB:
    return AABB(Vector3(a.x,a.y,b.z),Vector3(b.x-a.x,b.y-a.y,a.z-b.z))

static func parse_layout(path: String) -> Dictionary:
    var file := FileAccess.open(path, FileAccess.READ)
    if not file or file.get_length()>65536:
        return {}
    var lines := file.get_as_text().split("\n",false)
    if lines.size()<8 or lines.size()>19 or lines[0].strip_edges()!="GRU 1":
        return {}
    var boxes := {}
    var links: Array[Dictionary] = []
    for i in range(1,lines.size()):
        var row := lines[i].strip_edges().split(" ",false)
        var zone := i<=IDS.size()
        var trail := i==IDS.size()+1
        var expected: String = IDS[i-1] if zone else ("trail" if trail else "threshold")
        if row.size()!=(10 if zone else (7 if trail else 9)) or row[0]!=expected:
            return {}
        for k in range(1,row.size()):
            if not row[k].is_valid_float() or not is_finite(row[k].to_float()) or absf(row[k].to_float())>50000:
                return {}
        if zone:
            var box := _bounds(_point(row,4),_point(row,7))
            if not box.has_volume():
                return {}
            for other in boxes.values():
                if box.intersects(other.bounds):
                    return {}
            boxes[expected] = {"offset": _point(row,1), "bounds": box}
        else:
            var a := 1
            var b := 2
            if not trail:
                if not row[1].is_valid_int() or not row[2].is_valid_int():
                    return {}
                a = row[1].to_int()
                b = row[2].to_int()
                if (a>=3)==(b>=3) or mini(a,b)<0 or maxi(a,b)>=IDS.size():
                    return {}
            var start := _point(row,row.size()-6)
            var end := _point(row,row.size()-3)
            if start.is_equal_approx(end):
                return {}
            if not boxes[IDS[a]].bounds.grow(0.5).has_point(start) or not boxes[IDS[b]].bounds.grow(0.5).has_point(end):
                return {}
            links.append({"ids":[IDS[a],IDS[b]],"start":start,"end":end})
    return {"regions":boxes,"links":links}

static func matches_file(path: String, region: Dictionary) -> bool:
    var f := FileAccess.open(path,FileAccess.READ)
    if not f or f.get_length()<36 or f.get_32()!=4:
        return false
    var vertices := f.get_32()
    var faces := f.get_32()
    if vertices<3 or faces<1 or 36+vertices*12+faces*16!=f.get_length():
        return false
    var a := Vector3(f.get_float(),f.get_float(),-f.get_float())
    var b := Vector3(f.get_float(),f.get_float(),-f.get_float())
    var box := _bounds(a,b)
    box.position += region.offset
    return box.position.distance_to(region.bounds.position)<0.02 and box.end.distance_to(region.bounds.end)<0.02

func _ready():
    var data := parse_layout(layout)
    if data.is_empty() or levels_directory.is_empty() or not ClassDB.class_exists("GammaXRayLevel"):
        set_physics_process(false)
        push_error("GammaXRayAtlas requires GRE, a GRU1 layout and a levels directory")
        return
    regions = data.regions
    _links = data.links
    for id in regions:
        var path := levels_directory.path_join(id+"/level.cform")
        if not FileAccess.file_exists(path):
            unavailable[id] = "missing"
        elif not matches_file(path,regions[id]):
            unavailable[id] = "invalid or mismatched CFORM"
        if unavailable.has(id):
            region_unavailable.emit(id,unavailable[id])

func _mount(id: String, focus: Node3D):
    var body := Collision.new()
    body.name = id
    body.target = focus
    body.collision_layer = collision_layer
    body.level_file = levels_directory.path_join(id+"/level.cform")
    body.position = regions[id].offset
    body.window_changed.connect(func(cell): region_window.emit(id,cell))
    loaded[id] = body
    add_child(body,false,Node.INTERNAL_MODE_BACK)

func _physics_process(delta: float):
    var focus := target if is_instance_valid(target) else get_viewport().get_camera_3d()
    if not focus or not focus.is_inside_tree():
        _last = Vector3.INF
        return
    var p := to_local(focus.global_position)
    var ahead := p
    if _last.is_finite() and delta>0 and p.distance_to(_last)<8:
        ahead += ((p-_last)*(lookahead/delta)).limit_length(64)
    _last = p
    var linked := {}
    for link in _links:
        var near := Geometry3D.get_closest_point_to_segment(p,link.start,link.end)
        if p.distance_squared_to(near)<32*32:
            for id in link.ids:
                linked[id] = true
    for id in regions:
        if unavailable.has(id):
            continue
        var body: Collision = loaded.get(id)
        var margin := retention if body else 0.0
        var pad := Vector3(prefetch+margin,24.0+margin,prefetch+margin)
        var bounds: AABB = regions[id].bounds
        var warm := AABB(bounds.position-pad,bounds.size+2*pad)
        if linked.has(id) or warm.has_point(p) or warm.has_point(ahead):
            if not body:
                _mount(id,focus)
            else:
                body.target = focus
                if _retiring.erase(id):
                    body.set_physics_process(true)
        elif body:
            # Never join an active reader on the physics tick.
            if body.is_physics_processing():
                _retiring[id] = true
                body.set_physics_process(false)
            if body.can_retire():
                _retiring.erase(id)
                loaded.erase(id)
                body.queue_free()
                region_unloaded.emit(id)

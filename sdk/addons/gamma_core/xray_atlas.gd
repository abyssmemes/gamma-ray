extends Node3D
class_name GammaXRayAtlas

## Local GRU1 or GRU2 coordinates are reflected once at import. Each child reads
## its own X-Ray file in local space, including when the atlas is moved.
const Collision = preload("res://addons/gamma_core/xray_collision.gd")
const IDS = ["zaton","jupiter","pripyat","jupiter_underground","labx8"]

signal region_window(id: String, cell: Vector2i)
signal region_unloaded(id: String)
signal region_unavailable(id: String, reason: String)

@export_global_file("*.gru") var layout := ""
@export_global_dir var levels_directory := ""
@export var mounted_archives := false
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
var _registry: GammaWorld3D
var _retiring := {}

static func _point(parts: PackedStringArray, i: int) -> Vector3:
    return Vector3(parts[i].to_float(), parts[i+1].to_float(), -parts[i+2].to_float())

static func _bounds(a: Vector3, b: Vector3) -> AABB:
    return AABB(Vector3(a.x,a.y,b.z),Vector3(b.x-a.x,b.y-a.y,a.z-b.z))

static func parse_layout(path: String) -> Dictionary:
    var file := FileAccess.open(path, FileAccess.READ)
    if not file or file.get_length()>262144:
        return {}
    var lines := file.get_as_text().split("\n",false)
    if lines.size()<2 or lines.size()>1281:
        return {}
    var legacy := lines[0].strip_edges()=="GRU 1"
    if legacy and (lines.size()<8 or lines.size()>19):
        return {}
    if not legacy and lines[0].strip_edges()!="GRU 2":
        return {}
    var boxes := {}
    var links: Array[Dictionary] = []
    var valid_id := RegEx.create_from_string("^[a-z][a-z0-9_]{0,62}$")
    for i in range(1,lines.size()):
        var row := lines[i].strip_edges().split(" ",false)
        if row.is_empty():
            return {}
        var zone := i<=IDS.size() if legacy else row[0]=="region"
        var trail := legacy and i==IDS.size()+1
        if not legacy and zone:
            row = row.slice(1)
        if row.size()!=(10 if zone else (7 if trail else 9)):
            return {}
        var start_at := 1 if legacy or zone else 3
        for k in range(start_at,row.size()):
            if not row[k].is_valid_float() or not is_finite(row[k].to_float()) or absf(row[k].to_float())>50000:
                return {}
        if zone:
            var id := row[0]
            if not links.is_empty() or boxes.size()>=256 or boxes.has(id) or not valid_id.search(id):
                return {}
            if legacy and id!=IDS[i-1]:
                return {}
            var box := _bounds(_point(row,4),_point(row,7))
            if not box.has_volume():
                return {}
            for other in boxes.values():
                if box.intersects(other.bounds):
                    return {}
            boxes[id] = {"offset": _point(row,1), "bounds": box}
        else:
            var a := row[1]
            var b := row[2]
            if legacy:
                if trail:
                    if row[0]!="trail":
                        return {}
                    a = IDS[1]
                    b = IDS[2]
                else:
                    if row[0]!="threshold" or not a.is_valid_int() or not b.is_valid_int():
                        return {}
                    var ia := a.to_int()
                    var ib := b.to_int()
                    if (ia>=3)==(ib>=3) or mini(ia,ib)<0 or maxi(ia,ib)>=IDS.size():
                        return {}
                    a = IDS[ia]
                    b = IDS[ib]
            elif row[0]!="link" or not boxes.has(a) or not boxes.has(b) or a==b or links.size()>=1024:
                return {}
            var start := _point(row,row.size()-6)
            var end := _point(row,row.size()-3)
            if start.is_equal_approx(end):
                return {}
            if not boxes[a].bounds.grow(0.5).has_point(start) or not boxes[b].bounds.grow(0.5).has_point(end):
                return {}
            links.append({"ids":[a,b],"start":start,"end":end})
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
    _registry = GammaWorld3D.find_world(self)
    var data := parse_layout(layout)
    if data.is_empty() or (not mounted_archives and levels_directory.is_empty()) or not ClassDB.class_exists("GammaXRayLevel"):
        set_physics_process(false)
        push_error("GammaXRayAtlas requires GRE, a GRU layout and a level source")
        return
    regions = data.regions
    _links = data.links
    if mounted_archives:
        if not Collision.mount_available():
            push_error("Missing local X-Ray reader or filesystem")
            set_physics_process(false)
        return
    for id in regions:
        var path := levels_directory.path_join(id+"/level.cform")
        if not FileAccess.file_exists(path):
            unavailable[id] = "missing"
        elif not matches_file(path,regions[id]):
            unavailable[id] = "invalid or mismatched CFORM"
        if unavailable.has(id):
            region_unavailable.emit(id,unavailable[id])

func has_collision_window(world_point: Vector3) -> bool:
    var p := to_local(world_point)
    for id in loaded:
        var body: Collision = loaded[id]
        if body.covers_point(world_point) and regions[id].bounds.has_point(p):
            return true
    return false

func _mount(id: String, focus: Node3D):
    var body := Collision.new()
    body.name = id
    body.target = focus
    body.collision_layer = collision_layer
    if mounted_archives:
        body.archive_id = id
        body.archive_bounds = regions[id].bounds
        body.archive_bounds.position -= regions[id].offset
    else:
        body.level_file = levels_directory.path_join(id+"/level.cform")
    body.position = regions[id].offset
    body.read_failed.connect(func():
        unavailable[id] = "invalid or mismatched collision data"
        region_unavailable.emit(id,unavailable[id])
        loaded.erase(id)
        body.queue_free()
    )
    body.window_changed.connect(func(cell): region_window.emit(id,cell))
    loaded[id] = body
    add_child(body,false,Node.INTERNAL_MODE_BACK)
    if is_instance_valid(_registry):
        _registry.track_entity(StringName("%s/cform/%s"%[_registry.get_path_to(self),id]),body)

func _physics_process(delta: float):
    var focus := target if is_instance_valid(target) else (_registry.get_observer() if is_instance_valid(_registry) else get_viewport().get_camera_3d())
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

func follow_observer(observer: Node3D, prefetch_m: float, retention_m: float, ahead_seconds: float) -> bool:
    if not Vector3(prefetch_m,retention_m,ahead_seconds).is_finite() or prefetch_m<0 or prefetch_m>256 or retention_m<0 or retention_m>128 or ahead_seconds<0 or ahead_seconds>5:
        return false
    target = observer
    prefetch = prefetch_m
    retention = retention_m
    lookahead = ahead_seconds
    _last = Vector3.INF
    return true

func regions_at(world_point: Vector3) -> PackedStringArray:
    var local := to_local(world_point)
    var ids := PackedStringArray()
    for id in regions:
        if regions[id].bounds.has_point(local):
            ids.append(id)
    return ids

func has_region_collision(id: String, world_point: Vector3) -> bool:
    return loaded.has(id) and loaded[id].covers_point(world_point) and regions[id].bounds.has_point(to_local(world_point))

func mounted_regions() -> PackedStringArray:
    return PackedStringArray(loaded.keys())

@tool
extends Node3D
class_name GammaTerrainStream

# Runtime view of saved regions. Never assign an authoring directory to the
# transient Terrain3D: its normal save path deletes regions marked for removal.
signal region_loaded(location: Vector2i)
signal region_unloaded(location: Vector2i)
signal region_failed(location: Vector2i)

@export_dir var regions := ""
@export var assets: Resource
@export var material: Resource
@export_enum("64:64","128:128","256:256","512:512","1024:1024","2048:2048") var region_size := 256
@export_range(0.25,10,0.25,"suffix:m") var vertex_spacing := 2.0
@export var target: Node3D
var _shared_world: GammaWorld3D
var _bound_focus: Node3D
@export_group("Streaming")
@export_range(1,5) var radius := 1
@export_range(0,2) var lookahead := 1
@export_range(1,128) var max_regions := 12
@export_range(1,2048,1,"suffix:MiB") var map_budget := 128
@export_range(1,8) var batch_size := 3

const ALL := Vector2i(2147483647,2147483647)
var terrain: Node3D
var catalog := {}
var loaded := {}
var failed := {}
var _thread := Thread.new()
var _clock := 0.0
var _last := Vector2.ZERO
var _tracking := false
var _direction := Vector2i.ZERO

func file_for(loc: Vector2i) -> String:
    if regions.is_empty() or not ClassDB.class_exists("Terrain3DUtil"):
        return ""
    var name_part: String = ClassDB.class_call_static("Terrain3DUtil","location_to_filename",loc)
    return regions.path_join(name_part)

func has_region(loc: Vector2i) -> bool:
    if not Engine.is_editor_hint():
        return catalog.has(loc)
    var path := file_for(loc)
    return not path.is_empty() and ResourceLoader.exists(path,"Terrain3DRegion")

func source_settings(path: String) -> Dictionary:
    var filename := path.get_file()
    if not RegEx.create_from_string("^terrain3d[-_][0-9]{2}[-_][0-9]{2}\\.res$").search(filename):
        return {}
    var region := ResourceLoader.load(path,"Terrain3DRegion",ResourceLoader.CACHE_MODE_IGNORE)
    if not region or not region.is_class("Terrain3DRegion"):
        return {}
    return {"regions":path.get_base_dir(),"region_size":region.get_region_size(),"vertex_spacing":region.get_vertex_spacing()}

func _ready():
    set_process(false)
    if Engine.is_editor_hint() or regions.is_empty() or not ClassDB.class_exists("Terrain3D"):
        return
    if not global_transform.is_equal_approx(Transform3D.IDENTITY):
        push_error("GammaTerrainStream requires world origin and unit axes")
        return
    if (assets and not assets.is_class("Terrain3DAssets")) or (material and not material.is_class("Terrain3DMaterial")):
        push_error("Terrain3D assets or material expected")
        return
    var pattern := RegEx.create_from_string("^terrain3d[-_][0-9]{2}[-_][0-9]{2}\\.res$")
    for file in DirAccess.get_files_at(regions):
        var name_part := file.trim_suffix(".remap")
        if not pattern.search(name_part):
            continue
        var loc: Vector2i = ClassDB.class_call_static("Terrain3DUtil","filename_to_location",name_part)
        if ClassDB.class_call_static("Terrain3DData","get_region_map_index",loc)>=0 and file_for(loc).get_file()==name_part:
            catalog[loc] = file_for(loc)
    if catalog.is_empty() or capacity()<1:
        push_error("GammaTerrainStream needs saved Terrain3D regions and space for one map set")
        return
    terrain = ClassDB.instantiate("Terrain3D")
    terrain.name = "Terrain"
    terrain.vertex_spacing = vertex_spacing
    terrain.free_editor_textures = assets!=null and not assets.resource_path.is_empty()
    if assets:
        terrain.assets = assets
    if material:
        terrain.material = material
    var camera := get_viewport().get_camera_3d()
    if camera:
        terrain.set_camera(camera)
    add_child(terrain,false,Node.INTERNAL_MODE_BACK)
    terrain.change_region_size(region_size)
    _shared_world = GammaWorld3D.find_world(self)
    set_process(true)

func capacity() -> int:
    # RF heights, RF control, RGBA8 color. Excludes mip levels and transient buffers.
    return mini(max_regions,int(map_budget*1048576.0/(region_size*region_size*12)))

func wanted(center: Vector2i, direction: Vector2i) -> Array[Vector2i]:
    var result: Array[Vector2i] = []
    var limit := capacity()
    # Keep a complete guard ring before spending slots on forward prefetch.
    for ring in range(radius+1):
        for y in range(-ring,ring+1):
            for x in range(-ring,ring+1):
                if maxi(absi(x),absi(y))!=ring:
                    continue
                var loc := center+Vector2i(x,y)
                if catalog.has(loc) and result.size()<limit:
                    result.append(loc)
    if direction!=Vector2i.ZERO:
        for step in range(1,lookahead+1):
            var ahead := center+direction*(radius+step)
            for side in [0,-1,1]:
                var loc: Vector2i = ahead+Vector2i(-direction.y,direction.x)*side
                if catalog.has(loc) and not result.has(loc) and result.size()<limit:
                    result.append(loc)
    return result

static func read_batch(paths: Dictionary) -> Dictionary:
    var result := {}
    for loc in paths:
        result[loc] = ResourceLoader.load(paths[loc],"Terrain3DRegion",ResourceLoader.CACHE_MODE_IGNORE)
    return result

func _process(delta: float):
    _clock -= delta
    if _thread.is_alive() or (_clock>0 and not _thread.is_started()):
        return
    var focus := target if is_instance_valid(target) else (_shared_world.get_observer() if is_instance_valid(_shared_world) else get_viewport().get_camera_3d())
    if not focus:
        return
    if _bound_focus!=focus:
        terrain.set_collision_target(focus)
        terrain.set_clipmap_target(focus)
        _bound_focus=focus
        _tracking=false
    var p := Vector2(focus.global_position.x,focus.global_position.z)
    if not _tracking:
        _tracking = true
        _last = p
        var view := -focus.global_basis.z
        var forward := Vector2(view.x,view.z).normalized()
        _direction = Vector2i(roundi(forward.x),roundi(forward.y))
    elif p.distance_squared_to(_last)>0.0625:
        var travel := (p-_last).normalized()
        _direction = Vector2i(roundi(travel.x),roundi(travel.y))
        _last = p
    var center := Vector2i((p/(vertex_spacing*region_size)).floor())
    var desired := wanted(center,_direction)
    if _thread.is_started():
        apply_batch(_thread.wait_to_finish(),desired)
    var paths := {}
    for loc in desired:
        if not loaded.has(loc) and Time.get_ticks_msec()>=failed.get(loc,0):
            paths[loc] = catalog[loc]
            if paths.size()>=batch_size:
                break
    if not paths.is_empty():
        if _thread.start(read_batch.bind(paths))!=OK:
            push_error("Cannot start terrain reader")
    elif not catalog.has(center) or loaded.has(center):
        apply_batch({},desired)
    _clock = 0.1

func apply_batch(batch: Dictionary, desired: Array[Vector2i]):
    var data = terrain.data
    var added: Array[Vector2i] = []
    var removed: Array[Vector2i] = []
    for loc in batch:
        if not desired.has(loc):
            continue
        var region = batch[loc]
        if region and region.is_class("Terrain3DRegion") and region.get_region_size()==region_size and is_equal_approx(region.get_vertex_spacing(),vertex_spacing):
            region.set_location(loc)
            region.set_modified(false)
            region.set_edited(false)
            region.set_deleted(false)
            if data.add_region(region,false)==OK:
                loaded[loc] = true
                added.append(loc)
                failed.erase(loc)
                continue
        failed[loc] = Time.get_ticks_msec()+5000
        region_failed.emit(loc)
    # Retain old coverage until a replacement is ready. Drop completions
    # from an abandoned direction without ever putting them on the GPU.
    if not batch.is_empty() and added.is_empty():
        return
    for loc in loaded.keys():
        if desired.has(loc):
            continue
        var region = data.get_region(loc)
        data.remove_region(region,false)
        # Terrain3D normally retains deleted references for editor undo.
        data.get_regions_all().erase(loc)
        loaded.erase(loc)
        removed.append(loc)
    if added.is_empty() and removed.is_empty():
        return
    data.update_maps()
    terrain.instancer.update_mmis(-1,ALL,true)
    terrain.get_collision().update(ALL,true)
    for loc in removed:
        region_unloaded.emit(loc)
    for loc in added:
        region_loaded.emit(loc)

func _exit_tree():
    if _thread.is_started():
        _thread.wait_to_finish()

func follow_observer(observer: Node3D) -> void:
    target = observer
    _tracking = false
    _clock = 0
    if is_instance_valid(terrain) and observer:
        terrain.set_collision_target(observer)

func configure_streaming(radius_cells: int, ahead_cells: int, region_limit: int, budget_mib: int, batch: int) -> bool:
    if radius_cells<1 or radius_cells>5 or ahead_cells<0 or ahead_cells>2 or region_limit<1 or region_limit>128 or budget_mib<1 or budget_mib>2048 or batch<1 or batch>8 or budget_mib*1048576<region_size*region_size*12:
        return false
    radius = radius_cells
    lookahead = ahead_cells
    max_regions = region_limit
    map_budget = budget_mib
    batch_size = batch
    _clock = 0
    return true

func cell_at(world_point: Vector3) -> Vector2i:
    return Vector2i((Vector2(world_point.x,world_point.z)/(vertex_spacing*region_size)).floor())

func is_region_ready(cell: Vector2i) -> bool:
    return loaded.has(cell)

func loaded_region_count() -> int:
    return loaded.size()

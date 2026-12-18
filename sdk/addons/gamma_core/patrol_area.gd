@tool
extends Node3D
class_name GammaPatrolArea

@export var area_id: String = "patrol_area"
@export var size_m := Vector3(60, 60, 120):
    set(value):
        size_m = value
        update_gizmos()
@export_range(10, 250, 1, "suffix:%") var speed_percent := 60
@export var connected := true:
    set(value):
        connected = value
        update_gizmos()

@export_group("Terrain3D")
@export var terrain_source: Node3D
@export var region := Vector2i.ZERO

const Stream = preload("res://addons/gamma_core/terrain_stream.gd")

func region_box() -> Dictionary:
    if not terrain_source or not terrain_source.global_basis.is_equal_approx(Basis.IDENTITY):
        return {}
    if terrain_source is Stream:
        if not terrain_source.has_region(region):
            return {}
    elif not terrain_source.is_class("Terrain3D") or not terrain_source.data or not terrain_source.data.has_region(region):
        return {}
    var span := float(terrain_source.region_size)*float(terrain_source.vertex_spacing)
    var center := terrain_source.global_position+Vector3((region.x+0.5)*span,0,(region.y+0.5)*span)
    center.y = global_position.y
    return {"position":center,"size":Vector3(span,size_m.y,span)}

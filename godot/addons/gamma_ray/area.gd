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

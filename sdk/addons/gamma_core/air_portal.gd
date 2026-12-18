extends Resource
class_name GammaAirPortal

## Local R4-world coordinates in metres. The two rooms share this rectangle.
@export_range(0,7) var from_room := 0
@export_range(0,7) var to_room := 1
@export var opening := AABB(Vector3.ZERO,Vector3(0,2,1))
@export_range(0,1,0.01) var openness := 1.0
@export_range(-20,20,0.1) var flow_m_s := 1.0

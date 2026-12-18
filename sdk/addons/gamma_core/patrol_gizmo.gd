@tool
extends EditorNode3DGizmoPlugin

const Area = preload("res://addons/gamma_core/patrol_area.gd")

func _init():
    create_material("active", Color("83eac5"))
    create_material("inactive", Color("889499"))

func _has_gizmo(node: Node3D) -> bool:
    return node is Area

func _get_gizmo_name() -> String:
    return "Gamma-Ray · A-Life"

func _redraw(gizmo: EditorNode3DGizmo) -> void:
    gizmo.clear()
    var area = gizmo.get_node_3d()
    var box := AABB(-area.size_m / 2.0, area.size_m)
    var lines := PackedVector3Array()
    for corner in range(8):
        for bit in [1, 2, 4]:
            if (corner & bit) == 0:
                lines.append(box.get_endpoint(corner))
                lines.append(box.get_endpoint(corner | bit))
    gizmo.add_lines(lines, get_material("active" if area.connected else "inactive", gizmo))
    gizmo.add_collision_segments(lines)

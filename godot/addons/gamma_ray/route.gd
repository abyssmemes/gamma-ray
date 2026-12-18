@tool
extends Node3D

# A local guide to the surveyed road. Positions are in editor metres.
func _ready():
    var path := ProjectSettings.globalize_path("res://../worlds/yanov.route").simplify_path()
    var route := FileAccess.open(path, FileAccess.READ)
    if route == null or route.get_line() != "GRY1":
        push_warning("Missing Yanov route")
        return
    var points := PackedVector3Array()
    while not route.eof_reached():
        var fields := route.get_line().split_floats(" ", false)
        if fields.size() == 3:
            points.append(Vector3(fields[1],fields[2],fields[0]))
    if points.size() < 2:
        return
    var ribbon := ImmediateMesh.new()
    var mat := StandardMaterial3D.new()
    mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    mat.albedo_color = Color("d4ac68")
    mat.cull_mode = BaseMaterial3D.CULL_DISABLED
    ribbon.surface_begin(Mesh.PRIMITIVE_TRIANGLE_STRIP, mat)
    for p in points:
        ribbon.surface_add_vertex(p - Vector3.RIGHT * 3)
        ribbon.surface_add_vertex(p + Vector3.RIGHT * 3)
    ribbon.surface_end()
    var preview := MeshInstance3D.new()
    preview.mesh = ribbon
    add_child(preview, false, Node.INTERNAL_MODE_BACK)

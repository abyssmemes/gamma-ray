@tool
extends Node3D
const Survey = preload("res://addons/gamma_ray/survey.gd")
var result := {}
var preview: MeshInstance3D

# One value for undo/redo. The base survey and sparse author overrides stay
# separate. Reimport only replaces the base and never recreates scene nodes.
@export_storage var authoring: Dictionary = {}:
    set(value):
        authoring = value
        if is_node_ready():
            rebuild()

func _ready():
    if authoring.is_empty():
        authoring = {"source":Survey.source_text(),"edits":{}}
    if result.is_empty():
        rebuild()

func rebuild():
    result = Survey.compile(authoring)
    if not is_instance_valid(preview):
        preview = MeshInstance3D.new()
        add_child(preview,false,Node.INTERNAL_MODE_BACK)
    if not result.ok:
        preview.mesh = null
        return
    var ribbon := ImmediateMesh.new()
    var mat := StandardMaterial3D.new()
    mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
    mat.albedo_color = Color("d4ac68")
    mat.cull_mode = BaseMaterial3D.CULL_DISABLED
    ribbon.surface_begin(Mesh.PRIMITIVE_TRIANGLE_STRIP,mat)
    for p in result.curve:
        ribbon.surface_add_vertex(p-Vector3.RIGHT*3)
        ribbon.surface_add_vertex(p+Vector3.RIGHT*3)
    ribbon.surface_end()
    preview.mesh = ribbon

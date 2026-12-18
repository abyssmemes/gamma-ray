@tool
extends BTAction
class_name BTGammaPatrol

const Blueprint = preload("res://addons/gamma_core/patrol_blueprint.gd")

@export var frame_path: NodePath
@export var speed_variable: StringName = &"patrol_speed_percent"
@export var area_variable: StringName = &"patrol_area_id"
var frame: Node3D
var program := {}
var sampler: Blueprint.Sampler

func _generate_name() -> String:
    return "Gamma-Ray · скорость патруля"

func _setup():
    var root := get_scene_root() as Node3D
    sampler = null
    frame = null
    program = {}
    if root:
        if frame_path.is_empty():
            frame = root.get_node_or_null("Survey") as Node3D
            if not frame:
                frame = root
        else:
            frame = root.get_node_or_null(frame_path) as Node3D
        if frame:
            program = Blueprint.compile(root,frame)
            if program.ok:
                sampler = Blueprint.Sampler.new(program)

func _tick(_delta: float) -> Status:
    var actor := get_agent() as Node3D
    var state := sampler.sample(frame.to_local(actor.global_position)) if actor and is_instance_valid(frame) and sampler else {}
    if state.is_empty():
        get_blackboard().set_var(speed_variable,100)
        get_blackboard().set_var(area_variable,"")
        return FAILURE
    get_blackboard().set_var(speed_variable,state.speed)
    get_blackboard().set_var(area_variable,state.id)
    return SUCCESS

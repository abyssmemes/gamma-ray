@tool
extends BTCondition
class_name BTGammaInPatrolArea

@export var area_id := "":
    set(value):
        area_id = value
        emit_changed()
@export var area_variable: StringName = &"patrol_area_id"

func _generate_name() -> String:
    return "Gamma Ray · область патруля" if area_id.is_empty() else "Gamma Ray · "+area_id

func _tick(_delta: float) -> Status:
    var board := get_blackboard()
    if not board.has_var(area_variable):
        return FAILURE
    var id: String = board.get_var(area_variable)
    return SUCCESS if not id.is_empty() and (area_id.is_empty() or area_id==id) else FAILURE

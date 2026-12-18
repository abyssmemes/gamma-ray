@tool
extends RefCounted
const Survey = preload("res://addons/gamma_ray/survey.gd")
const Rules = preload("res://addons/gamma_ray/rules.gd")
const Area = preload("res://addons/gamma_core/patrol_area.gd")

static func vec(value: Variant) -> Variant:
    if not value is Array or value.size() != 3:
        return null
    for v in value:
        if not (v is float or v is int) or not is_finite(v) or absf(v)>100000:
            return null
    return Vector3(value[0],value[1],value[2])

static func perform(root: Node, cmd: Dictionary, undo: EditorUndoRedoManager = null) -> Dictionary:
    if cmd.get("op") in ["environment","set_environment","publish_environment"]:
        return preload("res://addons/gamma_ray/environment.gd").perform(root,cmd,undo)
    var before := Rules.inspect_scene(root)
    if not before.ok:
        return before
    var op = cmd.get("op")
    if op == "inspect":
        return before
    if (op != "export" or cmd.has("revision")) and cmd.get("revision") != before.revision:
        return Rules.invalid("Scene changed. Inspect and retry with the current revision.")
    if op == "export":
        return Rules.export_scene(root)
    if op in ["reimport","waypoint"]:
        return edit_road(root,cmd,before,undo)
    if op != "set" or not cmd.get("id") is String or not Rules.valid_id(cmd.id):
        return Rules.invalid("Invalid operation or area ID")
    var center = vec(cmd.get("center"))
    var size = vec(cmd.get("size"))
    var speed = cmd.get("speed")
    if center == null or size == null or not cmd.get("connected") is bool:
        return Rules.invalid("Expected center, size and connected")
    if not (speed is int or speed is float) or not is_finite(speed) or speed!=int(speed) or speed<10 or speed>250:
        return Rules.invalid("Speed must be an integer from 10 to 250")
    for i in 3:
        if size[i]<0.002 or absf(center[i])+size[i]*0.5>50000:
            return Rules.invalid("Invalid area bounds")
    var area = null
    for node in root.find_children("*","Node3D",true,false):
        if node is Area and node.area_id == cmd.id:
            area = node
            break
    var create: bool = area == null
    if create:
        if before.areas.size() >= Rules.MAX_AREAS or not root.global_basis.is_equal_approx(Basis.IDENTITY):
            return Rules.invalid("No free area slots or unsupported root transform")
        area = Area.new()
        area.name = "Zone_" + str(cmd.id)
        area.area_id = cmd.id
    var parent = Rules.survey(root) if create else area.get_parent()
    var changes := {"position":parent.to_local(Rules.survey(root).to_global(center)), "size_m":size, "speed_percent":int(speed), "connected":cmd.connected}
    if undo != null:
        undo.create_action("Gamma Ray · " + str(cmd.id), UndoRedo.MERGE_DISABLE, root)
        if create:
            undo.add_do_method(parent,"add_child",area,true)
            undo.add_do_property(area,"owner",root)
            undo.add_do_reference(area)
            undo.add_undo_method(parent,"remove_child",area)
        for key in changes:
            undo.add_do_property(area,key,changes[key])
            if not create:
                undo.add_undo_property(area,key,area.get(key))
        undo.commit_action()
    else:
        if create:
            parent.add_child(area,true)
            area.owner = root
        for key in changes:
            area.set(key,changes[key])
    var result := Rules.inspect_scene(root)
    result.created = create
    return result

static func edit_road(root: Node, cmd: Dictionary, before: Dictionary, undo: EditorUndoRedoManager) -> Dictionary:
    var road = Rules.survey(root).get_node("Road")
    var original: Dictionary = road.authoring
    var next := original.duplicate(true)
    var action := "Обновить маршрут"
    if cmd.op=="reimport":
        next.source = Survey.source_text()
    else:
        var id: String = cmd.get("station","")
        if not before.knots.any(func(p): return p.id==id):
            return Rules.invalid("Неизвестная точка "+id)
        if not cmd.get("reset",false) and not cmd.has("x") and not cmd.has("y"):
            return Rules.invalid("Укажите X или высоту")
        for key in ["x","y"]:
            if cmd.has(key) and (not (cmd[key] is float or cmd[key] is int) or not is_finite(cmd[key])):
                return Rules.invalid("Некорректная координата")
        next = Survey.changed(original,id,cmd)
        action = "Точка "+id+" м"
    var test := Survey.compile(next)
    if not test.ok:
        return test
    if original==next:
        before.changed = false
        return before
    if undo:
        undo.create_action("Gamma Ray · "+action,UndoRedo.MERGE_DISABLE,root)
        undo.add_do_property(road,"authoring",next)
        undo.add_undo_property(road,"authoring",original)
        undo.commit_action()
    else:
        road.authoring = next
    var result := Rules.inspect_scene(root)
    result.changed = true
    return result

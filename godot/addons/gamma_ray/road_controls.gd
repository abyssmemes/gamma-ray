@tool
extends HBoxContainer

signal change(cmd: Dictionary)
signal pick(id: String)
signal profile(enabled: bool)
signal create_area(knot: Dictionary)
var stations := OptionButton.new()
var view := OptionButton.new()
var x := SpinBox.new()
var y := SpinBox.new()
var reset := Button.new()
var add := Button.new()
var current := "614"
var revision := ""
var knots := []

func _ready():
    add_theme_constant_override("separation",6)
    view.add_item("План")
    view.add_item("Высоты")
    view.item_selected.connect(func(i): profile.emit(i==1))
    add_child(view)
    stations.item_selected.connect(func(i): select_id(knots[i].id))
    stations.tooltip_text = "Расстояние от начала оси Z. Звёздочка отмечает ручную правку."
    add_child(stations)
    for axis in ["x","y"]:
        var label := Label.new()
        label.text = "X" if axis=="x" else "Высота"
        add_child(label)
        var box := x if axis=="x" else y
        box.min_value = -129.99 if axis=="x" else 0.01
        box.max_value = -20.01 if axis=="x" else 79.99
        box.step = 0.01
        box.custom_minimum_size.x = 102
        box.value_changed.connect(func(v): edit(axis,v))
        add_child(box)
    reset.text = "Сброс"
    reset.tooltip_text = "Вернуть выбранную точку к данным последнего импорта"
    reset.pressed.connect(func(): change.emit({"op":"waypoint","station":current,"reset":true,"revision":revision}))
    add_child(reset)
    var gap := Control.new()
    gap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    add_child(gap)
    add.text = "+ Область"
    add.tooltip_text = "Добавить область патрулирования к выбранной точке"
    add.pressed.connect(func(): create_area.emit(knots[stations.selected]))
    add_child(add)

func edit(axis: String, value: float):
    var cmd := {"op":"waypoint","station":current,"revision":revision}
    cmd[axis] = snappedf(value,0.01)
    change.emit(cmd)

func update_view(data: Dictionary, force := false):
    visible = data.get("ok",false)
    if not visible or (revision==data.revision and not force):
        return
    revision = data.revision
    knots = data.knots
    stations.clear()
    for point in knots:
        stations.add_item(point.id+" м"+(" *" if point.edited else ""))
    select_id(current)

func select_id(id: String):
    if knots.is_empty():
        return
    var i := knots.find_custom(func(a):return a.id==id)
    if i<0:
        i = 0
    var knot: Dictionary = knots[i]
    current = knot.id
    stations.select(i)
    x.set_value_no_signal(knot.x)
    y.set_value_no_signal(knot.y)
    reset.disabled = not knot.edited
    pick.emit(current)

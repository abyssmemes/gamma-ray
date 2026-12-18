extends CanvasLayer
class_name GammaDialogue

## A choice panel for both native GRE and R4. Attach listeners to branch by index.
@export var world: GammaR4World
@export var speaker := "Сталкер"
@export_multiline var line := "Нужна аптечка?"
@export var choices := PackedStringArray(["Да, спасибо.","Справлюсь сам."])
@export var allow_cancel := true
@export_group("Memory")
@export var progress: GammaProgress
@export var character_key := ""
@export var topic := "hello"
@export var follow_up := PackedStringArray()
@export var trust_changes := PackedInt32Array()
signal memory_failed(character: String, subject: String)
signal opened
signal selected(index: int, actor_id: int)
signal accepted(actor_id: int)
signal declined(actor_id: int)
signal cancelled
var _panel: PanelContainer
var _focus: WeakRef
var _actor := -1
var _controls := false
var _capture := false
var _answers: Array[Button] = []

func _ready():
    if not world:
        world = get_parent() as GammaR4World
    if world:
        world.stopped.connect(close_dialogue)
        world.object_left.connect(_on_leave)
    layer = 12
    set_process_input(false)

func _on_leave(id: int):
    if id==_actor:
        close_dialogue()

func is_open() -> bool:
    return is_instance_valid(_panel)

func show_for(actor_id: int) -> bool:
    if actor_id>=0 and (not is_instance_valid(world) or not world.has_active_object(actor_id)):
        return false
    return _open(actor_id,speaker,next_line(),choices)

func next_line() -> String:
    if is_instance_valid(progress) and not character_key.is_empty():
        var previous := progress.last_choice(character_key,topic)
        if previous>=0 and previous<follow_up.size() and not follow_up[previous].strip_edges().is_empty():
            return follow_up[previous]
    return line

func ask(who: String, text: String, answers: PackedStringArray) -> bool:
    return _open(-1,who,text,answers)

func _open(actor_id: int, who: String, text: String, answers: PackedStringArray) -> bool:
    if not is_inside_tree() or is_open() or answers.is_empty() or answers.size()>9 or text.strip_edges().is_empty():
        return false
    for option in answers:
        if option.strip_edges().is_empty():
            return false
    var view := get_viewport()
    if view.has_meta(&"gre_dialogue"):
        return false
    view.set_meta(&"gre_dialogue",get_instance_id())
    _actor = actor_id
    var prev := view.gui_get_focus_owner()
    _focus = weakref(prev) if prev else null
    if is_instance_valid(world):
        _controls = world.take_input
        _capture = world.capture_mouse
        world.set_player_input(false,false)
    _panel = PanelContainer.new()
    _panel.name = "Dialogue"
    add_child(_panel)
    _panel.set_anchors_and_offsets_preset(Control.PRESET_CENTER_BOTTOM)
    _layout()
    view.size_changed.connect(_layout)
    _panel.grow_vertical = Control.GROW_DIRECTION_BEGIN
    var style := StyleBoxFlat.new()
    style.bg_color = Color("101719ec")
    style.shadow_color = Color("00000075")
    style.shadow_size = 8
    style.border_color = Color("d5b478")
    style.border_width_top = 2
    style.set_content_margin_all(16)
    _panel.add_theme_stylebox_override("panel",style)
    var scroll := ScrollContainer.new()
    scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
    scroll.follow_focus = true
    var box := VBoxContainer.new()
    box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    box.add_theme_constant_override("separation",6)
    _panel.add_child(scroll)
    scroll.add_child(box)
    box.minimum_size_changed.connect(_size_content.bind(box,scroll))
    var title := Label.new()
    title.text = who
    title.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
    title.add_theme_color_override("font_color",Color("e4c185"))
    title.add_theme_font_size_override("font_size",20)
    box.add_child(title)
    var sentence := Label.new()
    sentence.text = text
    sentence.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
    box.add_child(sentence)
    for i in answers.size():
        var button := Button.new()
        button.text = "%d   %s"%[i+1,answers[i]]
        var row := StyleBoxFlat.new()
        row.bg_color = Color("ffffff0a")
        row.content_margin_left = 12
        row.content_margin_right = 10
        row.content_margin_top = 5
        row.content_margin_bottom = 5
        var highlighted := row.duplicate() as StyleBoxFlat
        highlighted.bg_color = Color("d5b47825")
        highlighted.border_width_left = 2
        highlighted.border_color = Color("d5b478")
        button.add_theme_stylebox_override("normal",row)
        button.add_theme_stylebox_override("hover",highlighted)
        button.add_theme_stylebox_override("focus",highlighted)
        button.add_theme_color_override("font_focus_color",Color("ffe4b8"))
        button.alignment = HORIZONTAL_ALIGNMENT_LEFT
        button.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
        button.custom_minimum_size.y = 36
        button.pressed.connect(choose.bind(i))
        box.add_child(button)
        _answers.append(button)
    _size_content(box,scroll)
    _answers[0].grab_focus()
    set_process_input(true)
    opened.emit()
    return true

func _input(event: InputEvent):
    if not is_open() or not event is InputEventKey or not event.pressed or event.echo:
        return
    var index: int = event.keycode-KEY_1
    if index>=0 and index<_answers.size():
        get_viewport().set_input_as_handled()
        choose(index)
    elif allow_cancel and event.keycode==KEY_ESCAPE:
        get_viewport().set_input_as_handled()
        close_dialogue()

func choose(index: int) -> bool:
    if not is_open() or index<0 or index>=_answers.size():
        return false
    var id := _actor
    _dismiss()
    if is_instance_valid(progress) and not character_key.is_empty():
        var delta := trust_changes[index] if index<trust_changes.size() else 0
        if not progress.remember_encounter(character_key,topic,index,delta):
            memory_failed.emit(character_key,topic)
    selected.emit(index,id)
    if index==0:
        accepted.emit(id)
    elif index==1:
        declined.emit(id)
    return true

func close_dialogue():
    if is_open():
        _dismiss()
        cancelled.emit()

func _dismiss():
    set_process_input(false)
    get_viewport().size_changed.disconnect(_layout)
    _panel.hide()
    _panel.queue_free()
    _panel = null
    _actor = -1
    _answers.clear()
    get_viewport().remove_meta(&"gre_dialogue")
    if is_instance_valid(world):
        world.set_player_input(_controls,_capture)
    if _focus and is_instance_valid(_focus.get_ref()) and _focus.get_ref().is_inside_tree():
        _focus.get_ref().grab_focus()

func _exit_tree():
    if is_open():
        _dismiss()

func _layout():
    var viewport_size := get_viewport().get_visible_rect().size
    var width := minf(560,viewport_size.x*0.86)
    _panel.offset_left = -width*0.5
    _panel.offset_right = width*0.5
    _panel.offset_bottom = -minf(32,viewport_size.y*0.05)
    _panel.offset_top = _panel.offset_bottom
    if _panel.get_child_count():
        var scroll := _panel.get_child(0) as ScrollContainer
        _size_content(scroll.get_child(0),scroll)

func _size_content(box: VBoxContainer, scroll: ScrollContainer):
    if is_open() and scroll.get_parent()==_panel:
        scroll.custom_minimum_size.y = minf(box.get_combined_minimum_size().y,get_viewport().get_visible_rect().size.y*0.53)
        _panel.offset_top = _panel.offset_bottom-scroll.custom_minimum_size.y-32

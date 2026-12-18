@tool
extends Control

# This preview shows measured patrol positions, not simulated editor dots.
var road := PackedVector3Array()
var report := {}
var scene := {}
var report_time := -1
var path := ""

func _ready():
    custom_minimum_size = Vector2(315,195)
    size_flags_horizontal = Control.SIZE_EXPAND_FILL
    clip_contents = true
    mouse_default_cursor_shape = Control.CURSOR_CROSS
    tooltip_text = "Выберите точку на линии. Тяните вверх или вниз для правки. Esc отменяет перетаскивание."
    focus_mode = Control.FOCUS_CLICK

signal picked(id: String)
signal moved(id: String, axis: String, value: float, revision: String)
var station := "614"
var profile := false
var drag := {}
var pointer := Vector2.ZERO

func set_station(id: String):
    station = id
    queue_redraw()

func set_profile(enabled: bool):
    profile = enabled
    drag = {}
    queue_redraw()

func update_preview(data: Dictionary, directory: String, curve: PackedVector3Array):
    path = directory.path_join("verification.json")
    var stamp := int(FileAccess.get_modified_time(path)) if FileAccess.file_exists(path) else 0
    if report_time==stamp and data.get("revision","")==scene.get("revision",""):
        return
    if scene.get("revision","")!=data.get("revision",""):
        drag = {}
    scene = data
    road = curve
    report_time = stamp
    var value = JSON.parse_string(FileAccess.get_file_as_string(path)) if stamp else {}
    report = value if value is Dictionary else {}
    queue_redraw()

func project_point(p: Vector2) -> Vector2:
    return Vector2(16+(size.x-32)*(p.x-320)/770, 32+(size.y-90)*(p.y+165)/165)

func project_knot(s: float, x: float, y: float) -> Vector2:
    var point := project_point(Vector2(s,x))
    if profile:
        point.y = 32+(size.y-90)*(1-y/80)
    return point

func _gui_input(event: InputEvent):
    if event is InputEventKey and event.pressed and event.keycode==KEY_ESCAPE:
        drag = {}
        queue_redraw()
        accept_event()
    elif event is InputEventMouseButton and event.button_index==MOUSE_BUTTON_LEFT:
        if event.pressed:
            var best := 15.0
            var target := {}
            for knot in scene.get("knots",[]):
                var p := project_knot(float(knot.id),knot.x,knot.y)
                var distance := p.distance_to(event.position)
                if distance<best:
                    best = distance
                    target = knot
            if target.is_empty():
                return
            grab_focus()
            picked.emit(target.id)
            pointer = event.position
            drag = {"start":pointer,"knot":target,"revision":scene.revision}
        elif not drag.is_empty():
            var old := drag
            drag = {}
            var dy: float = event.position.y-old.start.y
            if absf(dy)>2:
                var v: float = old.knot.y if profile else old.knot.x
                var value := v+dy*(-80.0 if profile else 165.0)/(size.y-90)
                moved.emit(old.knot.id,"y" if profile else "x",snappedf(value,0.1),old.revision)
        queue_redraw()
        accept_event()
    elif event is InputEventMouseMotion and not drag.is_empty():
        pointer = event.position
        queue_redraw()
        accept_event()

func label(x: float, y: float, text: String, tint: Color, pixels: int = 13):
    draw_string(get_theme_default_font(), Vector2(x,y),text,HORIZONTAL_ALIGNMENT_LEFT,-1,pixels,tint)

func _draw():
    var dim := Color("9db0bb")
    var cyan := Color("7de3b9")
    var gold := Color("f4be74")
    draw_rect(Rect2(Vector2.ZERO,size), Color("151e25"))
    label(14,22,"ЗАТОН",dim,12)
    label(size.x-83,22,"ЮПИТЕР",dim,12)
    var plot := Rect2(12,30,size.x-24,size.y-83)
    for i in range(0,8):
        var x := project_point(Vector2(350+100*i,0)).x
        draw_line(Vector2(x,plot.position.y),Vector2(x,plot.end.y),Color("26353f"))
    if profile:
        for y in [20,40,60]:
            var h := project_knot(348,0,y).y
            draw_line(Vector2(12,h),Vector2(size.x-12,h),Color("26353f"))
            label(14,h-2,str(y)+" м",dim,11)
    for area in ([] if profile else scene.get("areas",[])):
        if not area.connected:
            continue
        var b: Array = area.bounds_mm
        var lo := project_point(Vector2(-b[5],b[0])*0.001)
        var hi := project_point(Vector2(-b[2],b[3])*0.001)
        var span := plot.intersection(Rect2(lo,hi-lo))
        if span.has_area():
            draw_rect(span,Color(cyan,0.12))
            draw_rect(span,Color(cyan,0.6),false,1)
            label(span.position.x+4,span.end.y-5,str(area.speed)+"%",cyan,12)
    if road.size()>=2:
        var points := PackedVector2Array()
        for point in road:
            points.append(project_knot(point.z,point.x,point.y))
        draw_polyline(points,Color("485561"),5,true)
        draw_polyline(points,Color("bac7cf"),1.2,true)
    var selected := {}
    for knot in scene.get("knots",[]):
        var pos := project_knot(float(knot.id),knot.x,knot.y)
        draw_circle(pos,2.6,cyan if knot.edited else Color("81929a"),true,-1,true)
        if knot.id==station:
            selected = knot
    var matching: bool = scene.get("ok",false) and report.get("packet","")==scene.get("code","") and report.get("route_hash","")==scene.get("route_hash","")
    if matching:
        # The two directions start at matching positions. Offset the marks
        # perpendicular to the track so both members of each pair are visible.
        for actor in ([] if profile else report.walkers):
            var point := project_point(Vector2(-actor.z,actor.x))
            point.y += -4.5 if actor.id < 12 else 4.5
            var tint := gold if actor.percent!=100 else Color("cbd6dd")
            if plot.has_point(point):
                draw_circle(point,4.6,Color("151e25"),true,-1,true)
                draw_circle(point,3.1,tint,true,-1,true)
        label(14,size.y-27,"Изменили скорость    "+str(int(report.modified)),gold)
        label(14,size.y-9,"Обычный шаг    "+str(int(report.unchanged)),dim)
    else:
        label(14,size.y-23,"Для этого графа ещё нет замера R4",dim)
    if not scene.get("ok",false):
        label(18,60,scene.get("error","Откройте маршрут Янов"),gold)
    if not selected.is_empty():
        var p := project_knot(float(station),selected.x,selected.y)
        draw_line(Vector2(p.x,30),Vector2(p.x,plot.end.y),Color("ff812b90"),1.0)
        draw_circle(p,7,Color("ff812b"),false,2.2,true)
        if not drag.is_empty():
            draw_circle(Vector2(p.x,p.y+pointer.y-drag.start.y),5,gold,true,-1,true)
        label(clampf(p.x-23,85,size.x-150),22,station+" м",gold)
        var edits: int = scene.knots.filter(func(a):return a.edited).size()
        label(size.x-207,size.y-10,"Точек   %d     Правок   %d" % [scene.knots.size(),edits],dim)

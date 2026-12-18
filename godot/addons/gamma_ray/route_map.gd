@tool
extends Control

# This preview shows measured patrol positions, not simulated editor dots.
var road := PackedVector2Array()
var report := {}
var scene := {}
var report_time := -1
var path := ""

func _ready():
    custom_minimum_size = Vector2(315,195)
    size_flags_horizontal = Control.SIZE_EXPAND_FILL
    clip_contents = true
    var source := ProjectSettings.globalize_path("res://../worlds/yanov.route").simplify_path()
    var file := FileAccess.open(source,FileAccess.READ)
    if file and file.get_line()=="GRY1":
        while not file.eof_reached():
            var line := file.get_line().split_floats(" ",false)
            if line.size()==3:
                road.append(Vector2(line[0],line[1]))

func update_preview(data: Dictionary, directory: String):
    path = directory.path_join("verification.json")
    var stamp := int(FileAccess.get_modified_time(path)) if FileAccess.file_exists(path) else 0
    if report_time==stamp and data.get("revision","")==scene.get("revision",""):
        return
    scene = data
    report_time = stamp
    var value = JSON.parse_string(FileAccess.get_file_as_string(path)) if stamp else {}
    report = value if value is Dictionary else {}
    queue_redraw()

func project_point(p: Vector2) -> Vector2:
    return Vector2(16+(size.x-32)*(p.x-320)/770, 32+(size.y-90)*(p.y+165)/165)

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
    for area in scene.get("areas",[]):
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
            points.append(project_point(point))
        draw_polyline(points,Color("485561"),5,true)
        draw_polyline(points,Color("bac7cf"),1.2,true)
    var matching: bool = scene.get("ok",false) and report.get("packet","")==scene.get("code","")
    if matching:
        # The two directions start at matching positions. Offset the marks
        # perpendicular to the track so both members of each pair are visible.
        for actor in report.walkers:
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

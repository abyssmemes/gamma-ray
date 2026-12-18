@tool
extends RefCounted

# GRY1 stores distance along -Z, X and elevation. The station (not its
# ordinal in the file) is the identity of each knot across surveys.
static func source_text() -> String:
    var path := ProjectSettings.globalize_path("res://../worlds/yanov.route").simplify_path()
    return FileAccess.get_file_as_string(path).replace("\r\n","\n") if FileAccess.file_exists(path) else ""

static func invalid(message: String) -> Dictionary:
    return {"ok":false,"error":message}

# Hermite interpolation with non-uniform spans as used by GammaPass::Road.
static func sample(points: PackedVector3Array, i: int, station: float) -> Vector3:
    var a := points[i]
    var b := points[i+1]
    var p := points[maxi(0,i-1)]
    var q := points[mini(i+2,points.size()-1)]
    var span := b.z-a.z
    var t := (station-a.z)/span
    var k := t*t*(3-2*t)
    var v := a*(1-k)+b*k+span*t*(1-t)*((1-t)*(b-p)/(b.z-p.z)-t*(q-a)/(q.z-a.z))
    v.z = station
    return v

static func compile(data: Dictionary) -> Dictionary:
    var raw: String = data.get("source","")
    var changes: Dictionary = data.get("edits",{})
    var rows := raw.strip_edges().split("\n")
    if rows[0]!="GRY1" or rows.size()<6 or rows.size()>128:
        return invalid("GRY1 · ожидается от 5 до 127 точек")
    var points := PackedVector3Array()
    var knots := []
    var lines := PackedStringArray(["GRY1"])
    var missing := changes.duplicate()
    var last := 0.0
    for i in range(1,rows.size()):
        var fields := rows[i].replace("\t"," ").split(" ",false)
        if fields.size()!=3 or not fields[0].is_valid_float() or not fields[1].is_valid_float() or not fields[2].is_valid_float():
            return invalid("GRY1 · ошибка в строке %d" % (i+1))
        var base := Vector3(float(fields[1]),float(fields[2]),float(fields[0]))
        if not base.is_finite() or base.z<=last or base.x<=-130 or base.x>=-20 or base.y<=0 or base.y>=80:
            return invalid("GRY1 · координаты или порядок в строке %d" % (i+1))
        last = base.z
        var id := String.num(base.z,6).trim_suffix(".0")
        var edit: Dictionary = changes.get(id,{})
        missing.erase(id)
        var pt := Vector3(edit.get("x",base.x),edit.get("y",base.y),base.z)
        if not pt.is_finite() or pt.x<=-130 or pt.x>=-20 or pt.y<=0 or pt.y>=80:
            return invalid("Точка %s выходит за границы маршрута" % id)
        knots.append({"id":id,"x":pt.x,"y":pt.y,"original_x":base.x,"original_y":base.y,"edited":not edit.is_empty()})
        points.append(pt)
        lines.append(id+" "+String.num(pt.x,8)+" "+String.num(pt.y,8))
    if not missing.is_empty():
        return invalid("В новом маршруте нет изменённой точки %s. Верните точку или сбросьте её правку." % missing.keys()[0])
    if points[0].z!=348 or points[-1].z!=1060:
        return invalid("GRY1 · концы маршрута должны быть 348 и 1060 м")
    var curve := PackedVector3Array()
    var segment := 0
    for s in range(348,1061):
        while s>points[segment+1].z:
            segment += 1
        var p := sample(points,segment,s)
        if s>=445 and s<=887 and (p.x<=-123.9999 or p.x>=-72.0001 or absf(p.y-curve[-1].y)>=0.39999):
            return invalid("Уклон или край полотна вне допуска R4 на %d м" % s)
        curve.append(p)
    var text := "\n".join(lines)+"\n"
    return {"ok":true,"knots":knots,"curve":curve,"text":text,"hash":text.sha256_text(),"source_hash":raw.sha256_text()}

static func changed(data: Dictionary, id: String, cmd: Dictionary) -> Dictionary:
    var next := data.duplicate(true)
    var edits: Dictionary = next.get("edits",{})
    var axes: Dictionary = edits.get(id,{})
    if cmd.get("reset",false):
        axes.clear()
    else:
        for axis in ["x","y"]:
            if cmd.has(axis):
                axes[axis] = cmd[axis]
    if axes.is_empty():
        edits.erase(id)
    else:
        edits[id] = axes
    next.edits = edits
    return next

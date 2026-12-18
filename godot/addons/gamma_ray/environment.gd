@tool
extends RefCounted

const LINK := &"_gamma_r4_weather"
static func invalid(error: String) -> Dictionary:
    return {"ok":false,"error":error}

const META := &"_gamma_environment_v1"
const LIBRARY := "res://native/gamma.gdextension"
const DEMO := "res://../out/Gamma-Ray-Marsh/GammaStudio.exe"
const DIRECTORY := "res://../.build/godot-bridge/horizon"
static var schema := {}
static var fields := {}

static func initialize() -> bool:
    if not schema.is_empty():
        return true
    if not ClassDB.class_exists("GammaRuntime") and FileAccess.file_exists(LIBRARY):
        GDExtensionManager.load_extension(LIBRARY)
    if not ClassDB.class_exists("GammaRuntime"):
        return false
    var data = JSON.parse_string(ClassDB.class_call_static("GammaRuntime","environment_schema"))
    if not data is Dictionary or data.get("version")!=1 or data.weather.size()!=96 or data.video.size()!=17:
        return false
    for row in data.weather:
        fields[row[0]] = [int(row[1]),int(row[2])]
    for row in data.video:
        fields[row[0]] = [0,int(row[1])]
    schema = data
    return true

static func defaults(preset := 4) -> Dictionary:
    var values := {}
    for row in schema.weather:
        values[row[0]] = int(row[3+preset])
    for row in schema.video:
        values[row[0]] = int(row[2])
    return values

static func validate(values: Dictionary) -> String:
    if values.size()!=fields.size():
        return "Неполный профиль окружения"
    for key in values:
        if not fields.has(key):
            return "Неизвестный параметр "+str(key)
        var v = values[key]
        var bounds: Array = fields[key]
        if not (v is int or v is float) or not is_finite(v) or v!=int(v) or v<bounds[0] or v>bounds[1]:
            return "%s · допустимый диапазон %d…%d" % [key,bounds[0],bounds[1]]
    return ""

static func inspect(root: Node) -> Dictionary:
    if not root or root.scene_file_path!="res://worlds/yanov.tscn":
        return invalid("Откройте маршрут Янов")
    if not initialize():
        return invalid("Для окружения запустите tools/godot.ps1 и откройте редактор заново")
    var values = root.get_meta(META,{})
    if not values is Dictionary:
        return invalid("Ошибка данных окружения")
    if values.is_empty():
        values = defaults()
    var error := validate(values)
    if not error.is_empty():
        return invalid(error)
    var linked: bool = root.get_meta(LINK,false)
    return {"ok":true,"values":values.duplicate(),"r4":linked,"revision":(JSON.stringify(values)+str(linked)).sha256_text()}

static func bytes(values: Dictionary, key: String) -> PackedByteArray:
    var data := PackedByteArray()
    data.resize(4+4*schema[key].size())
    data.encode_u32(0,0x31565247 if key=="video" else 0x33575247)
    var offset := 4
    for row in schema[key]:
        data.encode_s32(offset,int(values[row[0]]))
        offset += 4
    return data

static func digest(data: PackedByteArray) -> String:
    var ctx := HashingContext.new()
    ctx.start(HashingContext.HASH_SHA256)
    ctx.update(data)
    return ctx.finish().hex_encode()

static func perform(root: Node, cmd: Dictionary, undo: EditorUndoRedoManager = null) -> Dictionary:
    var info := inspect(root)
    if not info.ok:
        return info
    if cmd.op=="environment":
        info.bounds = fields
        return info
    if info.revision!=cmd.get("revision"):
        return invalid("Профиль изменился. Обновите ревизию окружения.")
    if cmd.op=="publish_environment":
        return publish(info)
    if cmd.op!="set_environment" or not cmd.get("changes") is Dictionary:
        return invalid("Некорректная команда окружения")
    var values: Dictionary = info.values.duplicate()
    var changes: Dictionary = cmd.changes
    if cmd.has("preset"):
        var preset := int(cmd.preset)
        if preset<0 or preset>4:
            return invalid("Пресет вне диапазона")
        for row in schema.weather:
            values[row[0]] = int(row[3+preset])
    values.merge(changes,true)
    var error := validate(values)
    if not error.is_empty():
        return invalid(error)
    for key in changes:
        values[key] = int(values[key])
    # Mirror the in-game requirements for reconstruction and RT reflections.
    if changes.has("Dynamic") and values.Dynamic>=2:
        values.TAA = 1
    if values.TAA==0 and values.Dynamic>=2:
        values.Dynamic = 0
    if values.Shadows==2 and values.RayReflection:
        if changes.has("Reflections") and values.Reflections!=2:
            values.RayReflection = 0
        else:
            values.Reflections = 2
    var linked: bool = cmd.get("r4",info.r4)
    if values==info.values and linked==info.r4:
        info.changed = false
        return info
    if undo:
        undo.create_action("Gamma-Ray · окружение",UndoRedo.MERGE_DISABLE,root)
        undo.add_do_method(root,"set_meta",META,values)
        if root.has_meta(META):
            undo.add_undo_method(root,"set_meta",META,info.values)
        else:
            undo.add_undo_method(root,"remove_meta",META)
        if linked!=info.r4:
            undo.add_do_method(root,"set_meta",LINK,linked)
            if root.has_meta(LINK):
                undo.add_undo_method(root,"set_meta",LINK,info.r4)
            else:
                undo.add_undo_method(root,"remove_meta",LINK)
        undo.commit_action()
    else:
        root.set_meta(META,values)
        if linked!=info.r4:
            root.set_meta(LINK,linked)
    var result := inspect(root)
    result.changed = true
    return result

static func publish(info: Dictionary, subdir := "live") -> Dictionary:
    if not info.ok:
        return info
    var dir := ProjectSettings.globalize_path(DIRECTORY).simplify_path().path_join(subdir)
    if DirAccess.make_dir_recursive_absolute(dir)!=OK:
        return invalid("Не удалось создать каталог Horizon")
    for key in ["video","weather"]:
        var dst := dir.path_join("video.grv" if key=="video" else "environment.grw")
        var tmp := dst+"."+str(OS.get_process_id())+".tmp"
        var file := FileAccess.open(tmp,FileAccess.WRITE)
        if not file:
            return invalid("Не удалось записать "+tmp)
        file.store_buffer(bytes(info.values,key))
        file.flush()
        var status := file.get_error()
        file.close()
        if status!=OK or DirAccess.rename_absolute(tmp,dst)!=OK:
            DirAccess.remove_absolute(tmp)
            return invalid("Ошибка публикации "+dst)
    return {"ok":true,"directory":dir,"revision":info.revision,"values":info.values}

static func read_weather(path: String) -> Dictionary:
    var input := FileAccess.open(path,FileAccess.READ)
    if not input or input.get_length()!=388 or input.get_32()!=0x33575247:
        return invalid("Ожидается профиль GRW3")
    var changes := {}
    for row in schema.weather:
        var n := input.get_32()
        changes[row[0]] = n-4294967296 if n>=2147483648 else n
    return {"ok":true,"changes":changes}

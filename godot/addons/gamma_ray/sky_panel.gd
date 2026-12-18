@tool
extends VBoxContainer

const Model = preload("res://addons/gamma_ray/environment.gd")
const NAMES = [
    "Азимут солнца","Высота солнца","Прямой свет","Рассеянный свет","Солнце · красный","Солнце · зелёный","Солнце · синий","Облачность",
    "Экспозиция","Контраст","Насыщенность","Свечение","Дальняя дымка","Плотность тумана","Высота слоя","Спад по высоте",
    "Туман · красный","Туман · зелёный","Туман · синий","Лучи в воздухе","Направление ветра","Скорость ветра","Порывы","Завихрения",
    "Дождь","Морось","Листья","Пыль","Пыльца","Импульс воздуха","Намокание","Качество",
    "Просвет · красный","Просвет · зелёный","Просвет · синий","Азимут просвета","Сила просвета","Затемнение облаков","Низкая дымка","Рябь",
    "Дымка X","Высота Y","Дымка Z","Азимут луча","Наклон вниз","Масштаб по XZ","Масштаб по Y","Доп. плотность",
    "Центр X","Высота Y","Центр Z","Радиус влияния","Небо · красный","Небо · зелёный","Небо · синий","Сила подсветки",
    "Час старта","Длина суток","Свет луны","Ночное небо","Период погоды","Дождь на пике","Облака на пике","Отражённый свет",
    "Лампа X","Высота Y","Лампа Z","Радиус","Лампа · красный","Лампа · зелёный","Лампа · синий","Мощность"
]
const VIDEO = ["Разрешение","Полный экран","Лимит FPS","VSync","Масштабирование","Эффекты",
    "Отражения","Облака","Тени и DXR","Контактные тени","TAA","Автофокус","Громкость",
    "Рассеяние света","RT-отражения","RTGI","Объёмный RT-туман"]
const GROUPS = [
    ["Освещение",0,8],["Туман и дымка",12,20],["Погода и частицы",24,32],["Ветер",20,24],
    ["Сутки и фронты",56,64],["Горизонт и вода",32,40],["Цвет и экспозиция",8,12],
    ["Локальная дымка",40,48],["Просвет в кроне",48,56],
    ["Лампа 1",64,72],["Лампа 2",72,80],["Лампа 3",80,88],["Лампа 4",88,96],
    ["Трассировка и тени",104,106,109,110,111,112],["Экран и качество",96,104,106,107,108]
]
const Log = preload("res://addons/gamma_ray/editor_log.gd")
var counters := {}
var group: OptionButton
var preset: OptionButton
var panel: VBoxContainer
var picture: TextureRect
var capture: Button
var play: Button
var r4 := CheckBox.new()
var undo: EditorUndoRedoManager
var controls := {}
var info := {}
var job := -1
var walk := -1
var submitted := {}
var rendered := ""
var syncing := false
var ready_ui := false

func button(parent: Control, caption: String, callback: Callable) -> Button:
    var b := Button.new()
    b.text = caption
    b.pressed.connect(callback)
    parent.add_child(b)
    return b

var content: HBoxContainer

func _ready():
    size_flags_vertical = Control.SIZE_EXPAND_FILL
    add_theme_constant_override("separation",12)
    if not Model.initialize():
        r4.free()
        Log.write("Для модуля GammaRuntime запустите tools/godot.ps1 и откройте редактор заново.")
        return
    group = OptionButton.new()
    preset = OptionButton.new()
    panel = VBoxContainer.new()
    picture = TextureRect.new()
    var toolbar := HBoxContainer.new()
    toolbar.add_theme_constant_override("separation",8)
    for name in ["Рассвет","Морось","Ливень","Осенний вечер","Топь"]:
        preset.add_item(name)
    preset.select(4)
    toolbar.add_child(preset)
    button(toolbar,"Применить пресет",func(): change({},preset.selected))
    button(toolbar,"Из демки",load_demo)
    var gap := Control.new()
    gap.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    toolbar.add_child(gap)
    button(toolbar,"Экспорт",publish)
    capture = button(toolbar,"Снять кадр",func(): launch(false))
    play = button(toolbar,"Запустить",func(): launch(true))
    play.icon = EditorInterface.get_editor_theme().get_icon("Play","EditorIcons")
    add_child(toolbar)
    content = HBoxContainer.new()
    content.size_flags_vertical = Control.SIZE_EXPAND_FILL
    content.add_theme_constant_override("separation",16)
    add_child(content)
    var side := VBoxContainer.new()
    side.custom_minimum_size.x = 391
    side.add_theme_constant_override("separation",10)
    content.add_child(side)
    for item in GROUPS:
        group.add_item(item[0])
    group.select(1)
    group.item_selected.connect(build_fields)
    side.add_child(group)
    var scroll := ScrollContainer.new()
    scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
    scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
    side.add_child(scroll)
    panel.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    scroll.add_child(panel)
    var aside := VBoxContainer.new()
    aside.add_theme_constant_override("separation",10)
    aside.size_flags_horizontal = Control.SIZE_EXPAND_FILL
    content.add_child(aside)
    var holder := ColorRect.new()
    holder.color = Color("11191e")
    holder.size_flags_vertical = Control.SIZE_EXPAND_FILL
    aside.add_child(holder)
    picture.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
    picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
    holder.add_child(picture)
    picture.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
    r4.text = "Передавать погоду в R4"
    r4.toggled.connect(func(enabled):
        if not info.is_empty():
            var cmd := {"op":"set_environment","revision":info.revision,"changes":{},"r4":enabled}
            var result := Model.perform(EditorInterface.get_edited_scene_root(),cmd,undo)
            if not result.ok:
                Log.write(result.error)
            refresh())
    side.add_child(r4)
    ready_ui = true
    refresh()
    build_fields(group.selected)

func switch_group(i: int):
    group.select(i)
    build_fields(i)

func choices(i: int) -> Array:
    match i:
        31: return ["Без частиц","Экономное","Среднее","Высокое"]
        96: return Model.schema.rows.map(func(n): return "%d × %d" % [int(n)*16/9,n])
        98: return Model.schema.caps.map(func(n): return str(int(n)))
        100: return ["Нативное","Авто (DRS)","Intel XeSS","NVIDIA DLSS","AMD FSR"]
        101: return ["Авто","Высокие","Средние","Низкие"]
        102: return ["Выкл.","Зеркальные","Гибрид"]
        104: return ["Без теней","Растровые","DXR / DX12"]
    return []

func display_scale(i: int) -> Array:
    if i==8: return [100,"EV"]
    if i in [0,1,20,35,43,44]: return [1,"°"]
    if i in [14,15]: return [1,"м"]
    if i==21: return [10,"м/с"]
    if i in [40,41,42,46,48,49,50,51] or (i>=64 and i<96 and i%8<4): return [10,"м"]
    if i==45: return [100,"м"]
    if i==56: return [1,"ч"]
    if i==57: return [1,"мин"]
    if i==60: return [1,"с"]
    return [1,"%" if i<96 else ""]

func build_fields(index: int):
    for old in panel.get_children():
        panel.remove_child(old)
        old.queue_free()
    controls.clear()
    var g: Array = GROUPS[index]
    var indices := range(g[1],g[2])
    indices.append_array(g.slice(3))
    for i in indices:
        var key: String = Model.schema.weather[i][0] if i<96 else Model.schema.video[i-96][0]
        var bounds: Array = Model.fields[key]
        var line := HBoxContainer.new()
        line.custom_minimum_size.y = 38
        var label := Label.new()
        label.text = NAMES[i if i<72 else 64+i%8] if i<96 else VIDEO[i-96]
        label.custom_minimum_size.x = 161
        label.clip_text = true
        line.add_child(label)
        var menu := choices(i)
        if not menu.is_empty():
            var options := OptionButton.new()
            for item in menu:
                options.add_item(item)
            options.size_flags_horizontal = Control.SIZE_EXPAND_FILL
            options.item_selected.connect(func(value): set_value(key,value))
            line.add_child(options)
            controls[key] = [options]
        elif bounds[1]==1:
            var toggle := CheckButton.new()
            toggle.toggled.connect(func(enabled): set_value(key,int(enabled)))
            line.add_child(toggle)
            controls[key] = [toggle]
        else:
            var unit := display_scale(i)
            var slider := HSlider.new()
            var box := SpinBox.new()
            slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
            box.custom_minimum_size.x = 112
            for bar in [slider,box]:
                bar.min_value = float(bounds[0])/unit[0]
                bar.max_value = float(bounds[1])/unit[0]
                bar.step = 1.0/unit[0]
                line.add_child(bar)
            box.suffix = unit[1]
            slider.drag_started.connect(func():slider.set_meta("dragging",true))
            slider.value_changed.connect(func(v):
                box.set_value_no_signal(v)
                if not slider.get_meta("dragging",false):
                    set_value(key,roundi(v*unit[0])))
            slider.drag_ended.connect(func(changed):
                slider.set_meta("dragging",false)
                if changed: set_value(key,roundi(slider.value*unit[0])))
            box.value_changed.connect(func(v):set_value(key,roundi(v*unit[0])))
            controls[key] = [box,slider,unit[0]]
        panel.add_child(line)
    sync()

func refresh():
    if not ready_ui:
        return
    var state := Model.inspect(EditorInterface.get_edited_scene_root())
    if not state.ok:
        Log.write(state.error)
        info = {}
        return
    if info.get("revision","")!=state.revision:
        info = state
        sync()
        picture.visible = rendered==info.revision
        if walk>0 and OS.is_process_running(walk):
            var exported := Model.publish(info)
            Log.write("Окружение обновлено. Для изменения графики перезапустите прогулку." if exported.ok else exported.error)

func sync():
    if info.is_empty():
        return
    syncing = true
    r4.set_pressed_no_signal(info.r4)
    for key in controls:
        var group_controls: Array = controls[key]
        var input = group_controls[0]
        var v: int = info.values[key]
        if input is OptionButton:
            input.select(v)
        elif input is CheckButton:
            input.set_pressed_no_signal(v==1)
            input.disabled = key in ["RayReflection","RayGI","RayFog"] and info.values.Shadows!=2
        else:
            input.set_value_no_signal(float(v)/group_controls[2])
            group_controls[1].set_value_no_signal(float(v)/group_controls[2])
    syncing = false

func set_value(key: String, value: int):
    if not syncing:
        var changes := {}
        changes[key] = value
        change(changes)

func change(changes: Dictionary, which := -1):
    if info.is_empty():
        return
    var cmd := {"op":"set_environment","revision":info.revision,"changes":changes}
    if which>=0:
        cmd.preset = which
    var result := Model.perform(EditorInterface.get_edited_scene_root(),cmd,undo)
    refresh()
    if not result.ok:
        Log.write(result.error)
    sync()

func load_demo():
    var result := Model.read_weather(ProjectSettings.globalize_path("res://../out/Gamma-Ray-Marsh/environment.grw").simplify_path())
    if result.ok:
        change(result.changes)
    else:
        Log.write(result.error)

func publish():
    refresh()
    if info.is_empty():
        return
    var result := Model.publish(info)
    Log.write("Экспортировано в .build/godot-bridge/horizon/live" if result.ok else result.error)

func launch(interactive: bool):
    refresh()
    if info.is_empty() or job>0 or walk>0:
        return
    var exe := ProjectSettings.globalize_path(Model.DEMO).simplify_path()
    if not FileAccess.file_exists(exe):
        Log.write("Подготовьте Топь и запустите tools/marsh-demo.ps1 -Studio")
        return
    var result := Model.publish(info,"live" if interactive else "shot")
    if not result.ok:
        Log.write(result.error)
        return
    var geometry := preload("res://addons/gamma_ray/placements.gd").export_to(result.directory)
    if not geometry.ok:
        Log.write(geometry.error)
        return
    result.transforms = geometry.count
    var pid := OS.create_process(exe,["--studio-play" if interactive else "--studio-shot",result.directory])
    if pid<=0:
        Log.write("Ошибка запуска Horizon")
        return
    if interactive:
        walk = pid
        Log.write("Horizon · прогулка. Параметры окружения обновляются автоматически.")
    else:
        job = pid
        capture.text = "Съёмка…"
        submitted = result
    capture.disabled = true
    play.disabled = true

func poll():
    if walk>0 and not OS.is_process_running(walk):
        Log.write("Прогулка завершена" if OS.get_process_exit_code(walk)==0 else "Ошибка Horizon. Проверьте horizon-error.log")
        walk = -1
        capture.disabled = false
        play.disabled = false
    if job<=0:
        return
    if OS.is_process_running(job):
        return
    var pid := job
    job = -1
    capture.text = "Снять кадр"
    capture.disabled = false
    play.disabled = false
    if OS.get_process_exit_code(pid)!=0:
        Log.write("Ошибка Horizon. Проверьте horizon-error.log")
        return
    show_frame(submitted)

func show_frame(request: Dictionary):
    var folder: String = request.directory
    var result = JSON.parse_string(FileAccess.get_file_as_string(folder.path_join("render.json")))
    var image := Image.new()
    if not result is Dictionary or not result.get("weather") is Array or result.weather.size()!=96:
        Log.write("Нет отчёта Horizon")
        return
    if result.get("transforms",-1)!=request.transforms:
        Log.write("GRX1 placement count mismatch")
        return
    for i in 96:
        if result.weather[i]!=request.values[Model.schema.weather[i][0]]:
            Log.write("Профиль кадра отличается от запроса")
            return
    if not result.get("video") is Array or result.video.size()!=17:
        Log.write("Неизвестная версия настроек Horizon")
        return
    for i in 17:
        var key: String = Model.schema.video[i][0]
        if key!="Fullscreen" and result.video[i]!=request.values[key]:
            Log.write("Настройки графики изменились во время съёмки")
            return
    if image.load_bmp_from_buffer(FileAccess.get_file_as_bytes(folder.path_join("frame.bmp")))!=OK:
        Log.write("Не удалось прочитать кадр Horizon")
        return
    picture.texture = ImageTexture.create_from_image(image)
    rendered = request.revision
    picture.visible = rendered==info.get("revision","")
    counters = result
    Log.write(JSON.stringify(result))
    if request.values.Shadows==2 and not result.traced:
        Log.write("DXR недоступен. Кадр снят в растровом режиме.")

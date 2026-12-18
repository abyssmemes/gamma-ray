@tool
extends VBoxContainer

const Model = preload("res://addons/gamma_core/environment.gd")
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
var group: OptionButton
var panel: VBoxContainer
var controls := {}
var info := {}
var syncing := false
var compact := false
signal field_changed(key: String, value: int)

func button(parent: Control, caption: String, callback: Callable) -> Button:
    var b := Button.new()
    b.text = caption
    b.pressed.connect(callback)
    parent.add_child(b)
    return b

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
        line.custom_minimum_size.y = 29 if compact else 38
        var label := Label.new()
        label.text = NAMES[i if i<72 else 64+i%8] if i<96 else VIDEO[i-96]
        label.custom_minimum_size.x = 110 if compact else 161
        label.clip_text = true
        if compact:
            panel.add_child(label)
        else:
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

func sync():
    if info.is_empty():
        return
    syncing = true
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
        field_changed.emit(key,value)

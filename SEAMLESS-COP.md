# Бесшовный мир в «Зове Припяти» на Advanced X-Ray

> Это исходное исследование старой архитектуры. Дальнейшее направление описано в [проекте новой ветки движка и SDK](ENGINE-SDK.md). Предложение ниже об объединении районов в один старый уровень оставлено как рассмотренный вариант. Целевой проект использует независимые графы, регионы и пакеты данных без требования совместимости со старыми форматами.

Разбор [исходников M.F.S. Team](https://github.com/DanceManiac/Advanced-X-Ray-Public/tree/823d7af77653d6ecd817d848ca5492dcab061558) на коммите `823d7af7`. Цель — одиночная игра, `xrGame`, x64 и DX11 (`xrRender_R4`). Для ТЧ и ЧН в решении есть отдельные игровые модули. Выводы получены чтением кода. Замеров игры на реальных картах здесь нет.

**Первый эксперимент — один небольшой уровень с двумя районами и связующей дорогой.** Игрок и NPC проходят её без смены сессии. Геометрию столкновений и навигацию сначала держим в памяти. Так можно проверить непрерывность игры до разработки фоновой подгрузки. Для полных Затона и окрестностей «Юпитера» сначала нужно проверить размер общей AI-сетки. Если он превышает предел, нужен другой способ хранения навигации.

## Что делает обычный переход

1. [level_changer.cpp, 119–135](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/level_changer.cpp#L119) и [UIGameSP.cpp, 339](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/UIGameSP.cpp#L339) формируют сообщение `M_CHANGE_LEVEL`. Прямой переход без окна тоже идёт через это сообщение.
2. [xrServer.cpp, 543](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/xrServer.cpp#L543) вызывает [game_sv_Single::change_level](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/game_sv_single.cpp#L217). При активной A-Life [CALifeUpdateManager::change_level](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/alife_update_manager.cpp#L152) временно подставляет целевые вершины графов и позицию игрока, сохраняет игру и возвращает прежние значения.
3. На клиенте [Level_network_messages.cpp, 299–320](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/Level_network_messages.cpp#L299) вызывает [MakeReconnect](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/Level.cpp#L564). В очередь попадают `KERNEL:disconnect` и `KERNEL:start`. Ветка быстрого восстановления в этом месте относится к `M_LOAD_GAME`.
4. [Level_network_start_client.cpp, 107–136](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/Level_network_start_client.cpp#L107) выбирает один уровень. [Level_Set](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrEngine/x_ray.cpp#L1356) меняет глобальный путь `$level$`. [IGame_Level::Load](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrEngine/IGame_Level.cpp#L100) загружает CFORM, передаёт модель звуку, вызывает загрузчик рендера и создаёт объекты.

Скрытие экрана загрузки оставит все эти операции. Удаление одного вызова `MakeReconnect` оставит старый мир. На непрерывной дороге нужен обычный проход внутри действующей сессии. Штатные переходы можно сохранить для изолированных подземелий, если на первом этапе достаточно бесшовной поверхности.

## Что придётся учитывать

| Система | Что видно в коде | Следствие для проекта |
|---|---|---|
| DX11 | [r4_loader.cpp, 24–217](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/Layers/xrRenderPC_R4/r4_loader.cpp#L24) проверяет `!b_loaded`, загружает буферы, визуальные объекты, секторы, порталы, детали, HOM и свет. [FVisual.cpp](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/Layers/xrRender/FVisual.cpp#L58) и [FHierrarhyVisual.cpp](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/Layers/xrRender/FHierrarhyVisual.cpp#L55) ищут ресурсы по индексам в общих массивах. | Второй вызов `level_Load` поверх первого не предусмотрен. Для потоковой загрузки нужны пакеты со своими таблицами индексов или переназначение ссылок при импорте. |
| Видимость | [r4_R_render.cpp, 110–144](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/Layers/xrRenderPC_R4/r4_R_render.cpp#L110) обходит порталы и корни секторов. [add_Static](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/Layers/xrRender/r__dsgraph_build.cpp#L1011) отсекает объекты за границами обзора и за преградами, обрабатывает LOD. | Сокращение числа отрисованных объектов помогает времени кадра. Выгрузка их буферов и текстур требует отдельного управления памятью. |
| Коллизии, звук и секторы | [xr_area.cpp, 102–175](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrCDB/xr_area.cpp#L102) читает `level.cform`, создаёт `Static` и задаёт границы двух пространственных индексов. [Физика](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrPhysics/PHSimpleCharacter.cpp#L914) обращается к этой модели. [detectSector](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/Layers/xrRenderPC_R4/r2_sector_detect.cpp#L39) берёт номер сектора из треугольника. | При сдвиге одной визуальной модели останутся старые столкновения и неверные секторы. При разбиении CFORM нужно сохранять принадлежность треугольника пакету и соответствие его сектора рендеру. |
| Навигация | [CAI_Space::load](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/ai_space.cpp#L88) создаёт один `CLevelGraph` и проверяет GUID. [set_current_level](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/game_graph_inline.h#L328) удаляет предыдущую таблицу соответствия локальных узлов глобальным вершинам. | Глобальный граф уже соединяет районы для симуляции. Для прохода NPC по земле нужны соседние локальные узлы и маршрут через стык. |
| A-Life | [setup_current_level](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/alife_graph_registry.cpp#L74) выбирает уровень по игроку. [CALifeLevelRegistry::add](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/alife_level_registry_inline.h#L23) пропускает объекты других уровней. [add_online](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/alife_switch_manager.cpp#L49) проверяет принадлежность текущему уровню. | Увеличение дистанции переключения A-Life само по себе не активирует NPC соседней карты. При отдельных уровнях нужно изменить отбор объектов и проверки в обе стороны. |
| Сохранения | [alife_spawn_registry.cpp, 104–151](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/alife_spawn_registry.cpp#L104) проверяет связь сохранения со спавном и читает игровой граф из блока 4 файла `.spawn`. | Пересобирать AI-карту, таблицы соответствия, граф и спавн согласованно. Первый прогон начинать новой игрой. Перенос старых сохранений потребует отдельной миграции. |
| Скрипты и КПК | [task_objects.script](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/Game/CallOfPripyat/gamedata/scripts/task_objects.script#L317) сравнивает имя уровня цели с `level.name()` и выбирает проводников. [pda.script](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/Game/CallOfPripyat/gamedata/scripts/pda.script#L340) проверяет `jupiter`. [bind_stalker.script](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/Game/CallOfPripyat/gamedata/scripts/bind_stalker.script#L348) индексирует данные выброса по уровню. | В единой карте добавить определение района по позиции игрока и цели. Проверить метки КПК, проводников, задания, укрытия, респавн и события входа. Глобальная подмена `level.name()` может сломать запросы к реальному графу. |

## Проверка до склейки карт

В [xrLevel.h](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrEngine/xrLevel.h#L95) позиция XZ хранится в трёх байтах, но [ссылки на соседей](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrEngine/xrLevel.h#L187) используют 23 бита. [MAX_NODE_BIT_COUNT](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrEngine/xrLevel.h#L310) равен 23. [Расчёт позиции](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/level_graph_inline.h#L102) и [valid_vertex_position](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/level_graph_inline.h#L571) требуют `xz < 8 388 607`. При [открытии карты](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrGame/level_graph.cpp#L37) движок вычисляет позицию дальнего угла ограничивающего прямоугольника.

Проверять надо **и прямоугольник, и число узлов**. Индекс равен `x * длина_строки_по_Z + z`, где x и z — целые координаты в сетке. Пустой промежуток между районами увеличивает индекс даже при малом числе проходимых точек. Этажи могут увеличить число узлов при той же площади. В [game_graph_space.h](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrServerEntities/game_graph_space.h#L20) ID вершины глобального графа имеет тип `u16`, а [ссылка на локальный узел](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrServerEntities/game_graph_space.h#L97) занимает 24 бита. Одна правка константы или переход на x64 эти форматы не расширяет.

Примеры для условного шага 0,7 м. Это размеры области AI, а не замеры оригинальных карт.

| Размер по X × Z | Сетка | Индекс дальнего угла | Проверка XZ |
|---|---:|---:|---|
| 1 500 × 800 м | 2 144 × 1 144 | 2 452 735 | проходит |
| 2 000 × 2 000 м | 2 858 × 2 858 | 8 168 163 | проходит близко к пределу |
| 4 000 × 2 000 м | 5 715 × 2 858 | 16 333 469 | превышение |

[check-ai.mjs](check-ai.mjs) использует Node.js без сторонних пакетов. Запускать из папки с этим документом. Для предполагаемых размеров укажите длину по X, длину по Z и шаг в метрах.

```powershell
node check-ai.mjs --box 2000 2000 0.7
node check-ai.mjs --box 4000 2000 0.7
node --test check-ai.test.mjs
```

Для распакованных `level.ai` версии 10 после каждого пути идут сдвиги X и Z относительно локальных координат. Пример сдвига на 2000 м условный. Выбирать его нужно по реальным границам и месту стыка.

```powershell
node check-ai.mjs --map .\levels\zaton\level.ai 0 0
node check-ai.mjs --map .\levels\jupiter\level.ai 0 0
node check-ai.mjs --map .\levels\zaton\level.ai 0 0 --map .\levels\jupiter\level.ai 2000 0
```

Утилита читает заголовки, считает общий прямоугольник и складывает исходные количества узлов. Код выхода 0 означает прохождение предварительной оценки, 1 — риск превышения, 2 — ошибка входных данных. Инструмент не учитывает поворот, удаление перекрытий, новые узлы дороги и не проверяет связность. После компиляции повторить проверку на итоговом файле.

## Как собрать первый работающий участок

1. Подготовить два небольших района в одной системе координат. Для первого теста хватит двух площадок и дороги с изгибом. Совместить высоты, убрать перекрывающиеся поверхности и проверить проход в обе стороны. Включить в общую систему координат пути патрулей, зоны, источники звука и точки появления.
2. В совместимом с ЗП редакторе собрать один уровень со сквозной AI-сеткой. Скомпилировать геометрию, CFORM, сектора и порталы, освещение и детали. Пересобрать таблицы соответствия, граф и спавн. Убрать триггер перехода только на внутренней дороге. Оставить один реальный `level_id` и два логических района.
3. Провести NPC по маршруту от площадки A до B и обратно при игроке рядом. Повторить с уходом игрока вдаль и возвращением. Проверить, что NPC сохраняет идентичность и маршрут при смене режима симуляции. На стыке сохраниться, загрузиться и сверить позицию, инвентарь, состояние задания и число NPC.
4. Записать время кадра на одном маршруте при первом и повторном проходе, отдельно CPU и GPU, p95/p99, максимум, RAM, VRAM, количество активных NPC и вызовов отрисовки. В журнале на дороге не должно быть `M_CHANGE_LEVEL`, `MakeReconnect`, повторной загрузки уровня или пересоздания игрока. Сделать десять проходов в обе стороны, проверить отсутствие накопления ресурсов, провалов под землю и исчезновения геометрии при развороте.

## Как масштабировать

**Если навигация и CFORM помещаются в память и форматы**, оставить их общими. Сначала измерить стоимость статической геометрии, теней, растительности и текстур. Если узкое место — GPU, проверить LOD, дальние упрощённые модели, видимость и дальность теней. Если не хватает памяти, выделить загружаемые пакеты визуальных данных. Если проседает CPU при росте числа NPC, профилировать A-Life и поиск путей отдельно.

**Если объединённая AI-сетка слишком велика**, для полной Зоны рассмотреть постоянную сессию с локальными графами районов. Альтернатива для одного большого уровня — версионированное расширение формата навигации с одновременной правкой компилятора, загрузчика, упаковки ссылок и зависимых форматов. Расширение формата само по себе не уменьшает расход памяти.

Для варианта с локальными графами порядок работ такой.

1. Описать районы стабильным ID, сдвигом, границами, соседями и парами узлов на проходах. Хранить локальную вершину вместе с ID района. Разделить глобальный маршрут по районам и локальные пути до следующей границы. Ввести явные пути к ресурсам, чтобы фоновые задачи не меняли `$level$`.
2. Начать с двух постоянно загруженных районов. Проверить совместные запросы коллизий, привязку треугольников к секторам, навигацию на границе и единый реестр активных объектов. Игрок должен видеть NPC по обе стороны, пока у каждого объекта остаётся один владелец. Сохранять ID объектов и их состояние независимо от текущего набора загруженных пакетов.
3. Добавить предварительное чтение данных в фоне и ограничить объём создания GPU-ресурсов за кадр. Упрощённый дальний вид можно показать заранее. До входа игрока в район должны быть готовы поверхность, коллизии, навигация и нужные объекты. Запас дистанции рассчитывать по максимальной скорости и измеренному времени подготовки с учётом очереди и возможных задержек.
4. Выгружать район на большей дистанции, чем загружать. Сначала завершить активные запросы и передать объекты симуляции, затем освобождать ресурсы после окончания их использования CPU и GPU. Проверить резкие развороты, загрузку сохранения прямо на стыке и медленный диск. Если данные опаздывают, предусмотреть контролируемую задержку входа вместо прохода в пустую область.

## Что есть локально

[Решение движка](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/engine.sln) рассчитано на Visual Studio 2022. В [каталоге уровней ЗП](https://github.com/DanceManiac/Advanced-X-Ray-Public/tree/823d7af77653d6ecd817d848ca5492dcab061558/Game/CallOfPripyat/gamedata/levels) на этой ревизии присутствуют только файлы `level.snd_env`. Даже для [обнаружения уровня](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/SourcesAXR/xrEngine/x_ray.cpp#L1291) движок ищет `level`, `level.ltx`, `level.geom` и `level.cform`. Для фактической оценки нужны распакованные `level.ai` и схема размещения. Для сборки прототипа нужны данные игры, редактируемая сцена и совместимые инструменты компиляции уровней, навигации и спавна. В клоне готовых сцен Затона и «Юпитера» и полного набора этих инструментов не обнаружено.

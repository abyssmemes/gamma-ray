<p align="center">
  <img src="branding/gamma-ray.png" width="144" height="144" alt="Gamma-Ray">
</p>

# Gamma-Ray

Gamma-Ray — проект новой ветки Advanced X-Ray и SDK для авторов модификаций. Цель проекта — единый бесшовный мир, в котором NPC продолжают свой маршрут через границы районов, а авторы могут менять размер чанков без переделки квестов.

**[Менеджер проектов](design/projects.md).** `./tools/projects.ps1` создаёт и открывает проекты Gamma-Ray. Выберите карту высот в свойствах и нажмите **F5** для запуска собранного Horizon. Встроенный редактор деклараций работает с ID текущего проекта.

**[Horizon — стенд больших ландшафтов](design/horizon.md).** После сборки запустите `./tools/horizon.ps1`. Встроенный режим DX11 позволяет пройти или пролететь над территорией 16,384 × 16,384 км без игровых архивов. Есть импорт карты высот, фоновое чтение, смена детализации и отсечение невидимого рельефа. **V** переключает процедурный лес с тенями, **Tab** показывает уровни детализации. Интеграция с R4 и симуляцией запланирована отдельно.

**[Порядок разработки](design/delivery.md).** Сначала развиваем технологическую базу и SDK. Существующий [маршрут Затон — Янов](design/yanov.md) оставлен для проверок. Перенос «Зова Припяти» на готовую платформу запланирован последним этапом как отдельный мод **Undead Unluck**.

## Сборка и запуск на Windows

После клонирования с подмодулем откройте PowerShell 7 в корне репозитория. Понадобятся Visual Studio 2022 Build Tools с C++ x64, Windows SDK, Git и Node.js. Подробности и ограничения описаны в [отчёте этапа 0](design/stage0.md).

```powershell
./tools/build.ps1
./tools/play.ps1 -GamePath 'F:\S.T.A.L.K.E.R Зов Припяти' -Smoke
node tools/frames.mjs
```

Укажите свой каталог установленной игры при первом запуске. Для последующих запусков путь берётся из локальной рабочей папки. `./tools/play.ps1 -NewGame` открывает новую игру, `./tools/play.ps1` открывает меню. Пока оба режима работают без звука. Выходные файлы и сохранения тестовой сборки находятся в `.build`.

Чтобы запускать Gamma-Ray из проводника, создайте локальные ярлыки в `out`. Они указывают на текущую папку проекта. После перемещения проекта создайте их заново.

```powershell
./tools/play.ps1 -CreateShortcut
./tools/play.ps1 -NewGame -CreateShortcut
./tools/play.ps1 -Road -CreateShortcut
./tools/edit-road.ps1 -CreateShortcut
./tools/play.ps1 -Seam -CreateShortcut
./tools/play.ps1 -Seam -Lower -CreateShortcut
./tools/play.ps1 -Terrain -CreateShortcut
./tools/play.ps1 -Jupiter -CreateShortcut
./tools/play.ps1 -Atlas -CreateShortcut
./tools/play.ps1 -Yanov -CreateShortcut
```

**Gamma-Ray - Watershed** открывает маршрут по рельефу. [Правка высот в Blender и проверка перехода](design/terrain.md).

**Gamma-Ray - Zaton to Jupiter** запускает тест соединения двух участков ландшафта из установленного классического ЗП. Идите прямо с северного участка через седловину. Игровые объекты и симуляция остаются на Затоне. [Границы эксперимента и проверка](design/terrain.md).

**Gamma-Ray - Yanov Pass** открывает [пеший маршрут Затон — Янов](design/yanov.md). Идите по стрелке через перевал до станции. Обе полные статические сцены загружены с начала игры. Переносы между точками отключены.

На маршруте Янова движок запускает сборщик мусора Lua с шагом 40. Для сравнения с прежним режимом используйте `./tools/play.ps1 -Yanov -LuaGcStep 10`. [Замеры пауз и расхода памяти](design/thread-baseline.md) можно повторить командой `./tools/play.ps1 -ThreadProbe`.

Для [поиска узлов навигации в нескольких потоках](design/navigation-workers.md) запустите `./tools/play.ps1 -Yanov -NavWorkers auto`. Без этого параметра поиск выполняется в основном потоке.

В нескольких метрах впереди стартует [курьер](design/navigation.md). Вблизи он виден в мире, вдали продолжает путь по графам Затона, перевала и «Юпитера». **Home** переключает метку. Команда `./tools/play.ps1 -CourierCheck -Capture` проверяет уход и возвращение курьера и сохраняет два кадра в `.build/courier`. Для проверки восстановления логического состояния в отдельном процессе запустите `./tools/play.ps1 -NavCheck`, затем `./tools/play.ps1 -ResumeJourney`.

Для [сохранения мира](design/world-save.md) введите в консоли `save my_pass`. После выхода запустите `./tools/play.ps1 -Yanov -LoadSlot my_pass`. Позиция игрока, прогресс курьера и задание доставки хранятся в одном файле `.scop`. Доступность двух связей графа курьера управляется [из Lua](design/sdk.md). Проверить ожидание и продолжение после перезапуска можно командами `./tools/play.ps1 -GateSave` и `./tools/play.ps1 -GateResume`.

При подходе к Янову движок показывает [людей из реестра «Юпитера»](design/residents.md). Вблизи видны до 16 анимированных моделей. Персонажи преграждают игроку путь. Диалоги пока не подключены.

**Gamma-Ray - Atlas** загружает исходные статические сцены Затона и «Юпитера» в общих координатах. F6 и F7 переносят персонажа в две точки «Юпитера», F8 возвращает на Затон. Home показывает метки реестра A-Life. Общая симуляция NPC ещё в работе. [Устройство режима и испытания](design/atlas.md).

**Gamma-Ray - Bridge** запускает верхнюю дорогу, **Gamma-Ray - Gallery** открывает нижний проход. [Секторы, порталы и проверка мостовых секций](design/stage2.md).

Откройте **Gamma-Ray - Road Editor**, выберите точку и сохраните маршрут. Затем запустите **Gamma-Ray - Crossing**. Для автоматической проверки редактора и двух запусков движка выполните `./tools/test-road.ps1 -Edited`. [Инструкция и результаты испытаний](design/stage1.md).

## С чего начать

- [Концепция Gamma-Ray](ENGINE-SDK.md) объясняет, как разделены регионы, подгрузка и навигация.
- [Архитектура движка](design/runtime.md) описывает симуляцию, физику, рендер и сохранения. [Редактор расширений](design/sdk.md#extensions) запускается отдельно через `./tools/edit-road.ps1 -Extensions`.
- [Проект SDK](design/sdk.md) охватывает создание, проверку и сборку мода.
- [План графики](design/graphics.md) описывает свет, материалы, растительность, пыль, пыльцу и испытания после стриминга.
- [План реализации](design/delivery.md) связывает этапы разработки с исходниками и критериями приёмки.
- [Исследование Advanced X-Ray](SEAMLESS-COP.md) разбирает ограничения исходного движка.

## Получить проект

```sh
git clone --recurse-submodules https://github.com/abyssmemes/gamma-ray.git
cd gamma-ray
```

Исходный Advanced X-Ray подключён как подмодуль в каталоге `Advanced-X-Ray`. Если репозиторий уже клонирован без подмодулей, выполните `git submodule update --init --recursive`.

## Запустить стенд

Понадобится Node.js. Проверено на версии 24. Для этих проверок достаточно файлов основного репозитория.

```sh
node world-lab/world.mjs
node --test world-lab/world.test.mjs world-lab/air.test.mjs check-ai.test.mjs tools/frames.test.mjs tools/road.test.mjs tools/seam.test.mjs tools/terrain.test.mjs
```

[Учебное задание](world-lab/README.md) показывает, как изменить разбиение карты и обнаружить ошибки в связях между участками. Утилита `check-ai.mjs` отдельно проверяет ограничения исходного формата навигации ЗП.

## Основа проекта

Gamma-Ray — неофициальный проект. Подмодуль указывает на [Advanced X-Ray от M.F.S. Team](https://github.com/DanceManiac/Advanced-X-Ray-Public/tree/823d7af77653d6ecd817d848ca5492dcab061558). Условия использования исходного движка и сторонних частей приведены в [лицензии Advanced X-Ray](https://github.com/DanceManiac/Advanced-X-Ray-Public/blob/823d7af77653d6ecd817d848ca5492dcab061558/LICENSE.md).

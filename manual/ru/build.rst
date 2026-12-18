Сборка форка
============

Сборка из исходников
--------------------

На Windows x64 установите Git, PowerShell 7, Node.js и Visual Studio 2022 с инструментами C++ и Windows SDK. Выполните в корне репозитория следующие команды.

.. code-block:: powershell

   ./tools/build-gre.ps1 -Jobs 6
   ./tools/godot.ps1 -Sdk
   ./tools/package-godot-sdk.ps1

Первая команда получает Godot 4.8-stable, восстанавливает ветку GRE из fork/gre-4.8.bundle и собирает нативную библиотеку и редактор. Исходники форка доступны в .build/gre-source. Для получения только исходников укажите -SourceOnly. Готовый архив — out/GRE-win64.zip. Примеры упаковываются отдельно.

Ветка содержит модуль C++ в modules/gamma_ray. Он связывается со статической библиотекой мира, которую собирает tools/build-gre-core.ps1. MSVC компилирует код нативного движка отдельно от модулей Godot с отключёнными исключениями. Текущий профиль предназначен для разработки. В нём отключены ANGLE, AccessKit и драйвер D3D12 самого Godot. Независимый рендер Horizon поддерживает D3D12.

Проверка изменений
------------------

.. code-block:: powershell

   ./tools/check-terrain3d.ps1 -Render
   ./tools/check-godot-sdk.ps1 -Portable -Terrain
   ./tools/check-xray-levels.ps1 -Levels "F:/data/levels"

В последней команде указывается каталог с локальными папками zaton, jupiter и pripyat, содержащими level.cform. Проверка вида модификации требует дополнительных локальных пакетов. Сборка R4 и экспортные шаблоны не входят в комплект редактора.

Инструменты модификации
-----------------------

Из подготовленного репозитория выполните ``./tools/godot.ps1 -World -Open``. В рабочем проекте мода доступны маршрут Янова, граф патрулей и связь с окружением. Локальная служба MCP в tools/godot-mcp работает по stdio. Доступны gamma_inspect, gamma_set_patrol_area, gamma_environment, gamma_set_environment и gamma_publish_environment. Перед изменением прочитайте текущую ревизию. При закрытом редакторе изменения могут сохраняться немедленно. Инструменты мода поставляются отдельно от шаблона GRE.

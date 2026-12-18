Horizon rendering
=================

Lighting and weather
--------------------

Select a 3D scene and press **Окружение**. The GammaEnvironment inspector exposes presets and 113 fields across weather and video settings. Choose a preset and press **Применить**. Built-in weather presets leave the video settings unchanged.

* Assign a shared preset under ``gamma_ray/environment/default_preset`` for project defaults. A scene-local profile takes precedence. Reset local changes to inherit again.
* Use **Пресеты** to import and export JSON. Files contain the full weather and video profile. Editing a shared .tres affects all its users. Use resources from trusted projects.
* In the Godot view an existing WorldEnvironment retains control of its environment. For one source of settings, use GammaEnvironment alone.

Camera and rendering
--------------------

In the 3D toolbar choose **Godot**, **Без освещения** for unlit color, **Без текстур** for lighting or **Horizon** for the native package. Select **Камера** to switch between the editor, perspective Camera3D and PhantomCamera3D. For host blends choose the parent Camera3D. Scene cameras use a 16:9 gate. Returning to the editor camera restores navigation.

For gameplay enable **Render In Game** on GammaHorizonWorld with a perspective Camera3D. In the running scene and the free editor view, Horizon returns color and depth from the same frame. A spatial shader reprojects depth into the GRE camera. A regular MeshInstance3D can occlude Horizon terrain or disappear behind it. A fixed camera selected in the editor menu uses a different projection and shows Horizon alone.

CPU transfers are limited to 1280 × 720 at 30 FPS. Moving the camera can introduce lag relative to GRE objects. Lighting, shadows, reflections, transparency and postprocessing remain separate for those objects. Keep visibility layer 1 enabled on the main camera.

Rendering options
-----------------

Horizon uses D3D11 for its raster path. On compatible hardware the D3D12 path can use ray-traced shadows, reflections, indirect light and fog. The standard viewport and the native view have different lighting implementations. Hardware support, optional provider libraries and the selected mode determine availability. A setting alone does not enable a missing upscaler.

First use can compile shaders for several minutes. If the view closes, check the viewport and Horizon logs. Check that both package paths exist and that the camera is in bounds.

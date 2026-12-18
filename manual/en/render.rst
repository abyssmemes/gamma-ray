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

In a running scene enable **Render In Game** on GammaHorizonWorld and activate a perspective Camera3D. Horizon takes over the 3D picture after the first frame. Scripted input and Godot physics continue. The current bridge transfers a 1280 × 720 color frame at up to 30 FPS. It has no shared depth buffer, so ordinary Godot meshes do not occlude or appear alongside a native package.

Rendering options
-----------------

Horizon uses D3D11 for its raster path. On compatible hardware the D3D12 path can use ray-traced shadows, reflections, indirect light and fog. The standard viewport and the native view have different lighting implementations. Hardware support, optional provider libraries and the selected mode determine availability. A setting alone does not enable a missing upscaler.

First use can compile shaders for several minutes. If the view closes, check the viewport and Horizon logs. Check that both package paths exist and that the camera is in bounds.

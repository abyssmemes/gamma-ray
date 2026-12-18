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

Environment blueprints
----------------------

Select GammaEnvironment and click the weather blueprint button. Call select_weather with a preset index of 0–4 and a duration in seconds. Use transition_to for a custom profile. Listen to profile_changed for updates and transition_finished to chain another action. Display settings change at the end of a transition.

.. list-table::
   :widths: 30 70

   * - Sun, sky and clock
     - ``configure_sun``, ``configure_sky``, ``configure_clock``
   * - Fog and local lighting
     - ``configure_fog``, ``configure_mist_volume``, ``configure_lamp``, ``configure_light_opening``
   * - Weather and particles
     - ``configure_weather_front``, ``configure_wind``, ``configure_precipitation``, ``configure_particles``
   * - Grading and horizon
     - ``configure_color_grade``, ``configure_horizon_glow``
   * - Display and graphics
     - ``configure_display``, ``configure_image_quality``, ``configure_shadows_and_rays``

Use lamp slots 1–4 and GRE local positions in metres. configure_display accepts heights of 720, 810, 900, 1080 or 1440 and frame limits of 30, 60, 75, 90, 100, 120 or 144 FPS. Set upscaler to 0 for native, 1 for automatic selection, 2 for XeSS, 3 for DLSS or 4 for FSR. Set shadow_mode to 0 for off, 1 for raster or 2 for DXR.

Read values with parameters, keys with parameter_names and bounds with parameter_limits. Pass a dictionary of changes to apply_parameters for validation using the inspector rules. save_profile and load_profile use slots 0–99 in ``user://gamma_profile_<slot>.json``.

Assign GammaR4World to R4 World to forward supported sunlight, day cycle, cloud cover, wind, rain, mist and wetness settings. Selecting DXR or an upscaler in a Horizon profile does not enable it in R4.

Local lighting in R4
--------------------

Link R4 World and call configure_lamp to control four point lights. Specify a position in metres relative to the R4 world, range, tint, power and night-only mode. Zero power disables a source. Night mode fades in around 18:00 and out around 06:00 on the profile clock. A stopped cycle uses Start Hour.

configure_mist_volume drives a fifth light, a volumetric spotlight tinted by Sky Red, Green and Blue. Its volume needs shadows. R4 uses raster shadows even when DXR is selected in the profile. In GammaR4Gameplay use request_local_lights to receive the local_lights mask. Bits 0–3 correspond to the lamps and bit 4 to the spotlight. Active sources can still be occluded or outside the camera view.

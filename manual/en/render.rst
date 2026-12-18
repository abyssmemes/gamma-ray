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

configure_mist_volume drives a fifth light, a volumetric spotlight tinted by Sky Red, Green and Blue. Its volume needs shadows. Local lamps use raster shadows even when DXR is selected in the profile. In GammaR4Gameplay use request_local_lights to receive the local_lights mask. Bits 0–3 correspond to the lamps and bit 4 to the spotlight. Active sources can still be occluded or outside the camera view.

R4 air, smoke and dust
----------------------

Embedded R4 selects the Horizon shader variants with ``-gamma_scatter``
on startup. Launch the process with ``--gre-basic-r4`` for comparison.
Enable Direct12 Compute on GammaR4World for ray tracing. Horizon upscalers are still separate.

#. Select GammaR4World and choose «Блюпринт дыма и пыли…». Save the
   Gamma Air graph in the project. The graph starts the source on world_ready.
#. Move the Emitter marker in 3D. Its initial position targets the Zaton
   starting area. Choose Smoke, Dust, Sand or Pressure. Set Mass up to 1
   or Impulse up to 12 for a pressure wave.
#. Set Interval to zero for a single burst or specify a repeat period in
   seconds. Enable Restart On Restore for a repeating source that should
   restart on load. Use burst, start_emitting and stop_emitting in graphs.
   Listen for emitted to confirm a burst or failed for an execution error.

Use one GammaR4Air per world. In Rooms, define up to eight non-overlapping
AABBs in metres local to GammaR4World. List zero-based outdoor room
indices in Exposed Rooms. Add up to 12 GammaAirPortal resources. Opening
is a rectangle on the shared wall with zero size along one axis.
For two rooms spanning X=0 to X=4 and X=4 to X=8, an opening starting
at (4, 0, 1) with size (0, 2, 1) must fit both faces. Positive Flow M S
moves air from From Room to To Room.

The layout in the inspector applies on startup. To edit it from a graph,
use clear_layout, add_room, add_portal and apply_layout. Changing the
layout resets local clouds. After layout_applied, use set_portal with
the door index, openness from 0 to 1 and flow between −20 and 20 m/s
to open a door without rebuilding the rooms.

Pass global GRE positions to emit_smoke, emit_dust, emit_sand and
pressure_wave. Local simulation covers 48 metres and up to 12 clouds.
request_air returns a request token. The air_state signal reports the
token, cloud counts per medium, volume count including the exterior,
door count and occupied volume bit mask. Token 0 means rejection before
submission. Keep the layout compatible when loading a saved world.

First-person optics
--------------------

Select GammaR4World → «Блюпринт оптики…» and save Gamma Optics in the
project. The graph enables post-processing and autofocus on world_ready.
Set Post Mode to Environment to read the GammaEnvironment profile.
With no profile this leaves the native R4 image intact. Override uses the
node controls. Off restores the stock path. The profile still supplies
weather and colour parameters independently of the focus mode.

.. list-table:: Initial GRE calibration
   :header-rows: 1

   * - Focus Style
     - Capture limit
     - Dwell
     - Maximum radius at 1440p
   * - Gameplay (0)
     - 2.2 m
     - 180 ms
     - 7 pixels
   * - Inspection (1)
     - 3.8 m
     - 120 ms
     - 13 pixels
   * - Cinematic (2)
     - 7.5 m
     - 75 ms
     - 20 pixels

Aperture Radius sets an additional limit at a reference height of 1440
pixels. Automatic focus takes the median of 25 centre depth samples on the
GPU and requires at least 13 supporting samples. In Gameplay and Inspection,
movement and turns reduce blur. Aiming follows the actual weapon animation.
The first-person depth range provides a separate hand and weapon mask.
Cinematic allows focus on the weapon. The HUD is drawn afterwards.

Graph controls
~~~~~~~~~~~~~~

* set_focus_style selects the profile. configure_lens takes mode 0 (off),
  1 (auto) or 2 (manual), distance from 0.22 to 500 m, and radius from
  1 to 24. Manual focus uses distance along the camera axis.
* focus_on_point sets a fixed plane. track_focus follows a Node3D with a
  local offset and smoothing of 0–5 seconds. Removing or hiding the target
  or moving it behind the camera restores autofocus. Tracking currently
  has no wall occlusion test.
* configure_horizon controls quality 0–3, grading, glow, contact shading
  and temporal filtering. Configure the lens separately. Call
  use_environment_post(true) to follow the environment profile again.
* On GammaEnvironment use configure_color_grade, configure_sky,
  configure_precipitation and configure_atmosphere_layers. The last call
  controls volume clouds and near-field multiple scattering. Disabling
  volume clouds keeps the native R4 sky.

In hybrid mode horizon_applied follows submission to the D3D11 context. The active mask
uses 1 for grade, 2 for glow, 4 for lens, 8 for contact shading and 16 for
temporal filtering. request_horizon_state requests horizon_state,
atmosphere_state and lens_state. The latter reports mask availability,
aiming and motion from 0 to 1. The game screen has no status labels.

Aiming and lighting with Gamma Optics
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Attach Gamma Optics to GammaR4World. After world_ready the
configure_render_path node sets HDR, reflections, DX12, sun shadows,
ray reflections, diffuse bounce and fog visibility. For direct Inspector
control select Horizon → Post Mode → Override. In Environment mode
enable Direct12 Compute to follow the weather profile's DXR settings
when Shadows is 2.

* Enable HDR Lighting and Wet Reflections for regular play. With Direct12
  Compute off, reflections run on D3D11.
* Enable Direct12 Compute for hybrid rendering. R4 passes depth and
  accumulated light to a D3D12 queue on the same adapter. The compute
  pass needs contact shading, reflections or at least one ray effect.
* For DXR 1.1 enable the desired Ray options. Ray Reflections also
  requires Wet Reflections. configure_render_path rejects incompatible
  requests. The lighting_path signal returns the applied flags in input order.
* Enable the lens and use configure_aim_blur(65) for soft edges when
  aiming. The centre retains regular depth of field. A weapon mask
  excludes the viewmodel. Without the mask this filter is disabled.
  Use 0 if a mod handles peripheral blur. The range is 0 to 100 percent.
  A manual focus of 0.75 m requires a subject at that distance.
  Use Auto for gameplay.

lighting_report returns a mask, triangle count, acceleration structure
build count, compute dispatch count and fallback code. Bits 7–13 follow
the inputs of configure_render_path. Code 0 indicates normal operation,
−2 missing DXR, −3 missing geometry, −4 incompatible buffers, −5 a busy
slot and −6 a failed fallback. A system HRESULT is also possible.
Raster rendering remains available if DX12 is unavailable.

Environment capture and lighting stability
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In Gamma Optics use configure_light_transport after configure_render_path.
Enable Direct12 Compute for these passes.

* Probe renders six depth-tested views of nearby static geometry. The
  capture refreshes after 30 frames or 2 m of movement. It supplies
  off-screen reflections and indirect light.
* Two Bounces adds a second diffuse bounce when Ray Bounce is enabled.
  Specular reflections remain independent.
* History Percent limits previous lighting to 0–95%. Start at 72%.
  Lower it if you notice trails. Mode changes, rapid camera movement
  and mismatched depth invalidate old samples.
* set_water_reflections enables the nearest visible horizontal water plane
  with Wet Reflections and either Probe or Ray Reflections. The ray uses
  the flat plane. The water shader adds ripples and refraction. Depth
  mismatch preserves the regular reflection.
* With HDR Lighting and Bloom enabled, a separate R11G11B10_FLOAT target
  preserves opaque highlights before tone mapping.

After request_horizon_state, light_transport reports capture, second
bounce, accumulation and HDR bloom activity. light_passes returns face
draws and D3D12 lighting resolves. water_reflections_active indicates
plane processing. An individual ray can still miss.

Native D3D12 level rendering
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

On Windows x64 select **GammaR4World → Horizon → Post Mode → Override**.
Enable **Native Level**. The Gamma Optics graph exposes the same settings.
Call configure_render_path before configure_native_frame(true, true, 550, 1).
The four inputs select the level renderer, transparent pass, draw distance
in metres (60–1500) and the largest requested DDS mip (indices 0–3 for
256, 512, 1024 and 2048). Changing texture size rebuilds the level buffers.
Disable Native Level to return to hybrid rendering. Keep it disabled for
a full gameplay view.

* Native Level uses the main viewport camera, static R4 mesh ranges,
  tree transforms and the current sky pair. Opaque and alpha-tested
  surfaces write depth. Glass and water blend back to front without
  changing the depth returned to the scene camera.
* Use set_water_reflections for screen-space water reflections. DXR 1.1
  can test nearby static collision for sun visibility, wet reflections,
  diffuse bounce and fog. The extra bounce and frame history are set by
  configure_light_transport. The six-face probe belongs to the hybrid path.
* request_horizon_state triggers native_frame. Its outputs give submitted
  frames, opaque and transparent draws, triangles, textures, frames passed
  to GRE and an error code. State 3 identifies the native renderer.
  A submitted frame may still be waiting for its GPU fence.

Display HDR
^^^^^^^^^^^^^^^^^^^^^^^^^^

HDR Lighting controls the film curve. **Display HDR** requests HDR for
the window. For D3D12 presentation select Forward+ and the Windows d3d12
driver in Project Settings, then restart. The equivalent launch options
are ``--rendering-method forward_plus --rendering-driver d3d12``.
Set configure_display_hdr(true) and listen to display_output for negotiated
headroom relative to SDR white. The operating system and display must
enable HDR. Subviewports also need HDR 2D. Turn the option off to restore
the previous window request.

Sky, opaque geometry, transparent surfaces and history use linear FP16.
In HDR mode the renderer sends RGBA half floats to GRE for its linear
scRGB swap chain. SDR uses an eight-bit frame. The automatic GammaEnvironment
rig skips a second tone curve during depth compositing. A custom environment
can apply its own curve. This path does not encode HDR10 PQ.

This mode is experimental. It still uses the D3D11 runtime during startup
and a CPU readback ring between the R4 and GRE devices. Initial uploads
are synchronous. The renderer handles one level. The original 2D HUD,
particles, detail grass, additional streamed regions and
custom material passes still require the hybrid renderer.

Characters and weapons
^^^^^^^^^^^^^^^^^^^^^^^^^^

In Gamma Optics call configure_native_characters(true, true, 120, true).
The inputs enable world skeletons, first-person hands and held items,
set a 10–400 metre search radius, and include nearby characters in DXR.
The level draw distance also limits the search. In the Inspector these
are Native Characters, Native Hands, Character Distance and Trace Characters.

The GPU applies up to four bone influences per vertex. First-person
meshes use the weapon projection, remain sharp during aiming and never
cast a floating shadow into the world. Aim Edge Blur sets the peripheral
effect strength. Set it to zero to disable that effect.

With ray effects active, up to 65,536 triangles from visible skinned
parts within 24 metres enter a separate acceleration structure. Off-camera
actors do not cast ray shadows. The native_skins signal reports world
and first-person mesh parts, palette entries and ray triangles after
request_horizon_state. Multiple parts can belong to one actor.

Hybrid R4 limitations
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Opaque surfaces receive reflected light from the linear FP16 light
buffer before tone mapping. HDR Lighting applies the Horizon curve.
Sky and transparent surfaces use separate R4 passes. Main geometry and
SDR output remain on D3D11. HDR10 output is pending.

Wet film uses screen depth and sky colour with a fade from 16 to 32 m.
Rays refine visibility. Off-screen colour is approximate. Transparent water
keeps its own shader and may report bottom depth. DXR queries up to
98,304 static collision triangles near the camera and rebuilds after 8 m.
Dynamic characters are excluded. Diffuse lighting uses one or two bounces.
Fog uses one or three sun visibility samples.
Contact shading and colour transfer use half width and height before tone
mapping. The display-space fallback runs only if that pass is unavailable.
Temporal filtering accounts for camera motion. Object deformation vectors
and Horizon projection jitter are pending. Without compatible depth only
grade and glow are available. Use R4 without MSAA for the full path.
An incompatible output buffer preserves the stock frame and reports
failure to the graph. Horizon reconstruction remains separate.

Design references include
`Infinity Ward on first-person weapons <https://developer.nvidia.com/gpugems/gpugems3/part-iv-image-effects/chapter-28-practical-post-process-depth-field>`_,
`AMD on circle of confusion limits <https://gpuopen.com/manuals/fidelityfx_sdk/techniques/depth-of-field/>`_
and `Epic on tracking focus <https://dev.epicgames.com/documentation/unreal-engine/cinematic-cameras-in-unreal-engine?lang=en-US>`_.
The numerical defaults are specific to GRE.

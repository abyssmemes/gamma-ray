Engine integration
==================

Gamma Ray Editor is built from the Godot 4.8 source tree. The Windows build links Gamma Ray Engine code into the same executable. The reference below applies to this build. Upstream Godot articles retain the original API names, screenshots and instructions for other platforms.

What runs where
---------------

.. list-table::
   :header-rows: 1
   :widths: 32 68

   * - Component
     - Execution path
   * - Standard 3D
     - Godot nodes, materials, physics server, scene tree and GDScript.
   * - Horizon
     - Native renderer on a worker in the GRE process. Reads GRH/GRM and returns color and optional depth through CPU memory. No child renderer is required.
   * - X-Ray level physics
     - GammaXRayLevel reads CFORM v4. GammaXRayCollision builds a local set of static triangles for the Godot physics server.
   * - Patrols
     - GammaPatrolGraph evaluates the shared GRBP1 rules. LimboAI consumes the result via the agent blackboard.
   * - R4 game session
     - GammaR4Runtime loads GammaXR, xrRender_R4, xrGame and xrScripts in the GRE play process. The GRE main thread advances the level, A-Life and Lua on the scene physics tick.

Native API
----------

**GammaWorldRuntime** owns the camera session or a ground reader. Use GammaHorizonWorld for scene integration. The low-level start call takes a profile directory, an optional geometry file, a height file and a packed camera pose. exchange returns a completed RGBA8 frame or an empty array while waiting. exchange_layers returns paired RGBA8 and R32F buffers and the active depth dimensions. stop joins the rendering worker. open_ground and ground_window work independently of drawing.

**GammaXRayLevel** opens a local level.cform. open returns the source triangle count, or zero for an invalid level. open_memory retains the source byte array for the lifetime of the reader. window takes a Vector2i cell and returns vertices and per-face flags. See :doc:`world`.

**GammaPatrolGraph** provides compile_rules and sample. The latter accepts at most 4,096 positions. See :doc:`alife`.

Run a local X-Ray scene
-----------------------

Use Windows x64 with the classic game installed. From the source checkout, run the following once with your own game and editor paths. These commands create a separate mount, configuration and save directory under .build/gre-cop. Keep the mount path ASCII, without spaces, up to 220 characters.

.. code-block:: powershell

   ./tools/prepare-gre-r4.ps1 -Game "F:/Games/CoP" -Engine "F:/GRE/Engine"
   ./tools/check-gre-r4.ps1 -Exe "F:/GRE/Engine/Gamma Ray Engine.exe"

#. Add **GammaR4World** to an empty scene. Leave Filesystem empty to use the local mount or select its fsgame.ltx explicitly. Press F6. Simulation starts in play mode only.
#. Assign a dedicated Camera3D to Scene Camera to follow R4. With MSAA off, the shader uses half-precision eye-space depth from opaque R4 geometry. A plain color frame is available without that camera. The stock HUD is already part of the color frame.
#. Select a GammaEnvironmentPreset in Weather. Clearing it restores the original game weather cycle. The R4 adapter maps sun, sky, wind, rain, wetness and mist settings. Sunlight, Fog Density and three tint controls multiply the mixed lighting. Lightning can add illumination independently.
#. Use Take Input and Capture Mouse for gameplay. Focus loss releases held controls. Only a subset of X-Ray keys and mouse buttons is forwarded.
#. Add **GammaR4Object** under the world. Object ID 0 tracks the player. Online positions come from the client and offline data from the server. The server_updated signal returns the section, parent, graph and level node, status and position. An empty result means no record. Session IDs can be reused.

Relocating a character controlled by Jolt
-----------------------------------------

#. Wait for **get_motion** to return a capsule body. Use ID 0 for the player. Place a **Marker3D** within the loaded collision window. The marker sets the body origin. Leave a small clearance above the floor.
#. In a graph call **request_relocation_to** on **GammaR4World** with the ID and marker. For world coordinates call **request_relocation** on the world or **GammaR4Object**. A false return means the request was rejected, for example because the capsule is inactive or another request is pending for the same tick.
#. Connect **relocation_resolved** to the next action. On processing a live character the signal returns the ID, world position requested and outcome. Jolt checks the capsule with its current collision mask at the destination. Overlap cancels relocation. Success resets velocity, contact history and interpolation.

Only the destination is tested. Load the surface ahead of time. When managing collision manually, make sure the floor is present. For a character controlled by GRE, Lua calls to ``set_actor_position`` and ``set_npc_position`` queue translation for the next physics tick. A simultaneous graph request takes precedence.

For a player controlled by Jolt, **Player Stance Override** on **GammaR4World** can follow input (-1) or hold standing (0), crouching (1) or low crouching (2). The graph method **set_player_stance** requests a posture. Read **player_stance** or connect **player_stance_changed** for the actual posture. A result of -1 from **player_stance** means there is no active player capsule. A low ceiling can delay standing. The existing movement rules still decide when the player may crouch. Jolt checks the proposed capsule against the character's collision mask and excludes the character itself.

To preview a path from a graph, call **sweep_character** during a physics tick on **GammaR4World** with the character ID and a world-space destination. On **GammaR4Object** pass only the destination. The query uses the current capsule and collision mask. The result dictionary contains **position** (endpoint reached) and **clear** (within 2 mm of the target). An empty dictionary means the query is unavailable. The maximum length is 8 m. The straight sweep does not step up or slide along walls. The character stays in place.

In Lua, **gre_character_state(id)** reads the active controller snapshot through the xrGame synchronization interface. It returns twelve numbers in groups of three for position, velocity, previous position and support normal. Coordinates and axes are relative to the GRE world node. If no managed character exists the function returns no values.

On transfer to Jolt the engine releases the old character body, restrictors and collision shapes. For a living character, **release_motion** rebuilds the xrGame body using the current stance and velocity. An existing legacy grab or an ongoing physics step prevents transfer.

While Jolt controls the player, the player can grab movable single-body props. Enable **player_grab_enabled** on **GammaR4World**. Native input retains the xrGame visual allowlist. In a graph, call **grab_body(id)**. A successful call queues a request. Wait for **body_grabbed(id, prop)** after distance, mass and visibility checks. **held_body()** returns the ID or −1. Call **drop_body()** to let go. **body_dropped(id)** refers to a previously confirmed grab.

In the inspector, **grab_reach** sets the reach, **grab_hold_distance** sets the hold distance, **grab_mass_limit** limits the mass and **grab_force_limit** caps the pull force. Defaults are 2.5 m, 1.25 m, 40 kg and 750 N respectively. The player must be managed by Jolt inside the active collision window. A ray to the center of mass checks for obstructions. A damped spring force pulls the prop. Articulated rigs and carrying characters are unsupported.

Lua can call **gre_character_backend(id)**. A result of **jolt** means GRE owns the controller and the old body is gone. **ode** indicates an xrGame body. **conflict** indicates a mismatch between controller state and the physical body. The function returns no values for a missing controller.

In a graph, use **GammaR4World.floor_material(id)** or **GammaR4Object.floor_material()** to read the support material. **floor_material_changed(id, material)** reports changes during movement. A value of −1 means there is no mapped support. In automatic mode use **motion_left** to detect release.

On a live level the CFORM triangle material takes precedence. For other surfaces in GRE, add an integer **gamma_step_material** metadata entry to the physics body or call **set_step_material(index, surface)** in a graph. Pass −1 to clear the entry. Use an index from the loaded xrGame material table. Indices are specific to that table and are validated on contact. For a mapped support, the engine updates the material used by xrGame to select the footstep sound pair. Lua **gre_floor_material(id)** returns that index or no values if there is no match.

For a standalone **GammaCharacterBody3D**, set **gravity_enabled** in the inspector or a graph. For a managed xrGame character, call **GammaR4World.set_character_gravity(id, enabled)** or **GammaR4Object.set_character_gravity(enabled)**. Query **character_gravity** with the character ID on the world or without arguments on the object. A result of 1 allows gravity, 0 disables it and −1 means the character is unavailable.

In Lua, **gre_character_gravity(id)** returns a boolean. Pass **true** or **false** as the second argument to change the setting. Gameplay zones can override it during the next update. Disabling gravity preserves airborne velocity. Collisions and impulses still affect movement.

Use **apply_character_impulse** on **GammaR4World** with an ID and a world-space impulse in newton-seconds. On **GammaR4Object** supply just the vector. For example, an upward impulse of 160 N·s gives an 80 kg actor an extra 2 m/s before gravity. Calls accumulate until the next physics tick. An accepted relocation clears pending impulses. The velocity change is limited to 90 m/s per tick.

In Lua, **gre_character_impulse(id, x, y, z)** uses GRE axes relative to the level root. For a managed capsule it routes through the same xrGame function as external gameplay impacts. The graph and Lua entry points reject zero, invalid vectors and inputs above 10,000 N·s. They require a character under GRE control.

Placing A-Life items
--------------------

Add **GammaR4Spawn** as a child of GammaR4World. Set Level Name and Section to names from the game configuration. To test on Zaton, use ``zaton``, ``bandage`` and local position (256.24, 20.01, -550.824). The marker and GammaR4Object follow translations and rotations of the world. Use unit scale.

The marker creates one A-Life object per session. Supported sections include S_FOOD and AMMO_S with a visual, the firearms listed in r4_items.gd, and AI_STL_S stalkers such as sim_default_stalker_1. The spawned signal means server registration. Wait for activated before changing the attitude of an online character. For event-driven placement, disable Auto Spawn and call spawn() after world_ready. The spawned signal carries the network ID. Assign it to object_id on a GammaR4Object to track the item. The failed signal reports errors. You can correct the marker and retry after failure.

The engine checks the navigation cell beneath the marker and maps it to the game graph through the cross table. The height must be between −0.35 and 3 m relative to the navigation plane. Snap To Ground sets the initial height to 12 cm above that plane. Use manual height for tables and shelves. The scene stores the marker. The item belongs to the running A-Life session. The all.spawn file stays unchanged.

Call the game VM
----------------

Only run trusted projects. On Start loads a local Lua file in preference to Startup Lua text. The in-game VM runs the code when the level becomes ready. Use startup_finished or submit code from GDScript and handle reply. Server queries use the same asynchronous queue. Zero means the request was declined.

.. code-block:: gdscript

   func _ready():
       var world = $GammaR4World
       world.reply.connect(_on_reply)
       world.world_ready.connect(func():
           world.execute_lua("return level.get_time_hours()")
           world.query_alife(0)
       )

   func _on_reply(token, response):
       if response.status == 0:
           print(token, response.text)

Use short, nonblocking scripts. The queue holds 32 requests. Up to four run per game tick. Each chunk accepts at most 8,191 UTF-8 bytes and returns one string, number, boolean or nil. Text is limited to 2,047 bytes. Script errors return a nonzero status. The VM is shared with the game.

A session starts a new game and runs once per play process. Stop play before restarting. X-Ray audio is disabled. R4 requires D3D11 at startup. Native Level keeps color and depth on the GPU when sharing a D3D12 queue. Other paths transfer frames through CPU memory. See the shared world section for collision, impulses, A-Life queries and Lua events. Ordinary viewport meshes use depth compositing. To include rigid and skinned meshes in the R4 lighting and ray passes, use **GammaR4Geometry3D** with **Game World**. Client snapshots contain at most 4,096 objects. Editing spawn files and navigation graphs is outside this interface.

Build boundaries
----------------

The Windows development build keeps the upstream OpenGL and Vulkan paths. Horizon selects D3D11 or D3D12 independently. Upstream export templates do not contain the GRE classes. The bundle includes the GRE Windows x64 release player. See :doc:`build` before following upstream platform and export instructions.

R4 geometry without a game session
-----------------------------------------

Use Windows x64 Forward+ with the D3D12 driver on the main render thread. Add **GammaR4Geometry3D**, assign **Source** to a subtree containing MeshInstance3D nodes and make a perspective Camera3D current. Optionally assign **Sunlight** to a DirectionalLight3D. No game data or X-Ray session is required. This path shares the GRE command queue, color target and depth with the rest of the viewport. Imported meshes keep their collision. Dynamic GRE meshes can occlude the R4 layer.

With **Follow Physics** enabled, meshes under RigidBody3D, CharacterBody3D and AnimatableBody3D follow their physics body. For motion from a graph or an animation, add a MeshInstance3D to **Moving Meshes** before starting. The source node stays in place in the hierarchy with its draw layers temporarily disabled. R4 tracks position, rotation and visibility. Call ``rebuild()`` after changing scale, surfaces or membership. Meshes hidden at startup are skipped.

DXR includes opaque moving parts whose bounding spheres intersect the 24 m camera neighbourhood. The dynamic budget is 65,536 triangles. Nearest parts take priority on overflow. Transparent surfaces use rasterization. When the poses and static scene remain unchanged the renderer reuses acceleration structures in each of its three frame slots.

Change fog, wetness, focus, aperture, distance or ray tracing on the node. **HDR Peak** above 1 selects FP16 output to GRE. This does not configure an HDR monitor. Query ``frame_data()`` for draw counts and ray geometry. Use the **started**, **failed** and **stopped** signals to drive a graph. Stop restores source visibility. Call ``rebuild()`` after changing static meshes or materials. It performs a synchronous upload.

One active submission per process supports triangle surfaces with normals and base color, an optional RGBA texture, alpha cutout and alpha blending. Custom shaders, skinning and blend shapes are excluded. The DXR scene uses opaque triangles up to the backend budget.

Loading an X-Ray level in GRE
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

1. Use a D3D12 project with **Camera3D** and **GammaR4Geometry3D**. Leave **Game World** empty. Set **Level Directory** to the directory holding ``level`` and ``level.geom``. Point **Texture Directory** at the shared DDS tree. Local textures take priority. Files must be accessible as original bytes at runtime. For a PCK, include the raw files explicitly or use an external directory.
2. Enable **Level Collision** to stream Jolt collision from ``level.cform``. Assign **Collision Target** to the player. Otherwise the component follows the world observer or camera. Set **Level Collision Layer** to a layer included in the character mask. Wait for **collision_window_ready** before enabling movement.
3. Place and rotate the node without scaling it. Rebuild after moving the level root. The static meshes, DXR geometry and collision share that transform. Optional **Source** meshes already use scene coordinates.
4. For graph control, disable **Auto Start** and call ``open_static_level(directory, textures, true)``. Use **started** for the first image and ``get_level_collision()`` for the collision body. Call ``stop()`` to release both. Export with the legacy R4 runtime disabled for a standalone GRE project.

To use the original local CoP DB archives on Windows, leave **Level Directory** empty. Set **Archive Root** to the installation containing the levels, resources, localization and patches folders. Enter the folder name, for example ``zaton``, in **Archive Level**. Graphs can call ``open_archive_level(root, id, true)``. Keep the installation external to the project and supply the path on each machine.

With both directories set, **Level Directory** supplies the entire geometry and collision set. GRE looks for DDS files there, then in **Texture Directory**, then in the archived level of the same folder name and finally in the archived shared textures. Patch archives override base entries. Clear **Archive Root** to work entirely from loose files.

For direct graph access, create a **GammaXRayDatabase**, call ``mount(absolute_directory)`` once on the main thread, then ``has_file(path)`` or ``read_file(path, limit)`` with a gamedata-relative key. The default read limit is 64 MiB and the maximum is 512 MiB. A missing entry, bad CRC or exceeded limit returns an empty byte array.

This mode reads one static level. Its geometry and base textures load synchronously. Only the collision window moves asynchronously. It does not start xrGame, scripts, NPCs, A-Life or quests. The DXR pass uses nearby opaque surfaces within the triangle budget. Material effects are inferred from names. The complete X-Ray shader library, lightmaps and detail grass are outside this import.

Standalone A-Life graph and object streaming
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Add **GammaLifeRoutes3D** under **GammaWorld3D**. Select a local installation in **Archive Root** or provide a version 10 CoP ``all.spawn`` in **Spawn File**. The file takes precedence. Assign a node path relative to the routes node for each level name in **Region Anchors**. Use the actual level root without scaling. The original global offsets can overlap.

* **GammaLifeGraph** reads common spawn fields, vertices, directed links and travel costs. ``find_spawns(section, region)`` returns spawn IDs, distinct from runtime network IDs. ``nearest(region, world_position)`` resolves a vertex through the anchor. ``find_route(start, finish)`` excludes blocked vertices. An empty result means no route.
* Use the **Gamma Routes** inspector template to run ``send_to(id, destination, speed_mps)`` after **graph_loaded**. Set both ID pins. The default −1 prevents unintended movement. Travel starts at the associated vertex. Close a vertex to stop before it. Reopen it to continue. Listen for **route_blocked**, **region_changed** and **arrived**. During interlevel transit ``spawn_state(id)`` has no world position. To drive the simulation from an external clock, set **Time Scale** to zero and call ``advance(seconds)``.
* Map a moving spawn ID to a **CharacterBody3D** scene with a collision shape in **Actor Scenes**, or use ``set_actor_scene(id, scene)``. Set **Observer** or use the world observer. Nearby bodies use a Jolt sweep on each physics frame. Distant records use **Tick Seconds**. A blocked sweep holds the route at its previous valid position, even across unload and restore. Listen for **actor_online**, **actor_offline** and **obstruction_changed**. Use ``clear_obstruction(id)`` only after removing an obstacle while the body is offline. With actor scenes assigned, call ``advance`` during physics processing.
* Do not assign a moving actor to the prop layer. Without a local grid the character follows straight segments between vertices.
* For a physical fall, place a **GammaSkeletalModel3D** directly under the route's character. Use **Packed Model** and enable **Auto Start**. On a fatal impact or blood loss a loaded model inherits the movement velocity. The actor leaves the live registry. **Fallen Limit** bounds the number of physical skeletons, **Fallen Radius** bounds their distance, and **Fallen Seconds** uses elapsed physics time independently of the travel clock. Set the limit to zero to disable falls. Use **actor_fell**, **fall_released**, **fallen_model** and **release_fallen** from graphs. Saved routes retain death. Transient physical poses are discarded on restore or unload. Offline deaths create no bodies.
* Add **GammaSpawnLayer3D** under the world. Assign **Routes** and map section names in **Scenes** to project scenes with a **Node3D** root. Use **RigidBody3D** for physical props. The layer indexes local positions in 64 m cells. Radius, retention, active cap and activation budget limit scene creation. Only use this layer for props, as it tracks initial placements and subsequent physics, independently of route travel. Call ``take_object(id)`` to remove a live item and obtain its record.
* Save both ``capture_state()`` results separately using binary Variant serialization. After loading the same spawn GUID, call ``restore_state(data)`` on each component. This preserves travel, closed vertices, removed items, poses and rigid body velocities. Custom scripts and inventories need their own persistence.

These components work without xrGame. They do not import full class-specific spawn packets, game saves, squad scripts or NPC behavior.

Local navigation and ground contact
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Use **GammaLifeRoutes3D** with a matching CoP version 10 ``level.ai``. The loader checks the region GUID, cell order, coordinates and links before publishing a grid. All point queries use GRE coordinates. The original level frame is local to its anchor.

* Set **Navigation Regions** to the names of maps to load synchronously from the local installation at startup. For background loading use ``request_navigation(region)`` and wait for **navigation_ready** or **navigation_failed**. Call ``load_navigation(region, bytes)`` for a loose file. Use ``release_navigation(region)`` to cancel a pending request or release an unused grid. A current cell path pins its grid until the edge is complete.
* Enable **Stream Navigation** for anchors of type **GammaRegion3D**. Their loaded content requests a grid and unloading cancels a pending read or schedules release. The background worker validates one grid at a time. Explicit startup regions stay loaded. A previously offline character is placed at the corresponding fraction of the detailed path before activation.
* Use ``nearest_cell(region, world_position)`` to pick a node. ``find_cell_path(region, start, finish, blocked)`` returns cells, local points, cumulative offsets, total length and the number of visited cells. A failed or over-budget search returns an empty dictionary. The **Search Budget** limits expanded nodes per search. The cache holds up to 128 paths per grid. A* runs synchronously.
* For a moving character set the scene root at its feet, with the collision shape above the origin. Enable **Follow Floor** and include terrain in its collision mask. **Floor Probe** controls vertical support search and **Step Height** bounds step clearance. Sweeps check every segment crossed. The **rerouted** signal reports a replacement path around a blocked cell. **Max Detours** caps retries per edge. The character stops when no passage is found.
* ``path_cells(id)`` returns the current local route. To restore a save in the middle of a local edge, first load its matching grid. GRE reconstructs path geometry from validated cell IDs. Unmounted maps use the coarser game graph. A directed link between maps represents transit, without a walkable corridor across the map boundary.

LTX settings, inventories and consumables
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

**GammaSettings** reads a CoP-style LTX tree. Use **load_directory** for UTF-8 project data. Include all original LTX files in the export filter. For a local CoP database use **load_archive** with the default Windows-1251 decoding. Includes are relative to the including file under the configs root. Later parents override earlier parents and explicit values override both. Read the resolved fields with **get_fields** or **get_text**. A failed load keeps the previous tree intact. Use **last_error** in a log. Loading is synchronous.

#. Add **GammaInventory** to a character. Assign its **Holder** and a unique **Inventory Key**. By default the key is the scene path. For placed objects assign **GammaSpawnLayer3D** to **Layer** and leave **Config Directory** empty to share the settings of the routes node. For custom supplies select **Config Directory** or call **configure** with a shared settings object.
#. Create **Gamma Inventory** from the inspector. After **inventory_ready** the graph calls **grant**. Enter a section, condition and ammunition count. An empty section does nothing. The value −1 uses a full box or empty magazine. IDs from 65536 belong to generated supplies. They have no placement to drop back into the world.
#. Call **pickup** on a nearby live spawn, **move_item** with ``ruck``, ``slot`` or ``belt``, and **drop** to return a placed item to its level. **transfer_to** requires distinct keys and shared settings. Placed items also require the same layer. Quest items cannot be transferred or dropped. Connect **load_changed** or query **can_walk** in your controller. Players can pick up excess weight. NPCs reject overweight transfers.
#. **reload_weapon**, **unload_weapon** and **spend_round** account for loaded rounds and partial boxes. Each magazine holds one cartridge type. Firing cadence, projectile hits, attachment bonuses and upgrade effects are outside this component.
#. Assign **GammaActorCondition** for immediate and timed consumable effects. **use_item** consumes one portion on success. Boosters of the same type replace each other. Disable **Automatic** and call **advance** in seconds for an external clock. Modifiers affect health, power, radiation, bleeding, satiety and carrying capacity. Other booster values are exposed for graph consumers.
#. Save the binary Variant returned by **capture_state** for each component. Restore the matching graph and spawn layer before inventories and conditions. **restore_state** rejects incompatible ownership and invalid ammunition counts. These records use GRE serialization. Original xrGame saves require a separate importer.

First-person movement on Jolt
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#. Place **GammaPlayer3D** at the feet with unit scale, upright, under **GammaWorld3D**. The node creates a capsule and uses **Camera** or creates its own. Point the world's **Observer Path** at the player if it drives streaming.
#. Assign **Inventory** and its **Actor Condition**. The controller uses the actor section from the inventory settings for dimensions, camera offset, acceleration, jump speed, movement coefficients and fatigue. **Walk Speed** is a GRE setting in metres per second. Disable **Metabolism** to supply your own stamina and hunger model. Existing weight and condition limits still apply.
#. For streamed terrain assign **Level** with **Level Collision** enabled or an existing **Collision Window**. Include the terrain layer in the collision mask. Motion waits for coverage. For fixed GRE geometry leave both references empty.
#. Enable **Capture Mouse** for mouse look on startup. Use WASD, Shift to walk, X to sprint forward, Ctrl to crouch, Ctrl with Shift to crouch lower and Space to jump. F traces from the camera using **Interaction Mask**. Include both objects and walls. A reachable item from the same spawn layer goes into the inventory. Other hits emit **used_object**.
#. Choose the **Gamma Player** graph in the Inspector to set walk speed and step height. A value of -1 preserves the property. For custom controls disable **Local Input** and call **drive**, **look** and **request_use**. Positive Y moves forward. Send zero axes to stop. **jumped**, **landed**, **stance_changed** and **waiting_for_collision** can drive other graphs.

**Push Mass** controls impulses on rigid objects. The actor's **ph_mass** overrides it on profile load. The collision speed is measured along the surface normal relative to the other body. **Damage Scale** at zero disables impact damage while retaining contact signals. Use **immunity_section** to override the actor's difficulty profile. Graphs can listen to **impact** or call **apply_impact** with speed in metres per second. Do not feed the signal back to that method or the hit will be counted twice.

With an actor condition assigned, a strike above the configured threshold reduces health and stamina. The outfit and helmet in slots 6 and 11 absorb damage according to their current condition and receive wear according to their own strike immunity. Timed protection applies after armour. An impact does not cause bleeding.

Swimming, ladders and weapon animations require additional gameplay logic. Use one player per controlled collision window.

Weapons and projectile contacts
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#. Add **GammaWeapon** under **GammaPlayer3D** inside **GammaWorld3D**. It can use the player's inventory, body and camera automatically. For another character assign **Inventory**, **Shooter** and **Aim**. Orient the aim node along local negative Z. Optionally supply a **Muzzle**. Include the layers for terrain, props and targets in **Collision Mask**.
#. Place a magazine weapon in an inventory slot and supply compatible ammunition. Select **Gamma Weapon** in the Inspector to set the slot and firing mode. Mode 0 uses the last mode in the weapon section, 1 selects single fire, -1 selects automatic fire when supported. Set **Reload Seconds** or call **finish_reload** at the magazine insertion event. **cancel_reload** keeps both counts intact.
#. Enable **Local Input** for the current camera. Left mouse fires, R reloads, 2 and 3 select slots 1 and 2, V changes mode. For a graph, send both press and release through **trigger** and use **request_reload**. **discharged** emits the item, salvo ID, projectile count and origin. Handle **misfired** or **empty** separately. A reload clears a jam.
#. The world owns the projectile queue. **projectile_hit** reports the salvo, pellet, shooter ID and key, position, velocity, distance, collider, face and material when known. A body or its ancestor can handle **gamma_projectile_hit** and return health lost. **projectile_expired** reports range, loss of speed or missing region coverage. Graphs can also call **launch_round** with world-space velocities and a profile containing a positive range. The queue accepts up to 4096 active projectiles and up to 64 per salvo. A rejected salvo returns zero.
#. To identify a hit bone, add **gamma_bone** metadata to its collision shape. With only a capsule the player estimates a body zone from height. Slots 6 and 11 use local armour and condition. **GammaLifeRoutes3D** keeps wound state for routed actors and emits **actor_wounded** and **actor_died**. Its save contains injuries. In-flight projectiles are transient.

On Windows the standalone X-Ray terrain reader can query static faces outside its current Jolt window using the existing level index. A distant face has **source_face** set and **face** equal to -1. Enable **Jolt Physics 3D / Queries / Enable Ray Cast Face Index** for material data from near meshes. Unloaded dynamic objects cannot be hit. The current model stops on first contact. It does not simulate wall penetration, ricochets, animated weapon models or explosive rounds.

Skeletal models and motion banks
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

#. Add **GammaSkeletalModel3D** to a scene. On Windows set **Archive Root** to the local installation and **Visual** to a mesh path. For loose sources select **Model File** in the project. Keep the original meshes and textures directories. **Load model** creates a preview. The original files stay external.
#. Select **Motion Bank**, starting at zero, and enter a clip name in **Initial Clip**. Use **Load animation** to add a clip. The preview uses ordinary **Skeleton3D**, **MeshInstance3D**, **Skin** and **AnimationPlayer** nodes. The first request indexes the selected OMF file. Only selected clips are decoded. **release_bank** discards the packed source for that bank while retaining decoded animations.
#. Use the Inspector's save-model action to create an editable binary scene in your project. The packed root contains the model and the clips loaded so far. **Clear preview** removes the generated instance. Packaging game content is a separate author decision.
#. The **Gamma Animation** graph plays a named clip and bank on **model_ready**. Call **available_clips**, **select_clip** or **play_motion** to switch motion from other graphs. **load_section** resolves an inventory visual or the first-person variant with a shared database and settings.
#. On **GammaWeapon** assign **Model**, **Motion Bank**, **Idle Clip**, **Shot Clip** and **Reload Clip**. Set **Reload Fraction** between 0 and 1 to commit ammunition at that position in the clip. Pausing or changing the playback speed affects the transfer. The default -1 retains the timer.
#. For D3D12, load the model before rebuilding **GammaR4Geometry3D** and include it under **Source**. Meshes are uploaded once. The renderer reads the animated pose each frame. Rebuild after changing topology, materials or bindings.

The importer supports OGF v4 skeletons, up to four bone influences, local rest transforms, joint metadata, DDS albedo and OMF motion tables v3/v4. The highest detail sliding window is selected. Full material reconstruction, layered animation and automatic distance LOD remain incomplete.

Assign a saved scene to **Packed Model** or call **load_packed**. This source takes priority over loose files and archives. Only clips included at save time are available. Each instance owns its animation playback settings. Stop physics before saving.

For a physical fall use Jolt Physics and a model at unit scale. Choose **Ragdoll Layer** and **Ragdoll Mask** for the scene. Assign **Death Source** to a **GammaActorCondition** before entering the tree to start on death, or enable **set_ragdoll** in Gamma Animation and choose a world velocity in metres per second. The current pose becomes the starting pose. The direct parent character's collision layer is temporarily cleared when **Replace Character Layer** is enabled.

Use **bone_body**, **bone_joint** and **push_bone** with OGF bone names. Rigid sections share a body and preserve separate hit shapes. Shapes marked **sfNoPhysics** are skipped. **set_ragdoll(false)** restores the previous local pose and playback state. Listen to **ragdoll_changed** for explicit mode changes. The solver uses hard limits. Source spring response, joint fracture and blending back into a get-up motion are still pending.

For a shared frame, assign **Game World** on **GammaR4Geometry3D** and enable **Native Characters** on **GammaR4World**. The game camera selects animated meshes from both GRE and xrGame. In Gamma Optics, **configure_native_characters** controls distance (10–400 m) and ray visibility. Tracing also requires an active DXR path and shares a 24 m, 65,536 triangle budget. **native_skins** counts bone matrices per submitted surface. The standalone path uses a 120 m limit.

Rendering GRE objects in a game level
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Set **Game World** on **GammaR4Geometry3D** to the **GammaR4World** of the same viewport. Enable **Native Level** on that world and select a source subtree. The game supplies camera, weather, exposure and ray settings. The layer uses the level's D3D12 color and depth targets. All submitted meshes follow rigid transforms, including edits from a graph. **Trace Characters** controls character skins independently.

A successful ``rebuild()`` queues a submission. Wait for **started** before relying on its presence in the frame. Only then does GRE clear the original draw layers. The masks return on fallback, world shutdown or ``stop()``. The latter detaches the geometry while the game keeps running. Only one submission can own a world. A replacement uploads just the new set. Level buffers stay resident. The graphics queue retains earlier sets until their frames finish. Building a large replacement still takes work on the main thread. Use transforms and visibility for movement. Keep the world's transform rigid. This feature adds rendering only. Use physics bodies for collision.

For a level with version 3 ``level.details``, set **Ground Cover Distance** on **GammaR4World** or a standalone **GammaR4Geometry3D**. The default distance is 36 m. In a shared frame the world owns this setting. Graphs can call **configure_ground_cover** with 0 to 56 metres. Zero stops drawing and keeps the loaded field. Out-of-range values return false and leave the previous setting intact. After the next frame read **ground_cover_instances** and **ground_cover_draws**.

The renderer batches plants by model and reconstructs placement from the density grid and terrain triangles. Provide the model textures, usually ``build_details.dds``. Placement may differ from the original R4. Plants grow on terrain only. They have no colliders and are excluded from ray acceleration structures.

The standalone frame uses only D3D12 and nine Shader Model 6 programs. Build it with the Windows SDK including DXC. The compiler dependency check rejects D3D11 headers in the two native graphics units. Switching between SDR and HDR replaces the output surface and resets temporal history while retaining geometry and ray acceleration structures. The full game loader still needs D3D11.

Presentation in the Windows editor
----------------------------------

On D3D12, **Native Level** starts enabled for new worlds. With one main camera and a shared queue, the game submits the world before the legacy device frame begins. Sector selection and spatial light updates still run. Use GRE controls for the HUD. Legacy render callbacks, including the old UI and bullet tracer drawing, do not run on this path. Turn **Native Level** off to restore them.

With a shared D3D12 queue, a supported level and one main camera, the native frame also runs during level precache. GRE provides the initial profile before gameplay scripts become available. The loading screen hides the rotating warm-up camera. A game pause can keep the native path if the original menu and post-processing UI are inactive. Use **configure_native_frame** or **Gamma Optics** before loading to choose the path. Settings are transmitted directly through **GammaR4Runtime**. The **horizon_applied** signal confirms a rendered revision. Lua scripts can still use **gre_horizon**.

When loading a single supported level on the shared queue, GRE reads the sector graph immediately. It defers the compatibility vertex and index buffers, static visuals, detail manager and fog volumes. Material names stay available to individual objects. The first switch to compatibility builds the hierarchy synchronously and may cause a hitch. It remains available until level unload. Multi-map atlas mounts, terrain cuts and custom room portals still use the original load order.

For skinned models loaded on this path, GRE retains CPU geometry for hit detection and skeleton animation. The first switch to compatibility restores pending shader bindings with the original skinning mode. Each visible part then creates its legacy vertex and index buffers on first use. Instances of the same registered part can share the buffers. Models already loaded before the level keep their resources.

With a shared D3D12 queue, R4 frame parameters are available at startup. **CRenderTarget** creates its GPU resources on the first request for legacy rendering. This can be a switch to compatibility mode, legacy menus, an item preview, a secondary view or use of the screenshot buffer. The resources include the G-buffer, shadow maps, shared frame surfaces, post-processing shaders and textures for SMAA, blur, depth of field, sun shafts, bloom and SSFX. Once allocated, the resources stay available until the owner is recreated or destroyed. Horizon uses its own D3D12 resources. Embedded R4 defers the main and scope color and depth buffers until a compatibility request. The compatibility device is still created at startup.

With a shared queue, save thumbnails use the last D3D12 frame. For an HDR display, the renderer converts linear color to SDR for the thumbnail. The BC1 DDS uses **gamesave_screenshot_size** from 1 to 2048 pixels. Readback is synchronous and may stall the game while saving. If no frame is ready and no legacy buffer exists, the renderer skips the request and logs the reason.

GRE synchronizes native frames on the D3D12 queue. R4 creates legacy event queries on the first compatibility world pass for the main view. With legacy fluid simulation enabled, R4 creates its simulation grid when loading the first volume from a version 3 **level.fog_vol** file. Horizon volumetric lighting operates independently of this grid.

In Native Level mode the engine defers the legacy R4 texture batch alongside geometry. An individual texture can still load on first use. On the first switch to compatibility rendering the remaining batch runs before geometry restoration. This switch can cause a hitch. Unloading the level without switching cancels the pending batch.

GRE draws the project interface in the embedded game. Legacy ImGui calls retain a CPU context and font atlas. Embedded R4 skips the ImGui font upload to the GPU, the D3D11 draw calls for those windows and their device reset handling. The old ImGui debug windows are hidden in GRE. Game menus can still use the compatibility renderer.

The original device setup, resource loader, menu and secondary viewport still require the compatibility renderer. When available, D3D11On12 submits these passes on the GRE queue. GRE alone presents the viewport. With no shared queue the embedded compatibility renderer uses an offscreen D3D11 target. Standalone X-Ray retains its swap chain. The editor, player and R4 module have no direct D3D11 import, but starting xrGame still loads the D3D11 runtime dynamically. The log records whether the native queue was accepted.

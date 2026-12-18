A-Life and behavior graphs
==========================

A patrol rule from scene to engine
----------------------------------

#. Open the patrol example from :doc:`start`. Add a GammaPatrolArea inside the scene root. Keep its rotation and scale unchanged and edit Size M to resize it.
#. Set Area ID to ``marsh`` or another unique name. Start with a lowercase ASCII letter. The remaining characters may be lowercase letters, numbers or underscores. The limit is 32 characters per ID and 64 areas per graph.
#. Set Speed Percent between 10 and 250. Connected toggles participation. To follow terrain boundaries, select a Terrain3D or GammaTerrainStream source and set Region. Press **По границам региона** to copy its horizontal bounds. Height stays editable. Repeat the operation after a region resize.
#. Export with **Экспорт правил патруля**. The compiler writes GRBP1 in millimetres with the Z axis reversed. The lower bound is inclusive and the upper bound is exclusive.

Visual behavior
---------------

In LimboAI create a sequence. First run **BTGammaPatrol**, then **BTGammaInPatrolArea**. The action uses Survey as its reference frame or the scene root when Survey is absent. It sets ``patrol_speed_percent`` and ``patrol_area_id``. The condition checks the winning ID. Leave Area ID empty to accept any active area. Put the desired action after the condition.

The lowest percentage wins. Equal speeds use alphabetical ID order. Outside all areas the speed is 100, the ID is empty and the condition fails. The movement controller must apply the percentage. The example changes the blackboard only. Reinitialize the task after changing the graph.

Native sampling
---------------

.. code-block:: gdscript

   var graph = ClassDB.instantiate("GammaPatrolGraph")
   if graph.compile_rules(FileAccess.get_file_as_string("res://patrol.grbp")):
       var result = graph.sample(PackedVector3Array([Vector3.ZERO]))
       if result.size() == 2:
           var speed_percent = result[0]
           var rule_index = result[1]

Pass local Godot positions. The native code handles the Z conversion. Results are byte pairs. The second byte is the one-based index of the connected rule, or zero outside. The 4,096-position limit is a batch size. It makes no claim about the number of simulated NPCs.

Background patrols
------------------

Add GammaDistrictPatrol and draw its Path3D curve. Set Gates M to increasing distances inside the route. Closed blocks the selected gates in both directions. Set Survey to the root containing GammaPatrolArea nodes. Call initialize after editing the curve or rules to start a new simulation.

GammaDistrictSimulation uses the GammaDistrict code from xrGame. It moves 24 residents with stable IDs. Assign an Actor Scene with a Node3D root for nearby proxies. Radius and Retention control their lifetime. An optional Atlas also requires an active collision window. Movement continues without a proxy. Store simulation.snapshot() and pass those bytes to simulation.restore() after initializing the same route and rules. Restoration validates the version, route, rules and checksum.

This simulation covers patrol movement. Inventories, quests and the full xrGame NPC handover are separate systems.

Blueprints in GRE
-----------------

The **Блюпринты** workspace opens Orchestrator. Visual OScript graphs use ``.torch`` files and can coexist with GDScript and game Lua. General graphs need no game data. For the Gamma R4 template, prepare a local session as described in :doc:`runtime`.

#. Add a **GammaR4World** with a **GammaR4Spawn** child named ``Supply``. Disable Auto Spawn. To test on Zaton, set Level Name to ``zaton``, Section to ``bandage`` and local position to (256.24, 20.01, -550.824).
#. Add a plain **Node** as a sibling of Supply. Attach a script, select **OScript** and the **Gamma R4** template, then save it. GammaR4World already has its own controller script.
#. Double-click the graph file. Edit Sun Factor and Fog Factor on Set Sun And Fog. Save and press F6.
#. After world_ready the graph changes lighting and fog, calls spawn, waits for spawned and passes the returned item ID to inspect_alife. The alife_resolved signal delivers the token, ID, section, position, online state, graph vertex, level cell and parent. Handle alife_failed and failed in your own error branches. The example stops advancing if the marker fails.

Drag a scene node into the graph and pull a connection from its output to access exposed properties, methods and signals. change_weather accepts a GammaEnvironmentPreset. set_weather_value changes an integer field on a private copy. Try Mist with a value of 60. A true result indicates a valid profile change. The active renderer determines which fields affect the image. Match query_alife responses by token. Trusted graphs can also use execute_lua and reply.

The Win64 GRE build pins a development revision of Orchestrator 2.6 with local changes. Automatic updates are disabled and diagnostic printing goes to the log. Internal C++ functions require engine bindings. Standalone game exports with OScript remain unverified.

Create a graph from the inspector
----------------------------------

Select a local scene node and use its template button. Pick a new ``.torch`` path inside the project. GRE adds and wires the dependencies and opens the graph. Save the scene. Undo and redo affect the entire group. Undo keeps the graph file on disk. Existing projects require updated gamma_core and orchestrator directories.

* **GammaEnvironment → Блюпринт погоды**. Gamma Atmosphere transitions to heavy rain over 2.5 seconds. After transition_finished it changes wind and leaves.
* **GammaEnvironment → Блюпринт блокпоста**. Gamma Outpost starts the outpost objective. Match the Trigger collision mask to the player layer. The first matching body completes the objective, opens the first patrol gate, changes rainfall and increments supplies once. Use gate_changed to animate a physical door.
* **GammaR4World → Блюпринт блокпоста**. Prepare local data as described in :doc:`runtime`. Walk forward from the initial position on Zaton. PlayerLink mirrors the player with a passive GRE body on layer 20 with collision mask 0. Reserve this layer for interactions. Adjust Trigger if you change layers. The body is disabled when the object goes offline. Size zones for the snapshot rate and travel speed.
* **GammaR4World → Блюпринт встречи**. Gamma Stalker places a stalker, waits for activation, increases goodwill by 10 and adds 17 to the wallet after the NPC reply. Keep the Gameplay node dedicated to this sequence. Match tokens when using concurrent commands. Move the marker onto a navigation cell and change Level Name for other levels.
* **GammaR4World → Блюпринт предмета** creates Gamma R4 and its Supply marker as described above.

Actions and events
------------------

* Set World on GammaR4Gameplay or parent it to GammaR4World. Commands include request_player_status, check_item, give_item, change_money, request_time, advance_time, set_time_factor, inspect_stalker and change_stalker_goodwill. The request token returns immediately. Listen for player_status, item_checked, item_given, wallet_changed, time_received, npc_received or command_failed. Zero indicates immediate rejection. Granting items supports consumables and ammunition. Clock commands affect game time. Use configure_clock for the visual cycle.
* GammaR4World exposes nearby_objects, nearest_object and active_object_position. Search matches section patterns on active objects. is_looking_at tests angle and distance only. Check occlusion separately.
* GammaDistrictPatrol uses gate indices 0 and 1. Use set_gate_locked, change_patrol_speed, follow_observer, resident_ids, resident_position, resident_region and resident_crossed. Positions use scene coordinates. The observer and radius affect visible representatives.
* GammaTerrainStream supports configure_streaming, follow_observer, cell_at and is_region_ready. GammaXRayAtlas provides regions_at, mounted_regions and has_region_collision. GammaXRayCollision reports material and sector by face index in the current window. GammaHorizonWorld allows starting or stopping a view, assigning the ground observer and waiting for view_started.

Checkpoints
-----------

GammaProgress stores flags, counters and objectives. Choose a unique ASCII identifier for Campaign. Use start_objective followed by advance_objective or fail_objective. The objective_state values are 0 for missing, 1 for active, 2 for complete and 3 for failed. Repeat completion is rejected.

Use save_checkpoint and load_checkpoint with slots 0–99 under user://. Assign Patrol to include the district simulation snapshot and closed gates. Incompatible routes and damaged data produce checkpoint_failed. Refresh the UI on checkpoint_loaded. Loading does not replay completion rewards. Player position, wallet, inventory, full X-Ray simulation and suspended graph execution remain outside these slots.

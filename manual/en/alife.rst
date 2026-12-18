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

* Set World on GammaR4Gameplay or parent it to GammaR4World. Commands include request_player_status, check_item, give_item, change_money, request_time, advance_time, set_time_factor, inspect_stalker and change_stalker_goodwill. The request token returns immediately. Listen for player_status, item_checked, item_given, wallet_changed, time_received, npc_received or command_failed. Zero indicates immediate rejection. Granting items supports consumables, ammunition and the firearms listed in r4_items.gd. Clock commands affect game time. Use configure_clock for the visual cycle.
* GammaR4World exposes nearby_objects, nearest_object and active_object_position. Search matches section patterns on active objects. is_looking_at tests angle and distance only. Check occlusion separately.
* GammaDistrictPatrol uses gate indices 0 and 1. Use set_gate_locked, change_patrol_speed, follow_observer, resident_ids, resident_position, resident_region and resident_crossed. Positions use scene coordinates. The observer and radius affect visible representatives.
* GammaTerrainStream supports configure_streaming, follow_observer, cell_at and is_region_ready. GammaXRayAtlas provides regions_at, mounted_regions and has_region_collision. GammaXRayCollision reports material and sector by face index in the current window. GammaHorizonWorld allows starting or stopping a view, assigning the ground observer and waiting for view_started.

Checkpoints
-----------

GammaProgress stores flags, counters and objectives. Choose a unique ASCII identifier for Campaign. Use start_objective followed by advance_objective or fail_objective. The objective_state values are 0 for missing, 1 for active, 2 for complete and 3 for failed. Repeat completion is rejected.

Use save_checkpoint and load_checkpoint with slots 0–99 under user://. Assign Patrol to include the district simulation snapshot and closed gates. Incompatible routes and damaged data produce checkpoint_failed. Refresh the UI on checkpoint_loaded. Loading does not replay completion rewards. Player position, wallet, inventory, full X-Ray simulation and suspended graph execution remain outside these slots.

Dialogue and gameplay actions
------------------------------

Select **GammaR4World → Блюпринт диалога…**, create a new graph file and save the scene. On Zaton the Gamma Dialogue template spawns a stalker, waits for activated and offers a medkit. Edit the speaker, line and up to nine choices in the inspector. Move Stalker and change Level Name for other levels.

Use the mouse, keys 1–9 or keyboard focus. Escape cancels when enabled. The selected signal carries a zero-based index and speaker ID. The first two choices also emit accepted and declined. The example links accepted to give_item. For branches connect selected to another ask call. A standalone ask uses speaker ID −1. Closing restores the prior input mode. Simulation continues while the panel is open.

Drag GammaR4Gameplay from the scene tree into a graph and select a member call. Connect signals before sending commands and match responses by token.

* **Inventory.** request_inventory returns up to 16 entries starting at the requested index. Use ID 0 for the player. inspect_item reports owner, price, mass, condition and quest status. set_item_condition accepts 0 to 1.
* **Trade.** trade_item takes the stalker ID, item ID, direction and price. Set buy_from_npc to buy from the stalker. Range is 5 m. Use price 0 for gifts. trade_submitted acknowledges submission. Balances update immediately while ownership travels through server events. Wait for trade_completed with the matching token. GRE checks ownership on the A-Life server and blocks another trade for that item and paired saves while pending. On command_failed check owner_id via inspect_item before retrying. A disconnected session has no automatic rollback.
* **Weapons.** After equip_player_slot wait for the desired ID and idle state 0 through inspect_active_weapon. Check ready_to_fire before shooting. Use fire_once, reload_weapon and next_fire_mode. weapon_command acknowledges dispatch to the actor. Check results with request_weapon. A chambered round can bring the total one above nominal capacity. Use set_magazine for scripted ammunition changes.
* **Physics.** trace_segment takes GRE endpoints, a static-only flag and a flag to ignore the player. trace_aim uses the R4 camera. Maximum length in R4 space is 5 km. trace_result includes the point, distance, object and element. Static hits have ID −1 and a triangle index. A miss has hit set to false. submit_hit sends a game hit event. change_health adjusts health directly.
* **A-Life.** configure_stalker controls talk, trade and vision. set_stalker_faction switches community. Call faction_goodwill with zero delta to read standing with the player. set_simulation_policy permits online and offline transitions for an unattached object. Query actual status through query_alife. X-Ray story logic can change NPC settings.

Paired world saves
------------------

The R4 outpost template creates a GammaR4Save named WorldSave. For manual setup assign World and Progress. Use a unique Campaign name. Call save_world or load_world with slot 0–99. Wait for world_saved, world_loaded or operation_failed. Avoid changing objectives or starting another save while busy.

GRE alternates two native X-Ray files per slot and stores the reference, checksum and Progress snapshot under user://. Move both parts together. The Zaton check covers same-session and new-process restore, wallet changes, objective state and rejection of mismatched checksums. Load paired slots through WorldSave. To resume a conversation or custom graph, store the branch in Progress and restore it on world_loaded. Arbitrary GRE nodes, execution stacks and suspended graphs are outside the snapshot.

Stalkers outside the active area
---------------------------------

Call inspect_server_stalker with an AI_STL_S server ID. The server_stalker signal reports online and alive flags, community, rank, assigned smart terrain, travel speeds and total goodwill towards the player. A terrain ID of −1 means no assignment.

For an offline edit, use set_simulation_policy with allow_online off and allow_offline on. Wait for online = false in server_stalker. Use set_stalker_travel for map and in-level travel speeds, then set_stalker_standing for rank and total goodwill. Enable online switching and wait for object_entered before interacting with the client object. Set both permissions to true to restore automatic A-Life switching.

inspect_stalker reports personal goodwill. The total includes faction effects. A +5 contribution and a total of 65 can yield a personal value of 60. Use inspect_faction_relation to read standing from the first faction towards the second. set_faction_relation changes it for the simulation. Store the previous value for temporary effects.

Resuming at startup
-------------------

Set Resume Slot on one WorldSave to a number from 0 through 99. The default −1 disables automatic loading. An absent file starts a fresh world. With a file present, GRE defers input and initial scene events until restore completes. A damaged pair raises resume_failed and closes the session.

Connect initial objectives and rewards to world_ready. Connect continuation logic to world_restored on GammaR4World. Handle world_loaded on WorldSave for an in-session load. Resuming skips startup Lua and world_ready. GammaR4Spawn uses the relative scene path and section to restore its saved ID and emits restored. Renaming the marker or its parent breaks the association. Check the section before sending commands because IDs can be reused after an actor disappears.

A-Life squads
-------------

On GammaR4World click **Блюпринт отряда…** and save the .torch file and scene. Gamma Rangers waits for world_ready, calls deploy on Rangers and sets a friendly stance after deployed. Leave Auto Deploy off when a graph handles creation. Turn it on for a standalone GammaR4Squad.

* Section identifies a free ``simulation_`` section with class ON_OFF_S, a faction and npc_random. Story sections with story_id or target_smart are excluded. Start Terrain selects the starting smart terrain. The Zaton example uses zat_sim_14.
* Waypoints accepts up to 24 terrain names. The example uses zat_sim_12 and zat_sim_13. Loop Route requires two or more points. Call order_move for a destination, order_route for a patrol and return_to_simulation to hand control back to A-Life. Names are checked before updating orders.
* In status, route_target is the requested destination and assigned_target is the simulation decision. Priority actions can delay execution. The reach_target action means travelling. Use roster_changed and members to track membership. Set Poll Seconds to 0 for manual inspection through inspect_squad.
* set_relation_to_player accepts friend, neutral or enemy and applies to current members. The graph owns the group it created. Keep the node path and Section stable across saves. After world_loaded wait for rebound. A mismatched section or a group with no member in common raises disbanded. There is no automatic respawn.

Encounter memory
----------------

Set Progress, a persistent Character Key and Topic on GammaDialogue. The dialogue template wires these fields. Follow Up contains the next line for each previous answer index. Trust Changes specifies per-choice adjustments. Cancelling records no meeting. Use show_for on the next interaction to select the remembered line.

For custom events call remember_encounter on GammaProgress. Read the number of meetings, last answer and trust score through encounter_count, last_choice and trust_score. Trust ranges from −1000 to 1000. forget_encounter clears a single topic. Up to 1024 character/topic pairs fit within the slot size limit. Use persistent character keys because network IDs can be reused. The designer decides how trust affects behaviour. To change A-Life goodwill, call GammaR4Gameplay explicitly.

Character bindings
------------------

Use Source on GammaR4Object to select an identity source. Network ID uses
Object ID, with 0 reserved for the player. In Spawn marker mode, assign
GammaR4Spawn to Marker. In Squad commander mode, assign GammaR4Squad to
Squad. Both nodes must refer to the same GammaR4World. The encounter and
dialogue templates create StalkerLink. The squad template creates
CommanderLink. Attach a 3D node to a link or read its position in a graph.

Use follow_spawn or follow_commander to switch targets and track to return
to a numeric ID. tracked_id returns the current ID or −1 while waiting.
Listen to target_changed for ID changes, online_changed for local presence
and server_updated for a server response. When the target becomes
unavailable its trigger is disabled. The last position can be stale.

During load, GRE waits for A-Life squad bindings before sending world_loaded.
Up to four squads are restored at a time. Commander changes are reflected
on the next roster update. A spawn marker checks the section. That check
cannot distinguish a replacement of the same section reusing the same ID.

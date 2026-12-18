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
   * - R4 and the modification
     - The original game world, full A-Life simulation, scripted quests, X-Ray object system and R4 gameplay run separately.

Native API
----------

**GammaWorldRuntime** owns the camera session or a ground reader. Use GammaHorizonWorld for scene integration. The low-level start call takes a profile directory, an optional geometry file, a height file and a packed camera pose. exchange returns a completed RGBA8 frame or an empty array while waiting. exchange_layers returns paired RGBA8 and R32F buffers and the active depth dimensions. stop joins the rendering worker. open_ground and ground_window work independently of drawing.

**GammaXRayLevel** opens a local level.cform. open returns the source triangle count, or zero for an invalid level. open_memory retains the source byte array for the lifetime of the reader. window takes a Vector2i cell and returns vertices and per-face flags. See :doc:`world`.

**GammaPatrolGraph** provides compile_rules and sample. The latter accepts at most 4,096 positions. See :doc:`alife`.

Build boundaries
----------------

The Windows development build keeps the upstream OpenGL and Vulkan paths. Horizon selects D3D11 or D3D12 independently. Upstream export templates do not contain the GRE classes. The current package targets editing and local scene playback. See :doc:`build` before following upstream platform and export instructions.

World streaming
===============

Choose a data path
------------------

* **GammaTerrainStream** reads saved Terrain3D regions while a Godot scene runs.
* **GammaHorizonWorld** streams compiled GRH height pages and GRM geometry in the native renderer.
* **GammaXRayCollision** reads original static collision geometry from a local uncompressed X-Ray level file.

Only enable one ground collider for a given surface. Coordinates are in metres. GRE reflects the Z axis when crossing between Godot and Horizon or X-Ray.

Save and stream Terrain3D regions
---------------------------------

#. Save an authoring scene with Terrain3D. Save Terrain3DAssets and Terrain3DMaterial as external resources.
#. In a separate gameplay scene, create GammaTerrainStream at the origin with unit scale. Click **Настроить по региону Terrain3D…** and pick a file such as ``terrain3d-01_02.res``. Assign Assets, Material and Target. An empty target uses the active camera.
#. Radius keeps nearby rings around the target. Lookahead adds cells along travel. Max Regions limits the resident set. A complete ring of radius one needs nine slots before prefetch. Batch Size controls how many files one worker reads at once.
#. Map Budget counts 12 bytes per sample of the three base maps. Allow extra memory for mipmaps, staging, meshes and GPU allocations. Connect region_loaded, region_unloaded and region_failed for related game logic.

The loader discards stale reads after turns. It owns a temporary Terrain3D with no save directory. Edits during play require a separate persistence system. Loaded source maps in the authoring scene are independent.

Bake a native world
-------------------

Assign Terrain Source on GammaHorizonWorld. Align X and Z to 2 m and keep axes unrotated. Select **Собрать рельеф Terrain3D…** in the standard viewport. Rebuild to the same filename to reuse validated pages. A change still requires an input snapshot and a complete output write.

GRH3 covers 16,384 m per side at a finest spacing of 2 m. Input spacing may be 0.25, 0.5, 1 or 2 m. The renderer streams paint masks alongside height pages. Up to 32 albedo layers use a shared 128 × 128 palette. Material normals, holes and automatic slope painting are not carried over.

Include Instances creates a companion GRM3 using shared meshes and 256 m groups. Save both files. An explicit Geometry path overrides the generated file. Use uniform scale, Y rotation, standard triangle materials and at most 65,536 placements. The current exporter takes the first mesh LOD. It accepts cutout albedo up to 512 × 512.

Terrain Collision streams a 3 × 3 window of 64 m pages. Set Collision Target or use the active camera. Wait for ground_ready and the next physics tick before spawning a body. The collision layer is independent of the rendering option.

Use a local X-Ray level
-----------------------

Add GammaXRayCollision, set Level File to a local ``level.cform`` version 4 and set Target to the player. Place the body at the region offset in Godot coordinates. The worker maps the file read-only, validates indices and builds a spatial index once. The physics server receives a 3 × 3 window of 32 m cells. Triangles crossing cell boundaries are deduplicated. The index stays in memory while the node is active.

After window_changed, the attributes array holds face flags. The low 14 bits are the material ID and the upper 16 bits are the sector. The current collider does not implement X-Ray surface responses. This path supplies no visual geometry or game data.

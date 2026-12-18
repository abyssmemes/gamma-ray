Quick start
===========

Open the editor
---------------

#. Extract **GRE-win64.zip** into a writable directory on Windows x64. Keep the Engine directory next to **Gamma Ray Editor.exe**.
#. Launch **Gamma Ray Editor.exe**. GRE creates a working copy in ``Projects/Workspace`` on the first run. The editor, its dependencies and the native renderer are bundled. No Godot installation is required.
#. Use **Project → Tools → Новый проект Gamma Ray…** to create a separate project in an empty folder. Choose **Открыть проект Gamma Ray…** to open its ``project.godot``. These custom menu commands currently have Russian labels.

Create a first scene
--------------------

#. Select **3D Scene**, save it as ``world.tscn``, and add a :doc:`/classes/class_camera3d` and a :doc:`/classes/class_meshinstance3d`. Assign a BoxMesh. Place the camera at (0, 0, 4) looking down its local −Z axis.
#. Press **Окружение** in the 3D toolbar. Select a weather preset in the inspector and press **Применить**.
#. Run the current scene with **F6**. This example uses the built-in Godot viewport. For a packaged world follow :doc:`world` and :doc:`render`.

Projects and examples
---------------------

Copy the **examples** folder from Gamma-Ray-Examples.zip next to your project's descriptor. Open ``examples/atmosphere/drizzle.tscn`` for lighting or ``examples/patrol/patrol.tscn`` for a behavior tree. The separate modification project uses local game assets and is outside the portable kit.

Keep a backup of Projects. The clean template in Engine/Template is copied once. A new editor build does not automatically migrate a project's scripts. Install a new distribution alongside the old one and test a copy of the project first.

**Next** · :doc:`runtime` · :doc:`/getting_started/step_by_step/nodes_and_scenes`

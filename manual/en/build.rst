Building the fork
=================

Build from the source checkout
------------------------------

On Windows x64 install Git, PowerShell 7, Node.js and Visual Studio 2022 with C++ tools and Windows SDK. Run the following in the repository root.

.. code-block:: powershell

   ./tools/build-gre.ps1 -Jobs 6
   ./tools/godot.ps1 -Sdk
   ./tools/package-godot-sdk.ps1

The first command checks out Godot 4.8-stable, reads the GRE branch from fork/gre-4.8.bundle and builds the native library and editor. The reconstructed fork is under .build/gre-source. Use -SourceOnly for a source checkout without compilation. The package is out/GRE-win64.zip. The optional examples are built separately.

The fork includes a C++ module at modules/gamma_ray. It links the static world library built by tools/build-gre-core.ps1. Windows MSVC handles the native runtime separately from Godot's exception-free translation units. The current profile is a development build. It disables ANGLE, AccessKit and Godot's D3D12 driver. The independent Horizon backend can still use D3D12.

Check a change
--------------

.. code-block:: powershell

   ./tools/check-terrain3d.ps1 -Render
   ./tools/check-godot-sdk.ps1 -Portable -Terrain
   ./tools/check-xray-levels.ps1 -Levels "F:/data/levels"

The last command expects local zaton, jupiter and pripyat directories containing level.cform. The modification viewport test uses additional local packages. The separate R4 build and export templates are outside this editor bundle.

Modification tools
------------------

Run ``./tools/godot.ps1 -World -Open`` in the prepared checkout. The modification workspace includes the Yanov route, patrol graph and local environment bridge. The stdio MCP service in tools/godot-mcp provides gamma_inspect, gamma_set_patrol_area, gamma_environment, gamma_set_environment and gamma_publish_environment. Read the current revision before writing changes. Offline edits may save immediately. The standalone GRE template does not ship these modification-specific tools.

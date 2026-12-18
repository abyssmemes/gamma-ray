#requires -Version 7.0
param([Parameter(Mandatory)][string]$Target)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$src="$root/.build/gre-orch-src"
$plugin="$src/project/addons/orchestrator"
$dll='orchestrator.windows.64.editor.dll'
if(!(Test-Path -LiteralPath "$plugin/$dll")){throw 'Run tools/build-gre-orchestrator.ps1 first'}
if(!(Test-Path -LiteralPath "$Target/project.godot")){throw 'Expected a GRE project'}
$dir=Join-Path $Target 'addons/orchestrator'
if((Test-Path -LiteralPath $dir) -and !(Test-Path -LiteralPath "$dir/.gre-managed")){
    throw "Preserving the existing third-party plugin at $dir"
}
$null=New-Item -ItemType Directory -Path $dir -Force
'GRE Orchestrator 2.6 / 33c6ed51d88e4cc5bdf309f216beac30093ab1f6'|Set-Content "$dir/.gre-managed" -Encoding ascii
Copy-Item -LiteralPath "$plugin/$dll","$src/LICENSE","$src/AUTHORS.md","$src/README.md","$root/fork/orchestrator-gre.diff" -Destination $dir -Force
foreach($name in 'editor','icons','scenes'){
    Copy-Item -LiteralPath "$plugin/$name" -Destination $dir -Recurse -Force
}
Copy-Item -LiteralPath "$src/extern/godot-cpp/LICENSE.md" -Destination "$dir/LICENSE-godot-cpp.md" -Force
$release='orchestrator.windows.64.release.dll'
$entry=''
if(Test-Path -LiteralPath "$plugin/$release"){
    Copy-Item -LiteralPath "$plugin/$release" -Destination $dir -Force
    $entry='windows.release.x86_64 = "res://addons/orchestrator/'+$release+'"'
}
@"
[configuration]
entry_symbol = "extension_library_init"
compatibility_minimum = "4.8"
reloadable = false

[libraries]
windows.debug.x86_64 = "res://addons/orchestrator/orchestrator.windows.64.editor.dll"
$entry
"@ | Set-Content -LiteralPath "$dir/orchestrator.gdextension" -Encoding ascii

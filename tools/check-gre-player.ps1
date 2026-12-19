#requires -Version 7.0
param([Parameter(Mandatory)][string]$Lab,[string]$Exe,[switch]$DXR,[switch]$NativeFrame)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!(Test-Path "$Lab/author.tscn")){throw 'Expected the isolated project produced by check-gre-blueprints.ps1'}
$folder="$root/.build/gre-player-"+[guid]::NewGuid().ToString('N').Substring(0,8)
$src="$folder/source"
$dest="$folder/release"
Write-Host $folder
$null=New-Item -ItemType Directory -Path "$src/addons",$dest -Force
Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$src/addons" -Recurse
Copy-Item -LiteralPath "$root/tools/godot-mcp/shared-frame-test.gd" -Destination $src
Copy-Item -LiteralPath "$root/sdk/branding" -Destination $src -Recurse
Copy-Item "$Lab/attempt_*.torch","$Lab/author.tscn" -Destination $src
# Exercise the exported visual nodes. Change only the isolated copy.
$variant=''
if($DXR -or $NativeFrame){
    $graph=@(Get-ChildItem -Path "$src/attempt_*_gamma_optics.torch")
    if($graph.Count -ne 1){throw 'Expected a single Gamma Optics graph'}
    $text=[IO.File]::ReadAllText($graph[0].FullName)
    $pins=@('dx12','shadows','mirrors','bounce','fog','two_bounces')
    if($NativeFrame){$pins+=@('enabled','request_hdr')}
    foreach($pin in $pins){
        $pattern='("pin_name":\s*&"'+$pin+'"[^{}]*?"dv":\s*)false'
        if([regex]::Matches($text,$pattern).Count -ne 1){throw "Missing disabled Gamma Optics pin $pin"}
        $text=$text -replace $pattern,'$1true'
    }
    [IO.File]::WriteAllText($graph[0].FullName,$text)
    $variant=if($NativeFrame){' dxr native'}else{' dxr'}
}
Copy-Item -LiteralPath "$root/tools/godot-mcp/step-test.gd","$root/tools/godot-mcp/step-test.torch","$root/tools/godot-mcp/impact-test.torch","$root/tools/godot-mcp/guide-test.torch","$root/tools/godot-mcp/cover-test.torch","$root/tools/godot-mcp/relocate-test.torch","$root/tools/godot-mcp/impulse-test.torch","$root/tools/godot-mcp/stance-test.torch","$root/tools/godot-mcp/floor-test.torch","$root/tools/godot-mcp/gravity-test.torch","$root/tools/godot-mcp/release-test.torch" -Destination $src
Copy-Item -LiteralPath "$root/tools/godot-mcp/blueprint-player-test.gd" -Destination "$src/player.gd"
@"
config_version=5
[physics]
3d/physics_engine="Jolt Physics"
jolt_physics_3d/queries/enable_ray_cast_face_index=true
[application]
config/name="GRE Player Lab"
run/main_scene="res://player.tscn"
[editor_plugins]
enabled=PackedStringArray("res://addons/gamma_core/plugin.cfg")
[rendering]
renderer/rendering_method="gl_compatibility"
"@|Set-Content "$src/project.godot" -Encoding utf8
& "$PSScriptRoot/install-godot-addons.ps1" -Target $src
& "$PSScriptRoot/install-gre-orchestrator.ps1" -Target $src
@"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://player.gd" id="1"]
[node name="Test" type="Node"]
script = ExtResource("1")
"@|Set-Content "$src/player.tscn" -Encoding utf8
@"
[preset.0]
name="GRE"
platform="Windows Desktop"
export_filter="all_resources"
include_filter="*.torch"
exclude_filter="addons/phantom_camera/examples/*"
export_path="../release/Launch.exe"
[preset.0.options]
binary_format/architecture="x86_64"
application/modify_resources=false
debug/export_console_wrapper=0
gamma_ray/include_r4=true
"@|Set-Content "$src/export_presets.cfg" -Encoding utf8
function Run-GrePlayerStep([string]$file,[string]$name,[string]$options,[string]$cwd){
    $log="$folder/$name.log"
    $mode=if($NativeFrame -and $name -eq 'run'){'--rendering-method forward_plus --rendering-driver d3d12 --resolution 1280x720'}else{'--headless'}
    $p=Start-Process -FilePath $file -PassThru -WindowStyle Hidden -WorkingDirectory $cwd -ArgumentList "$mode --audio-driver Dummy --log-file `"$log`" $options"
    if(!$p.WaitForExit(120000)){$p.Kill();throw "$name timeout"}
    if($p.ExitCode -or !(Test-Path $log) -or (Select-String -LiteralPath $log -Pattern 'ERROR:')){throw "Failed $name. See $log"}
}
Run-GrePlayerStep $Exe 'import' '--import' $src
Run-GrePlayerStep $Exe 'export' '--export-release GRE' $src
foreach($file in 'Launch.exe','Launch.pck','GammaXR/GammaXR.dll','orchestrator.windows.64.release.dll'){
    if(!(Test-Path "$dest/$file")){throw "Missing $file"}
}
if((Test-Path "$dest/GammaXR/local.txt") -or (Test-Path "$dest/orchestrator.windows.64.editor.dll")){throw 'Leaked local or editor files'}
Run-GrePlayerStep "$dest/Launch.exe" 'run' "--max-fps 60 -- `"$root/.build/gre-cop/fsgame.ltx`"$variant" $dest
if(!(Select-String -LiteralPath "$folder/run.log" -Pattern 'GRE PLAYER OK')){throw 'Graph did not finish'}
Get-Content "$folder/run.log" -Tail 4

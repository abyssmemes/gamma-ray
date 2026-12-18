#requires -Version 7.0
param([string]$Exe,[switch]$Export)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
$lab="$root/.build/world-core-"+[guid]::NewGuid().ToString('N').Substring(0,8)
$src="$lab/source"
Write-Host $lab
$null=New-Item -ItemType Directory -Force "$src/addons/gamma_core","$lab/player"
foreach($file in "district_patrol","patrol_blueprint","patrol_area","xray_atlas","xray_collision","terrain_stream"){
    Copy-Item -LiteralPath "$root/sdk/addons/gamma_core/$file.gd" -Destination "$src/addons/gamma_core"
}
Copy-Item -LiteralPath "$root/tools/godot-mcp/gre-world-test.gd" -Destination "$src/test.gd"
@"
config_version=5
[application]
config/name="GRE World Lab"
run/main_scene="res://test.tscn"
[physics]
jolt_physics_3d/queries/enable_ray_cast_face_index=true
"@|Set-Content "$src/project.godot"
@"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://test.gd" id="1"]
[node name="Test" type="Node"]
script = ExtResource("1")
"@|Set-Content "$src/test.tscn"
@"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://addons/gamma_core/xray_collision.gd" id="1"]
[node name="Wall" type="StaticBody3D"]
collision_layer = 2
script = ExtResource("1")
level_file = "res://wall.cform"
[node name="Box" type="Node3D" parent="." groups=["gamma_persistent"]]
"@|Set-Content "$src/wall.tscn"
$bin=[IO.BinaryWriter]::new([IO.File]::Create("$src/wall.cform"))
try {
    foreach($n in 4,4,2){$bin.Write([int]$n)}
    foreach($n in 2,-4,-4,2,4,4,2,-4,-4,2,4,-4,2,4,4,2,-4,4){$bin.Write([single]$n)}
    foreach($n in 0,1,2,589861,0,2,3,589861){$bin.Write([int]$n)}
}finally{$bin.Dispose()}
function Invoke-GammaWorldStage([string]$file,[string]$dir,[string]$stage,[string]$argsText){
    $log="$lab/$stage.log"
    $p=Start-Process -FilePath $file -WindowStyle Hidden -WorkingDirectory $dir -PassThru -ArgumentList ('--headless --audio-driver Dummy --log-file "'+$log+'" --quit-after 600 '+$argsText)
    if(!$p.WaitForExit(90000)){$p.Kill();throw "$stage timeout"}
    if($p.ExitCode -or !(Test-Path $log) -or (Select-String -Path $log -Pattern 'ERROR:') -or
        ($stage -in 'world','standalone' -and !(Select-String -Path $log -Pattern 'GRE WORLD OK'))){
        Get-Content $log -Tail 25
        throw "Failed $stage $($p.ExitCode)"
    }
    Get-Content $log -Tail 5
}
Invoke-GammaWorldStage $Exe $src 'import' '--import'
Invoke-GammaWorldStage $Exe $src 'world' '--max-fps 120'
if(!$Export){return}
@"
[preset.0]
name="GRE"
platform="Windows Desktop"
export_filter="all_resources"
include_filter="*.cform"
exclude_filter=""
export_path="../player/Play.exe"
[preset.0.options]
binary_format/architecture="x86_64"
application/modify_resources=false
debug/export_console_wrapper=0
"@|Set-Content "$src/export_presets.cfg"
Invoke-GammaWorldStage $Exe $src 'export' '--export-release GRE'
if(Test-Path "$lab/player/GammaXR"){throw 'Unexpected legacy runtime'}
Invoke-GammaWorldStage "$lab/player/Play.exe" "$lab/player" 'standalone' '--max-fps 120'

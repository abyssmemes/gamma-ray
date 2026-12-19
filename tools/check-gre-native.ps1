#requires -Version 7.0
param([string]$Exe,[string]$Mount,[switch]$Compatibility,[switch]$GeometryOnly,[switch]$ExportGeometry,[string]$StaticLevel,[string]$Textures,[string]$ArchiveRoot,[string]$ArchiveLevel,[switch]$LifeGraph,[switch]$Skeleton,[switch]$SharedSkin)
if($SharedSkin -and ($Compatibility -or $LifeGraph -or $Skeleton -or $StaticLevel -or $ArchiveRoot -or $GeometryOnly -or $ExportGeometry)){throw 'SharedSkin requires the embedded D3D12 runtime'}
if($Skeleton -and (!$ArchiveRoot -or $LifeGraph -or $StaticLevel -or $ArchiveLevel)){throw 'Specify only the archive root for the skeleton test'}
if($LifeGraph -and (!$ArchiveRoot -or $StaticLevel -or $ArchiveLevel)){throw 'Specify only the archive root for the graph test'}
if($ArchiveLevel -and ($StaticLevel -or !$ArchiveRoot -or $ArchiveLevel -notmatch '^[a-zA-Z_][a-zA-Z_0-9]*$')){throw 'Specify a DB root and a level identifier without a loose level'}
if(!$LifeGraph -and !$Skeleton -and $ArchiveRoot -and !$StaticLevel -and !$ArchiveLevel){throw 'Specify a level'}
$checkLevel=$StaticLevel -or $ArchiveLevel
if($Skeleton -or $LifeGraph -or $ExportGeometry -or $checkLevel){$GeometryOnly=$true}
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
if(!$Mount){$Mount="$root/.build/gre-cop/fsgame.ltx"}
if($GeometryOnly -and $Compatibility){throw "Native geometry requires D3D12"}
if(!$GeometryOnly -and !(Test-Path -LiteralPath $Mount)){throw 'Prepare the local R4 lab mount first'}
$lab="$root/.build/native-r4-"+[guid]::NewGuid().ToString('N').Substring(0,8)
Write-Host $lab
$null=New-Item -ItemType Directory -Force "$lab/addons"
Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$lab/addons" -Recurse
Copy-Item -LiteralPath "$root/tools/godot-mcp/shared-frame-test.gd" -Destination $lab
'config_version=5'|Set-Content -LiteralPath "$lab/project.godot" -Encoding ascii
$work=$lab
if($GeometryOnly){
    if($LifeGraph -or $Skeleton){& "$root/tools/install-gre-orchestrator.ps1" -Target $lab}
    if($LifeGraph){
        $null=New-Item -ItemType Directory -Path "$lab/test-config" -Force
        @"
[base]
class = S_FOOD
inv_weight = 0.33
slot = -1
cost = 2
eat_portions_num = 2
"@ | Set-Content -LiteralPath "$lab/test-config/base.ltx" -Encoding utf8NoBOM
        @"
#include "base.ltx"
[fruit]:base
inv_name = "Тестовый фрукт"
cost = 7
eat_satiety = 0.2
"@ | Set-Content -LiteralPath "$lab/test-config/system.ltx" -Encoding utf8NoBOM
    @"
[gd_scene format=3]
[node name="NavigationRegion" type="Node3D"]
"@ | Set-Content -LiteralPath "$lab/nav_region.tscn" -Encoding ascii
    }
    $test=if($Skeleton){'gre-skeleton-test.gd'}elseif($LifeGraph){'gre-life-test.gd'}elseif($checkLevel){'gre-level-test.gd'}else{'gre-geometry-test.gd'}
    Copy-Item -LiteralPath "$root/tools/godot-mcp/$test" -Destination "$lab/test.gd"
    @"
[application]
config/name="GRE Native Geometry"
run/main_scene="res://main.tscn"
[physics]
3d/physics_engine="Jolt Physics"
jolt_physics_3d/queries/enable_ray_cast_face_index=true
[rendering]
rendering_device/driver.windows="d3d12"
"@ | Add-Content -LiteralPath "$lab/project.godot" -Encoding ascii
    @"
[gd_scene load_steps=2 format=3]
[ext_resource type="Script" path="res://test.gd" id="1"]
[node name="Native" type="Node"]
script = ExtResource("1")
"@ | Set-Content -LiteralPath "$lab/main.tscn" -Encoding ascii
}
if($ExportGeometry){
    $includeFiles=if($LifeGraph){"test-config/*.ltx"}else{""}
    $release="$lab-player"
    $null=New-Item -ItemType Directory -Path $release
    @"
[preset.0]
name="GRE"
platform="Windows Desktop"
export_filter="all_resources"
include_filter="$includeFiles"
exclude_filter=""
[preset.0.options]
binary_format/architecture="x86_64"
application/modify_resources=false
debug/export_console_wrapper=0
gamma_ray/include_r4=false
"@ | Set-Content -LiteralPath "$lab/export_presets.cfg" -Encoding ascii
}
function Confirm-GreLevelResidency([datetime]$since,[bool]$restore){
    # Only the local CoP fixture has a known X-Ray log path and level layout.
    if($Compatibility -or [IO.Path]::GetFullPath($Mount) -ne [IO.Path]::GetFullPath("$root/.build/gre-cop/fsgame.ltx")){return}
    $logs=@(Get-ChildItem -LiteralPath "$root/.build/gre-cop/mfs_userdata/logs" -File -Filter 'xray_*.log' |
        Where-Object LastWriteTimeUtc -ge $since |
        Where-Object {Select-String -LiteralPath $_.FullName -SimpleMatch 'GRE Frame12: decoded' -Quiet})
    if($logs.Count -ne 1){throw "Expected a single fresh level log, found $($logs.Count)"}
    $ui=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE UI: ' | ForEach-Object Line)
    if(!($ui -match 'renderer backend=none') -or !($ui -match 'shutdown backend=none') -or ($ui -match 'backend=unexpected')){
        throw 'Unexpected embedded ImGui renderer state'
    }
    $ui | Set-Content -LiteralPath "$lab/ui-backend.log"
    $targets=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE targets: ' | ForEach-Object Line)
    $targets | Set-Content -LiteralPath "$lab/targets.log"
    $aux=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE auxiliary: ' | ForEach-Object Line)
    $aux | Set-Content -LiteralPath "$lab/auxiliary.log"
    $previews=@(Get-ChildItem -LiteralPath "$root/.build/gre-cop/mfs_userdata/savedgames" -File -Filter '*.dds' |
        Where-Object {$_.LastWriteTimeUtc -ge $since})
    $captures=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE save preview: D3D12 BC1 ' | ForEach-Object Line)
    if($previews.Count -or $captures.Count){
        if(!$previews.Count -or !$captures.Count){throw 'Native autosave preview missing'}
        foreach($file in $previews){
            $bytes=[IO.File]::ReadAllBytes($file.FullName)
            $side=[BitConverter]::ToUInt32($bytes,12)
            $blocks=[Math]::Ceiling($side/4.0)
            if(!$side -or $side -gt 2048 -or [BitConverter]::ToUInt32($bytes,16) -ne $side -or
                [Text.Encoding]::ASCII.GetString($bytes,0,4) -ne 'DDS ' -or
                [Text.Encoding]::ASCII.GetString($bytes,84,4) -ne 'DXT1' -or $bytes.Length -ne (128+8*$blocks*$blocks)){
                throw 'Invalid native save thumbnail'
            }
            $tile=[BitConverter]::ToUInt64($bytes,128)
            $different=$false
            for($i=136;$i -lt $bytes.Length;$i+=8){
                if($tile -ne [BitConverter]::ToUInt64($bytes,$i)){$different=$true;break}
            }
            if(!$different){throw 'Uniform native save thumbnail'}
        }
        $captures | Set-Content -LiteralPath "$lab/save-preview.log"
    }
    if(!$aux.Count -or $aux[0] -notmatch 'boot events=0 fluid=0 colorViews=0 depthViews=0$'){throw 'Legacy GPU events or fluid allocated at boot'}
    if($restore){
        if(@($aux -match 'sync events=[1-9]').Count -ne 1 -or $aux[-1] -notmatch 'end events=[1-9]\d* fluid=[01] colorViews=2 depthViews=2$'){
            throw 'Expected a single GPU event pool for the compatibility world'
        }
        if(@($aux -match 'volume events=').Count -gt 1){throw 'Duplicate fluid initialization'}
    }elseif($aux.Count -ne 2 -or $aux[-1] -notmatch 'end events=0 fluid=0 colorViews=0 depthViews=0$'){
        throw 'Unexpected GPU events or fluid resources in native mode'
    }
    if(!($targets -match 'boot gbuffer=0 shadows=0 post=0 ready=0 generic=0 capture=0')){throw 'Legacy world targets allocated on startup'}
    if($restore){
        if(@($targets -match 'compatibility gbuffer=[3-6] shadows=[12] post=[1-9]\d+ ready=1 generic=1 capture=1').Count -ne 1){
            throw 'Expected a single G-buffer, shadow and post-processing restoration'
        }
    }elseif(($targets -match 'compatibility') -or !($targets -match 'end gbuffer=0 shadows=0 post=0 ready=0 generic=0 capture=0')){
        throw 'Unexpected compatibility targets on the native path'
    }
    $batches=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE textures: |CResourceManager::DeferredUpload .*START|t-report - base:' | ForEach-Object Line)
    $batches | Set-Content -LiteralPath "$lab/texture-batches.log"
    if(!($batches -match 'native registered=\d+ deferred=[1-9]\d*')){throw 'Missing deferred texture batch'}
    $starts=@($batches -match 'DeferredUpload .*START')
    $flushes=@($batches -match 'compatibility batch restored')
    if($starts.Count -ne [int]$restore -or $flushes.Count -ne [int]$restore){
        throw 'Unexpected compatibility texture batch count'
    }
    $lines=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE R4 residency |\[Loading (VB|IB)\]' | ForEach-Object Line)
    $lines | Where-Object {$_ -match 'GRE R4 residency '} | Tee-Object -FilePath "$lab/residency.log"
    if(!$lines.Count -or $lines[0] -notmatch 'residency native sectors=([1-9]\d*) visuals=0 vb=0 ib=0 shaders=0 details=0'){
        throw "D3D11 level resources were allocated during native startup. See $($logs[0].Name)"
    }
    $sectors=$Matches[1]
    $skins=@(Select-String -LiteralPath $logs[0].FullName -Pattern 'GRE skin (materials|buffers) ' | ForEach-Object Line)
    $skins | Tee-Object -FilePath "$lab/residency.log" -Append
    $phase=if($restore){'native'}else{'end'}
    if(!($skins -match "buffers $phase deferred=[1-9]\d* restored=0 reused=0") -or
       !($skins -match "materials $phase pending=[1-9]\d*")){
        throw 'Missing deferred skin data or premature D3D11 skin restoration'
    }
    if($restore){
        if(@($skins -match 'materials restored=[1-9]\d*').Count -ne 1 -or
           !($skins -match 'buffers end deferred=[1-9]\d* restored=[1-9]\d*')){
            throw 'Expected a single shader restoration and at least one visible compatibility skin'
        }
    }elseif($skins -match '(materials restored=|buffers .* restored=[1-9])'){
        throw 'Unexpected skin restoration on the native path'
    }
    if(!$restore){
        if($lines.Count -ne 1){throw 'Unexpected D3D11 geometry on the native path'}
        return
    }
    if($lines[-1] -notmatch "residency restored sectors=$sectors visuals=[1-9]\d* vb=([1-9]\d*) ib=([1-9]\d*) shaders=[1-9]\d* details=1"){
        throw "Compatibility resources were not restored. See $($logs[0].Name)"
    }
    $vb=[int]$Matches[1]
    $ib=[int]$Matches[2]
    if(@($lines -match '\[Loading VB\]').Count -ne $vb -or @($lines -match '\[Loading IB\]').Count -ne $ib -or $lines.Count -ne (2+$vb+$ib)){
        throw 'Unexpected buffer count or repeated restoration'
    }
}
function Invoke-GreNativeStage([string]$stage,[string]$arguments){
    $since=[datetime]::UtcNow
    $log="$lab/$stage.log"
    $p=Start-Process -FilePath $Exe -WorkingDirectory $work -PassThru -WindowStyle Hidden -ArgumentList ('--audio-driver Dummy --log-file "'+$log+'" '+$arguments)
    if(!$p.WaitForExit(150000)){$p.Kill();throw "Timeout in $stage"}
    if($p.ExitCode -or !(Test-Path $log) -or (Select-String -LiteralPath $log -Pattern 'ERROR:')){
        throw "Failed $stage. See $log"
    }
    if($stage -in 'shared-skin','native-world'){Confirm-GreLevelResidency $since ($stage -eq 'native-world')}
}
Invoke-GreNativeStage 'import' '--headless --import'
$driver=if($Compatibility){'--rendering-method gl_compatibility'}else{'--rendering-method forward_plus --rendering-driver d3d12'}
if($GeometryOnly){
    if($Skeleton){
        Invoke-GreNativeStage 'template' ('--headless --script "'+$root+'/tools/godot-mcp/gre-skeleton-graph.gd"')
    }
    if($LifeGraph){
        Invoke-GreNativeStage 'template' ('--headless --script "'+$root+'/tools/godot-mcp/gre-life-graph-build.gd"')
    }
    if($ExportGeometry){
        Invoke-GreNativeStage 'export' ('--headless --export-release GRE "'+$release+'/Native.exe"')
        if((Test-Path "$release/GammaXR") -or (Get-ChildItem -LiteralPath $release -Filter 'xr*.dll' -Recurse)){
            throw "Legacy runtime present in standalone GRE geometry export"
        }
        $Exe="$release/Native.exe"
        $work=$release
    }
    if($Skeleton){
        $db=(Resolve-Path -LiteralPath $ArchiveRoot).Path
        Invoke-GreNativeStage 'skeleton' ($driver+' --resolution 640x360 --fixed-fps 60 -- "'+$db+'" "'+$lab+'/actor.scn"')
        if(!(Select-String -LiteralPath "$lab/skeleton.log" -Pattern 'GRE SKELETON true')){throw 'Skeleton playback failed'}
        Get-Content -LiteralPath "$lab/skeleton.log" -Tail 9
        return
    }
    if($LifeGraph){
        $db=(Resolve-Path -LiteralPath $ArchiveRoot).Path
        Invoke-GreNativeStage 'routes' ('--headless --fixed-fps 60 --quit-after 2400 -- "'+$db+'"')
        if(!(Select-String -LiteralPath "$lab/routes.log" -Pattern 'GRE LIFE true')){throw 'Life graph test failed'}
        Get-Content -LiteralPath "$lab/routes.log" -Tail 7
        return
    }
    if($checkLevel){
        $level=if($StaticLevel){(Resolve-Path -LiteralPath $StaticLevel).Path}else{'-'}
        if(!$Textures -and $StaticLevel){$Textures=Join-Path (Split-Path (Split-Path $level)) 'textures'}
        $images=if($Textures){(Resolve-Path -LiteralPath $Textures).Path}else{'-'}
        $db=if($ArchiveRoot){(Resolve-Path -LiteralPath $ArchiveRoot).Path}else{'-'}
        if(!$ArchiveLevel){$ArchiveLevel='-'}
        Invoke-GreNativeStage 'level' ($driver+' --resolution 1280x720 --max-fps 60 -- "'+$level+'" "'+$images+'" "'+$lab+'" "'+$db+'" "'+$ArchiveLevel+'"')
        if(!(Select-String -LiteralPath "$lab/level.log" -Pattern 'NATIVE LEVEL true')){throw 'Native level failed'}
        Get-Content -LiteralPath "$lab/level.log" -Tail 7
        return
    }
    Invoke-GreNativeStage 'geometry' ($driver+' --resolution 640x360 --max-fps 60')
    if(!(Select-String -LiteralPath "$lab/geometry.log" -Pattern 'NATIVE GEOMETRY true')){throw 'Native geometry test failed'}
    Get-Content -LiteralPath "$lab/geometry.log" -Tail 10
    return
}
if($SharedSkin){
    Invoke-GreNativeStage 'shared-skin' ($driver+' --resolution 1280x720 --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'" shared-skin')
    if(!(Select-String -LiteralPath "$lab/shared-skin.log" -Pattern 'NATIVE FRAME RESULT true')){throw 'Shared skinned scene failed'}
    Get-Content -LiteralPath "$lab/shared-skin.log" -Tail 9
    return
}
Invoke-GreNativeStage 'native-world' ($driver+' --resolution 1280x720 --max-fps 60 --script "'+$root+'/tools/godot-mcp/blueprint-native-test.gd" -- "'+$Mount+'"')
$log="$lab/native-world.log"
if(!(Select-String -LiteralPath $log -Pattern 'NATIVE FRAME RESULT true')){throw 'Native frame did not complete'}
if(!$Compatibility -and (!(Select-String -LiteralPath $log -Pattern 'WINDOW DRIVER d3d12') -or !(Select-String -LiteralPath $log -Pattern 'FP16 TEST READBACK'))){throw 'Missing D3D12 presentation or FP16 readback'}
Get-Content -LiteralPath $log -Tail 16

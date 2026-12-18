#requires -Version 7.0
param([string]$Exe,[switch]$Capture,[switch]$GraphsOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
$mount="$root/.build/gre-cop/fsgame.ltx"
if(!(Test-Path -LiteralPath $mount)){throw 'Prepare the local X-Ray mount first'}
$lab=Join-Path $root ('.build/blueprints-'+[guid]::NewGuid().ToString('N').Substring(0,8))
Write-Host $lab
$null=New-Item -ItemType Directory -Force "$lab/addons/gamma_core","$lab/addons/probe"
Copy-Item -LiteralPath "$root/sdk/branding" -Destination $lab -Recurse
"config_version=5`n[physics]`n3d/physics_engine=`"Jolt Physics`"`njolt_physics_3d/queries/enable_ray_cast_face_index=true"|Set-Content "$lab/project.godot" -Encoding ascii
Copy-Item -Path "$root/sdk/addons/gamma_core/*" -Destination "$lab/addons/gamma_core" -Recurse -Force
& "$root/tools/install-gre-orchestrator.ps1" -Target $lab
Copy-Item -LiteralPath "$root/tools/godot-mcp/blueprint-ui-test.gd" -Destination "$lab/addons/probe/plugin.gd"
@"
[plugin]
name="GRE graph test"
description=""
author="GRE"
version="1"
script="plugin.gd"
"@ | Set-Content -LiteralPath "$lab/addons/probe/plugin.cfg" -Encoding ascii
function Invoke-GammaBlueprintCheck([string]$Stage,[string[]]$Options){
    $log="$lab/$Stage.log"
    $p=Start-Process -FilePath $Exe -WorkingDirectory $lab -WindowStyle Hidden -PassThru -ArgumentList (@('--audio-driver','Dummy','--path',('"' + $lab + '"'),'--log-file',('"' + $log + '"'))+$Options)
    if(!$p.WaitForExit(150000)){$p.Kill();throw "Timeout in $Stage"}
    $text=Get-Content -Raw -LiteralPath $log
    $markers=@{optics='GRE OPTICS OK';air='GRE AIR OK';airResume='GRE AIR OK';squad='GRE SQUAD OK';squadResume='GRE SQUAD OK';resume='GRE RESUME OK';save='GRE SAVE OK';systems='BLUEPRINT SYSTEMS OK';gameplay='GRE GAMEPLAY OK';game='GRAPH RESULT 0.75 0.5';editor='BLUEPRINT EDITOR visible nodes 9';reopen='GRE AUTHOR PLAY OK'}
    if($p.ExitCode -or $text -match 'ERROR:|SCRIPT ERROR:' -or ($markers.ContainsKey($Stage) -and !$text.Contains($markers[$Stage]))){
        throw "$Stage failed ($($p.ExitCode)). See $log"
    }
    Get-Content -LiteralPath $log -Tail 3
}
Invoke-GammaBlueprintCheck 'import' @('--headless','--import')
Invoke-GammaBlueprintCheck 'systems' @('--headless','--max-fps','90','--script',('"' + $root + '/tools/godot-mcp/blueprint-systems-test.gd"'))
if(!$GraphsOnly){
Invoke-GammaBlueprintCheck 'gameplay' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-gameplay-test.gd"'),'--',('"' + $mount + '"'))
Invoke-GammaBlueprintCheck 'save' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-save-test.gd"'),'--',('"' + $mount + '"'))
Invoke-GammaBlueprintCheck 'resume' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-save-test.gd"'),'--',('"' + $mount + '"'),'resume')
Invoke-GammaBlueprintCheck 'squad' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-squad-test.gd"'),'--',('"' + $mount + '"'))
Invoke-GammaBlueprintCheck 'squadResume' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-squad-test.gd"'),'--',('"' + $mount + '"'),'resume')
$airDisplay=if($Capture){@('--rendering-method','gl_compatibility','--resolution','1280x720')}else{@('--headless')}
$airArgs=@('--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-air-test.gd"'),'--',('"' + $mount + '"'))
Invoke-GammaBlueprintCheck 'optics' (@($airDisplay)+@('--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-optics-test.gd"'),'--',('"' + $mount + '"')))
Invoke-GammaBlueprintCheck 'air' (@($airDisplay)+$airArgs)
Invoke-GammaBlueprintCheck 'airResume' (@('--headless')+$airArgs+@('resume'))
if($Capture){
    Copy-Item -LiteralPath "$lab/before_air.png" -Destination "$root/out/GRE-Air-before.png" -Force
    Copy-Item -LiteralPath "$lab/after_air.png" -Destination "$root/out/GRE-Air-after.png" -Force
}
}
Invoke-GammaBlueprintCheck 'game' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-r4-test.gd"'),'--',('"' + $mount + '"'))
@"

[editor_plugins]
enabled=PackedStringArray("res://addons/gamma_core/plugin.cfg", "res://addons/probe/plugin.cfg")
"@ | Add-Content -LiteralPath "$lab/project.godot" -Encoding ascii
$editor=@('--editor','--rendering-method','gl_compatibility','--resolution','1600x900')
if(!$Capture){$editor+='--headless'}
Invoke-GammaBlueprintCheck 'editor' $editor
$display=if($Capture){@('--rendering-method','gl_compatibility','--resolution','1280x720')}else{@('--headless')}
Invoke-GammaBlueprintCheck 'reopen' ($display+@('--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-roundtrip-test.gd"'),'--',('"' + $mount + '"')))
if($Capture){Copy-Item -LiteralPath "$lab/dialogue.png" -Destination "$root/out/GRE-Dialogue.png" -Force}
if($Capture){Copy-Item -LiteralPath "$lab/graph.png" -Destination "$root/out/GRE-Blueprints.png" -Force}

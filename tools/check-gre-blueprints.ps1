#requires -Version 7.0
param([string]$Exe,[switch]$Capture)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
$mount="$root/.build/gre-cop/fsgame.ltx"
if(!(Test-Path -LiteralPath $mount)){throw 'Prepare the local X-Ray mount first'}
$lab=Join-Path $root ('.build/blueprints-'+[guid]::NewGuid().ToString('N').Substring(0,8))
Write-Host $lab
$null=New-Item -ItemType Directory -Force "$lab/addons/gamma_core","$lab/addons/probe"
'config_version=5'|Set-Content "$lab/project.godot" -Encoding ascii
foreach($name in "r4_world","r4_object","r4_spawn","environment","environment_preset","horizon_world"){
    Copy-Item -LiteralPath "$root/sdk/addons/gamma_core/$name.gd" -Destination "$lab/addons/gamma_core"
}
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
    if(!$p.WaitForExit(90000)){$p.Kill();throw "Timeout in $Stage"}
    $text=Get-Content -Raw -LiteralPath $log
    if($p.ExitCode -or $text -match 'ERROR:|SCRIPT ERROR:' -or ($Stage -eq 'game' -and $text -notmatch 'GRAPH RESULT 0.75 0.5') -or ($Stage -eq 'editor' -and $text -notmatch 'BLUEPRINT EDITOR visible nodes 9')){
        throw "$Stage failed ($($p.ExitCode)). See $log"
    }
    Get-Content -LiteralPath $log -Tail 3
}
Invoke-GammaBlueprintCheck 'import' @('--headless','--import')
Invoke-GammaBlueprintCheck 'game' @('--headless','--max-fps','60','--script',('"' + $root + '/tools/godot-mcp/blueprint-r4-test.gd"'),'--',('"' + $mount + '"'))
@"

[editor_plugins]
enabled=PackedStringArray("res://addons/probe/plugin.cfg")
"@ | Add-Content -LiteralPath "$lab/project.godot" -Encoding ascii
$editor=@('--editor','--rendering-method','gl_compatibility','--resolution','1600x900')
if(!$Capture){$editor+='--headless'}
Invoke-GammaBlueprintCheck 'editor' $editor
if($Capture){Copy-Item -LiteralPath "$lab/graph.png" -Destination "$root/out/GRE-Blueprints.png" -Force}

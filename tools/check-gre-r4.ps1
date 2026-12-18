#requires -Version 7.0
param([string]$Exe, [switch]$Headless)
$ErrorActionPreference="Stop"
$root=Split-Path $PSScriptRoot
if(!$Exe){$Exe="$root/.build/gre-source/bin/godot.windows.editor.x86_64.exe"}
$mount=Join-Path $root ".build/gre-cop/fsgame.ltx"
if(!(Test-Path -LiteralPath $mount)){$mount=& "$PSScriptRoot/prepare-gre-r4.ps1"}
$lab=Join-Path $root ".build/gre-r4-test"
$null=New-Item -ItemType Directory -Force -Path "$lab/addons/gamma_core"
'config_version=5'|Set-Content "$lab/project.godot" -Encoding ascii
foreach($name in "r4_world","r4_object","r4_spawn","environment","environment_preset","horizon_world"){
    Copy-Item -LiteralPath "$root/sdk/addons/gamma_core/$name.gd" -Destination "$lab/addons/gamma_core" -Force
}
$argsList=@('--path',"`"$lab`"",'--audio-driver','Dummy','--rendering-method','gl_compatibility','--resolution','1280x720','--script',"`"$PSScriptRoot/godot-mcp/r4-runtime-test.gd`"",'--max-fps','60','--log-file',"`"$lab/play.log`"",'--',"`"$mount`"")
if($Headless){$argsList=@('--headless')+$argsList}
$p=Start-Process -FilePath $Exe -WorkingDirectory $lab -WindowStyle Hidden -PassThru -ArgumentList $argsList
$p.Id|Set-Content "$lab/pid.txt"
$loaded=$false
$timer=[Diagnostics.Stopwatch]::StartNew()
while(!$p.WaitForExit(300)){
    $p.Refresh()
    if(!$loaded){
        $names=$p.Modules.ModuleName
        $loaded=($names -contains 'GammaXR.dll' -and $names -contains 'xrGame.dll' -and $names -contains 'xrRender_R4.dll' -and $names -contains 'xrScripts.dll')
    }
    if($timer.Elapsed.TotalSeconds -gt 185 -or $p.MainWindowTitle -eq "Fatal Error"){
        $p.Kill()
        $p.WaitForExit()
        throw "GRE runtime failed. See $lab/play.log and the isolated mount logs."
    }
}
$log=Get-Content -Raw -LiteralPath "$lab/play.log"
Get-Content "$lab/play.log" -Tail 14
if(!$loaded -or $p.ExitCode -or $log -match "ERROR:|Unicode parsing error" -or $log -notmatch 'GRE R4 OK'){throw 'R4 session test failed'}
Write-Host "Native modules verified in GRE process $($p.Id)"

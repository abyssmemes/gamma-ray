#requires -Version 7.0
[CmdletBinding()]
param([switch]$Verify,[switch]$CreateShortcut,[switch]$BuildOnly)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$folder=if($Verify){"$root\.build\projects-test"}else{"$root\.build\projects"}
$null=New-Item -ItemType Directory -Force -Path $folder
$exe=Join-Path $folder 'GammaProjects.exe'
& $compiler /nologo /target:winexe /platform:x64 /codepage:65001 /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/win32icon:$root\branding\gamma-ray.ico" "/out:$exe" "/resource:$root\engine\GammaWeather.inc,GammaWeather.inc" "$root\editor\ProjectCatalog.cs" "$root\editor\ProjectManager.cs" "$root\editor\Extensions.cs" "$root\editor\Atmosphere.cs" "$root\editor\ColourTable.cs" "$root\editor\ClusterLights.cs" "$root\editor\AirProfile.cs"
if($LASTEXITCODE){throw 'Project manager compilation failed'}
Copy-Item -LiteralPath "$root\third_party\godot\LICENSE.txt" -Destination "$folder\Godot-LICENSE.txt"
if($BuildOnly){return}
$argsLine='"'+$root+'"'
if($Verify){
    $argsLine+=' "'+$folder+'"'
    $process=Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList $argsLine -WindowStyle Hidden -PassThru -Wait
    if($process.ExitCode){throw (Get-Content -LiteralPath "$folder\error.txt" -Raw)}
    Write-Host 'Project manager verification passed.'
}elseif($CreateShortcut){
    $null=New-Item -ItemType Directory -Force -Path "$root\out"
    $shell=New-Object -ComObject WScript.Shell
    $link=$shell.CreateShortcut("$root\out\Gamma-Ray - Projects.lnk")
    $link.TargetPath=$exe
    $link.WorkingDirectory=$root
    $link.Arguments=$argsLine
    $link.Save()
}else{
    Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList $argsLine
}

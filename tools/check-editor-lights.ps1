#requires -Version 7.0
# Compile the WinForms sources, run only the data model and import checks.
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$dir=Join-Path $root '.build/editor-lights'
$null=New-Item -ItemType Directory -Force -Path $dir
$exe=Join-Path $dir 'CheckLights.exe'
$files='ProjectCatalog','ProjectManager','Extensions','Atmosphere','ColourTable','ClusterLights','AirProfile' | ForEach-Object { Join-Path $root "editor\$_.cs" }
& $compiler /nologo /target:exe /platform:x64 /codepage:65001 /main:CheckLights /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/out:$exe" "/resource:$root\engine\GammaWeather.inc,GammaWeather.inc" $files "$root\tools\check-editor-lights.cs"
if($LASTEXITCODE){throw 'Editor lighting compilation failed'}
& $exe $dir
if($LASTEXITCODE){throw 'Editor lighting test failed'}

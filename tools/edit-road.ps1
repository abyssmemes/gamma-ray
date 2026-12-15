#requires -Version 7.0
[CmdletBinding()]
param([switch]$Verify,[switch]$CreateShortcut)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$folder=if($Verify){"$root\.build\editor-test"}else{"$root\.build\road-editor"}
$null=New-Item -ItemType Directory -Force -Path $folder
$exe="$folder\Crossing.exe"
& $compiler /nologo /target:winexe /platform:x64 /codepage:65001 /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/win32icon:$root\branding\gamma-ray.ico" "/out:$exe" "$root\editor\Crossing.cs"
if($LASTEXITCODE){throw 'Crossing compilation failed'}
$dataDir=if($Verify){$folder}else{"$root\.build\cop"}
$argsLine='"'+$root+'" "'+$dataDir+'"'
if($Verify){
    $process=Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList "$argsLine --verify" -WindowStyle Hidden -PassThru -Wait
    if($process.ExitCode){throw (Get-Content -LiteralPath "$folder\error.txt" -Raw)}
    Write-Host "Editor verification passed. $folder\editor.png"
} elseif($CreateShortcut){
    $null=New-Item -ItemType Directory -Force -Path "$root\out"
    $shell=New-Object -ComObject WScript.Shell
    $link=$shell.CreateShortcut("$root\out\Gamma-Ray - Road Editor.lnk")
    $link.TargetPath=$exe
    $link.WorkingDirectory=$root
    $link.Arguments=$argsLine
    $link.Save()
} else {
    Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList $argsLine
}

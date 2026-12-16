#requires -Version 7.0
[CmdletBinding()]
param([switch]$Verify,[switch]$CreateShortcut,[switch]$VerifyExtensions,[switch]$Extensions)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$compiler="$env:WINDIR\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
$folder=if($VerifyExtensions){"$root\.build\editor-extensions-test"}elseif($Verify){"$root\.build\editor-test"}else{"$root\.build\road-editor"}
$null=New-Item -ItemType Directory -Force -Path $folder
$exe="$folder\Crossing.exe"
& $compiler /nologo /target:winexe /platform:x64 /codepage:65001 /r:System.Web.Extensions.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll "/win32icon:$root\branding\gamma-ray.ico" "/out:$exe" "$root\editor\Crossing.cs" "$root\editor\Extensions.cs"
if($LASTEXITCODE){throw 'Crossing compilation failed'}
$dataDir=if($Verify -or $VerifyExtensions){$folder}else{"$root\.build\cop"}
$argsLine='"'+$root+'" "'+$dataDir+'"'
if($VerifyExtensions){
    $process=Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList "$argsLine --verify-extensions" -WindowStyle Hidden -PassThru -Wait
    if($process.ExitCode){throw (Get-Content -LiteralPath "$folder\error.txt" -Raw)}
    Write-Host 'Extension manifest round trip and duplicate ID check passed.'
} elseif($Verify){
    $process=Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList "$argsLine --verify" -WindowStyle Hidden -PassThru -Wait
    if($process.ExitCode){throw (Get-Content -LiteralPath "$folder\error.txt" -Raw)}
    Write-Host "Editor verification passed. $folder\editor.png"
} elseif($CreateShortcut){
    $null=New-Item -ItemType Directory -Force -Path "$root\out"
    $shell=New-Object -ComObject WScript.Shell
    $name=if($Extensions){'Mod Extensions'}else{'Road Editor'}
    $link=$shell.CreateShortcut("$root\out\Gamma-Ray - $name.lnk")
    $link.TargetPath=$exe
    $link.WorkingDirectory=$root
    $link.Arguments=if($Extensions){"$argsLine --extensions"}else{$argsLine}
    $link.Save()
} else {
    if($Extensions){$argsLine+=' --extensions'}
    Start-Process -FilePath $exe -WorkingDirectory $root -ArgumentList $argsLine
}

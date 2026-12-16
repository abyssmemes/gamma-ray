#requires -Version 7.0
[CmdletBinding()]
param([switch]$Probe,[string]$Terrain,[switch]$CreateShortcut,[string]$Scene)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$exe=Join-Path $root '.build/axr/OutputDirectory/Binaries/Release/AdvancedXRay.exe'
if(!(Test-Path -LiteralPath $exe)){throw 'Build the engine first with ./tools/build.ps1 -EngineOnly -SkipProbe'}
if(Get-Process AdvancedXRay,MSBuild -ErrorAction SilentlyContinue){throw 'Wait for the current build or engine run to finish'}
$dir=Join-Path $root '.build/horizon'
if($Terrain){$dir=Join-Path $dir 'external'}
if($Scene){$dir=Join-Path $dir 'scene'}
$null=New-Item -ItemType Directory -Force -Path $dir
$option=if($Probe){'-gamma_horizon_probe'}else{'-gamma_horizon'}
if($Terrain){
    $source=Get-Item -LiteralPath $Terrain
    if($source.PSIsContainer -or $source.Extension -ne '.grh'){throw 'Expected a packed .grh file'}
    $option+=' "'+$source.FullName+'"'
}
if($Scene){
    $file=Get-Item -LiteralPath $Scene
    if($file.PSIsContainer -or $file.Extension -ne '.grm'){throw 'Expected a packed .grm file'}
    $option+=' "'+$file.FullName+'"'
}
if($CreateShortcut){
    if($Probe -or $Terrain){throw 'Create the shortcut separately from the probe or custom terrain'}
    $null=New-Item -ItemType Directory -Force -Path "$root\out"
    $shell=New-Object -ComObject WScript.Shell
    $name=if($Scene){"Horizon - "+$file.BaseName}else{"Horizon"}
    $link=$shell.CreateShortcut("$root\out\Gamma-Ray - $name.lnk")
    $link.TargetPath=$exe
    $link.WorkingDirectory=$dir
    $link.Arguments=$option
    $link.IconLocation="$root\branding\gamma-ray.ico"
    $link.Save()
    return
}
if(!$Probe){
    Start-Process -FilePath $exe -ArgumentList $option -WorkingDirectory $dir
    return
}
$start=[datetime]::UtcNow
$proc=Start-Process -FilePath $exe -ArgumentList $option -WorkingDirectory $dir -PassThru -WindowStyle Hidden
if(!$proc.WaitForExit(30000)){
    $proc.Kill()
    throw 'Terrain diagnostic timed out'
}
if($proc.ExitCode){
    $log=Get-Item -LiteralPath "$dir/horizon-error.log" -ErrorAction SilentlyContinue
    if($log -and $log.LastWriteTimeUtc -ge $start){Get-Content -LiteralPath $log.FullName}
    throw "Horizon probe failed with code $($proc.ExitCode)"
}
$views=@('walk','fly','lod')
$report=Get-Item -LiteralPath "$dir/horizon.json"
if($report.LastWriteTimeUtc -lt $start){throw "Missing fresh report"}
$result=Get-Content -Raw -LiteralPath $report.FullName | ConvertFrom-Json
if($result.firstTextureBytes){$views+='normals'}
foreach($view in $views){
    $name="horizon-$view.bmp"
    $file=Get-Item -LiteralPath (Join-Path $dir $name)
    if($file.LastWriteTimeUtc -lt $start){throw "Missing fresh output $name"}
}
Add-Type -AssemblyName System.Drawing
foreach($name in $views){
    $img=[System.Drawing.Bitmap]::new("$dir/horizon-$name.bmp")
    try{$img.Save("$dir/horizon-$name.png",[System.Drawing.Imaging.ImageFormat]::Png)}
    finally{$img.Dispose()}
}
if($Terrain -and ($result.requests -ne ($result.initial+$result.newPages) -or $result.diskPages -lt 1 -or
    $result.diskPages -gt $result.requests)){throw 'Unexpected disk page count'}
if(!$Terrain -and $result.diskPages){throw 'Unexpected access to a terrain file'}
$result | ConvertTo-Json -Compress

#requires -Version 7.0
# Requires an already built demo. Only test optional SDKs present in the package.
param([ValidateSet('Marsh','Vault')][string]$Demo='Marsh',[switch]$RayTracing,[switch]$Timing,[switch]$DX11)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$out=Join-Path $root "out/Gamma-Ray-$Demo"
$build=Join-Path $root $(if($Demo -eq 'Vault'){'.build/vault'}else{'.build/marsh-demo'})
$null=New-Item -ItemType Directory -Path $build -Force
$info=[Diagnostics.ProcessStartInfo]::new("$out/$Demo.exe",'--1440p')
$info.UseShellExecute=$false
$info.WindowStyle='Hidden'
$info.WorkingDirectory=$out
if($DX11 -and $RayTracing){throw 'Ray tracing requires DX12'}
if($DX11){$info.Environment['GAMMA_MATRIX_DX11']='1'}
$info.Environment['GAMMA_BACKEND']=if($DX11){'dx11'}else{'dx12'}
$info.Environment['GAMMA_MARSH_SMOKE']='1'
$info.Environment['GAMMA_VIDEO_MATRIX']='1'
$null=$info.Environment.Remove('GAMMA_DXR')
if($RayTracing){$info.Environment['GAMMA_DXR']='1'}
if($Timing){$info.Environment['GAMMA_MATRIX_TIMING']='1'}
$start=[datetime]::UtcNow
$process=[Diagnostics.Process]::Start($info)
if(!$process.WaitForExit(180000)){$process.Kill();throw "$Demo matrix timeout"}
if($process.ExitCode){
    if(Test-Path -LiteralPath "$out/horizon-error.log"){Get-Content -LiteralPath "$out/horizon-error.log"}
    throw "$Demo matrix exited with code $($process.ExitCode)"
}
$path="$out/video-matrix.txt"
$log=Get-Content -LiteralPath $path
$log
if($RayTracing -and !($log -match '^DXR BLAS [1-9]')){throw 'DXR missing from this build'}
$modes=$log | ForEach-Object {if($_ -match '^mode (\d+) '){$Matches[1]}} | Sort-Object -Unique
if('0' -notin $modes -or '1' -notin $modes){throw 'Missing native or adaptive result'}
foreach($n in $modes){
    $frame=Get-Item -LiteralPath "$out/accept-$n.bmp"
    if($frame.LastWriteTimeUtc -lt $start -or $frame.Length -lt 2560*1440*3){throw "Invalid capture $n"}
    Move-Item -LiteralPath $frame.FullName -Destination "$build/accept-$n.bmp" -Force
}
$report=if($Timing){'video-timing'}else{'video-matrix'}
if($DX11){$report+='-dx11'}elseif($Timing -and $RayTracing){$report+='-dxr'}
$report+='.txt'
Move-Item -LiteralPath $path -Destination "$build/$report" -Force

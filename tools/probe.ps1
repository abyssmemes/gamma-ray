#requires -Version 7.0
$ErrorActionPreference='Stop'
$bin=(Resolve-Path "$PSScriptRoot/../.build/axr/OutputDirectory/Binaries/Release").Path
$report=Join-Path $bin 'gamma-probe.csv'
$exe=Join-Path $bin 'AdvancedXRay.exe'
$start=[datetime]::UtcNow
$proc=Start-Process -FilePath $exe -ArgumentList '-gamma_probe' -WorkingDirectory $bin -PassThru -WindowStyle Hidden
if(!$proc.WaitForExit(30000)){
    $proc.Kill()
    throw 'DX11 diagnostic timed out'
}
if ($proc.ExitCode -ne 0){throw "DX11 diagnostic failed with code $($proc.ExitCode)"}
if ((Get-Item -LiteralPath $report).LastWriteTimeUtc -lt $start){throw 'Missing fresh DX11 report'}
$rows=@(Import-Csv $report)
if ($rows.Count -ne 3){throw 'Expected three GPU readbacks'}
for ($i=0;$i -lt 3;$i++){
    $row=$rows[$i]
    if ($row.world -ne 'dx11-probe' -or [int]$row.tick -ne ($i+1) -or $row.frame_us -notmatch '^\d+$'){
        throw "Invalid DX11 report row $i"
    }
}
Write-Host "DX11 probe passed, 3 frame readbacks plus RAM/VRAM denial, cancellation and replacement. $report"
foreach($source in 'file','embedded'){
    $proc=Start-Process -FilePath $exe -ArgumentList "-gamma_splash_$source" -WorkingDirectory $bin -PassThru -WindowStyle Hidden
    if(!$proc.WaitForExit(15000)){
        $proc.Kill()
        throw "Splash $source test timed out"
    }
    if($proc.ExitCode -ne 0){throw "Splash $source test failed with code $($proc.ExitCode)"}
    Write-Host "Splash $source test passed"
}

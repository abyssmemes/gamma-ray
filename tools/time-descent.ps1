#requires -Version 7.0
# Existing executable only. Never invoke this from packaging or a unit test.
param([switch]$RT,[ValidateSet(810,1080,1440)][int]$Height=1440)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $dir=(Resolve-Path out/Gamma-Ray-Descent).Path
    $file=Join-Path $dir 'descent-frames.csv'
    $info=[Diagnostics.ProcessStartInfo]::new("$dir/Descent.exe","--${Height}p")
    $info.UseShellExecute=$false
    $info.WindowStyle='Hidden'
    $info.WorkingDirectory=$dir
    $info.Environment['GAMMA_DESCENT_TIMING']='1'
    $info.Environment['GAMMA_BACKEND']='dx12'
    $info.Environment['GAMMA_DXR']=if($RT){'1'}else{'0'}
    $info.Environment.Remove('GAMMA_UPSCALER')|Out-Null
    $start=[datetime]::UtcNow
    $proc=[Diagnostics.Process]::Start($info)
    if(!$proc.WaitForExit(360000)){$proc.Kill();throw 'Timing timeout'}
    if($proc.ExitCode -or (Get-Item $file).LastWriteTimeUtc -lt $start){throw 'Missing current descent report'}
    $rows=Import-Csv -LiteralPath $file
    if($rows.Count -lt 2400 -or ($rows|Where-Object {[int]$_.height -ne $Height -or [int]$_.dxr -ne [int]$RT.IsPresent})){throw 'Unexpected output mode or incomplete route'}
    $labels='Shore','Bend','Stairs','Pump','Overlap','All'
    $stats=foreach($n in 0..5){
        $samples=if($n -eq 5){$rows}else{$rows | Where-Object {[int]$_.section -eq $n}}
        if(!$samples){throw "Missing section $n"}
        $t=@($samples|ForEach-Object {[double]$_.ms}|Sort-Object)
        $mean=($t|Measure-Object -Average).Average
        [pscustomobject]@{
            Section=$labels[$n];Frames=$t.Count;FPS=[Math]::Round(1000/$mean,2)
            P95ms=$t[[math]::Ceiling(.95*$t.Count)-1];P99ms=$t[[math]::Ceiling(.99*$t.Count)-1]
            Over33ms=@($t|Where-Object {$_ -gt 33.333}).Count
            LocalMiB=[math]::Round(($samples|Measure-Object localBytes -Maximum).Maximum/1MB)
            FreeRAMMiB=[math]::Round(($samples|Measure-Object ramFree -Minimum).Minimum/1MB)
            QueueWaitMs=[math]::Round(($samples|Measure-Object fenceUs -Sum).Sum/1000,2)
        }
    }
    $null=New-Item -ItemType Directory -Force '.build/descent'
    $name=".build/descent/ultra-$Height-rt$([int]$RT.IsPresent)"
    $stats|ConvertTo-Json|Set-Content "$name.json"
    Move-Item -LiteralPath $file -Destination "$name.csv" -Force
    $stats|Format-Table
}finally{Pop-Location}

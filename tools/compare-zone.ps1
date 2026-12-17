#requires -Version 7.0
# Two independent captures of the same camera path. All frames come from R4.
param(
    [Parameter(Mandatory)][string]$Base,
    [Parameter(Mandatory)][string]$Horizon,
    [Parameter(Mandatory)][string]$Destination
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$encoder=Join-Path $root '.build/media/node_modules/@ffmpeg-installer/win32-x64/ffmpeg.exe'
if($env:GAMMA_FFMPEG){$encoder=$env:GAMMA_FFMPEG}
$names=@('Затон','Юпитер','Припять','Путепровод','Лаборатория X8','Дорога в Припять')
$keys=@('zaton','jupiter','pripyat','jupiter_underground','labx8','causeway')
$positions=@{}
foreach($dir in $Base,$Horizon){
    $lines=Get-Content -LiteralPath "$dir/engine.log"
    if($lines -match 'Gamma shader incompatible|Gamma: near scatter unavailable'){throw 'Renderer fallback'}
    $marks=@($lines|Where-Object {$_ -match 'Gamma tour:'})
    if($marks.Count -ne $names.Count){throw 'Invalid camera count'}
    for($i=0;$i -lt $marks.Count;++$i){
        if($marks[$i] -notmatch 'Gamma tour: (\w+) actor \d+ zone \d+ package (-?\d+) expected (-?\d+) at ([-.\d]+) ([-.\d]+) ([-.\d]+) error ([-.\d]+)'){throw 'Invalid survey row'}
        if($Matches[1] -ne $keys[$i] -or $Matches[2] -ne $Matches[3] -or [double]$Matches[7] -gt .65){throw "Survey contact $i"}
        $pos=@([double]$Matches[4],[double]$Matches[5],[double]$Matches[6])
        if($positions.ContainsKey($i)){
            for($k=0;$k -lt 3;++$k){if([Math]::Abs($positions[$i][$k]-$pos[$k]) -gt .1){throw "Different viewpoints $i"}}
        }
        $positions[$i]=$pos
    }
    if(!(Test-Path "$dir/zones.mp4") -or !(Test-Path "$dir/gr-zone-0431.jpg")){throw 'Movie required'}
}
if(!(Select-String -LiteralPath "$Horizon/engine.log" -Pattern 'Gamma indoor:')){throw 'Missing Horizon lighting'}
$null=New-Item -ItemType Directory -Path $Destination -ErrorAction Stop
$font=($env:windir.Replace('\','/').Replace(':','\:'))+'/Fonts/segoeuib.ttf'
$style="fontfile='$font':fontcolor=white:fontsize=26:y=18"
$filters=@("[0:v][1:v]hstack=inputs=2:shortest=1,pad=2560:784:0:64:color=0x101b22",
    "drawtext=${style}:text='R4':x=36",
    "drawtext=${style}:text='R4 + Horizon':x=w-tw-36")
for($i=0;$i -lt $keys.Count;++$i){
    $filters+="drawtext=${style}:text='$($names[$i])':x=(w-tw)/2:enable='between(n,$($i*72),$($i*72+71))'"
}
& $encoder -v error -n -i "$Base/zones.mp4" -i "$Horizon/zones.mp4" -filter_complex ($filters -join ',') -frames:v 432 -an -c:v libx264 -crf 16 -preset fast -pix_fmt yuv420p -movflags +faststart "$Destination/compare.mp4"
if($LASTEXITCODE){throw 'Comparison encoding failed'}
& $encoder -v error -n -i "$Destination/compare.mp4" -vf "select='eq(mod(n,72),36)'" -vsync vfr -q:v 2 "$Destination/pair-%02d.jpg"
if($LASTEXITCODE -or !(Test-Path "$Destination/pair-06.jpg")){throw 'Comparison frames incomplete'}
Copy-Item -LiteralPath "$Base/zones.mp4" -Destination "$Destination/R4.mp4"
Copy-Item -LiteralPath "$Horizon/zones.mp4" -Destination "$Destination/Horizon-R4.mp4"
Get-ChildItem -LiteralPath $Destination -File |Select-Object Name,Length

#requires -Version 7.0
# Compile DXBC once at build time. The renderer never starts a compiler at play time.
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $fxc=Get-ChildItem "${env:ProgramFiles(x86)}/Windows Kits/10/bin/*/x64/fxc.exe" |
        Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
    if(!$fxc){ throw 'Install Windows SDK with fxc.exe' }
    $dir='.build/axr/SourcesAXR/Layers/xrRenderPC_R4'
    node --input-type=module -e "import {postR4Shaders} from './tools/horizon-shaders.mjs';import {writeFileSync} from 'node:fs';writeFileSync('$dir/GammaPostR4.hlsl',postR4Shaders())"
    if($LASTEXITCODE){throw 'Horizon shader assembly failed'}
    $all=[Text.StringBuilder]::new()
    foreach($entry in 'fullscreenVS','weaponPS','autofocusCS','contactPS','resolvePS','lensPrefilterPS','bloomPS','finishPS'){
        $type=$entry.Substring($entry.Length-2).ToLowerInvariant()+'_5_0'
        $path="$dir/GammaPostR4.$entry.cso"
        $defines=if($entry -eq 'autofocusCS'){'/DGRE_AUTOFOCUS=1'}else{'/DGRE_POST=1'}
        & $fxc.FullName $defines /nologo /O3 /T $type /E $entry /Fo $path "$dir/GammaPostR4.hlsl"
        if($LASTEXITCODE){throw "R4 shader compilation failed for $entry"}
        $bytes=[IO.File]::ReadAllBytes((Resolve-Path $path))
        $null=$all.AppendLine("static const unsigned char $entry[] = {")
        for($i=0;$i -lt $bytes.Length;$i+=64){
            $last=[Math]::Min($bytes.Length-1,$i+63)
            $null=$all.AppendLine(($bytes[$i..$last] -join ',')+',')
        }
        $null=$all.AppendLine('};')
    }
    $header="$PWD/$dir/GammaPostR4.bytecode.h"
    if(!(Test-Path $header) -or [IO.File]::ReadAllText($header) -cne $all.ToString()){
        [IO.File]::WriteAllText($header,$all.ToString())
    }
} finally {Pop-Location}

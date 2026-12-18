#requires -Version 7.0
# Compile DXBC once at build time. The renderer never starts a compiler at play time.
$ErrorActionPreference = 'Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $fxc=Get-ChildItem "${env:ProgramFiles(x86)}/Windows Kits/10/bin/*/x64/fxc.exe" |
        Sort-Object { [version]$_.Directory.Parent.Name } -Descending | Select-Object -First 1
    if(!$fxc){ throw 'Install Windows SDK with fxc.exe' }
    $dir='.build/axr/SourcesAXR/Layers/xrRenderPC_R4'
    $null=New-Item -ItemType Directory -Force -Path $dir
    node --input-type=module -e "import {postR4Shaders,lightR4Shaders,frame12Shaders} from './tools/horizon-shaders.mjs';import {writeFileSync} from 'node:fs';writeFileSync('$dir/GammaPostR4.hlsl',postR4Shaders());writeFileSync('$dir/GammaLightR4.generated.hlsl',lightR4Shaders());writeFileSync('$dir/GammaFrame12.generated.hlsl',frame12Shaders())"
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
    $dxc=Join-Path $fxc.DirectoryName 'dxc.exe'
    $light="$dir/GammaLightR4.bytecode.h"
    $parts=@()
    foreach($name in 'lighting11','lighting12','lightingDXR','probeVS','probePS','resolveVS','resolvePS','worldVS','skinVS','skinCS','worldPS','worldRayPS','screenVS','skyPS','outputPS'){
        $path="$dir/$name.h"
        if($name -eq 'lighting11'){
            & $fxc.FullName /nologo /O3 /T cs_5_0 /E computeLight /Vn $name /Fh $path "$dir/GammaLightR4.generated.hlsl"
        }elseif(Test-Path $dxc){
            $defines=if($name -eq 'lightingDXR'){'-DGRE_RAY=1'}else{'-DGRE_COMPUTE=1'}
            $target='cs_6_5'
            $function='computeLight'
            if($name -match '(VS|PS)$'){
                $target=$Matches[1].ToLowerInvariant()+'_6_0'
                $function=$name
            }
            $source="$dir/GammaLightR4.generated.hlsl"
            if($name -match '^(world|skin|screen|sky|output)'){
                $source="$dir/GammaFrame12.generated.hlsl"
                if($name -eq 'skinCS'){$target='cs_6_0';$function='skinCS'}
                if($name -eq 'worldRayPS'){$defines='-DGRE_RAY=1';$target='ps_6_5';$function='worldPS'}
            }
            & $dxc $defines -T $target -E $function -O3 -Qstrip_debug -Qstrip_reflect -Vn $name -Fh $path $source
        }else{
            $parts+="static const unsigned char $name[]={0};"
            continue
        }
        if($LASTEXITCODE){throw "R4 lighting compilation failed for $name"}
        $parts+=[IO.File]::ReadAllText((Resolve-Path $path))
    }
    $text=$parts -join [Environment]::NewLine
    if(!(Test-Path $light) -or [IO.File]::ReadAllText((Join-Path $PWD $light)) -cne $text){
        [IO.File]::WriteAllText((Join-Path $PWD $light),$text)
    }
    $header="$PWD/$dir/GammaPostR4.bytecode.h"
    if(!(Test-Path $header) -or [IO.File]::ReadAllText($header) -cne $all.ToString()){
        [IO.File]::WriteAllText($header,$all.ToString())
    }
} finally {Pop-Location}

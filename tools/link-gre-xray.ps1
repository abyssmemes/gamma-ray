#requires -Version 7.0
# Relink the exact Release object set from build.ps1 against a private engine
# import library. Never replace the standalone player's import libraries.
param([ValidateSet('all','xrEngine','xrGame','xrRender_R4')][string]$Only='all')
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $axr="$PWD\.build\axr"
    $out="$PWD\.build\gre-source\bin\GammaXR"
    $lib="$axr\OutputDirectory\Libraries\Release"
    $bin="$axr\OutputDirectory\Binaries\Release"
    $private="$PWD\.build\gre-xrlink"
    $null=New-Item -ItemType Directory -Force -Path $private,$out
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $vc=Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    $atl=Get-ChildItem "$PWD/.build/atl-X64.base" -File -Filter atls.lib -Recurse -ErrorAction SilentlyContinue |Where-Object DirectoryName -like '*\lib\x64' |Select-Object -First 1
    $dx="$axr\SourcesAXR\packages\Microsoft.DXSDK.D3DX.9.29.952.8\build\native\release\lib\x64"
    foreach($project in 'xrEngine','xrRender_R4','xrGame'){
        if($Only -ne 'all' -and $project -ne $Only){continue}
        $name=if($project -eq 'xrEngine'){'GammaXR'}else{$project}
        $implib=if($project -eq 'xrEngine'){'AdvancedXRay'}else{$project}
        $int="$axr\OutputDirectory\Intermediate\Release\$project"
        $lines=Get-Content -Encoding Unicode "$int\$project.tlog\link.command.1.tlog"
        $start=($lines |Select-String '^/OUT:'|Select-Object -Last 1).LineNumber
        if(!$start){throw "Build Release first for $project"}
        $objects=foreach($line in $lines[($start-1)..($lines.Count-1)]){
            if($line -match '(?i)[\\/]([^\\/:*?"<>|]+\.obj)"?$'){
                $obj=Join-Path $int $Matches[1]
                if(!(Test-Path -LiteralPath $obj)){throw "Missing $obj"}
                '"'+$obj+'"'
            }
        }
        if($objects.Count -lt 100){throw "Incomplete object set for $project"}
        $flags=@('/DLL /NOLOGO /INCREMENTAL:NO /MACHINE:X64 /OPT:REF /OPT:ICF /LTCG /DYNAMICBASE /NXCOMPAT /MANIFEST:EMBED',
            ('/OUT:"'+$out+'\'+$name+'.dll"'),('/IMPLIB:"'+$private+'\'+$implib+'.lib"'),
            'kernel32.lib user32.lib gdi32.lib winspool.lib comdlg32.lib advapi32.lib shell32.lib ole32.lib oleaut32.lib uuid.lib odbc32.lib odbccp32.lib',
            'imgui.lib xrScripts.lib xrCore.lib')
        if($atl){$flags+='/LIBPATH:"'+$atl.DirectoryName+'"'}
        foreach($dir in $private,$lib,$bin,$dx,"$axr\SDK\Libraries\x64","$axr\SDK\Libraries","$axr\SDK\OutputDirectory\Libraries\Release","$axr\SourcesAXR\3rd party\tbb\lib\intel64\vc14"){
            $flags+='/LIBPATH:"'+$dir+'"'
        }
        if($project -eq 'xrEngine'){
            $flags+='"'+$PWD.Path+'\.build\vendor\dlss\lib\windows_x86_64\x64\nvsdk_ngx_d.lib"'
            $flags+='/NODEFAULTLIB:LIBCMT d3dx9.lib d3dx10.lib d3dx11.lib DiscordRPC.lib soft_oal.lib vfw32.lib windowscodecs.lib libogg_static.lib libtheora_static.lib oalib.lib xrAPI.lib xrNetServer.lib xrSound.lib'
            $flags+='"'+$int+'\resource.res"'
        }else{
            $flags+='AdvancedXRay.lib crypto.lib jpeg.lib CxImage.lib'
            if($project -eq 'xrGame'){$flags+='xrAPI.lib xrGameSpy.lib xrNetServer.lib xrPhysics.lib xrXMLParser.lib'}
            else{$flags+='dxerr.lib d3dx9.lib d3dx10.lib d3dx11.lib dxguid.lib d3dcompiler.lib d3d11.lib dxgi.lib nvapi.lib d3d10.lib'}
        }
        $rsp="$private\$project.rsp"
        Set-Content -LiteralPath $rsp -Encoding Unicode -Value ($flags+$objects)
        Write-Host "Linking $name from $($objects.Count) objects"
        $cwd=if($project -eq 'xrRender_R4'){"$axr\SourcesAXR\Layers\xrRenderPC_R4"}else{"$axr\SourcesAXR\$project"}
        Push-Location $cwd
        try { & $env:ComSpec /d /c "call ""$vc"" >nul && link @""$rsp""" } finally {Pop-Location}
        if($LASTEXITCODE){throw "Cannot link $name"}
    }
    foreach($file in 'xrCore','xrAPI','xrScripts','xrParticles','xrSound','xrCDB','xrNetServer','xrGameSpy','xrPhysics','xrXMLParser','ode','tbb','imgui','jpeg62','OpenAL32','D3DCompiler_43','d3dx10_43','d3dx11_43','d3dx9_43'){
        Copy-Item -LiteralPath "$bin\$file.dll" -Destination $out -Force
    }
}finally{Pop-Location}

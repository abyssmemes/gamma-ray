#requires -Version 7.0
[CmdletBinding(DefaultParameterSetName='All')]
param(
    [ValidateRange(1,16)][int]$Jobs=3,
    [Parameter(ParameterSetName='Engine')][switch]$EngineOnly,
    [Parameter(ParameterSetName='Renderer')][switch]$RendererOnly,
    [Parameter(ParameterSetName='GameObjects')][switch]$GameObjectsOnly,
    [switch]$SkipProbe
)
$ErrorActionPreference='Stop'
$priorCL=$env:CL
$priorLink=$env:LINK
Push-Location (Split-Path $PSScriptRoot)
try {
    $locator=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs=& $locator -products '*' -version '[17.0,18.0)' -latest -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if(!$vs){throw 'Visual Studio 2022 Build Tools with C++ x64 are required.'}
    $ms=Join-Path $vs 'MSBuild\Current\Bin\amd64\MSBuild.exe'
    $toolset=(Get-Content -Raw "$vs\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt").Trim()
    node tools/stage.mjs
    if ($LASTEXITCODE){throw 'AXR preparation failed'}
    if(!$EngineOnly -and !$GameObjectsOnly){& "$PSScriptRoot/build-r4-post.ps1"}
    function Get-GammaDependency([string]$Uri,[string]$Digest,[string]$Target,[string]$Check) {
        if(Test-Path -LiteralPath "$Target/$Check"){return}
        $file=Join-Path '.build' ([IO.Path]::GetFileName($Uri))
        if(!(Test-Path -LiteralPath $file) -or (Get-FileHash -LiteralPath $file).Hash -ne $Digest){
            Invoke-WebRequest $Uri -OutFile $file
        }
        if((Get-FileHash -LiteralPath $file).Hash -ne $Digest){throw "Unexpected SHA-256 for $file"}
        [IO.Compression.ZipFile]::ExtractToDirectory((Resolve-Path $file).Path, (Join-Path $PWD $Target), $true)
        if(!(Test-Path -LiteralPath "$Target/$Check")){throw "Missing $Check"}
    }
    $atl="$vs\VC\Tools\MSVC\$toolset\atlmfc"
    if(!(Test-Path "$atl\include\atlstr.h") -or !(Test-Path "$atl\lib\x64\atls.lib")){
        if($toolset -ne '14.44.35207'){throw "Install Visual Studio ATL for toolset $toolset"}
        # VS 17.14 component payloads. Use only the local build cache.
        $packages=@{
            'Headers.base'='f8d375a254b6cfdbe0e7dc4fe7342d6212052068eb6394070dd932c815adb500'
            'X64.base'='6dd0b7f8079c654db2b8fdaebc74900e8418b5204914a77bde93a5b01ac0998c'
        }
        $path="Contents/VC/Tools/MSVC/$toolset/atlmfc"
        foreach ($id in $packages.Keys){
            $hash=$packages[$id]
            $name="Microsoft.VC.14.44.17.14.ATL.$id.vsix"
            $check=if($id -eq 'Headers.base'){"$path/include/atlstr.h"}else{"$path/lib/x64/atls.lib"}
            Get-GammaDependency "https://download.visualstudio.microsoft.com/download/pr/d2fa077f-a814-4fb2-b903-1fca7658d17e/$hash/$name" $hash ".build/atl-$id" $check
        }
        $inc=(Resolve-Path ".build/atl-Headers.base/$path/include").Path
        $lib=(Resolve-Path ".build/atl-X64.base/$path/lib/x64").Path
        $env:CL='/I"'+$inc+'" '+$priorCL
        $env:LINK='/LIBPATH:"'+$lib+'" '+$priorLink
    }
    $id='Microsoft.DXSDK.D3DX.9.29.952.8'
    Get-GammaDependency 'https://api.nuget.org/v3-flatcontainer/microsoft.dxsdk.d3dx/9.29.952.8/microsoft.dxsdk.d3dx.9.29.952.8.nupkg' 'EAD0906AE8A26C18A7525DA7490127A2110F7C58F18293738283E30E97C6EA4B' ".build/axr/SourcesAXR/packages/$id" 'build/native/Microsoft.DXSDK.D3DX.targets'
    if($GameObjectsOnly){
        # Incremental GRE changes to existing xrGame sources. Keep the last
        # complete link manifest for link-gre-xray.ps1 -Only xrGame.
        if(!(Test-Path '.build/axr/OutputDirectory/Intermediate/Release/xrGame/xrGame.tlog/link.command.1.tlog')){
            throw 'Build the full Release target once before using GameObjectsOnly'
        }
        & $ms .build/axr/SourcesAXR/xrGame/xrGame.vcxproj /t:ClCompile "/p:SolutionDir=$PWD\.build\axr\SourcesAXR\" /p:BuildProjectReferences=false /nr:false /p:Configuration=Release /p:Platform=x64 "/p:CL_MPCount=$Jobs" /nologo /clp:ErrorsOnly /fl '/flp:logfile=.build/axr.log;verbosity=normal;encoding=UTF-8'
        if($LASTEXITCODE){throw "MSBuild exited with $LASTEXITCODE"}
        return
    }
    . "$PSScriptRoot/ray-query.ps1"
    Build-GammaRayQuery '.build/axr/SourcesAXR/xrEngine'
    $target=if($EngineOnly){'xrEngine'}elseif($RendererOnly){'xrRender_R4'}else{'xrGame;xrRender_R4;xrParticles'}
    $binaryDirectory='.build/axr/OutputDirectory/Binaries/Release'
    $versions=[ordered]@{
        upstream=git -C Advanced-X-Ray rev-parse HEAD
        toolset=$toolset
        msbuild=(Get-Item $ms).VersionInfo.ProductVersion
        windows=[Environment]::OSVersion.VersionString
        node=node --version
        target=$target
        configuration='Release|x64'
        compilerProcesses=$Jobs
    }
    $versions | ConvertTo-Json | Set-Content .build/environment.json
    Write-Host "Building $target x64 with MSVC $toolset. See .build/axr.log"
    & $ms .build/axr/SourcesAXR/engine.sln "/t:$target" /m:2 /nr:false /p:Configuration=Release /p:Platform=x64 "/p:CL_MPCount=$Jobs" /nologo /clp:ErrorsOnly /fl '/flp:logfile=.build/axr.log;verbosity=normal;encoding=UTF-8'
    if($LASTEXITCODE){throw "MSBuild exited with $LASTEXITCODE"}
    $outputs=@('AdvancedXRay.exe','xrCore.dll')
    if(!$EngineOnly){$outputs+='xrRender_R4.dll'}
    if(!$EngineOnly -and !$RendererOnly){$outputs+=@('xrGame.dll','xrParticles.dll')}
    foreach ($file in $outputs) {
        if(!(Test-Path "$binaryDirectory/$file")){throw "No $file after build"}
    }
    Copy-Item -LiteralPath 'branding/splash.png' -Destination "$binaryDirectory/splash.png"
    if(!$SkipProbe){& "$PSScriptRoot/probe.ps1"}
} finally {
    $env:CL=$priorCL
    $env:LINK=$priorLink
    Pop-Location
}

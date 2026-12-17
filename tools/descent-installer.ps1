#requires -Version 7.0
[CmdletBinding()]
param([ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version='0.1.0',[switch]$UseBuiltGame)
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try {
    $stage="$PWD\.build\descent\installer"
    $game="$PWD\out\Gamma-Ray-Descent"
    $wix="$stage\wix"
    $null=New-Item -ItemType Directory -Force -Path $stage
    function Get-SetupArtifact([string]$Uri,[string]$Name,[string]$Hash){
        $dst=Join-Path $stage $Name
        if(!(Test-Path -LiteralPath $dst)){Invoke-WebRequest $Uri -OutFile $dst}
        if((Get-FileHash -LiteralPath $dst).Hash -ne $Hash){throw "Unexpected SHA256 for $Name"}
    }
    Get-SetupArtifact 'https://github.com/wixtoolset/wix3/releases/download/wix3141rtm/wix314-binaries.zip' 'wix.zip' '6AC824E1642D6F7277D0ED7EA09411A508F6116BA6FAE0AA5F2C7DAA2FF43D31'
    if(!(Test-Path "$wix\light.exe")){[IO.Compression.ZipFile]::ExtractToDirectory("$stage\wix.zip",$wix)}
    $amd='https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/7539ae8b6568ad29ed78a753404351daf3b5cca7'
    Get-SetupArtifact "$amd/Kits/FidelityFX/docs/license.md" 'Kits-FidelityFX-docs-license.md' '32357259B965D6A8001E9E508BA60EDA6034027C5923A7D226FFBAFF813C2BFB'
    Get-SetupArtifact "$amd/3rdpartynotice.md" '3rdpartynotice.md' '3B69B1A1011622557A81B55A9A211DD797D01B8160924A5EC51B4C3432D33A4F'
    $vendor="$PWD\.build\vendor"
    foreach($path in 'DLSS/include/nvsdk_ngx.h','DLSS/lib/Windows_x86_64/x64/nvsdk_ngx_s.lib','XeSS/inc/xess/xess_d3d12.h','FSR/upscalers/include/ffx_upscale.h'){
        if(!(Test-Path "$vendor/$path")){throw "Missing developer SDK file $path"}
    }
    if(!$UseBuiltGame){& ./tools/vault.ps1 -Descent -Recompile}
    $vs=& "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products '*' -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $crt=(Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory | Sort-Object {[version]$_.Parent.Parent.Name} -Descending | Select-Object -First 1).FullName
    if(!$crt){throw 'Missing x64 VC redist folder'}
    $payload=[ordered]@{}
    function Add-SetupFile([string]$Directory,[string]$Name,[string]$Source){
        $file=Get-Item -LiteralPath $Source
        if(!$file.Length){throw "Empty $Name"}
        if($Name -like '*.dll' -and (Get-AuthenticodeSignature $file.FullName).Status -ne 'Valid'){throw "Invalid signature on $Name"}
        $payload.Add("$Directory/$Name",$file.FullName)
    }
    foreach($name in 'Descent.exe','environment.grw','descent.flag','marsh.sfx','SOUND-SOURCES.txt'){
        Add-SetupFile INSTALLFOLDER $name "$game/$name"
    }
    $guide=(Get-Content design/descent.md -Raw).Replace('Распакуйте всю папку и запустите Descent.exe','Запустите Gamma-Ray Descent из меню «Пуск»').Replace('В переносном ZIP доступны нативное и динамическое разрешение. Отдельные библиотеки DLSS, FSR и XeSS остаются в локальной сборке разработчика.','В MSI входят библиотеки NVIDIA DLSS, Intel XeSS и AMD FSR. Выберите режим в настройках, примените изменения и перезапустите игру. Для дополнительных режимов нужен совместимый графический процессор и драйвер с DirectX 12.')
    $guide+="`r`nТехнологии и лицензии`r`nNVIDIA RTX™  /  NVIDIA DLSS SDK`r`nThis software contains source code provided by NVIDIA Corporation.`r`nAMD FidelityFX SDK и Intel XeSS SDK. Условия использования находятся в папке licenses.`r`n"
    Set-Content "$stage/README.txt" $guide -Encoding utf8BOM
    Add-SetupFile INSTALLFOLDER README.txt "$stage/README.txt"
    Add-SetupFile Vault environment.grw "$game/vault/environment.grw"
    foreach($name in 'marsh.grm','marsh.grm.gri','marsh.grm.grs'){
        Add-SetupFile Scenes $name "$game/scenes/$name"
        Add-SetupFile VaultScenes $name "$game/vault/scenes/$name"
    }
    foreach($name in 'marsh.grm.air','marsh.grm.lights'){Add-SetupFile VaultScenes $name "$game/vault/scenes/$name"}
    Add-SetupFile Terrain basin.grh "$game/terrain/basin.grh"
    Add-SetupFile VaultTerrain basin.grh "$game/vault/terrain/basin.grh"
    foreach($name in 'vcruntime140.dll','vcruntime140_1.dll','msvcp140.dll'){Add-SetupFile INSTALLFOLDER $name "$crt/$name"}
    foreach($name in 'amd_fidelityfx_loader_dx12.dll','amd_fidelityfx_upscaler_dx12.dll','libxess.dll','nvngx_dlss.dll'){Add-SetupFile INSTALLFOLDER $name "$game/$name"}
    Add-SetupFile Notices DLSS.txt "$vendor/DLSS/LICENSE.txt"
    Add-SetupFile Notices XeSS.txt "$vendor/XeSS/LICENSE.txt"
    Add-SetupFile Notices FidelityFX.txt "$stage/Kits-FidelityFX-docs-license.md"
    Add-SetupFile Notices AMD-ThirdParty.md "$stage/3rdpartynotice.md"
    # Only ship known, current bytecode. The renderer also validates each cache entry on read.
    foreach($prefix in '','vault-','rt-','vault-rt-'){
        foreach($shader in Get-ChildItem "$game/shader-cache/*.dxbc" | Where-Object Name -Match '^[A-Za-z0-9_]+-(cs|vs|ps)_5_0\.dxbc$'){
            $name=$prefix+$shader.Name
            Add-SetupFile Shaders $name "$game/shader-cache/$name"
        }
        if(!$payload.Contains("Shaders/${prefix}skyPS-ps_5_0.dxbc")){throw 'Warm the native and DXR shader caches first. See design/descent-build.md'}
    }
    # Stable component IDs let MSI repair an individual file and remove only its own files.
    $lines=foreach($entry in $payload.GetEnumerator()){
        $dir,$name=$entry.Key.Split('/')
        $hash=[Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes("Gamma-Ray/Descent/"+$entry.Key))
        $guid=[guid]::new([byte[]]$hash[0..15])
        $id='F'+$guid.ToString('N')
        $key=if($name -eq 'Descent.exe'){'GameExe'}elseif($name -eq 'README.txt'){'Readme'}else{$id}
        $source=[Security.SecurityElement]::Escape($entry.Value)
        @"
<Component Id="C$id" Guid="$guid" Directory="$dir" Win64="yes">
<File Id="$key" Source="$source" Name="$name" />
<RegistryValue Root="HKCU" Key="Software\Gamma-Ray\Descent\Files" Name="$id" Type="integer" Value="1" KeyPath="yes"/>
</Component>
"@
    }
    foreach($dir in 'INSTALLFOLDER','Vault','Scenes','VaultScenes','Terrain','VaultTerrain','Shaders','Notices'){
        $lines+="<Component Id=`"Cleanup$dir`" Directory=`"$dir`" Guid=`"*`" Win64=`"yes`"><RemoveFolder Id=`"Drop$dir`" On=`"uninstall`"/><RegistryValue Root=`"HKCU`" Key=`"Software\Gamma-Ray\Descent\Folders`" Name=`"$dir`" Type=`"integer`" Value=`"1`" KeyPath=`"yes`"/></Component>"
    }
    Set-Content "$stage/files.wxs" ('<Wix xmlns="http://schemas.microsoft.com/wix/2006/wi"><Fragment><ComponentGroup Id="GameFiles">'+($lines -join "`n")+'</ComponentGroup></Fragment></Wix>') -Encoding utf8
    $terms="Условия использования компонентов Gamma-Ray Descent`r`n`r`nВ комплекте есть графические библиотеки сторонних разработчиков. Ниже приведены условия для соответствующих компонентов. Копии сохраняются в папке licenses.`r`n"
    foreach($name in 'DLSS.txt','XeSS.txt','FidelityFX.txt','AMD-ThirdParty.md'){
        $terms+="`r`n"+(Get-Content -LiteralPath $payload["Notices/$name"] -Raw)+"`r`n"
    }
    $escaped=$terms.Replace('\','\\').Replace('{','\{').Replace('}','\}').Replace("`r",'').Replace("`n","\par`n")
    $escaped=$escaped -creplace '[^\x00-\x7f]',{ '\u'+([int][char]$_.Value-65536*([int][char]$_.Value -gt 32767))+'?' }
    Set-Content "$stage/Terms.rtf" ('{\rtf1\ansi\uc1{\fonttbl{\f0 Segoe UI;}}\f0\fs18 '+$escaped+'}') -Encoding ascii
    & "$PSScriptRoot/installer/artwork.ps1" -Stage $stage
    & "$wix/candle.exe" -nologo -arch x64 "-dVersion=$Version" "-dStage=$stage" -out "$stage\" tools/installer/descent.wxs "$stage/files.wxs"
    if($LASTEXITCODE){throw 'WiX compilation failed'}
    $msi="$PWD\out\Gamma-Ray-Descent-$Version-x64.msi"
    $result="$stage\Descent.msi"
    # ICE91 only concerns mixed per-user / machine packages. This MSI is per-user only.
    & "$wix/light.exe" -nologo -sice:ICE91 -ext "$wix/WixUIExtension.dll" -cultures:ru-ru -out $result -pdbout "$stage/descent.wixpdb" "$stage/descent.wixobj" "$stage/files.wixobj"
    if($LASTEXITCODE){throw 'WiX link failed'}
    Move-Item -LiteralPath $result -Destination $msi -Force
    Set-Content "$msi.sha256" ((Get-FileHash $msi).Hash+'  '+[IO.Path]::GetFileName($msi)) -Encoding ascii
    Get-Item $msi | Select-Object FullName,Length
}finally{Pop-Location}

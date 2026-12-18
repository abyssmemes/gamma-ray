#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Target,
    [ValidateSet('Terrain3D','limboai','phantom-camera','godot_dialogue_manager')]
    [string[]]$Name=@('Terrain3D','limboai','phantom-camera')
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$cache=Join-Path $root '.build/sdk-candidates'
$target=(Resolve-Path -LiteralPath $Target).Path
if(!(Test-Path -LiteralPath "$target/project.godot")){throw 'Expected a Godot project'}
$null=New-Item -ItemType Directory -Path $cache,"$target/addons" -Force
$packages=@{
    Terrain3D=@('terrain_3d','https://github.com/TokisanGames/Terrain3D/releases/download/v1.1.0-stable/Terrain3D_v1.1.0-stable.zip','51B78BC758F5759CBC8EAAAB14E5CF4E8661717E265FDD760F5ABF945F15B243')
    limboai=@('limboai','https://github.com/limbonaut/limboai/releases/download/v1.9.0/limboai%2Bv1.9.0.gdextension-4.8.zip','C518D61E2D9E4E8A1224EB2F92181AF6AD3F4F407948DB5B584E9C1CC435DA53')
    'phantom-camera'=@('phantom_camera','https://codeload.github.com/ramokz/phantom-camera/zip/refs/tags/v0.12.1.1','5BEC8A92CA12523C4A9517FD9736989E21A972FE057B8FD50D86D6DE1AA48ECC')
    godot_dialogue_manager=@('dialogue_manager','https://codeload.github.com/nathanhoad/godot_dialogue_manager/zip/refs/tags/v4.2.0','DE456557A3D231F124C9B387A571E55CE2F8B390C8AE31A7B2681236874AA85A')
}
foreach($key in $Name|Sort-Object -Unique){
    $folder,$url,$hash=$packages[$key]
    $file=Join-Path $cache "$key.zip"
    if(!(Test-Path -LiteralPath $file)){Invoke-WebRequest -Uri $url -OutFile $file}
    if((Get-FileHash -LiteralPath $file).Hash -ne $hash){throw "Unexpected hash for $key"}
    $archive=[IO.Compression.ZipFile]::OpenRead($file)
    $base=Join-Path $target "addons/$folder"
    $stamp=Join-Path $base '.gamma-version'
    if(Test-Path -LiteralPath $base){
        $archive.Dispose()
        if(!(Test-Path -LiteralPath $stamp) -or (Get-Content $stamp -Raw).Trim() -ne $hash){
            throw "Existing addon at $base differs. Preserving the local files."
        }
        continue
    }
    $stage=Join-Path $cache ([guid]::NewGuid().ToString('N'))
    try{
        foreach($member in $archive.Entries){
            if(!$member.Name -or $member.FullName -notmatch "^(?:[^/]+/)?addons/$folder/(.+)$"){continue}
            $dest=[IO.Path]::GetFullPath((Join-Path $stage $Matches[1]))
            if(!$dest.StartsWith($stage+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid addon path'}
            $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($member,$dest)
        }
    }finally{$archive.Dispose()}
    Set-Content -LiteralPath "$stage/.gamma-version" -Value $hash
    Move-Item -LiteralPath $stage -Destination $base
}

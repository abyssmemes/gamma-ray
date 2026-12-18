#requires -Version 7.0
[CmdletBinding()]
param(
    [ValidateSet('Terrain3D','limboai','phantom-camera','godot_dialogue_manager')]
    [string[]]$Name=@('Terrain3D','limboai','phantom-camera')
)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$cache=Join-Path $root '.build/sdk-candidates'
$target=Join-Path $root ('.build/addon-check-'+[guid]::NewGuid().ToString('N'))
$exe=Join-Path $root '.build/godot48-standard/Godot_v4.8-stable_win64_console.exe'
$packages=@{
    Terrain3D=@('terrain_3d','https://github.com/TokisanGames/Terrain3D/releases/download/v1.1.0-stable/Terrain3D_v1.1.0-stable.zip','51B78BC758F5759CBC8EAAAB14E5CF4E8661717E265FDD760F5ABF945F15B243')
    limboai=@('limboai','https://github.com/limbonaut/limboai/releases/download/v1.9.0/limboai%2Bv1.9.0.gdextension-4.8.zip','C518D61E2D9E4E8A1224EB2F92181AF6AD3F4F407948DB5B584E9C1CC435DA53')
    'phantom-camera'=@('phantom_camera','https://codeload.github.com/ramokz/phantom-camera/zip/refs/tags/v0.12.1.1','5BEC8A92CA12523C4A9517FD9736989E21A972FE057B8FD50D86D6DE1AA48ECC')
    godot_dialogue_manager=@('dialogue_manager','https://codeload.github.com/nathanhoad/godot_dialogue_manager/zip/refs/tags/v4.2.0','DE456557A3D231F124C9B387A571E55CE2F8B390C8AE31A7B2681236874AA85A')
}
$null=New-Item -ItemType Directory -Path $cache,$target -Force
Write-Host $target
foreach($item in 'project.godot','addons','branding','native'){
    Copy-Item -LiteralPath "$root/sdk/$item" -Destination $target -Recurse
}
$entries=@('"res://addons/gamma_core/plugin.cfg"')
foreach($key in $Name|Sort-Object -Unique){
    $folder,$url,$hash=$packages[$key]
    $file=Join-Path $cache "$key.zip"
    if(!(Test-Path -LiteralPath $file)){Invoke-WebRequest -Uri $url -OutFile $file}
    if((Get-FileHash -LiteralPath $file).Hash -ne $hash){throw "Unexpected hash for $key"}
    $archive=[IO.Compression.ZipFile]::OpenRead($file)
    $base=Join-Path $target "addons/$folder"
    try{
        foreach($member in $archive.Entries){
            if(!$member.Name -or $member.FullName -notmatch "^(?:[^/]+/)?addons/$folder/(.+)$"){continue}
            $dest=[IO.Path]::GetFullPath((Join-Path $base $Matches[1]))
            if(!$dest.StartsWith($base+[IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)){throw 'Invalid addon path'}
            $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
            [IO.Compression.ZipFileExtensions]::ExtractToFile($member,$dest)
        }
    }finally{$archive.Dispose()}
    if(Test-Path "$base/plugin.cfg"){$entries+='"res://addons/'+$folder+'/plugin.cfg"'}
}
$project="$target/project.godot"
& $exe --headless --path $target --editor --import *> "$target-import.log"
if($LASTEXITCODE){throw "Import failed. See $target-import.log"}
$text=Get-Content -LiteralPath $project -Raw
Set-Content -LiteralPath $project -Value ($text.Replace('"res://addons/gamma_core/plugin.cfg"',($entries -join ', ')))
$plugin="$target/addons/gamma_core/plugin.gd"
$code=(Get-Content -LiteralPath $plugin -Raw).Replace('    set_process(true)',"    set_process(true)`n    verify_plugins.call_deferred()")
$checks=@'
func verify_plugins():
    for i in 10:
        await get_tree().process_frame
    for plugin in ProjectSettings.get_setting("editor_plugins/enabled"):
        var key: String = plugin.get_base_dir().get_file()
        assert(EditorInterface.is_plugin_enabled(key),key)
        print("Enabled ",key)
    if FileAccess.file_exists("res://addons/limboai/bin/limboai.gdextension"):
        assert(ClassDB.class_exists("BTPlayer") and ClassDB.class_exists("LimboHSM"))
        print("LimboAI classes OK")
    if FileAccess.file_exists("res://addons/terrain_3d/terrain.gdextension"):
        assert(ClassDB.class_exists("Terrain3D"))
        print("Terrain3D class OK")
    print("ADDONS OK")
'@
Set-Content -LiteralPath $plugin -Value ($code+"`n"+$checks)
& $exe --headless --path $target --editor --quit-after 40 *> "$target-check.log"
Get-Content "$target-check.log" -Tail 14
if(!(Select-String -Path "$target-check.log" -Pattern 'ADDONS OK')){throw 'Plugin initialization failed'}
if($LASTEXITCODE -or (Select-String -Path "$target-check.log","$target-import.log" -Pattern 'ERROR:')){throw 'Addon check failed'}

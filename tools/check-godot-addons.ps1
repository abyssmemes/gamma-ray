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
$null=New-Item -ItemType Directory -Path $cache,$target -Force
Write-Host $target
foreach($item in 'project.godot','branding','native'){
    Copy-Item -LiteralPath "$root/sdk/$item" -Destination $target -Recurse
}
$null=New-Item -ItemType Directory "$target/addons"
Copy-Item -LiteralPath "$root/sdk/addons/gamma_core" -Destination "$target/addons" -Recurse
& "$root/tools/install-godot-addons.ps1" -Target $target -Name $Name
$entries=@('"res://addons/gamma_core/plugin.cfg"')
foreach($addon in Get-ChildItem "$target/addons" -Directory){
    if($addon.Name -ne 'gamma_core' -and (Test-Path "$($addon.FullName)/plugin.cfg")){
        $entries+='"res://addons/'+$addon.Name+'/plugin.cfg"'
    }
}
$project="$target/project.godot"
$text=(Get-Content -LiteralPath $project -Raw) -replace 'enabled=PackedStringArray\(.*\)','enabled=PackedStringArray("res://addons/gamma_core/plugin.cfg")'
if('phantom-camera' -notin $Name){$text=$text -replace '(?m)^PhantomCameraManager=.*$',''}
Set-Content -LiteralPath $project -Value $text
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

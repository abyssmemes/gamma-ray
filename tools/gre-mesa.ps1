#requires -Version 7.0
# Match the Mesa release selected by this GRE fork for MSVC x64.
$ErrorActionPreference='Stop'
$cache=Join-Path (Split-Path $PSScriptRoot) '.build'
$target=Join-Path $cache 'gre-mesa12'
if(!(Test-Path "$target/bin")){
    $zip=Join-Path $cache 'gre-mesa12.zip'
    if(!(Test-Path $zip)){
        Invoke-WebRequest 'https://github.com/godotengine/godot-nir-static/releases/download/25.3.1-3/godot-nir-static-x86_64-msvc-release.zip' -OutFile $zip
    }
    if((Get-FileHash $zip).Hash -ne 'F7796C97657FAB348774906DC938BB46FBFD1E45434244141FC8886E5E4B5530'){throw 'Unexpected Mesa archive'}
    [IO.Compression.ZipFile]::ExtractToDirectory($zip,$target)
}
if(!(Test-Path "$target/godot-mesa/src")){throw "Incomplete Mesa headers in $target"}
$target.Replace('\','/')

#requires -Version 7.0
param([string]$Archives="F:\Call of the Zone\Downloads")
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot
$dest=Join-Path $root '.build/cotz'
$null=New-Item -ItemType Directory -Force -Path $dest,"$dest/appdata","$dest/gamedata","$dest/database/maps","$dest/database/configs"
# Mount only data packs in an isolated local workspace. No binaries or scripts run.
foreach($zip in 'DRXCoTZ1.0.zip','DRXCoTZUpdate1.2.zip'){
    $archive=[IO.Compression.ZipFile]::OpenRead((Join-Path $Archives $zip))
    try{
        foreach($entry in $archive.Entries){
            $name=$entry.FullName -creplace '^S\.T\.A\.L\.K\.E\.R\. - Call of The Zone/',''
            if($name -cnotmatch '^(fsgame\.ltx|database/maps/[a-z0-9_]+\.db|database/configs/(z_)?(configs|ai|spawns|scripts)\.db)$'){continue}
            if($entry.Length -gt 1GB){throw "Unexpected package size $name"}
            $path=Join-Path $dest $name
            if(Test-Path -LiteralPath $path){
                if((Get-Item -LiteralPath $path).Length -ne $entry.Length){throw "Existing pack differs from $zip - $name"}
                continue
            }
            $tmp="$path.$([guid]::NewGuid()).tmp"
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$tmp)
            Move-Item -LiteralPath $tmp -Destination $path
        }
    } finally {$archive.Dispose()}
}
Write-Host "Local CoTZ maps:" (Get-ChildItem -LiteralPath "$dest/database/maps" -Filter *.db).Count

#requires -Version 7.0
param([string]$Levels=".build/local-packs/profile/gamedata/levels",[string]$Layout=".build/yanov-packs/gamma-zones.gru")
$ErrorActionPreference='Stop'
Push-Location (Split-Path $PSScriptRoot)
try{
    $path=(Resolve-Path -LiteralPath $Levels).Path
    $layoutPath=(Resolve-Path -LiteralPath $Layout).Path
    $exe="$PWD/.build/gre-source/bin/godot.windows.editor.x86_64.exe"; $log="$PWD/.build/gre-cform.log"
    $p=Start-Process -FilePath $exe -PassThru -WindowStyle Hidden -ArgumentList @('--headless','--path','sdk','--script',"`"$PWD/tools/godot-mcp/xray-level-test.gd`"",'--quit-after','2400','--max-fps','120','--log-file',"`"$log`"",'--',"`"$path`"","`"$layoutPath`"")
    $null=$p.WaitForExit(35000);Get-Content $log -Tail 17
    if(!$p.HasExited -or $p.ExitCode -or (Select-String -LiteralPath $log -Pattern 'ERROR:') -or !(Select-String -LiteralPath $log -Pattern 'XR LEVELS OK')){throw "CFORM test failed"}
}finally{Pop-Location}

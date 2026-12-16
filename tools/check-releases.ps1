#requires -Version 7.0
[CmdletBinding()]
param([string]$GamePath,[ValidateRange(3,30)][int]$NavCycles=5,[ValidateRange(0,65535)][int]$HeapTraceBytes=0)
$ErrorActionPreference='Stop'
$params=@{NavCycles=$NavCycles;NavWorkers='4';HeapOwners=$true;HeapTraceBytes=$HeapTraceBytes}
if($GamePath){$params.GamePath=$GamePath}
& "$PSScriptRoot/play.ps1" @params
& "$PSScriptRoot/resolve-owners.ps1"
$root=Join-Path $PSScriptRoot '../.build/yanov'
node "$PSScriptRoot/verify-releases.mjs" "$root/gamma-owners.csv" "$root/gamma-owners.tsv" $NavCycles
if($LASTEXITCODE){throw 'Yanov allocation regression or missing symbols'}
& "$PSScriptRoot/resolve-owners.ps1" -Report "$root/gamma-callers.csv"
node "$PSScriptRoot/verify-callers.mjs" $root $NavCycles --symbols --indices --supplies --rain "--bytes=$HeapTraceBytes"
if($LASTEXITCODE){throw 'Invalid allocation stack symbols'}

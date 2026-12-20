param([Parameter(Mandatory=$true)][string]$EngineRoot)
$ErrorActionPreference = 'Stop'
$Run = Join-Path $EngineRoot 'Engine\Build\BatchFiles\RunUAT.bat'
if (!(Test-Path -LiteralPath $Run)) { throw "Missing RunUAT.bat in $EngineRoot" }
$Descriptor = Join-Path $PSScriptRoot 'SuperEasySteamPlugin.uplugin'
$Output = Join-Path ([IO.Path]::GetTempPath()) ('SES-Win64-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $Output | Out-Null
$Log = Join-Path $Output 'Build.log'
$Package = Join-Path $Output 'Package'
Write-Host "Build log and package folder $Output"
& $Run BuildPlugin "-Plugin=$Descriptor" "-Package=$Package" -TargetPlatforms=Win64 -NoP4 2>&1 | Tee-Object -FilePath $Log
if ($LASTEXITCODE -ne 0) { throw "BuildPlugin failed. See $Log" }
Write-Host "BuildPlugin succeeded. Package in $Package"

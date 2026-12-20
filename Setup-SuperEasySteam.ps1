# Example: .\Setup-SuperEasySteam.ps1 -Project 'D:\Games\BadTerritory\BadTerritory.uproject' -GameName 'BadTerritory' -AppId 480
param(
    [Parameter(Mandatory=$true)][string]$Project,
    [Parameter(Mandatory=$true)][string]$GameName,
    [Parameter(Mandatory=$true)][int]$AppId
)
$ErrorActionPreference = 'Stop'
if (-not (Test-Path -LiteralPath $Project -PathType Leaf)) { throw "Project .uproject not found: $Project" }
if ([string]::IsNullOrWhiteSpace($GameName)) { throw 'GameName cannot be empty.' }
if ($GameName -match '[\r\n\[\]]') { throw 'Invalid GameName' }
if ($AppId -le 0) { throw 'AppId must be a positive number.' }
$Project = (Resolve-Path -LiteralPath $Project).Path
$ProjectRoot = Split-Path -Parent $Project
$ConfigDir = Join-Path $ProjectRoot 'Config'
$ConfigFile = Join-Path $ConfigDir 'DefaultEngine.ini'
New-Item -ItemType Directory -Path $ConfigDir -Force | Out-Null
$Stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
Copy-Item -LiteralPath $Project -Destination "$Project.backup_$Stamp"
if (Test-Path -LiteralPath $ConfigFile) { Copy-Item -LiteralPath $ConfigFile -Destination "$ConfigFile.backup_$Stamp" }

# Update .uproject: force-disable the conflicting engine Steam plugins.
$Json = Get-Content -LiteralPath $Project -Raw | ConvertFrom-Json
$Plugins = @()
if ($null -ne $Json.Plugins) { $Plugins = @($Json.Plugins) }
foreach ($Item in @(@('OnlineSubsystemSteam',$false), @('SteamSockets',$false), @('SteamShared',$false), @('SuperEasySteamPlugin',$true))) {
    $Name = [string]$Item[0]
    $Enabled = [bool]$Item[1]
    $Match = @($Plugins | Where-Object { $_.Name -eq $Name })
    if ($Match.Count -gt 0) { foreach ($Entry in $Match) { $Entry.Enabled = $Enabled } }
    else { $Plugins += [pscustomobject]@{ Name = $Name; Enabled = $Enabled } }
}
$Json | Add-Member -NotePropertyName 'Plugins' -NotePropertyValue $Plugins -Force
[System.IO.File]::WriteAllText($Project, ($Json | ConvertTo-Json -Depth 60), (New-Object System.Text.UTF8Encoding $false))

# Keep unrelated sections, settings and drivers. Replace legacy plugin driver entries only.
$Ini = ''
if (Test-Path -LiteralPath $ConfigFile) { $Ini = [string](Get-Content -LiteralPath $ConfigFile -Raw) }
$Ini = [regex]::Replace($Ini, '(?ims)^\[/Script/SuperEasySteamTransport\.SESSteamSocketsNetDriver\][^\r\n]*\r?\n.*?(?=^\[|\z)', '')
$Ini = [regex]::Replace($Ini, '(?im)^(\s*\+NetDriverDefinitions\s*=.*?DriverClassName\s*=\s*")/Script/SuperEasySteamTransport\.SESSteamSocketsNetDriver(".*)$', '${1}/Script/OnlineSubsystemUtils.IpNetDriver${2}')
$Settings = "[SuperEasySteam]`r`nbUseSteam=true`r`nSteamAppId=$AppId`r`nGameName=$GameName`r`n"
$Section = '(?ims)^\[SuperEasySteam\][^\r\n]*(?:\r?\n|\z).*?(?=^\[|\z)'
if ($Ini -match $Section) {
    $Ini = [regex]::Replace($Ini, $Section, {
        param($m)
        $Rest = [regex]::Replace($m.Value, '(?im)^(?:\[SuperEasySteam\][^\r\n]*|[ \t]*(?:bUseSteam|SteamAppId|GameName|bAllowP2PPacketRelay)[ \t]*=[^\r\n]*)(?:\r?\n|\z)', '')
        return $Settings + $Rest
    })
} else { $Ini = $Ini.TrimEnd() + "`r`n`r`n" + $Settings }
[System.IO.File]::WriteAllText($ConfigFile, $Ini, (New-Object System.Text.UTF8Encoding $false))
Write-Host "Super Easy Steam relay configured for $GameName (AppID $AppId). Backups created."
Write-Host 'Check that GameNetDriver resolves to OnlineSubsystemUtils.IpNetDriver before testing.'

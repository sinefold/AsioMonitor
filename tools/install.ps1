param(
    [string]$RealDriverName = "",
    [switch]$Force
)

$ErrorActionPreference = "Stop"

$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)

if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "Run this script from an elevated PowerShell (administrator)."
}

$root = Split-Path -Parent $PSScriptRoot
$source = Join-Path $root "build\win-x64\Release\SineFoldMonitorAsio.dll"

if (-not (Test-Path $source)) {
    throw "Driver not built: $source. Run cmake --build --preset win-x64 first."
}

$regsvr = Join-Path $env:SystemRoot "System32\regsvr32.exe"

# Remove the pre-rebrand installation so the old device does not linger.
$legacyDir = Join-Path $env:ProgramFiles "FourKandles\Monitor"
$legacyDll = Join-Path $legacyDir "FourKandlesMonitorAsio.dll"

if (Test-Path $legacyDll) {
    Start-Process -FilePath $regsvr -ArgumentList "/u", "/s", "`"$legacyDll`"" -Wait | Out-Null
}

if (Test-Path $legacyDir) {
    Remove-Item -Path $legacyDir -Recurse -Force -ErrorAction SilentlyContinue
}

Remove-Item -Path "HKLM:\SOFTWARE\ASIO\FourKandles Monitor" -Recurse -Force -ErrorAction SilentlyContinue

$targetDir = Join-Path $env:ProgramFiles "SineFold\Monitor"
$target = Join-Path $targetDir "SineFoldMonitorAsio.dll"

New-Item -ItemType Directory -Force -Path $targetDir | Out-Null

try {
    Copy-Item -Path $source -Destination $target -Force
}
catch {
    throw "Could not replace $target. Close Dorico, Bitwig, Eclectic and any other ASIO host that may have loaded it, then retry. ($($_.Exception.Message))"
}

$process = Start-Process -FilePath $regsvr -ArgumentList "/s", "`"$target`"" -Wait -PassThru

if ($process.ExitCode -ne 0) {
    throw "regsvr32 failed with exit code $($process.ExitCode)."
}

$settingsDir = Join-Path $env:APPDATA "SineFold\Monitor"
$settingsFile = Join-Path $settingsDir "settings.json"
New-Item -ItemType Directory -Force -Path $settingsDir | Out-Null

if ($Force -or -not (Test-Path $settingsFile)) {
    $settings = [ordered]@{
        version = 2
        realDriverName = $RealDriverName
        activeChain = 0
        fadeMs = 20
        outputTrimDb = 0.0
        trayEnabled = $true
        chains = @(
            [ordered]@{ name = "Monitors"; slots = @() },
            [ordered]@{ name = "Headphones"; slots = @() }
        )
    }

    $json = $settings | ConvertTo-Json -Depth 6
    [System.IO.File]::WriteAllText($settingsFile, $json, [System.Text.UTF8Encoding]::new($false))
    Write-Host "Wrote $settingsFile"
}
elseif (-not [string]::IsNullOrWhiteSpace($RealDriverName)) {
    $settings = Get-Content -Raw $settingsFile | ConvertFrom-Json
    $settings.realDriverName = $RealDriverName
    $json = $settings | ConvertTo-Json -Depth 6
    [System.IO.File]::WriteAllText($settingsFile, $json, [System.Text.UTF8Encoding]::new($false))
    Write-Host "Updated realDriverName in $settingsFile"
}

Write-Host "Installed SineFold Monitor to $target"
if ([string]::IsNullOrWhiteSpace($RealDriverName)) {
    Write-Host "Set realDriverName in $settingsFile to the real ASIO driver's display name (for example, 'MOTU M2')."
}
else {
    Write-Host "Real driver: $RealDriverName"
}
Write-Host "Restart the ASIO host, then select 'SineFold Monitor' as its ASIO device."

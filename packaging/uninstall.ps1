# SineFold Monitor uninstaller for the packaged (zip) build.
#
# Usage: double-click uninstall.cmd, or from an elevated prompt:
#   powershell -ExecutionPolicy Bypass -File uninstall.ps1
#
# Saved chains, EQ and convolution settings are kept unless -RemoveSettings is
# passed or you answer yes at the prompt.

param(
    [switch]$RemoveSettings,
    [switch]$Quiet
)

$ErrorActionPreference = "Stop"

function Test-IsAdministrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

if (-not (Test-IsAdministrator)) {
    Write-Host "Requesting administrator rights..." -ForegroundColor Cyan

    $arguments = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"")

    if ($RemoveSettings) {
        $arguments += "-RemoveSettings"
    }

    if ($Quiet) {
        $arguments += "-Quiet"
    }

    try {
        $process = Start-Process -FilePath "powershell.exe" -ArgumentList $arguments `
            -Verb RunAs -Wait -PassThru
        exit $process.ExitCode
    }
    catch {
        Write-Host "Uninstallation was cancelled at the administrator prompt." -ForegroundColor Yellow
        exit 1
    }
}

if (-not $Quiet -and -not $RemoveSettings) {
    Write-Host ""
    $answer = Read-Host "Also delete your saved chains, EQ and convolution settings? [y/N]"

    if ($answer -match "^\s*[Yy]") {
        $RemoveSettings = $true
    }
}

Write-Host ""
Write-Host "SineFold Monitor uninstaller" -ForegroundColor Cyan
Write-Host "============================"
Write-Host ""

$targetDir = Join-Path $env:ProgramFiles "SineFold\Monitor"
$target = Join-Path $targetDir "SineFoldMonitorAsio.dll"
$regsvr = Join-Path $env:SystemRoot "System32\regsvr32.exe"

if (Test-Path $target) {
    Start-Process -FilePath $regsvr -ArgumentList "/u", "/s", "`"$target`"" -Wait | Out-Null
}

if (Test-Path $targetDir) {
    try {
        Remove-Item -Path $targetDir -Recurse -Force -ErrorAction Stop
    }
    catch {
        throw ("Could not remove $targetDir because an application is using the driver. " +
               "Close Dorico, Bitwig, Eclectic and any other ASIO application, then run " +
               "uninstall.cmd again.")
    }
}

$sineFoldDir = Join-Path $env:ProgramFiles "SineFold"

if ((Test-Path $sineFoldDir) -and
    -not (Get-ChildItem $sineFoldDir -Force -ErrorAction SilentlyContinue)) {
    Remove-Item -Path $sineFoldDir -Force -ErrorAction SilentlyContinue
}

# regsvr32 removes these too; do it explicitly in case the DLL was already gone.
Remove-Item -Path "HKLM:\SOFTWARE\ASIO\SineFold Monitor" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "Registry::HKEY_CLASSES_ROOT\CLSID\{A3E7B2C4-5D19-4F8A-9C61-2E4B7D0F8A35}" `
    -Recurse -Force -ErrorAction SilentlyContinue

# Pre-rebrand leftovers.
Remove-Item -Path "HKLM:\SOFTWARE\ASIO\FourKandles Monitor" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path (Join-Path $env:ProgramFiles "FourKandles\Monitor") -Recurse -Force `
    -ErrorAction SilentlyContinue

if ($RemoveSettings) {
    $settingsDir = Join-Path $env:APPDATA "SineFold\Monitor"
    Remove-Item -Path $settingsDir -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "Removed settings from $settingsDir"
}
elseif (Test-Path (Join-Path $env:APPDATA "SineFold\Monitor\settings.json")) {
    Write-Host "Kept your settings in $(Join-Path $env:APPDATA 'SineFold\Monitor')."
}

Write-Host ""
Write-Host "SineFold Monitor is uninstalled." -ForegroundColor Green
Write-Host "Close and reopen any ASIO application that was using it."

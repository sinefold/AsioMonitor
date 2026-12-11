# SineFold Monitor installer for the packaged (zip) build.
#
# Usage: double-click install.cmd, or from an elevated prompt:
#   powershell -ExecutionPolicy Bypass -File install.ps1 -RealDriverName "MOTU M2"

param(
    [string]$RealDriverName = "",
    [switch]$Quiet
)

$ErrorActionPreference = "Stop"

function Test-IsAdministrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = [Security.Principal.WindowsPrincipal]::new($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Relaunch-Elevated {
    Write-Host "Requesting administrator rights..." -ForegroundColor Cyan

    $arguments = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$PSCommandPath`"")

    if (-not [string]::IsNullOrWhiteSpace($RealDriverName)) {
        $arguments += @("-RealDriverName", "`"$RealDriverName`"")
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
        Write-Host "Installation was cancelled at the administrator prompt." -ForegroundColor Yellow
        exit 1
    }
}

function Get-AsioDrivers {
    $root = "HKLM:\SOFTWARE\ASIO"

    if (-not (Test-Path $root)) {
        return @()
    }

    $drivers = @()

    foreach ($key in Get-ChildItem $root -ErrorAction SilentlyContinue) {
        $name = $key.PSChildName

        if ($name -eq "SineFold Monitor") {
            continue
        }

        $description = ""

        try {
            $description = [string] (Get-ItemProperty -Path $key.PSPath -ErrorAction Stop).Description
        }
        catch {
        }

        $drivers += [pscustomobject]@{
            Name        = $name
            Description = $description
        }
    }

    return @($drivers | Sort-Object Name)
}

function Select-RealDriver {
    param([object[]] $Drivers)

    if ($Drivers.Count -eq 0) {
        Write-Host "No ASIO drivers were found in HKLM\SOFTWARE\ASIO." -ForegroundColor Yellow
        Write-Host "Install your audio interface's ASIO driver first, or type its driver name now."
        Write-Host "You can also leave this empty and choose the driver later in the control panel."

        if ($Quiet) {
            return ""
        }

        return (Read-Host "ASIO driver name").Trim()
    }

    Write-Host ""
    Write-Host "Available ASIO drivers:" -ForegroundColor Cyan

    for ($index = 0; $index -lt $Drivers.Count; $index++) {
        $driver = $Drivers[$index]
        $label = $driver.Name

        if (-not [string]::IsNullOrWhiteSpace($driver.Description) -and
            $driver.Description -ne $driver.Name) {
            $label = "$label - $($driver.Description)"
        }

        Write-Host ("  {0}. {1}" -f ($index + 1), $label)
    }

    if ($Quiet) {
        return $Drivers[0].Name
    }

    while ($true) {
        $answer = Read-Host ("Select your audio interface's ASIO driver [1-{0}] (Enter for 1)" -f $Drivers.Count)

        if ([string]::IsNullOrWhiteSpace($answer)) {
            $answer = "1"
        }

        $selection = 0

        if ([int]::TryParse($answer, [ref] $selection) -and
            $selection -ge 1 -and $selection -le $Drivers.Count) {
            return $Drivers[$selection - 1].Name
        }

        Write-Host ("Enter a number between 1 and {0}." -f $Drivers.Count) -ForegroundColor Yellow
    }
}

function Install-VCRuntime {
    $system32 = Join-Path $env:SystemRoot "System32"
    $required = @("vcruntime140.dll", "vcruntime140_1.dll", "msvcp140.dll")
    $missing = @($required | Where-Object { -not (Test-Path (Join-Path $system32 $_)) })

    if ($missing.Count -eq 0) {
        return
    }

    Write-Host ""
    Write-Host "The Microsoft Visual C++ 2015-2022 x64 runtime is missing." -ForegroundColor Yellow
    Write-Host "Installing it from the package (this can take a minute)..."

    $redist = Join-Path $PSScriptRoot "vc_redist.x64.exe"

    if (-not (Test-Path $redist)) {
        throw ("The Visual C++ runtime is not installed and vc_redist.x64.exe is not in the " +
               "package. Install it from https://aka.ms/vs/17/release/vc_redist.x64.exe and " +
               "run install.cmd again.")
    }

    $process = Start-Process -FilePath $redist -ArgumentList "/install", "/quiet", "/norestart" `
        -Wait -PassThru

    # 0 = success, 1638 = a newer version is already installed, 3010 = reboot required.
    if ($process.ExitCode -notin @(0, 1638, 3010)) {
        throw ("The Visual C++ runtime installer failed with exit code " +
               "$($process.ExitCode). Install it manually from " +
               "https://aka.ms/vs/17/release/vc_redist.x64.exe and run install.cmd again.")
    }

    Write-Host "Visual C++ runtime installed." -ForegroundColor Green
}

function Write-Settings {
    param([string] $DriverName)

    $settingsDir = Join-Path $env:APPDATA "SineFold\Monitor"
    New-Item -ItemType Directory -Force -Path $settingsDir | Out-Null
    $settingsFile = Join-Path $settingsDir "settings.json"

    $settings = $null

    if (Test-Path $settingsFile) {
        try {
            $settings = Get-Content -Raw $settingsFile | ConvertFrom-Json
        }
        catch {
            Copy-Item -Path $settingsFile -Destination "$settingsFile.bak" -Force
            Write-Host "The existing settings file could not be read; a backup was kept as" -ForegroundColor Yellow
            Write-Host "$settingsFile.bak" -ForegroundColor Yellow
            $settings = $null
        }
    }

    if ($null -eq $settings) {
        $settings = [ordered]@{
            version        = 4
            realDriverName = $DriverName
            activeChain    = 0
            fadeMs         = 20
            outputTrimDb   = 0.0
            trayEnabled    = $true
            chains         = @(
                [ordered]@{ name = "Monitors"; slots = @() },
                [ordered]@{ name = "Headphones"; slots = @() }
            )
        }
    }
    else {
        if ($settings.PSObject.Properties.Name -notcontains "realDriverName") {
            $settings | Add-Member -NotePropertyName realDriverName -NotePropertyValue "" -Force
        }

        $settings.realDriverName = $DriverName
    }

    $json = $settings | ConvertTo-Json -Depth 20
    [IO.File]::WriteAllText($settingsFile, $json, [Text.UTF8Encoding]::new($false))
    return $settingsFile
}

if (-not (Test-IsAdministrator)) {
    Relaunch-Elevated
}

$dllName = "SineFoldMonitorAsio.dll"
$source = Join-Path $PSScriptRoot $dllName

if (-not (Test-Path $source)) {
    throw "The package is incomplete: $dllName was not found next to install.ps1."
}

Write-Host ""
Write-Host "SineFold Monitor installer" -ForegroundColor Cyan
Write-Host "=========================="
Write-Host ""

if ([string]::IsNullOrWhiteSpace($RealDriverName)) {
    if ($Quiet) {
        throw "-Quiet requires -RealDriverName."
    }

    $RealDriverName = Select-RealDriver -Drivers @(Get-AsioDrivers)
}

Install-VCRuntime

# Remove the pre-rebrand installation so the old device does not linger.
$legacyDir = Join-Path $env:ProgramFiles "FourKandles\Monitor"
$legacyDll = Join-Path $legacyDir "FourKandlesMonitorAsio.dll"
$regsvr = Join-Path $env:SystemRoot "System32\regsvr32.exe"

if (Test-Path $legacyDll) {
    Start-Process -FilePath $regsvr -ArgumentList "/u", "/s", "`"$legacyDll`"" -Wait | Out-Null
}

if (Test-Path $legacyDir) {
    Remove-Item -Path $legacyDir -Recurse -Force -ErrorAction SilentlyContinue
}

Remove-Item -Path "HKLM:\SOFTWARE\ASIO\FourKandles Monitor" -Recurse -Force -ErrorAction SilentlyContinue

Write-Host ""
Write-Host "Installing the driver..."
Write-Host ""

$targetDir = Join-Path $env:ProgramFiles "SineFold\Monitor"
$target = Join-Path $targetDir $dllName
New-Item -ItemType Directory -Force -Path $targetDir | Out-Null

$copied = $false

for ($attempt = 1; $attempt -le 3; $attempt++) {
    try {
        Copy-Item -Path $source -Destination $target -Force -ErrorAction Stop
        $copied = $true
        break
    }
    catch {
        if ($Quiet -or $attempt -eq 3) {
            break
        }

        Write-Host ""
        Write-Host "The installed driver is in use, so it could not be replaced." -ForegroundColor Yellow
        Write-Host "Close Dorico, Bitwig, Eclectic and any other ASIO application, then press Enter to retry."
        Read-Host | Out-Null
    }
}

if (-not $copied) {
    throw ("Could not replace $target. Close every application that uses the driver " +
           "and run install.cmd again.")
}

$process = Start-Process -FilePath $regsvr -ArgumentList "/s", "`"$target`"" -Wait -PassThru

if ($process.ExitCode -ne 0) {
    throw ("Registering the driver failed (regsvr32 exit code $($process.ExitCode)). " +
           "Try running install.cmd again from an administrator prompt.")
}

$settingsFile = Write-Settings -DriverName $RealDriverName

Write-Host ""
Write-Host "SineFold Monitor is installed." -ForegroundColor Green
Write-Host ""
Write-Host "Driver:   $target"
Write-Host "Settings: $settingsFile"

if ([string]::IsNullOrWhiteSpace($RealDriverName)) {
    Write-Host "Real ASIO driver: not chosen yet. Pick it under Device in the control panel."
}
else {
    Write-Host "Real ASIO driver: $RealDriverName"
}

Write-Host ""
Write-Host "Next steps:"
Write-Host "  1. Open your ASIO application (for example your DAW or notation app)."
Write-Host "  2. Select 'SineFold Monitor' as its ASIO device."
Write-Host "  3. Open the application's ASIO control panel to reach the SineFold panel."
Write-Host ""
Write-Host "Close and reopen the application if it was already running."

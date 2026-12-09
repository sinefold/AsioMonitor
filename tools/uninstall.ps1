$ErrorActionPreference = "Stop"

$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = [Security.Principal.WindowsPrincipal]::new($identity)

if (-not $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    throw "Run this script from an elevated PowerShell (administrator)."
}

$regsvr = Join-Path $env:SystemRoot "System32\regsvr32.exe"

function Remove-Driver([string]$directory, [string]$dllName) {
    $dll = Join-Path $directory $dllName

    if (Test-Path $dll) {
        Start-Process -FilePath $regsvr -ArgumentList "/u", "/s", "`"$dll`"" -Wait | Out-Null
    }

    if (Test-Path $directory) {
        Remove-Item -Path $directory -Recurse -Force
    }
}

Remove-Driver (Join-Path $env:ProgramFiles "SineFold\Monitor") "SineFoldMonitorAsio.dll"
Remove-Driver (Join-Path $env:ProgramFiles "FourKandles\Monitor") "FourKandlesMonitorAsio.dll"

Remove-Item -Path "HKLM:\SOFTWARE\ASIO\SineFold Monitor" -Recurse -Force -ErrorAction SilentlyContinue
Remove-Item -Path "HKLM:\SOFTWARE\ASIO\FourKandles Monitor" -Recurse -Force -ErrorAction SilentlyContinue

Write-Host "Removed the SineFold Monitor driver and its registration."
Write-Host "Settings remain in $env:APPDATA\SineFold\Monitor."

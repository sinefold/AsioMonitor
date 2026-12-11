# Builds the distributable SineFold Monitor package locally.
#
# Usage (from the repo root):
#   pwsh tools/package.ps1
#   pwsh tools/package.ps1 -SkipBuild -SkipTests
#
# Produces:
#   dist/SineFoldMonitor-<version>-win-x64.zip
#   dist/SineFoldMonitor-<version>-win-x64.zip.sha256
#
# The zip contains the driver DLL, double-click install/uninstall scripts,
# the AGPL licence, third-party notices and the Visual C++ redistributable.
# Upload it with: gh release create v<version> <zip> <sha256> --prerelease

param(
    [string]$Version = "",
    [switch]$SkipBuild,
    [switch]$SkipTests,
    [switch]$NoRedist
)

$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot

if ([string]::IsNullOrWhiteSpace($Version)) {
    $cmakeLists = Get-Content -Raw (Join-Path $root "CMakeLists.txt")

    if ($cmakeLists -match "project\s*\(\s*SineFoldMonitor\s+VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)") {
        $Version = $Matches[1]
    }
    else {
        throw "Could not read the project version from CMakeLists.txt; pass -Version."
    }
}

$packageName = "SineFoldMonitor-$Version-win-x64"
$distDir = Join-Path $root "dist"
$stageDir = Join-Path $distDir $packageName
$dll = Join-Path $root "build\win-x64\Release\SineFoldMonitorAsio.dll"
$zip = Join-Path $distDir "$packageName.zip"
$hashFile = "$zip.sha256"

if (-not $SkipBuild) {
    Write-Host "Building Release..." -ForegroundColor Cyan
    & cmake --build --preset win-x64

    if ($LASTEXITCODE -ne 0) {
        throw "Build failed with exit code $LASTEXITCODE."
    }

    if (-not $SkipTests) {
        Write-Host "Running tests..." -ForegroundColor Cyan
        & ctest --preset win-x64

        if ($LASTEXITCODE -ne 0) {
            throw "Tests failed with exit code $LASTEXITCODE."
        }
    }
}

if (-not (Test-Path $dll)) {
    throw "Driver not found: $dll. Build it first (cmake --build --preset win-x64)."
}

Write-Host "Staging $packageName..." -ForegroundColor Cyan

if (Test-Path $stageDir) {
    Remove-Item -Path $stageDir -Recurse -Force
}

New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

Copy-Item -Path $dll -Destination (Join-Path $stageDir "SineFoldMonitorAsio.dll")
Copy-Item -Path (Join-Path $root "packaging\install.cmd") -Destination $stageDir
Copy-Item -Path (Join-Path $root "packaging\install.ps1") -Destination $stageDir
Copy-Item -Path (Join-Path $root "packaging\uninstall.cmd") -Destination $stageDir
Copy-Item -Path (Join-Path $root "packaging\uninstall.ps1") -Destination $stageDir
Copy-Item -Path (Join-Path $root "LICENSE") -Destination (Join-Path $stageDir "LICENSE.txt")
Copy-Item -Path (Join-Path $root "THIRD-PARTY-NOTICES.md") `
    -Destination (Join-Path $stageDir "THIRD-PARTY-NOTICES.txt")

$packageReadme = Get-Content -Raw (Join-Path $root "packaging\README.txt")
$packageReadme = $packageReadme -replace "@VERSION@", $Version
[IO.File]::WriteAllText((Join-Path $stageDir "README.txt"), $packageReadme,
    [Text.UTF8Encoding]::new($false))

if (-not $NoRedist) {
    $cacheDir = Join-Path $distDir "cache"
    $redist = Join-Path $cacheDir "vc_redist.x64.exe"
    New-Item -ItemType Directory -Force -Path $cacheDir | Out-Null

    if (-not (Test-Path $redist)) {
        Write-Host "Downloading the Visual C++ redistributable..." -ForegroundColor Cyan
        Invoke-WebRequest -Uri "https://aka.ms/vs/17/release/vc_redist.x64.exe" `
            -OutFile $redist -UseBasicParsing
    }

    $signature = Get-AuthenticodeSignature -FilePath $redist

    if ($signature.Status -ne "Valid") {
        throw ("The downloaded vc_redist.x64.exe does not have a valid Microsoft " +
               "signature (status: $($signature.Status)). Refusing to package it.")
    }

    if ($signature.SignerCertificate.Subject -notmatch "O=Microsoft Corporation") {
        throw "vc_redist.x64.exe is not signed by Microsoft Corporation."
    }

    Copy-Item -Path $redist -Destination $stageDir
}

if (Test-Path $zip) {
    Remove-Item -Path $zip -Force
}

Write-Host "Creating $zip..." -ForegroundColor Cyan
Compress-Archive -Path (Join-Path $stageDir "*") -DestinationPath $zip -CompressionLevel Optimal

$hash = (Get-FileHash -Path $zip -Algorithm SHA256).Hash.ToLowerInvariant()
$hashLine = "{0}  {1}" -f $hash, (Split-Path -Leaf $zip)
[IO.File]::WriteAllText($hashFile, $hashLine + "`n", [Text.UTF8Encoding]::new($false))

$sizeMb = [math]::Round((Get-Item $zip).Length / 1MB, 1)

Write-Host ""
Write-Host "Package ready: $zip ($sizeMb MB)" -ForegroundColor Green
Write-Host "SHA-256: $hash"
Write-Host "Checksum file: $hashFile"
Write-Host ""
Write-Host "Upload it with:"
Write-Host "  gh release create v$Version `"$zip`" `"$hashFile`" --prerelease --title `"SineFold Monitor $Version (pre-release)`" --notes-file docs/releases/$Version.md"

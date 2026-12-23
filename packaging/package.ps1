# Builds VAULT for installing (I1): a Release build, gathered with everything it needs into
# build\package\VAULT (runs on any Windows 10/11 PC, no MSYS2), then the installer
# build\installer\VAULT-Setup-<version>.exe with Inno Setup 6 (packaging\vault.iss).
#
#   powershell -ExecutionPolicy Bypass -File packaging\package.ps1
#   ... -NoInstaller   only the folder (e.g. before Inno Setup is installed)
#
# Needs: MSYS2 UCRT64 (g++, CMake, Ninja, Qt 6, libsodium, SQLite) in C:\msys64, and for the
# installer Inno Setup 6. Everything it writes goes under build\ (git-ignored).
param([switch]$NoInstaller)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$msysBin = 'C:\msys64\ucrt64\bin'
$ldd = 'C:\msys64\usr\bin\ldd.exe'
$env:PATH = "$msysBin;$env:PATH"

function Invoke-Step([string]$what, [scriptblock]$command) {
    Write-Host "== $what"
    & $command
    if ($LASTEXITCODE -ne 0) { throw "$what failed (exit code $LASTEXITCODE)" }
}

# The version, from project(Vault VERSION x.y.z) in CMakeLists.txt.
$cmakeText = Get-Content (Join-Path $root 'CMakeLists.txt') -Raw
if ($cmakeText -notmatch 'project\(Vault VERSION (\d+\.\d+\.\d+)') { throw 'No version in CMakeLists.txt' }
$version = $Matches[1]

# 1. A Release build of the program (not the tests).
$release = Join-Path $root 'build\release'
Invoke-Step 'Configure (Release)' { cmake -S $root -B $release -G Ninja -DCMAKE_BUILD_TYPE=Release }
Invoke-Step 'Build vault.exe' { cmake --build $release --target vault }

# 2. A clean folder with vault.exe and Qt's files (windeployqt6 comes with Qt).
$stage = Join-Path $root 'build\package\VAULT'
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item (Join-Path $release 'vault.exe') $stage
# Qt's own words (its Yes / No / Cancel buttons) in VAULT's languages only (L3), in translations\.
Invoke-Step 'Gather Qt' {
    windeployqt6 --release --translations fr,es,de,pt_BR --no-system-d3d-compiler --no-opengl-sw --no-quick-import `
        (Join-Path $stage 'vault.exe')
}

# 3. Every other DLL they use that comes from MSYS2 (the compiler's runtime, libsodium, SQLite,
#    ICU, ...): asked from ldd by name, copied from MSYS2's own folder; Windows' own DLLs are
#    not there, so they are left out. Repeated until nothing new is needed.
do {
    $added = 0
    $binaries = Get-ChildItem $stage -Recurse -Include *.exe, *.dll
    foreach ($binary in $binaries) {
        foreach ($line in (& $ldd $binary.FullName 2>$null)) {
            if ($line -match '^\s*(\S+\.dll)\s+=>') {
                $name = $Matches[1]
                $source = Join-Path $msysBin $name
                $target = Join-Path $stage $name
                if ((Test-Path $source) -and -not (Test-Path $target) -and
                    -not (Get-ChildItem $stage -Recurse -Filter $name)) {
                    Copy-Item $source $target
                    $added++
                }
            }
        }
    }
} while ($added -gt 0)

$files = Get-ChildItem $stage -Recurse -File
$sizeMb = [math]::Round(($files | Measure-Object Length -Sum).Sum / 1MB, 1)
Write-Host "== VAULT $version gathered in $stage ($($files.Count) files, $sizeMb MB)"

# 4. The installer.
if ($NoInstaller) { return }
$iscc = @(
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe",
    "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) {
    throw 'Inno Setup 6 was not found. Install it from https://jrsoftware.org/isdl.php, or run with -NoInstaller.'
}
$output = Join-Path $root 'build\installer'
Invoke-Step 'Make the installer' {
    & $iscc "/DAppVersion=$version" "/DSourceDir=$stage" "/DOutputDir=$output" `
        "/DIconFile=$(Join-Path $root 'resources\vault.ico')" (Join-Path $PSScriptRoot 'vault.iss')
}
Write-Host "== Installer: $(Join-Path $output "VAULT-Setup-$version.exe")"

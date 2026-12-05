# N6Pilot - install build prerequisites on Windows (no admin rights needed).
#
#   powershell -ExecutionPolicy Bypass -File Tools\environment_install\install-prereqs-windows.ps1
#
# Installs:
#   - host GCC (MinGW-w64, WinLibs) for the SITL board
#   - Arm GNU Toolchain (arm-none-eabi-gcc) for STM32N6 boards
#   - Python packages for the SITL helper tools
# Python 3.10+ and git must already be installed.
param(
    [string]$Prefix = (Join-Path $env:USERPROFILE ".n6pilot"),
    [string]$ArmVersion = "15.2.rel1"
)
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

function Add-UserPath([string]$dir) {
    $cur = [Environment]::GetEnvironmentVariable("Path", "User")
    if (($cur -split ";") -notcontains $dir) {
        [Environment]::SetEnvironmentVariable("Path", ($cur.TrimEnd(";") + ";" + $dir), "User")
        Write-Host "added to user PATH: $dir"
    }
    if (($env:Path -split ";") -notcontains $dir) { $env:Path += ";$dir" }
}

New-Item -ItemType Directory -Force $Prefix | Out-Null

# 1. Host compiler for SITL: MinGW-w64 GCC >= 11 (C++17). Older MinGW.org GCC is not enough.
function Get-GccMajor {
    $gxx = Get-Command g++ -ErrorAction SilentlyContinue
    if (-not $gxx) { return 0 }
    try { $v = (cmd /c "`"$($gxx.Source)`" -dumpversion 2>nul") } catch { return 0 }
    if (-not $v) { return 0 }
    return [int](("$v".Trim()) -split "\.")[0]
}
if ((Get-GccMajor) -ge 11) {
    Write-Host "host g++ found: $((Get-Command g++).Source)"
} else {
    Write-Host "installing MinGW-w64 GCC (WinLibs) with winget ..."
    winget install --id BrechtSanders.WinLibs.POSIX.UCRT -e `
        --accept-package-agreements --accept-source-agreements --disable-interactivity
    $env:Path = [Environment]::GetEnvironmentVariable("Path", "User") + ";" + [Environment]::GetEnvironmentVariable("Path", "Machine")
    if ((Get-GccMajor) -lt 11) {
        Write-Warning "g++ on PATH is still older than 11 (an old MinGW may come first). Put the WinLibs mingw64\bin folder before it in PATH."
    }
}

# 2. Arm GNU Toolchain
$armName = "arm-gnu-toolchain-$ArmVersion-mingw-w64-x86_64-arm-none-eabi"
$armDir = Join-Path $Prefix $armName
if (Test-Path (Join-Path $armDir "bin\arm-none-eabi-gcc.exe")) {
    Write-Host "Arm GNU Toolchain found: $armDir"
} else {
    $url = "https://developer.arm.com/-/media/Files/downloads/gnu/$ArmVersion/binrel/$armName.zip"
    $zip = Join-Path $env:TEMP "$armName.zip"
    Write-Host "downloading $url ..."
    Invoke-WebRequest -Uri $url -OutFile $zip
    Write-Host "extracting ..."
    New-Item -ItemType Directory -Force $armDir | Out-Null   # the zip has no top-level folder
    tar -xf $zip -C $armDir
    Remove-Item $zip
}
Add-UserPath (Join-Path $armDir "bin")

# 3. Python packages: code generators (waf configure) + Tools/vision (SITL camera, display viewer, NPU server)
Write-Host "installing Python packages ..."
python -m pip install --user -q -r (Join-Path $PSScriptRoot "requirements-build.txt") -r (Join-Path $PSScriptRoot "..\vision\requirements.txt")

Write-Host ""
Write-Host "Done. Open a new terminal, then:"
Write-Host "  python waf configure --board sitl ; python waf persondetect"
Write-Host "  python waf configure --board N6570-DK ; python waf persondetect"

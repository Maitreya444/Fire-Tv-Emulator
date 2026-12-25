# build-cores.ps1 — builds the emulator cores with the Android NDK and copies
# them into the app as app/src/main/jniLibs/<abi>/lib<name>_libretro.so.
#
# First add the cores (once), from the repository root:
#   git submodule add https://github.com/libretro/libretro-fceumm cores/fceumm
#   (see cores/README.md for all four)
#
# Then run, in PowerShell from the repository root:
#   .\scripts\build-cores.ps1                  # every core found in cores/
#   .\scripts\build-cores.ps1 -Cores fceumm    # just one
#
# Needs the NDK: Android Studio > SDK Manager > SDK Tools > NDK (Side by side).

param(
    [string[]]$Cores = @(),
    [string]$Ndk = $env:ANDROID_NDK_HOME
)
$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot

# Folder in cores/ -> library name the app looks for (Console.core in Games.kt).
$Names = @{
    "fceumm"          = "fceumm"
    "gambatte"        = "gambatte"
    "genesis-plus-gx" = "genesis_plus_gx"
    "snes9x2010"      = "snes9x2010"
}
$Abis = @("armeabi-v7a", "arm64-v8a")  # 32-bit for older sticks, 64-bit for newer

if (-not $Ndk) {
    $sdk = if ($env:ANDROID_HOME) { $env:ANDROID_HOME } else { Join-Path $env:LOCALAPPDATA "Android\Sdk" }
    $ndkRoot = Join-Path $sdk "ndk"
    if (-not (Test-Path $ndkRoot)) { throw "NDK not found. Install it from Android Studio's SDK Manager." }
    $Ndk = (Get-ChildItem $ndkRoot -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
}
$NdkBuild = Join-Path $Ndk "ndk-build.cmd"
Write-Host "Using NDK: $Ndk"

if ($Cores.Count -eq 0) { $Cores = $Names.Keys | Where-Object { Test-Path (Join-Path $Root "cores\$_") } }
if ($Cores.Count -eq 0) { throw "No cores in cores/. Add them first (see cores/README.md)." }

foreach ($core in $Cores) {
    $dir = Join-Path $Root "cores\$core"
    $mk = Get-ChildItem $dir -Recurse -Filter "Android.mk" |
        Where-Object { $_.Directory.Name -eq "jni" } | Select-Object -First 1
    if (-not $mk) { Write-Warning "${core}: no jni/Android.mk found, skipped"; continue }
    $project = $mk.Directory.Parent.FullName
    Write-Host "`n== Building $core in $project"
    & $NdkBuild -C $project "APP_ABI=$($Abis -join ' ')" "-j$([Environment]::ProcessorCount)"
    if ($LASTEXITCODE -ne 0) { throw "$core failed to build" }

    foreach ($abi in $Abis) {
        $so = Get-ChildItem (Join-Path $project "libs\$abi") -Filter "*.so" | Select-Object -First 1
        if (-not $so) { throw "${core}: no .so produced for $abi" }
        $dest = Join-Path $Root "app\src\main\jniLibs\$abi"
        New-Item -ItemType Directory -Force $dest | Out-Null
        Copy-Item $so.FullName (Join-Path $dest "lib$($Names[$core])_libretro.so") -Force
        Write-Host "   $abi -> lib$($Names[$core])_libretro.so"
    }
}
Write-Host "`nDone. Rebuild and reinstall the app in Android Studio."

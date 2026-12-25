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
    # Same SDK as Gradle: local.properties first (written as F\:/Android/Sdk or
    # F\:\\Android\\Sdk), then ANDROID_HOME, then Android Studio's default folder.
    $sdk = $null
    $localProps = Join-Path $Root "local.properties"
    if (Test-Path $localProps) {
        $line = Get-Content $localProps | Where-Object { $_ -match '^\s*sdk\.dir\s*=' } | Select-Object -First 1
        if ($line) { $sdk = ($line -replace '^\s*sdk\.dir\s*=\s*', '') -replace '\\(.)', '$1' }
    }
    if (-not $sdk) { $sdk = $env:ANDROID_HOME }
    if (-not $sdk) { $sdk = Join-Path $env:LOCALAPPDATA "Android\Sdk" }
    $ndkRoot = Join-Path $sdk "ndk"
    if (-not (Test-Path $ndkRoot)) { throw "NDK not found. Install it from Android Studio's SDK Manager." }
    $Ndk = (Get-ChildItem $ndkRoot -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
}
$NdkBuild = Join-Path $Ndk "ndk-build.cmd"
Write-Host "Using NDK: $Ndk"

if ($Cores.Count -eq 0) { $Cores = $Names.Keys | Where-Object { Test-Path (Join-Path $Root "cores\$_") } }
if ($Cores.Count -eq 0) { throw "No cores in cores/. Add them first (see cores/README.md)." }

# ndk-build can't handle spaces in paths. If this folder has one, build through
# a temporary junction (a folder link) whose path has none.
$BuildRoot = $Root
$Link = $null
if ($Root -match '\s') {
    $linkParent = @($env:TEMP, $env:PUBLIC, "$env:SystemDrive\") |
        Where-Object { $_ -and $_ -notmatch '\s' -and (Test-Path $_) } | Select-Object -First 1
    # Always the same name, so a second run only rebuilds what changed.
    $Link = Join-Path $linkParent "khel-cores"
    $old = Get-Item $Link -ErrorAction SilentlyContinue
    if ($old) {
        if ($old.LinkType -ne "Junction") { throw "$Link is in the way. Move it, then try again." }
        [IO.Directory]::Delete($Link)  # left over from an interrupted build
    }
    New-Item -ItemType Junction -Path $Link -Target $Root | Out-Null
    $BuildRoot = $Link
}

try {
    foreach ($core in $Cores) {
        $dir = Join-Path $Root "cores\$core"
        $mk = Get-ChildItem $dir -Recurse -Filter "Android.mk" |
            Where-Object { $_.Directory.Name -eq "jni" } | Select-Object -First 1
        if (-not $mk) { Write-Warning "${core}: no jni/Android.mk found, skipped"; continue }
        $project = $BuildRoot + $mk.Directory.Parent.FullName.Substring($Root.Length)
        # Build output goes to build/ (ignored by Git), so the submodule stays clean.
        $out = "$BuildRoot\build\cores\$core".Replace('\', '/')
        Write-Host "`n== Building $core in $project"
        # An absolute NDK_PROJECT_PATH matters: with a relative one, the cores'
        # makefiles look for their sources in jni/jni/.
        # -O3: the NDK builds for small size by default, which costs frame time.
        # APP_SHORT_COMMANDS keeps the link command under Windows' length limit.
        & $NdkBuild -C $project "NDK_PROJECT_PATH=$($project.Replace('\', '/'))" "APP_ABI=$($Abis -join ' ')" "APP_SHORT_COMMANDS=true" "APP_CFLAGS=-O3" "NDK_OUT=$out/obj" "NDK_LIBS_OUT=$out/libs" "-j$([Environment]::ProcessorCount)"
        if ($LASTEXITCODE -ne 0) { throw "$core failed to build" }

        foreach ($abi in $Abis) {
            $so = Get-ChildItem "$out/libs/$abi" -Filter "*.so" | Select-Object -First 1
            if (-not $so) { throw "${core}: no .so produced for $abi" }
            $dest = Join-Path $Root "app\src\main\jniLibs\$abi"
            New-Item -ItemType Directory -Force $dest | Out-Null
            Copy-Item $so.FullName (Join-Path $dest "lib$($Names[$core])_libretro.so") -Force
            Write-Host "   $abi -> lib$($Names[$core])_libretro.so"
        }
    }
} finally {
    # Removes only the link, never the folder it points to.
    if ($Link -and (Test-Path $Link)) { [IO.Directory]::Delete($Link) }
}
Write-Host "`nDone. Rebuild and reinstall the app in Android Studio."

#!/usr/bin/env bash
# build-cores.sh — same as build-cores.ps1, for Linux, macOS or WSL with a
# Linux NDK (set ANDROID_NDK_HOME). Usage: scripts/build-cores.sh [core ...]
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
ndk="${ANDROID_NDK_HOME:?set ANDROID_NDK_HOME to your NDK folder}"
abis=(armeabi-v7a arm64-v8a)

declare -A names=([fceumm]=fceumm [gambatte]=gambatte [genesis-plus-gx]=genesis_plus_gx [snes9x2010]=snes9x2010)
cores=("$@")
if [ ${#cores[@]} -eq 0 ]; then
    for c in "${!names[@]}"; do [ -d "$root/cores/$c" ] && cores+=("$c"); done
fi
[ ${#cores[@]} -gt 0 ] || { echo "No cores in cores/. See cores/README.md."; exit 1; }

for core in "${cores[@]}"; do
    mk="$(find "$root/cores/$core" -path '*/jni/Android.mk' | head -n1)"
    [ -n "$mk" ] || { echo "$core: no jni/Android.mk, skipped"; continue; }
    project="$(dirname "$(dirname "$mk")")"
    echo "== Building $core in $project"
    "$ndk/ndk-build" -C "$project" "APP_ABI=${abis[*]}" "APP_CFLAGS=-O3" -j"$(nproc)"
    for abi in "${abis[@]}"; do
        so="$(find "$project/libs/$abi" -name '*.so' | head -n1)"
        mkdir -p "$root/app/src/main/jniLibs/$abi"
        cp "$so" "$root/app/src/main/jniLibs/$abi/lib${names[$core]}_libretro.so"
        echo "   $abi -> lib${names[$core]}_libretro.so"
    done
done
echo "Done. Rebuild and reinstall the app."

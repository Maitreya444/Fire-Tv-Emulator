# Khel — retro games for Fire TV

A simple, low-latency retro game app for Fire TV Stick: NES, SNES, Game Boy,
Mega Drive, Master System and Game Gear, 2-player local multiplayer, games loaded from the stick's storage.
"Khel" is a working name.

The design lives in the Claude project as `retro-app-spec.md`;
[docs/architecture.md](docs/architecture.md) explains the code.

## Status

**The app runs on a Fire TV Stick (3rd gen, Fire OS 7)**, with a library like a video app's:
rows for the games you are playing, each console, games for two, and each genre.

| Part | State |
|---|---|
| Engine (C++): core loading, game loop, 2-player input, audio, run-ahead, saves, scanner, zip | Done. 76 tests pass, also under ThreadSanitizer and AddressSanitizer |
| OpenGL ES renderer, 4 screen sizes, crisp/smooth | Done. Shaders tested on a software GPU |
| Oboe audio, JNI bridge | Working on the stick |
| Kotlin: game screen, pause menu, controllers, settings, controller test | Working on the stick |
| Emulator cores | All four built with `scripts/build-cores` (below). NES played on the stick; the others only checked on a PC so far |
| Library screen: consoles, genres, continue playing | Working on the stick |
| Wi-Fi upload page | Next milestone |

## Getting it running

### 1. Get the emulator cores

They are git submodules:

```powershell
git submodule update --init
```

### 2. Build them for the Fire TV

Install Android Studio, then SDK Manager → SDK Tools → **NDK (Side by side)** and **CMake**.
In PowerShell, from this folder:

```powershell
.\scripts\build-cores.ps1
```

This puts `lib<core>_libretro.so` files in `app/src/main/jniLibs/`.
For just one: `.\scripts\build-cores.ps1 -Cores fceumm`.

### 3. Install on the stick

1. On the stick: Settings → My Fire TV → About → click the stick's name 7 times,
   then Developer options → turn on **ADB debugging** and **Apps from unknown sources**.
2. Find the stick's IP: Settings → My Fire TV → About → Network.
3. On your PC: `adb connect <stick-ip>:5555` and accept the prompt on the TV.
4. Open this folder in Android Studio, pick the stick as the device, press Run.

### 4. Add games

```powershell
adb shell mkdir -p /sdcard/Khel/Games
adb push "C:\path\to\your\games\." /sdcard/Khel/Games/
```

Folders inside `Games/` are fine, for example one per console.

For pictures, put a `.png` or `.jpg` with the same name as the game next to it or in an
`images/` folder beside it. Without one, the library shows your last auto save.

The app looks for new games when it starts, or with **Settings → Look for new games**.
Supported: `.nes .sfc .smc .gb .gbc .md .gen .bin .sms .gg .zip`.

Genre, year and number of players come from a list inside the app, found by the game's file name.
Names like `Contra (USA).zip` work best. Unknown games are under **Genres → More games**.
On Android 11+ sticks use `/sdcard/Android/data/com.khel.app/files/Games/` instead.

### Playing

- **Library:** up and down between rows, left and right between games, A or START to choose.
  MENU opens Settings. Back goes up to the tabs, then Home, then leaves the app.
- First controller to press a button is Player 1, the next is Player 2.
- **Pause menu:** Home/Mode button, Back, or START + SELECT together.
  Save (4 slots), load, screen size, run-ahead, swap players, restart, quit.
- Leaving the game, pressing Home or a controller disconnecting all auto-save.
- **Controller test** (in Settings) shows report rate and jitter, and flashes a
  square for slow-motion lag measurements.
- Logs: `adb logcat -s khel`

## Engine tests on your PC

WSL (Ubuntu) has ThreadSanitizer, so it's the best place:

```bash
sudo apt install build-essential cmake zlib1g-dev
cd "/mnt/f/Maitreya Works/Fire Tv Emulator"
cmake -S engine -B build/engine && cmake --build build/engine -j && ./build/engine/engine_tests
cmake -S engine -B build/tsan -DKHEL_SANITIZE=thread && cmake --build build/tsan -j && ./build/tsan/engine_tests
```

`build/engine/desktop_runner <core.so> <game> [frames] [out.ppm]` runs a real
core (built for Linux with `make` in its folder) and saves a screenshot.

The library's own logic (rows, genres, titles) has tests too: `.\gradlew testDebugUnitTest`.

## Rules we follow

- No raw `new`/`delete` outside the JNI handle; ownership through RAII and `std::unique_ptr`.
- Warnings on (`-Wall -Wextra -Wconversion`), tests under AddressSanitizer and ThreadSanitizer.
- `engine/` never includes Android headers.
- Only `NativeEngine.kt` and `jni_bridge.cpp` cross between Kotlin and C++.
- The audio callback never allocates, locks or touches files.

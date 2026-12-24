# Khel — retro games for Fire TV

A simple, low-latency retro game app for Fire TV Stick: NES, SNES, Game Boy and
Mega Drive, 2-player local multiplayer, games loaded from the stick's storage.
"Khel" is a working name.

The full design lives in the Claude project as `retro-app-spec.md`;
[docs/architecture.md](docs/architecture.md) explains how the code is laid out.

## Status

Milestone 0 — skeleton:

- `engine/` builds and has tests. **The ring buffer is an exercise for you** (below).
- `app/` is a Fire TV app that shows the engine version and detects two
  controllers as Player 1 and Player 2. No emulation yet.

## Layout

```
app/        Android app (Kotlin) + Android-only C++ (JNI, later OpenGL ES, Oboe)
engine/     pure C++17: no Android code, builds and tests on your PC
cores/      emulator cores (libretro), added as git submodules from milestone 1
third_party/ libretro.h, Oboe (added when needed)
docs/       architecture notes, lag measurements
```

## Exercise: the ring buffer

Open `engine/include/khel/ring_buffer.h` and replace the `TODO`s. The comment
at the top explains the contract and has hints. The tests in
`engine/tests/ring_buffer_test.cpp` tell you when you're done: today 8 of 9 fail.

### Building the engine tests on Windows

**Option A — WSL (recommended, it has ThreadSanitizer):**

```bash
sudo apt install build-essential cmake
cd "/mnt/f/Maitreya Works/Fire Tv Emulator"
cmake -S engine -B build/engine -DCMAKE_BUILD_TYPE=Debug
cmake --build build/engine -j
./build/engine/engine_tests
```

Then check for data races and memory bugs:

```bash
cmake -S engine -B build/tsan -DKHEL_SANITIZE=thread && cmake --build build/tsan -j && ./build/tsan/engine_tests
cmake -S engine -B build/asan -DKHEL_SANITIZE=address && cmake --build build/asan -j && ./build/asan/engine_tests
```

**Option B — Visual Studio 2022:** File → Open → Folder… → pick `engine/`.
Visual Studio reads the CMakeLists.txt; choose `engine_tests.exe` as the
startup item and run it. (MSVC has no ThreadSanitizer, so also run Option A
when you can.)

When all 9 pass under ThreadSanitizer, send me the file for a review.

## Running the app on your Fire TV Stick

1. Install Android Studio, then open this folder. Let it download the Android
   SDK, NDK and CMake when it asks (SDK Manager → SDK Tools).
2. On the stick: Settings → My Fire TV → About → click the stick's name 7 times,
   then Developer options → turn on **ADB debugging** and **Apps from unknown sources**.
3. Find the stick's IP: Settings → My Fire TV → About → Network.
4. On your PC: `adb connect <stick-ip>:5555` and accept the prompt on the TV.
5. In Android Studio, pick the stick as the device and press Run.

Pair two controllers, press a button on each, and they should appear as
Player 1 and Player 2. The Fire TV remote is ignored as a player on purpose.

## Rules we follow

- No raw `new`/`delete`; ownership through RAII and `std::unique_ptr`.
- Warnings on (`-Wall -Wextra`), tests under AddressSanitizer and ThreadSanitizer.
- `engine/` never includes Android headers.
- Only `NativeEngine.kt` and `jni_bridge.cpp` cross between Kotlin and C++.
- The audio callback never allocates, locks or touches files.

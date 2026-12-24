# Architecture

## Folders

```
khel/
├─ app/                    Android app
│  └─ src/main/
│     ├─ java/com/khel/app/
│     │  ├─ input/         controllers, player slots, remapping
│     │  ├─ library/       game grid, scanner            (milestone 4)
│     │  ├─ player/        game screen, pause menu       (milestone 1–2)
│     │  ├─ settings/                                    (milestone 2)
│     │  ├─ data/          game list, saved settings     (milestone 2)
│     │  ├─ MainActivity.kt
│     │  └─ NativeEngine.kt   the only Kotlin → C++ door
│     ├─ cpp/              Android-only C++
│     │  ├─ jni_bridge.cpp    the only C++ ← Kotlin door
│     │  ├─ gl_renderer.cpp   (milestone 1)
│     │  └─ oboe_audio.cpp    (milestone 1)
│     ├─ res/
│     └─ assets/games/     free homebrew
├─ engine/                 pure C++17, testable on a PC
│  ├─ include/khel/        public headers (ring_buffer.h, ...)
│  ├─ src/                 core_loader, game_loop, frame_pacer, resampler, save_state
│  └─ tests/
├─ cores/                  libretro cores as git submodules, never edited
├─ tools/desktop-runner/   runs a core on a PC              (week 3)
├─ third_party/            libretro.h, Oboe
├─ scripts/                build cores, push games
└─ docs/
```

Folders marked with a milestone don't exist yet; we create them when needed.

## Rules

1. **Dependencies point one way:** `app` → `engine`, never the reverse. The
   engine defines small interfaces (`VideoSink`, `AudioSink`, `InputSource`)
   and the Android code implements them.
2. **One door between Kotlin and C++:** `NativeEngine.kt` ↔ `jni_bridge.cpp`.
3. **Cores are pinned submodules**, each built to its own `.so`. Pinning keeps
   save states compatible.
4. **Your games stay out of Git** (see `.gitignore`).

## Threads

| Thread | Does | Talks to others through |
|---|---|---|
| UI (Kotlin) | controller events, menus | one `std::atomic<uint32_t>` per player port (4 ports, 2 used) |
| Game (C++) | wait → read buttons → emulate → draw → swap | — |
| Audio (Oboe callback) | plays samples | `RingBuffer<int16_t, N>` (the exercise) |
| Save (C++) | compresses and writes saves | copies handed over between frames |

## Input path for 2 players

```
Controller → Android KeyEvent → MainActivity / player screen
  → PlayerSlots (device descriptor → port 0 or 1)
  → NativeEngine.setButtons(port, mask)        (milestone 1)
  → buttons[port].store(mask)                  (atomic, no lock)
  → game thread loads all ports just before each frame
  → libretro input_state callback answers the core
```

# Architecture

## Folders

```
khel/
├─ app/                         Android app
│  └─ src/main/
│     ├─ java/com/khel/app/
│     │  ├─ NativeEngine.kt       the only Kotlin → C++ door
│     │  ├─ MainActivity.kt       test game list (Look 3 library replaces it)
│     │  ├─ data/Games.kt         consoles, scanning, where files live
│     │  ├─ input/                RetroPad bits, ControllerMapper, PlayerSlots
│     │  ├─ player/GameActivity   game screen, GL thread, pause menu
│     │  ├─ settings/Settings.kt  screen size (game → console → default), run-ahead
│     │  └─ tools/                controller / lag test
│     ├─ cpp/                     Android-only C++
│     │  ├─ jni_bridge.cpp        the only C++ ← Kotlin door
│     │  ├─ session.*             one open game: emulator + renderer + audio
│     │  ├─ gl_renderer.*         OpenGL ES 2, crisp/smooth shaders
│     │  ├─ oboe_audio.*          low-latency audio output
│     │  └─ android_log.*         engine logs → logcat
│     └─ jniLibs/<abi>/           cores from scripts/build-cores (not in Git)
├─ engine/                      pure C++17, testable on a PC
│  ├─ include/khel/
│  │  ├─ emulator.h               the orchestrator the app drives
│  │  ├─ core.h                   hosts one libretro core
│  │  ├─ input_state.h            4 ports of atomic button masks
│  │  ├─ ring_buffer.h            lock-free audio buffer
│  │  ├─ resampler.h              audio rate conversion
│  │  ├─ frame_pacer.h            1 frame per TV refresh, or real time for 50 Hz
│  │  ├─ viewport.h               Original / Stretch / Wide / Zoom
│  │  ├─ save_store.h, save_worker.h, bmp.h
│  │  ├─ rom.h, zip_reader.h, console.h, game_scanner.h
│  │  └─ log.h, dynamic_library.h, libretro_ext.h
│  └─ tests/                      68 tests + fake_core.cpp (a stand-in core)
├─ cores/                       libretro cores as git submodules, never edited
├─ third_party/libretro/        libretro.h (MIT)
├─ tools/desktop-runner/        runs a core on a PC, saves a screenshot
├─ scripts/build-cores.*        builds cores with the NDK
└─ docs/
```

## Rules

1. **Dependencies point one way:** `app` → `engine`. The engine knows nothing about Android.
2. **One door between Kotlin and C++:** `NativeEngine.kt` ↔ `jni_bridge.cpp`.
3. **Cores are pinned submodules**, each its own `.so`, loaded with `dlopen`.
   Pinning keeps save states compatible. One core is loaded at a time
   (libretro callbacks have no user-data pointer).
4. **Your games stay out of Git.**

## Threads

| Thread | Runs | Shares data through |
|---|---|---|
| UI (Kotlin main) | controller events, menus | `InputState`: one `std::atomic<uint32_t>` per port |
| Game (GLSurfaceView thread) | `Session::draw_frame` → `Emulator::run_display_frame` → draw | owns the core; control calls take the emulator's mutex |
| Audio (Oboe callback) | `Emulator::read_audio` | `RingBuffer<int16_t, 8192>` — no locks |
| Save (`SaveWorker`) | compress and write saves, screenshots | jobs hold their own copies of the data |

## One TV frame

```
GLSurfaceView vsync → onDrawFrame
  → Emulator::run_display_frame(now)
      FramePacer: 1 frame (locked to TV), or 0–2 (50 Hz game on 60 Hz TV)
      update_audio_ratio(): nudge ±0.5% to keep the audio cushion at its target
        (the target grows after a gap in the sound, for devices that take big chunks)
      Core::run()  → core asks input_state → InputState read right now (latest possible)
                   → on_video: copy frame (RGB1555 → RGB565)
                   → on_audio: resample → RingBuffer
      [run-ahead: run hidden frame, snapshot, run visible frame, rewind]
      every 3 s: in-game save changed? → SaveWorker writes .srm
      every 60 s: snapshot → SaveWorker writes .auto.state (+ .bak, + .bmp)
  → compute_viewport(screen mode, aspect, fit) → GlRenderer::draw
eglSwapBuffers (GLSurfaceView) waits for the next vsync
```

## Input path for 2 players

```
Controller → KeyEvent / MotionEvent (GameActivity)
  → PlayerSlots: device descriptor → port 0 or 1 (first to press joins)
  → ControllerMapper: Android buttons → libretro bits (keys and axes kept separate)
  → NativeEngine.setButtons(handle, port, mask)
  → InputState.set(port, mask)           atomic, no lock
  → read by the core inside retro_run    no queue, no extra frame
```

## Saves

Named by the game's CRC32, in the app's private `files/saves/`:
`<crc>.srm`, `<crc>.auto.state` (+ `.bak`), `<crc>.slot1..4.state`, matching `.bmp` screenshots.
Each state file: `KHELSAV1` header (core name and version, size, checksum) + zlib data.
Every write goes to `.tmp` and is renamed into place, so a power cut can't corrupt it.

## Known gaps

- Mega Drive games using X/Y/Z need Genesis Plus GX's 6-button pad device selected; not wired yet.
- Core options are each core's defaults (`coreOptions()` in GameActivity is the place to add some).
- No free homebrew games bundled yet (`app/src/main/assets/games/`).
- Bluetooth "late input" sleeping and per-controller remap UI are later tuning.

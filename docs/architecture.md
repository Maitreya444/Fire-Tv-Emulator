# Architecture

## Folders

```
khel/
├─ app/                         Android app
│  └─ src/main/
│     ├─ java/com/khel/app/
│     │  ├─ NativeEngine.kt       the only Kotlin → C++ door
│     │  ├─ MainActivity.kt       test game list (Look 3 library replaces it)
│     │  ├─ GameListAdapter.kt    its rows, with covers
│     │  ├─ data/Games.kt         consoles, scanning, where files live
│     │  ├─ input/                RetroPad bits, ControllerMapper, PlayerSlots, BluetoothWaker
│     │  ├─ player/GameActivity   game screen, GL thread, pause menu
│     │  ├─ settings/Settings.kt  screen size (game → console → default), run-ahead
│     │  └─ tools/                controller / lag test
│     ├─ cpp/                     Android-only C++
│     │  ├─ jni_bridge.cpp        the only C++ ← Kotlin door
│     │  ├─ session.*             one open game: emulator + renderer + audio
│     │  ├─ gl_renderer.*         OpenGL ES 2, crisp/smooth shaders
│     │  ├─ shared_texture.*      a picture in memory the CPU and GPU share
│     │  ├─ frame_timing.*        keeps finished pictures from queueing up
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
│  └─ tests/                      73 tests + fake_core.cpp (a stand-in core)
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
Choreographer vsync (UI thread, after it delivered new input) → requestRender → onDrawFrame
  → Emulator::run_display_frame(now)
      FramePacer: 1 frame (locked to TV; 2 after a missed refresh), or 0–2 (50 Hz game on 60 Hz TV)
      update_audio_ratio(): nudge ±0.5% to keep the audio cushion at its target
        (the target grows after a gap in the sound, for devices that take big chunks)
      Core::run()  → core asks input_state → InputState read right now (latest possible)
                   → on_video: copy frame (RGB1555 → RGB565)
                   → on_audio: resample → RingBuffer
      [run-ahead: a button changed? rewind one frame and redo it with the new buttons, unseen;
                  then snapshot and run this frame. One frame less delay, extra work only on changes]
      every 3 s: in-game save changed? → SaveWorker writes .srm
      every 60 s: snapshot → SaveWorker writes .auto.state (+ .bak, + .bmp)
  → compute_viewport(screen mode, aspect, fit) → GlRenderer::draw
  → FrameTiming: did recent pictures reach the TV late? then the next vsync only runs the
      game (Session::run_unseen) and draws nothing, so the line drains
eglSwapBuffers (GLSurfaceView)
```

To be on screen two refreshes after its vsync, a picture must be finished (emulated, uploaded and
drawn by the GPU) within about 17 ms. Miss that and it takes three. So:

- Native code is optimised even in debug builds.
- The UI and game threads run at audio priority during a game. Below that, they sometimes waited
  4-7 ms for other apps.
- Pictures are written straight into memory the GPU draws from (`SharedTexture`, Android 8 and newer),
  four buffers in turn so nobody waits. Elsewhere they are uploaded in strips.
- The crisp shader runs for every pixel of the TV, so it does as little as it can.

## Input path for 2 players

```
Controller → KeyEvent / MotionEvent (GameActivity)
  → PlayerSlots: device descriptor → port 0 or 1 (first to press joins)
  → ControllerMapper: Android buttons → libretro bits (keys and axes kept separate)
  → NativeEngine.setButtons(handle, port, mask)
  → InputState.set(port, mask)           atomic, no lock
  → read by the core inside retro_run    no queue, no extra frame
```

Bluetooth itself can be the slowest part. Fire OS lets a classic-Bluetooth controller send only every
112 ms, from seven seconds after its link last woke up. `BluetoothWaker` wakes it again each time.
Then it sends every 5 ms (measured with the Ares: about 90% of the time). Bluetooth LE controllers
don't need it.

## Saves

Named by the game's CRC32, in the app's private `files/saves/`:
`<crc>.srm`, `<crc>.auto.state` (+ `.bak`), `<crc>.slot1..4.state`, matching `.bmp` screenshots.
Each state file: `KHELSAV1` header (core name and version, size, checksum) + zlib data.
Every write goes to `.tmp` and is renamed into place, so a power cut can't corrupt it.

## Known gaps

- Mega Drive games using X/Y/Z need Genesis Plus GX's 6-button pad device selected; not wired yet.
- Core options are each core's defaults (`coreOptions()` in GameActivity is the place to add some).
- No free homebrew games bundled yet (`app/src/main/assets/games/`).
- Per-controller remap UI is still to do.
- `BluetoothWaker` does nothing on Android 12 and newer, or when only one of two paired controllers
  with the same name is connected. When a controller doesn't answer a wake-up request (the Ares: about
  every two minutes), it can still be slow for about 8 seconds.

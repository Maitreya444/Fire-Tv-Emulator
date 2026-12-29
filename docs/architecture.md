# Architecture

## Folders

```
khel/
├─ app/                         Android app
│  └─ src/main/
│     ├─ java/com/khel/app/
│     │  ├─ NativeEngine.kt       the only Kotlin → C++ door
│     │  ├─ KhelApp.kt            keeps controllers awake while the app is showing
│     │  ├─ MainActivity.kt       the library screen
│     │  ├─ library/              what is on it (Library), tabs, shelves, search, pictures, play sheet
│     │  ├─ data/                 Games: consoles, scanning, files. GameInfo: genre, year, players
│     │  ├─ input/                RetroPad bits, ControllerMapper, PlayerSlots, BluetoothWaker, HidService
│     │  ├─ player/GameActivity   game screen, GL thread, pause menu
│     │  ├─ settings/             screen size (game → console → default), run-ahead, their menu
│     │  └─ tools/                controller / lag test
│     ├─ cpp/                     Android-only C++
│     │  ├─ jni_bridge.cpp        the only C++ ← Kotlin door
│     │  ├─ session.*             one open game: emulator + renderer + audio
│     │  ├─ gl_renderer.*         OpenGL ES 2, crisp/smooth shaders
│     │  ├─ shared_texture.*      a picture in memory the CPU and GPU share
│     │  ├─ frame_timing.*        keeps finished pictures from queueing up
│     │  ├─ oboe_audio.*          low-latency audio output
│     │  └─ android_log.*         engine logs → logcat
│     ├─ assets/game-info.tsv     made by scripts/make-game-info.py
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
│  │  ├─ online_play.h            two players at two TVs, in step
│  │  ├─ net_link.h, udp_link.h   the road between them
│  │  ├─ rom.h, zip_reader.h, console.h, game_scanner.h
│  │  └─ log.h, dynamic_library.h, libretro_ext.h
│  └─ tests/                      96 tests + fake_core.cpp (a stand-in core)
├─ cores/                       libretro cores as git submodules, never edited
├─ third_party/libretro/        libretro.h (MIT)
├─ tools/desktop-runner/        runs a core on a PC, saves a screenshot, can be an online player
├─ scripts/build-cores.*        builds cores with the NDK
├─ scripts/make-game-info.py    makes the genre list from libretro-database
└─ docs/
```

## Rules

1. **Dependencies point one way:** `app` → `engine`. The engine knows nothing about Android.
2. **One door between Kotlin and C++:** `NativeEngine.kt` ↔ `jni_bridge.cpp`.
3. **Cores are pinned submodules**, each its own `.so`, loaded with `dlopen`.
   Pinning keeps save states compatible. One core is loaded at a time
   (libretro callbacks have no user-data pointer).
4. **Your games stay out of Git.**
5. **No raw `new`/`delete`** outside the JNI handle; ownership through RAII and `std::unique_ptr`.
6. **The audio callback never allocates, locks or touches files.**
7. **Warnings stay on** (`-Wall -Wextra -Wconversion`), and tests also run under AddressSanitizer and ThreadSanitizer.

## Library

```
GameScanner (engine) → Game: file, console, title, CRC
  → GameInfoTable: console + title key → genre, year, players, developer
  → Library.shelves(page): the rows of Home, of one console, or of the genres
  → MainActivity: tabs, the big picture, a VerticalGridView of HorizontalGridViews (Leanback)
```

`Library`, `GameSearch` and `GameInfo` use no Android classes, so they are tested on the PC (`app/src/test`).
Games are matched by title, not CRC: many NES files have a header that changes the CRC. `titleKey` in
`GameInfo.kt` and `title_key` in `make-game-info.py` must stay the same.

### Search

`SearchScreen` is the page: letters on the left, results on the right. `GameSearch` finds the games. It is
made again after every scan and takes all names apart then, because it runs again for every letter.
The order of the results:

1. titles that start with what was typed ("mega" → Mega Man 2)
2. titles with a later word that starts with it ("man" → Mega Man 2)
3. games where every typed word fits the title, console, genre, company or year ("snes 1992"),
   and initials ("tmnt")
4. titles with it inside a word ("man" → Batman)

Accents, apostrophes, spaces and a leading "The" don't matter, and "3" also finds "III".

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

Bluetooth itself can be the slowest part. Fire OS puts the link of a classic-Bluetooth controller to
sleep seven seconds after it was last used. The controller then sends only every 112 ms instead of
every 5 ms, and pressing buttons doesn't wake it. `BluetoothWaker` prevents that:

- It wakes the link by opening a new channel to the controller.
- Then, every 3 seconds, it asks the controller a tiny question through `HidService`, over the channel that
  is already there. Each one starts Android's seven seconds again, so the link doesn't fall asleep.
  A question can't wake a sleeping link.
- `HidService` calls an Android service by number. It works on Android 9 only, and checks the numbers
  first. Elsewhere the waker opens a new channel every 7.3 seconds, which keeps the link quick about
  90% of the time (measured with the Ares).

Measured on the stick with the Ares on 2026-12-29, while games were played: it never fell asleep in
more than 7 minutes of recording. Bluetooth LE controllers don't need any of this.

## Online play

The engine part is done. The app has no screen for it yet, and there is no server that brings two homes
together (see "Known gaps").

Both devices run the whole game and send each other only their buttons, about 60 small packets a second.

```
host                                      guest
  ←──────────── Hello: game CRC, core ──────  every 0.1 s until the host answers
  ── State: the console, zlib, in pieces ──→  loads it
  ←──────────────── StateAck ───────────────
loads the same state, starts
  ←──── Input: buttons, checksum, delay ───→  both, once per frame
```

- **In step.** Frame n runs only when both players' buttons for frame n are known. The same start and the
  same buttons give the same game. The host is player 1, the guest is player 2.
- **Delay.** A button counts a few frames after it was pressed, on both sides. That hides the trip. The
  delay comes from the measured round trip, and grows by a frame when buttons come too late four times
  in ten seconds. It never shrinks during a game.
- **Lost packets.** Every packet repeats all buttons that the other side hasn't confirmed.
- **Check.** Every 120 frames both compare a checksum of the console's memory. If it differs, the host
  sends its state again. The same happens when the host loads a save or restarts the game.
- **Saves.** The game that counts is the host's. The guest saves nothing, so their own saves are safe.
- **Run-ahead** is off online.

`OnlinePlay` knows no sockets, only a `NetLink`, so the tests give it a connection as bad as they like.
`UdpLink` is the only real one so far. It needs an address it can reach: the same home, or a private network
such as Tailscale.

Real Contra, two PC runners, 3000 frames each, on 2026-12-29. Every checksum was equal, and so was the
last picture:

| One way | Lost packets | Delay | Frames that came late |
|---|---|---|---|
| 0 ms | 0% | 1 frame | 2 |
| 15 ms | 0.5% | 2 frames | 8 |
| 40 ms | 1% | 5 frames | 13 |
| 40 ms | 10% | 6 frames | 7 |
| 100 ms | 1% | 8 frames | 5 |

Try it (the core built for Linux, see "Tests"):

```bash
desktop_runner <core.so> <game> 3000 host.ppm --host 5600 --far 40 --loss 1 &
desktop_runner <core.so> <game> 3000 guest.ppm --join 127.0.0.1 5600 --far 40 --loss 1
```

## Saves

Named by the game's CRC32, in the app's private `files/saves/`:
`<crc>.srm`, `<crc>.auto.state` (+ `.bak`), `<crc>.slot1..4.state`, matching `.bmp` screenshots.
Each state file: `KHELSAV1` header (core name and version, size, checksum) + zlib data.
Every write goes to `.tmp`, is flushed to the storage and renamed into place, so a power cut can't corrupt it.

## Tests

The engine's tests run on a PC. Linux (or WSL on Windows) is best, because it has ThreadSanitizer.
From the repository root:

```bash
sudo apt install build-essential cmake zlib1g-dev
cmake -S engine -B build/engine && cmake --build build/engine -j && ./build/engine/engine_tests
cmake -S engine -B build/tsan -DKHEL_SANITIZE=thread && cmake --build build/tsan -j && ./build/tsan/engine_tests
```

`build/engine/desktop_runner <core.so> <game> [frames] [out.ppm]` runs a real core (built for Linux
with `make` in its folder) and saves a screenshot.

The library's own logic (rows, genres, titles): `.\gradlew testDebugUnitTest`.

On the stick: `adb logcat -s khel` shows the log. **Settings → Controller test** shows how often a
controller reports, and flashes a square for slow-motion lag measurements.

## Speed on the stick

Measured on a Fire TV Stick (3rd gen) on 2026-12-29, one game for each. There are 16.7 ms for each
picture. The time is the processor time of the game thread: emulating, drawing and handing over.

| Console | Game | Time for each picture | Pictures left out |
|---|---|---|---|
| Mega Drive | Bubsy | 9.4 ms | 53 a minute |
| SNES | Breath of Fire II | 8.9 ms | 36 a minute |
| Master System | Bubble Bobble | 4.8 ms | 4 a minute |
| Game Boy | Bomberman Quest | 3.7 ms | 2 a minute |

The measuring itself slowed the stick down. Without it, an SNES game left out about 10 a minute.

## Known gaps

- Online play has no screens and no server yet, was only tried with NES, and never on a stick.
- An online guest loads the host's state into the core, and cores don't expect states made to harm them.
  The key keeps strangers out, but play only with people you trust.
- Mega Drive games using X/Y/Z need Genesis Plus GX's 6-button pad device selected; not wired yet.
- Core options are each core's defaults (`coreOptions()` in GameActivity is the place to add some).
- No free homebrew games bundled yet (`app/src/main/assets/games/`).
- Per-controller remap UI is still to do.
- `BluetoothWaker` does nothing on Android 12 and newer. On versions other than 9 it also does nothing
  when only one of two paired controllers with the same name is connected.
- Heavy games sometimes leave out a picture (see the table above). Fewer would be better.
- Game Gear was not tried on the stick yet. It uses the same core as Master System.

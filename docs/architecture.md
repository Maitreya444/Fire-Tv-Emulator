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
│     │  ├─ library/              what is on it (Library), tabs, shelves, search, My Games, pictures, game sheet
│     │  ├─ store/                games to download: Store, StoreServer, StoreGame, the page
│     │  ├─ menu/                 what Settings and the pause menu are made of: MenuView, sheets
│     │  ├─ online/               play with a friend: room server, code sheet, page to type a code
│     │  ├─ data/                 Games: consoles, scanning, files. GameInfo: genre, year, players. Card
│     │  ├─ input/                RetroPad bits, ControllerMapper, PlayerSlots, BluetoothWaker, HidService
│     │  ├─ player/               GameActivity: game screen, GL thread. PauseMenu
│     │  ├─ settings/             screen size (game → console → default), run-ahead, the Settings page
│     │  └─ tools/                controller / lag test
│     ├─ cpp/                     Android-only C++
│     │  ├─ jni_bridge.cpp        the only C++ ← Kotlin door
│     │  ├─ session.*             one open game: emulator + renderer + audio
│     │  ├─ gl_renderer.*         OpenGL ES 2, crisp/smooth shaders
│     │  ├─ shared_texture.*      a picture in memory the CPU and GPU share
│     │  ├─ frame_timing.*        keeps finished pictures from queueing up
│     │  ├─ oboe_audio.*          low-latency audio output
│     │  └─ android_log.*         engine logs → logcat
│     ├─ assets/game-info.tsv, title-pictures.tsv    made by scripts/make-game-info.py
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
│  │  ├─ net_link.h, ice_link.h   the road between them (udp_link.h: the short one, for tests)
│  │  ├─ rom.h, zip_reader.h, console.h, game_scanner.h
│  │  └─ log.h, dynamic_library.h, libretro_ext.h
│  └─ tests/                      102 tests + fake_core.cpp (a stand-in core)
├─ cores/                       libretro cores as git submodules, never edited
├─ third_party/libretro/        libretro.h (MIT)
├─ third_party/libjuice/        connects two homes (MPL 2.0), a git submodule, never edited
├─ server/                      the room server, for Cloudflare Workers (its own README)
├─ store/                       the store, a script for Google Drive (its own README)
├─ tools/desktop-runner/        runs a core on a PC, saves a screenshot, can be an online player
├─ scripts/build-cores.*        builds cores with the NDK
├─ scripts/make-game-info.py    makes the genre list from libretro-database, and the list of title pictures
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
  → Showcase: the big picture, a VerticalGridView of HorizontalGridViews (Leanback)
```

`MainActivity` has the tabs and one view for each kind of page. `Showcase`, the cards, the sheet and the search work with
a `Card`: a `Game` on this TV or a `StoreGame` in the store. So both look and behave the same.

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

### Store

```
Google Drive folder ← store/Code.gs (Google Apps Script, in the owner's account)
  ← StoreServer: POST {password, what} → 302 → JSON, or the file in Base64
    ← Store: keeps the list, downloads one game after the other, tells its listener
      ← StorePage: shelves, marks on the cards, the sheet with the progress
```

- The app knows its store from `khel.store` and `khel.store.password` in `local.properties`. Without them there is
  no Store tab. Both are inside the APK, so an APK gives its owner's games to whoever has it.
- The script gives out one folder, read-only. Each id in its list has a signature, and it only sends files whose
  signature is right. (Asking Google which folder a file is in doesn't work if someone else shared the folder.)
- A TV can't sign in to Google Drive by itself: Google lets TVs see only files that the same app made.
- The list comes from the Drive API, 1000 files at once and one folder at a time. Folders of other machines are skipped.
- Google sends its answers packed, so they come out in pieces of any length. `FullReads` in `StoreServer` is for that:
  Android's `Base64InputStream` takes a read of fewer than 4 letters for the end. `store/local/server.js` does it too.
- `StoreList` reads the list. The console comes from the file's ending, its folder, or its title if only one
  console has a game with this title. Otherwise the game is under "Other games", and shows its console after the
  download. Files for other machines, and files over 32 MB, are left out.
- A download goes to `files/Arriving/` first. There the engine's scanner must recognise it. Then it moves to
  `files/Games/<console>/` in the app's own folder on the shared storage, which needs no permission. 50 MB always stay free.
- `GamesHere` knows which of the store's games are on this TV: by CRC if this TV downloaded it, else by file name.
- Pictures: the file next to the game in the store, or the title screen from thumbnails.libretro.com, which is
  asked only for this picture's name. `title-pictures.tsv` has the names. A downloaded game keeps its picture.
- The list from last time is shown at once, and a new one replaces it when it comes.

### My Games

`MyGamesScreen` lists all games of one console, or all, with their size. Deleting removes the game file and its
picture. The saves stay: they are named by the game's CRC, so the same game finds them again.

### Menus

`MenuView` shows the lines of a menu, and next to them the choices of the line you are on. Settings (a page of
the library) and the pause menu only hand it a list of `MenuLine`s, and make a new list after everything the
player chooses. So a value on the screen is always the real one. What covers the whole screen is a `Sheet`.
Android's own dialogs are not used: they look different on every device.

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

A menu that a button opens is opened with `Handler.post`, not while the button is still being handled.
Otherwise Android sometimes never gives the new window the keys.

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

Both devices run the whole game and send each other only their buttons, about 60 small packets a second.

### Finding each other

```
host                          room server                         guest
  ── POST /rooms: game ─────→
  ←── code, key, token ──────
IceLink asks a STUN server for its own addresses
  ── PUT description ───────→
shows the code                             ←── GET /rooms/CODE ─────────  has this game file?
                                           ←── POST join ───────────────
                                           ─── key, host's description ─→ IceLink, too
  ── GET friend, every 1.5 s →             ←── PUT description ─────────
  ←── guest's description ───
IceLink: both try all addresses at once, and use the first pair that works
  ←───────────────── UDP, straight from home to home ──────────────────→
```

- `online/RoomServer` speaks to the server, `Rooms` does it off the UI thread, and `OnlineGame` goes through
  the steps for `GameActivity`. A host can start before or during a game. A guest starts at `OnlineScreen`.
- The app knows its server from `khel.server` in `local.properties` (`BuildConfig.ROOM_SERVER`). Without one,
  `Rooms.exist` is false and the app shows nothing about playing online.
- `IceLink` wraps libjuice (ICE, STUN, TURN). One answer from the STUN server is enough, and after 4 seconds
  it goes on without: otherwise a home without IPv6 waits over 20 seconds.
- If no pair works, a TURN relay can pass the packets on. It is optional and only the server knows its key.
- The key marks the packets of this game, so strangers are ignored. The packets are not encrypted: they
  contain buttons and the state of the console.
- Each player's TV learns the other's internet address, and the server knows both for up to 10 minutes.
- Debug builds may also use a server without encryption at `10.0.2.2`, which is the PC around a virtual TV.

### Playing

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
  in ten seconds, up to three frames above what the round trip needs. After 30 calm seconds it tries a
  frame less. If that was too little, it waits twice as long before the next try, at most 8 minutes. Each
  side says what it needs, and both use the larger number.
- **Lost packets.** Every packet repeats all buttons that the other side hasn't confirmed.
- **Check.** Every 120 frames both compare a checksum of the console's memory. If it differs, the host
  sends its state again. The same happens when the host loads a save or restarts the game.
- **Saves.** The game that counts is the host's. The guest saves nothing, so their own saves are safe.
- **Run-ahead** is off online.

`OnlinePlay` knows no sockets, only a `NetLink`, so the tests give it a connection as bad as they like.
`UdpLink` is the simplest real one: it needs an address it can reach, and the PC runner uses it.

Real Contra, two PC runners, 3000 frames each, on 2026-12-29. Every checksum was equal, and so was the
last picture:

| One way | Lost packets | Delay | Frames that came late |
|---|---|---|---|
| 0 ms | 0% | 1 frame | 4 |
| 15 ms | 0.5% | 2 frames | 11 |
| 40 ms | 1% | 4 frames | 14 |
| 40 ms | 10% | 5 frames | 19 |
| 100 ms | 1% | 8 frames | 17 |

Try it (the core built for Linux, see "Tests"):

```bash
desktop_runner <core.so> <game> 3000 host.ppm --host 5600 --far 40 --loss 1 &
desktop_runner <core.so> <game> 3000 guest.ppm --join 127.0.0.1 5600 --far 40 --loss 1
```

`tools/desktop-runner/friend.sh` is a friend that goes through a room server, so one person can try the app:

```bash
friend.sh <server> K7P4 <core.so> <game>    # joins a TV that shows this code
friend.sh <server> host <core.so> <game>    # makes a code to type at a TV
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

The app's own logic (rows, genres, titles, the answers of the room server and the store): `.\gradlew testDebugUnitTest`.

The room server: `npm test` in `server/`. It runs the real server on your PC, with a pretend relay.

The store: `npm test` in `store/`. It runs the real script, with a folder on your PC in place of Google Drive.

On the stick: `adb logcat -s khel` shows the log. **Settings → Controller test** shows how often a
controller reports, and flashes a square for slow-motion lag measurements.

## The app file for everyone

`./gradlew assembleRelease` makes `app/build/outputs/apk/release/app-release.apk`. It goes to GitHub as a release, with the
name `Khel.apk`, because the address in the README always leads to the file with this name in the newest release.

- A release never has a store, whatever is in `local.properties`. It does have the room server from `khel.server`.
- It is signed with the debug key of the PC that builds it (`.android/debug.keystore` in your home folder). Keep a copy
  of that file: with another key, TVs refuse the update, and people would have to uninstall the app and lose their saves.
- Raise `versionCode` and `versionName` for every release.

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

- The store's list is slow to make: about 40 to 65 seconds for a folder with 4400 games and a picture for most of them
  (2026-12-30). The app shows the list from last time meanwhile.
- Online play was tried between a virtual TV and a PC, also through the real server at Cloudflare. Never on
  a stick, never between two real homes, and never through Cloudflare's relay.
- Online play is for NES only (`Rooms.canPlay`). The other cores must first show that two of them stay in step.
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

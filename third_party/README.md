# Third-party code

- `libretro/libretro.h` — the libretro API header (MIT licence, notice inside the file).
  It's the 2015 version; the few newer constants we use are in
  `engine/include/khel/libretro_ext.h`.
- Oboe — Google's low-latency audio library, from the `com.google.oboe:oboe`
  Gradle package (see `app/build.gradle.kts`).
- zlib — part of Android's NDK and of every Linux system.
- Leanback Grid — Google's rows for TV screens, from the `androidx.leanback:leanback-grid`
  Gradle package (Apache 2.0).
- libretro-database — genre, year and players of each game, in `app/src/main/assets/game-info.tsv`.
  Licence: CC BY-SA 4.0. Made by `scripts/make-game-info.py`, which names the exact version.

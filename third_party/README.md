# Third-party code

- `libretro/libretro.h` — the libretro API header (MIT licence, notice inside the file).
  It's the 2015 version; the few newer constants we use are in
  `engine/include/khel/libretro_ext.h`.
- Oboe — Google's low-latency audio library, from the `com.google.oboe:oboe`
  Gradle package (see `app/build.gradle.kts`).
- zlib — part of Android's NDK and of every Linux system.

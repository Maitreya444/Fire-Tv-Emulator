# Emulator cores

Each core is a libretro core added as a git submodule, pinned to one commit,
and built into its own `.so` for `armeabi-v7a` and `arm64-v8a`. We never edit
core source; changes go in the engine.

Added in build order (run from the repository root once it is a git repo), then
built with `scripts/build-cores.ps1`:

```bash
git submodule add https://github.com/libretro/libretro-fceumm cores/fceumm             # milestone 1: NES
git submodule add https://github.com/libretro/gambatte-libretro cores/gambatte         # Game Boy / Color
git submodule add https://github.com/libretro/Genesis-Plus-GX cores/genesis-plus-gx    # Mega Drive / Genesis
git submodule add https://github.com/libretro/snes9x2010 cores/snes9x2010              # SNES
```

Licences: FCEUmm and Gambatte are GPL; Genesis Plus GX and Snes9x 2010 are
non-commercial. Fine for personal use; review before sharing or selling.

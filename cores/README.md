# Emulator cores

Each core is a libretro core added as a git submodule, pinned to one commit,
and built into its own `.so` for `armeabi-v7a` and `arm64-v8a`. We never edit
core source; changes go in the engine.

| Folder | Consoles |
|---|---|
| `fceumm` | NES |
| `gambatte` | Game Boy, Game Boy Color |
| `genesis-plus-gx` | Mega Drive / Genesis, Master System, Game Gear |
| `snes9x2010` | SNES |

Get them with `git submodule update --init`, then build them with `scripts/build-cores.ps1`.

Licences: FCEUmm and Gambatte are GPL; Genesis Plus GX and Snes9x 2010 are
non-commercial. Fine for personal use; review before sharing or selling.

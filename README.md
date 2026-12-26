# PokeSurvivor for the Miyoo Mini

Unofficial, free, non-commercial fan port of [PokeSurvivor](https://pokesurvivor.com)
by JPTER78, based on the
[C++ 3DS port](https://github.com/juanluismm521/pokesurvivor3ds) by juanluismm521.
It adds a software renderer, plus input and sound for the Miyoo Mini.

## Layout

- `miyoo/` - the port: platform code, renderer, menus, audio, asset scripts
- `miyoo/ui3ds/`, `miyoo/shim/` - runs the 3DS screens on one 640x480 display
- `app/` - Miyoo app folders (launcher, config, icon), without binaries or game data
- `upstream/` - the 3DS port, as a submodule pinned to the version this builds against

## Building

Clone with `--recurse-submodules`. The scripts run in a POSIX shell (Git Bash on
Windows) and expect a Python environment with `ziglang` in `.tools/`.

    python -m venv .tools
    .tools/Scripts/python -m pip install ziglang
    mkdir -p build/obj_pc build/obj_arm
    sh build3.sh arm    # full version -> dist/v3 (use "pc" for a Windows build)
    sh build.sh arm     # demo -> dist/v2

Game data is not included. `miyoo/pack.py` packs the demo's sprites, `miyoo/ui3ds/pak.py`
packs data extracted from the 3DS release, and `miyoo/ui3ds/fonts.py` makes the menu fonts.

## Licenses

- Code: PolyForm Noncommercial 1.0.0. See `LICENSE` and `LICENSE-NONCOMMERCIAL.md`.
  Required Notice: Copyright 2026 JPTER78 (https://github.com/JPTER78/pokesurvivor)
- Sprites: PMD SpriteCollab, CC BY-NC 4.0. Artists are in `CREDITS.md`.
- Fonts: SIL Open Font License, in `miyoo/fonts/`.
- Pokemon belongs to Nintendo, Creatures Inc. and GAME FREAK inc.

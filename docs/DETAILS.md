# Details

[Back to the README](../README.md)

## Troubleshooting

- **Picture upside down:** in `launch.sh`, put `PS_ROTATE=0` before `./pokesurvivor`.
- **Crashes or slowdown:** look at `log.txt` in the game folder. It has the frame rate and any errors.
- **Volume and FPS display:** both are in the game's Settings.

There are no online features, co-op, touch or 3D in this port.

## Build from source

You need Git, Python 3 and [Zig](https://ziglang.org) (tried with 0.17.1 on a Mac).

    git clone --recurse-submodules --shallow-submodules https://github.com/tbui0801/pokesurvivors_miyoo.git
    cd pokesurvivors_miyoo
    sh build3.sh arm

On Windows, use Git Bash. Zig can also come from Python there:

    python -m venv .tools
    .tools/Scripts/python -m pip install ziglang

This makes `pokesurvivor` and `snd_helper` in `dist/v3`. Copy both over the ones in the
release's `PokeSurvivorFull` folder, which already has the game data.
`sh build3.sh pc` makes a Windows version instead; it needs the release's `data` folder in `dist/v3`.

| Folder | Contents |
|---|---|
| `miyoo/` | The port: platform code, audio, asset scripts, and the earlier demo's renderer and menus |
| `miyoo/ui3ds/`, `miyoo/shim/` | Runs the 3DS screens on one 640x480 display |
| `app/` | Miyoo app folders: launcher, config and icon |
| `upstream/` | The 3DS version, as a submodule pinned to the version used here |

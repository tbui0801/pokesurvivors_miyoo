# PokeSurvivor for the Miyoo Mini

An unofficial, free fan port of **[PokéSurvivor](https://pokesurvivor.com)** to the Miyoo Mini:
survive the horde, with 1082 Pokémon, saves and gacha.

**The game was created by [JPTER78](https://github.com/JPTER78/pokesurvivor)**, and this port is built on
the **[3DS version](https://github.com/juanluismm521/pokesurvivor3ds) by juanluismm521**.
Full [credits](#credits) are below.

## Install

1. Download `PokeSurvivorFull-miyoo.zip` from the [latest release](../../releases/latest).
2. Unzip it and copy the `PokeSurvivorFull` folder into `/App` on your SD card.
3. Start **PokeSurvivor** from the Apps menu.

To update, copy the new files over the old ones and keep the `save` folder: it holds your progress.

## Controls

| Button | Action |
|---|---|
| D-pad | Move |
| L / R | Switch move |
| A | Use orb |
| B | Pick orb |
| Y | Mega or power |
| START | Pause |
| SELECT | Big map |
| L2 / R2 | Show the 3DS top screen (in menus) |

A run is saved when you pause, every minute, and when you leave (pause, then Y).

## Troubleshooting

- **Picture upside down:** in `launch.sh`, put `PS_ROTATE=0` before `./pokesurvivor`.
- **Crashes or slowdown:** look at `log.txt` in the game folder. It has the frame rate and any errors.
- **Volume and FPS display:** both are in the game's Settings.

There are no online features, co-op, touch or 3D in this port.

## Build from source

You need Git and Python 3. On Windows, run these in Git Bash:

    git clone --recurse-submodules --shallow-submodules https://github.com/tbui0801/pokesurvivors_miyoo.git
    cd pokesurvivors_miyoo
    python -m venv .tools
    .tools/Scripts/python -m pip install ziglang
    mkdir -p build/obj_pc build/obj_arm
    sh build3.sh arm

This makes `pokesurvivor` and `snd_helper` in `dist/v3`. Copy both over the ones in the
release's `PokeSurvivorFull` folder, which already has the game data.
`sh build3.sh pc` makes a Windows version instead; it needs the release's `data` folder in `dist/v3`.

The scripts use the Windows location of the Python environment (`.tools/Scripts`).

| Folder | Contents |
|---|---|
| `miyoo/` | The port: platform code, audio, asset scripts, and the earlier demo's renderer and menus |
| `miyoo/ui3ds/`, `miyoo/shim/` | Runs the 3DS screens on one 640x480 display |
| `app/` | Miyoo app folders: launcher, config and icon |
| `upstream/` | The 3DS version, as a submodule pinned to the version used here |

## Credits

- **PokéSurvivor**, the original game, music and sounds: [JPTER78](https://github.com/JPTER78/pokesurvivor)
- **PokéSurvivor 3DS**, the C++ version this is built on: [juanluismm521](https://github.com/juanluismm521/pokesurvivor3ds)
- **Miyoo Mini port**: [tbui0801](https://github.com/tbui0801), made with Claude Code
- **Sprites**: the artists of [PMD SpriteCollab](https://github.com/PMDCollab/SpriteCollab), each listed in [CREDITS.md](CREDITS.md)
- **Extra Pokémon and mega evolutions**: Pokémon Edición Reloaded, by F3R and its artists, including Jhony_Ryu
- **Pokémon data**: [PokeAPI](https://pokeapi.co/)
- **Fonts**: Fredoka, Nunito, [Pixelify Sans](https://github.com/eifetx/Pixelify-Sans) and [Tiny5](https://github.com/Gissio/font_tiny5)
- **Libraries**: [stb_vorbis and stb_truetype](https://github.com/nothings/stb) and [Monocypher](https://monocypher.org/)

## License

Free for **non-commercial use only**. Don't sell it, charge for it or put ads on it.

- **Code, music and sounds:** [PolyForm Noncommercial 1.0.0](LICENSE-NONCOMMERCIAL.md); see also [LICENSE](LICENSE).
  Required Notice: Copyright 2026 JPTER78 (https://github.com/JPTER78/pokesurvivor)
- **SpriteCollab sprites:** [CC BY-NC 4.0](https://creativecommons.org/licenses/by-nc/4.0/), converted to the game's format.
- **Fonts:** SIL Open Font License.

Pokémon belongs to Nintendo, Creatures Inc. and GAME FREAK inc. This is a non-profit fan project,
not affiliated with or endorsed by them.

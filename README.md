# Butter Doom

A port of [Chocolate Doom](https://www.chocolate-doom.org/) 3.1.1 to the Sony PSP. It plays Doom, Doom II, Final
Doom (TNT: Evilution and The Plutonia Experiment) and custom WADs, in native 480x272 widescreen at up to 60 fps.

Version 1.0.0.

## Features

- Game picker at startup: choose Doom, Doom II, TNT or Plutonia, or any custom WAD.
- Native widescreen: the 3D view fills the whole 480x272 screen (classic 4:3 is a setting).
- Up to 60 fps with smooth movement (the game logic still runs at Doom's original 35 tics per second).
- Analog stick movement and turning, with a precision zone for fine aiming and a faster turn at the edge of the stick.
- Every button can be remapped in-game (Options > Controls).
- Music from MP3 files, decoded by the PSP's own audio hardware.
- Save names typed on the PSP's on-screen keyboard; saves can be renamed and deleted from the menu.
- Separate saves, music and volume settings for each game.
- Sleep mode (power switch) and resume, with the music picking up where it left off.

## Requirements

- A PSP running custom firmware. Developed and tested on a PSP-1001 with ARK-4. Later models get the extra RAM.
- Your own copy of the game data (the WAD files). **No game data is included.** The Steam/GOG releases of
  Ultimate Doom, Doom II and Final Doom contain them.

## Installation

1. Copy the `PSP` folder from this release to the root of your memory stick, so the game ends up in
   `ms0:/PSP/GAME/DOOM/EBOOT.PBP`.
2. Copy your WAD files into the same folder (`ms0:/PSP/GAME/DOOM/`), with these names (lower or upper case):

   | Game | File |
   |---|---|
   | The Ultimate Doom (or registered Doom) | `doom.wad` |
   | Doom II: Hell on Earth | `doom2.wad` |
   | Final Doom: TNT: Evilution | `tnt.wad` |
   | Final Doom: The Plutonia Experiment | `plutonia.wad` |

3. Optionally add music (see below).
4. Start **Butter Doom** from the XMB's Game menu.

Games whose WAD is missing are shown as grey "NOT FOUND" tiles.

## Music

Doom's music is MIDI, and the PSP has no MIDI synthesizer in this port, so **music needs a music pack**: one recording
of each song. Without one, the games play silently (sound effects still work).

Put the files in a folder per game under `ms0:/PSP/GAME/DOOM/music/`:

```
music/doom/      Doom
music/doom2/     Doom II
music/tnt/       TNT: Evilution
music/plutonia/  Plutonia (optional, see below)
```

Name each file after the song's lump name in the WAD, for example `d_e1m1.mp3`, `d_runnin.mp3`, `d_inter.mp3`.
Packs in the usual standard-name layout (such as the popular Roland SC-55 recordings) can be copied in as they are.

- **Use MP3.** MP3 files are decoded by the PSP's media hardware and cost almost no CPU. `.ogg` and `.flac` also
  play, but are decoded in software and can slow the game down.
- **Plutonia** reuses tracks from Doom and Doom II under different names. If `music/doom/` and `music/doom2/` are
  filled, Plutonia finds its songs there by themselves; no copies needed.
- **Custom WADs** look in `music/<wad name>/` first, then in their base game's folder.

The game picker plays each game's title track while it is highlighted.

## The game picker

| Button | Action |
|---|---|
| D-pad left/right, L/R, stick | Choose a game |
| Cross or Start | Start the game |
| Triangle | Open the custom WAD list |
| HOME | Exit to the XMB |

The picker remembers the last game you played. Choosing **Quit Game** from the in-game menu brings you back to the
picker (on ARK-4; on other custom firmware it may return to the XMB instead).

### Custom WADs

Copy `.wad` files into `ms0:/PSP/GAME/DOOM/` and press Triangle on the picker to list them.

- A **PWAD** (a mod or map set) is loaded on top of the right game automatically: Doom II (or TNT/Plutonia if Doom II
  is missing) for `MAPxx` maps, Doom for `ExMy` maps. If that game's WAD is missing, the entry is dimmed.
- An **IWAD** (a complete game) is started on its own.
- Each custom WAD gets its own save folder (`saves/<wad name>/`) and music folder (`music/<wad name>/`).

Only plain WAD files are supported, with what Chocolate Doom itself supports: vanilla-compatible (limit-removing
or Boom maps will not work), no `.pk3`, and DeHackEd patches inside a WAD are not applied.

### Custom tile pictures

The tiles show each game's title screen. To use your own picture, put a PNG at `launcher/doom.png`,
`launcher/doom2.png`, `launcher/tnt.png` or `launcher/plutonia.png` (any size; it is cropped to 4:3).

## Controls

These are the defaults. Everything except the menu buttons can be changed under **Options > Controls**, and the
in-game **Read This!** page shows your current layout.

### Playing

| Button | Action |
|---|---|
| Analog stick | Move and turn |
| Cross | Fire |
| Triangle | Use (open doors, press switches) |
| L / R | Strafe left / right |
| Circle / Square | Next / previous weapon |
| Select | Automap |
| D-pad left / right | Quick save / quick load |
| D-pad up / down | Brightness (gamma) up / down |
| Start | Menu |

Always run is on by default. Run (hold) and strafe (hold) are unbound; bind them on the Controls page if you want
them. With always run on, the run button walks instead.

**Screenshot** is unbound by default. Bound, it works anywhere (in a level, on the automap, in the menus) and saves the
screen as `screenshots/<game>_0001.bmp` and so on.

The system buttons (music note, screen, volume up and volume down) can be bound to any control on the Controls page;
HOME can't. A bound system button no longer does its system job (brightness, volume, sound mode) while the game runs;
unbound ones keep it. This needs ARK-4 (or another custom firmware with its kernel bridge); without it they stay the
system's.

### Automap

| Button | Action |
|---|---|
| Circle / Square | Zoom in / out |
| Cross | Place a mark |
| D-pad right | Clear marks |
| D-pad left | Follow mode on/off |
| D-pad up | Whole map / back to zoom |
| Analog stick | Pan the map (with follow mode off) |

### Menus

| Button | Action |
|---|---|
| Cross | Confirm |
| Circle | Back |
| Start | Open / close the menu |
| Triangle (save list) | Rename a save |
| Square (save and load lists) | Delete a save |

### Stick settings

Options > Controls also has the stick settings: dead zone, turn speed, edge speed and edge ramp (the faster turn at
the edge of the stick), precision zone and precision speed (a slower range for fine aiming), smooth turning and always
run. "Reset to defaults" restores the original layout and settings.

## Settings

Most settings are in the menus. A few more are in `default.cfg` in the game folder (created on the first run):

| Setting | Default | Meaning |
|---|---|---|
| `psp_widescreen` | 1 | 1: 3D view across the full 480x272 screen. 0: classic 4:3 picture. |
| `psp_uncapped_fps` | 1 | 1: up to 60 fps with smooth movement. 0: Doom's original 35 fps. |
| `aspect_ratio_correct` | 1 | 0: stretch the 4:3 picture to the full screen width. |
| `smooth_pixel_scaling` | 1 | 0: sharp (unfiltered) scaling of the menus and status bar. |

Sound effect and music volumes are stored per game in `settings/<game>.cfg`; everything else is shared.

## Files

Everything lives in `ms0:/PSP/GAME/DOOM/`:

| Path | Contents |
|---|---|
| `EBOOT.PBP` | The game |
| `*.wad` | Your game data |
| `music/<game>/` | Music packs |
| `saves/<game>/` | Saved games |
| `settings/<game>.cfg` | Per-game volumes |
| `default.cfg` | Controls and other settings |
| `launcher/` | Optional tile pictures |
| `screenshots/` | Screenshots |
| `last_game.txt` | The last game chosen on the picker |
| `doompsp_log.txt` | Log of the last run (`doompsp_log_prev.txt`: the one before). Please include it in bug reports. |

## Known limitations

- No MIDI or OPL (AdLib) music: music needs a music pack (see Music).
- No multiplayer.
- At 60 fps, scrolling wall textures, flickering lights and the automap still move at 35 fps.
- Quit Game returns to the picker only on ARK-4; elsewhere it may exit to the XMB.

## Building from source

The build uses the [pspdev](https://github.com/pspdev/pspdev) toolchain (release v20241201) with its SDL2 and
SDL2_mixer packages:

```
./build.sh          # EBOOT.PBP and dist/
./build.sh clean
```

`build.ps1` runs the same build in WSL from Windows. The version number is `BUTTER_VERSION` in the `Makefile`.

## License and credits

Butter Doom is free software under the GNU General Public License, version 2 (see `COPYING.md`). Its source code is
available at: **<link to the source>**

- [Chocolate Doom](https://www.chocolate-doom.org/) by Simon Howard and contributors (see `AUTHORS`), based on the
  Doom source code released by id Software.
- Brightness levels from [Crispy Doom](https://github.com/fabiangreffrath/crispy-doom).
- [SDL2](https://www.libsdl.org/), SDL2_mixer, libpng, zlib, libogg/libvorbis, libmodplug and the
  [pspdev](https://github.com/pspdev) PSP SDK.

DOOM is a registered trademark of id Software LLC, a ZeniMax Media company. Butter Doom is not affiliated with or
endorsed by id Software, ZeniMax or Bethesda. You need your own copy of the games to play.

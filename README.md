# Butter Doom

A port of [Chocolate Doom](https://www.chocolate-doom.org/) 3.1.1 to the Sony PSP that runs smooth like butter.
It plays Doom, Doom II, Final Doom (TNT: Evilution and The Plutonia Experiment) and custom WADs, in native 480x272 widescreen 
at up to 60 fps.

Version 1.5.0.

## Features

- Various performance improvements that ensure good performance and full sound support even on a PSP 1000 series.
- Game picker at startup: choose Doom, Doom II, TNT or Plutonia, or any custom WAD. Limit-removing WADs work too.
- Native widescreen: the 3D view fills the whole 480x272 screen (classic 4:3 is a setting).
- Up to 60 fps with smooth movement (the game logic still runs at Doom's original 35 tics per second).
- Analog stick movement and turning, with a precision zone for fine aiming and a faster turn at the edge of the stick.
- Every button and analog stick direction can be remapped in-game (Options > Controls). Supports binding to all PSP system buttons except for Home.
- A choice of HUD: Doom's status bar, a minimal HUD in the corners of the screen (with or without the face), or none.
- Taking screenshots, not initially bound to any button.
- Music from MP3 files, decoded by the PSP's own audio hardware. Songs without an MP3 file play from the WAD (MIDI songs
  included), as on a Gravis Ultrasound or an AdLib sound card, on the PSP's second processor, the media engine.
- Suspend and resume support.
- Sensible default controls. I find existing Doom ports don't have very natural controls. This control scheme maps strafe 
  to the shoulder buttons, and move/turn on thumbstick, which lets you move fluidly. I'm no pro Doom player, but I was
  able to complete E1 without much struggle on Ultra-Violence. KBM is better, but it's as good as it will get on a PSP.

## Requirements

- A PSP running custom firmware. Tested on a PSP-1001 with ARK-4; it should also work on ARK-5 and on the
  PSP-2000, PSP-3000 and PSP Go, which get the extra RAM.
- Your own copy of the game data (the WAD files). **No game data is included.** The Steam/GOG releases of
  Ultimate Doom, Doom II and Final Doom contain them.
- Optionally, MP3's of the music files. Without them the game plays the WAD's own music as a Gravis Ultrasound or
  AdLib card would, on the PSP's second processor, the media engine, so it takes almost no time from the game (on the
  PSP-2000 and later only once switched on, see [Music](#music)). The PSP also decodes MP3 natively, and MP3 music needs the
  least memory. You must furnish your own MP3 files, look at the Music Files section for a list
  of file names to use. I suggest music packs made with the Roland SC-55 sound module, which provides the most authentic
  recreation of Doom's music.

## Installation

1. Copy the `PSP` folder from this release to the root of your memory stick, so the game ends up in
   `ms0:/PSP/GAME/BUTTERDOOM/EBOOT.PBP`.
2. Copy your WAD files into the same folder (`ms0:/PSP/GAME/BUTTERDOOM/`), with these names (lower or upper case):

   | Game | File |
   |---|---|
   | The Ultimate Doom (or registered Doom) | `doom.wad` |
   | Doom II: Hell on Earth | `doom2.wad` |
   | Final Doom: TNT: Evilution | `tnt.wad` |
   | Final Doom: The Plutonia Experiment | `plutonia.wad` |

   The release already includes one game, so the port can be played straight away:

   - **Doom shareware** (`doom1.wad`, episode 1): id Software's freely distributable shareware version 1.9,
     unmodified; © id Software. The Doom tile runs it when `doom.wad` isn't there. Its saves and music share the
     `doom` folders. Add-on WADs can't be loaded over the shareware version.

3. Add the music files (optional: songs without one play from the WAD). **No MP3 files are included**: you need your
   own recordings of the soundtracks as MP3 files, named and placed as listed below.
4. Start **Butter Doom** from the XMB's Game menu.

**Updating from 1.3.1 or earlier:** the game's folder used to be `PSP/GAME/DOOM`. Rename it to `BUTTERDOOM` before copying
the new version, and your WADs, music, saves and settings carry over.

Games whose WAD is missing are shown as grey "NOT FOUND" tiles.

### Music files

Each game has its own folder under `ms0:/PSP/GAME/BUTTERDOOM/music/`, and each file is named after the song's music lump
in the WAD, in lower case, with `.mp3` added. Packs in the standard layout (such as the popular Roland SC-55
recordings) already use these names and can be copied in as they are.

**`music/doom/`** (The Ultimate Doom; 31 files):

```
d_e1m1.mp3  d_e1m2.mp3  d_e1m3.mp3  d_e1m4.mp3  d_e1m5.mp3  d_e1m6.mp3  d_e1m7.mp3  d_e1m8.mp3  d_e1m9.mp3
d_e2m1.mp3  d_e2m2.mp3  d_e2m3.mp3  d_e2m4.mp3  d_e2m5.mp3  d_e2m6.mp3  d_e2m7.mp3  d_e2m8.mp3  d_e2m9.mp3
d_e3m1.mp3  d_e3m2.mp3  d_e3m3.mp3  d_e3m4.mp3  d_e3m5.mp3  d_e3m6.mp3  d_e3m7.mp3  d_e3m8.mp3  d_e3m9.mp3
d_intro.mp3   title screen
d_inter.mp3   intermission (between levels)
d_victor.mp3  end of an episode
d_bunny.mp3   end of episode 3
```

Episode 4 has no songs of its own; it plays episode 1-3 songs.

**`music/doom2/`** (Doom II; 35 files) and **`music/tnt/`** (TNT: Evilution; the same 35 names, with TNT's own
recordings):

```
d_runnin.mp3  MAP01        d_stlks2.mp3  MAP11        d_count2.mp3  MAP21        d_ultima.mp3  MAP32
d_stalks.mp3  MAP02        d_theda2.mp3  MAP12        d_ddtbl3.mp3  MAP22        d_dm2ttl.mp3  title screen
d_countd.mp3  MAP03        d_doom2.mp3   MAP13        d_ampie.mp3   MAP23        d_dm2int.mp3  intermission
d_betwee.mp3  MAP04        d_ddtbl2.mp3  MAP14        d_theda3.mp3  MAP24        d_read_m.mp3  story screens
d_doom.mp3    MAP05        d_runni2.mp3  MAP15        d_adrian.mp3  MAP25
d_the_da.mp3  MAP06        d_dead2.mp3   MAP16        d_messg2.mp3  MAP26
d_shawn.mp3   MAP07        d_stlks3.mp3  MAP17        d_romer2.mp3  MAP27
d_ddtblu.mp3  MAP08        d_romero.mp3  MAP18        d_tense.mp3   MAP28
d_in_cit.mp3  MAP09        d_shawn2.mp3  MAP19        d_shawn3.mp3  MAP29
d_dead.mp3    MAP10        d_messag.mp3  MAP20        d_openin.mp3  MAP30
                                                      d_evil.mp3    MAP31
```

Doom and Doom II reuse some songs under several names (Doom's E2M3 is the intermission song, Doom II's MAP11 is
MAP02's). A pack that leaves out those duplicates still works: the game recognises the song and plays the file it
already has.

**`music/plutonia/`** (Plutonia) isn't needed: all of Plutonia's songs are Doom and Doom II songs under other names,
and it finds them in `music/doom/` and `music/doom2/` by itself. A Plutonia pack can also go in `music/plutonia/`,
with the same 35 names as Doom II.

## Music

The music in Doom's WAD files is a score, not a recording. Butter Doom plays a recording of each song if you add a
music pack; any song without one is played from the WAD, in one of two ways:

- **Gravis Ultrasound**: with recorded instruments, as on the Gravis Ultrasound card. The release includes a
  set of instrument files (patches) in `ms0:/PSP/GAME/BUTTERDOOM/ultrasound/`. It uses up to 1.5 MB of memory.
- **AdLib**: synthesized, as on the AdLib and Sound Blaster cards of many PCs of the time. It takes over when there are
  no Ultrasound patches or not enough memory for a song's.

**Options > Sound Volume > Music** chooses what comes first: MP3, Gravis or AdLib. The current song starts again when
you change it.

The Gravis and AdLib music is played by the PSP's second processor, the media engine, so it takes almost no time from
the game. On a PSP-1000 this is always on. On the PSP-2000, PSP-3000 and PSP Go it hasn't been tested yet, so it starts
off, and **Options > Sound Volume > Media Engine** switches it on as a trial for that session only. If the game keeps
running fine, choose Media Engine again and confirm to keep it on. If the game ever freezes with it on, set
`psp_media_engine` to 1 in `chocolate-doom.cfg` to turn it off again.

You can also [use your own Ultrasound patches](#using-your-own-ultrasound-patches).

The files and folders are listed under [Music files](#music-files) in the installation steps.

- **Use MP3.** MP3 files are decoded by the PSP's media hardware and cost almost no CPU. `.ogg` and `.flac` also
  play, but are decoded in software and can slow the game down.
- **Custom WADs** look in `music/<wad name>/` first, then in their base game's folder. A custom WAD's own songs
  without a file play from the WAD.

The game picker plays a track of each game while it is highlighted, as MP3, Gravis or AdLib music like in
the game, following the same setting.

### Making SC-55 music packs

The **SC-55 Music Maker**, a separate download on the releases page, turns the songs of any WAD into MP3 files played
on an emulated Roland SC-55: drop the WAD on it and copy the folder it makes into `music/`. It comes as a Windows
program, or as a Python script that builds the same program from source on your own computer (Windows or Linux). It
needs the ROM files of your own SC-55, which can't be included. See its `README.txt`.

### Using your own Ultrasound patches

The instruments for the Gravis music are in `PSP/GAME/BUTTERDOOM/ultrasound/`. Any set of Gravis patch files (`.pat`, in the
GF1 format) can take their place. SoundFonts (`.sf2`) don't work.

1. Rename the `ultrasound` folder, for example to `ultrasound-original`, so you can go back to it.
2. Make a new `ultrasound` folder and copy the set's `.pat` files into it, all directly in that folder. If the set only
   replaces part of the original Gravis patches, copy the original ones first and then the set's over them.
3. If the files have the original Gravis names (`acpiano.pat`, `britepno.pat`, `kick1.pat` and so on), that's all: the
   game uses the instrument list in the WAD. It was made to fit a 1 MB card, so some instruments share a patch. To
   give each its own, or if the files have other names, add a `map.txt` as below.
4. Start the game, and set **Options > Sound Volume > Music** to Gravis.

`map.txt` is a plain text file with one line for each instrument: its number five times, then the name of its file
without `.pat` (up to 15 characters, no spaces).

```
0,0,0,0,0,acpiano
1,1,1,1,1,britepno
163,163,163,163,163,kick1
```

- **Instruments** are 0 to 127, in the General MIDI order counted from 0 (0 is the grand piano).
- **Drums** are 128 plus their General MIDI key: the bass drum, key 35, is 163.
- Many sets come with an `ULTRASND.INI` or a TiMidity `.cfg` file that lists the same numbers and names. In
  `ULTRASND.INI`, `0=acpiano` under `[Melodic Bank 0]` becomes the first line above, and `35=kick1` under
  `[Drum Patches]` the last one.
- The five numbers are the instrument itself and what plays it on a card with 256, 512, 768 and 1024 KB. The game uses
  the last one, so `2,2,2,2,0,synpiano` plays instrument 2 with instrument 0's patch.

If something doesn't sound right:

- **An instrument is silent:** its file is missing, or its name in `map.txt` is wrong.
- **A song plays as AdLib:** its patches don't fit in memory. Only those the song uses are loaded, and about 1.5 MB is
  the most that fits, so sets made for 1 MB cards are a safe choice.
- **Drums are cut short:** version 1.3.0 did this with some sets, such as Pro Patches Lite. Later versions play them in
  full.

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

Copy `.wad` files into `ms0:/PSP/GAME/BUTTERDOOM/` and press Triangle on the picker to list them (Circle or Triangle goes back).
Games that have a tile on the picker aren't listed.

- A **PWAD** (a mod or map set) is loaded on top of the right game automatically: Doom II (or TNT/Plutonia if Doom II
  is missing) for `MAPxx` maps, Doom for `ExMy` maps. If that game's WAD is missing, the entry is dimmed.
- An **IWAD** (a complete game, such as [Freedoom](https://freedoom.github.io/)) is started on its own.
- The list's background is the selected WAD's title screen (for a PWAD without one, its game's).
- Each custom WAD gets its own save folder (`saves/<wad name>/`) and music folder (`music/<wad name>/`).

- New sprites and flats in a WAD replace the game's, and a DeHackEd patch is applied, from the WAD itself or from a
  `.deh` or `.bex` file of the same name beside it (`mywad.wad` and `mywad.deh`).

Vanilla and limit-removing WADs work: vanilla Doom's limits on what a view or a level can hold are gone, and maps with
extended nodes load. WADs made for Boom, MBF or ZDoom may start, but their special features don't work, and `.pk3`
files aren't supported. The largest maps may not fit in the memory of a PSP-1000. WADs that come in two parts can't be
loaded together.

### Custom tile pictures

The tiles show each game's title screen. To use your own picture, put a PNG at `launcher/doom.png`,
`launcher/doom2.png`, `launcher/tnt.png` or `launcher/plutonia.png` (any size; it is cropped to 4:3).
`launcher/<wad name>.png` does the same for the background of a custom WAD.

## Controls

These are the defaults. Everything except the menu buttons can be changed under **Options > Controls**, and the
in-game **Read This!** page shows your current layout. In the shareware game it is the second page, after the
original ordering information (D-pad left/right or L/R switches pages).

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

Always run is on by default (Options > Always Run). Run (hold) and strafe (hold) are unbound; bind them on the Controls
page if you want them. With always run on, the run button walks instead.

Moving forward and back, turning left and right and strafing left and right are separate controls, and each direction
of the analog stick can be bound like a button: for example strafe on the stick with turning on Circle and Square, or
movement on the D-pad. Moving, turning and strafing stay analog on the stick; any other control acts when it is pushed
past halfway. Turning with buttons starts slowly and speeds up (less so while walking), with settings of its own.

**Screenshot** is unbound by default. Bound, it works anywhere (in a level, on the automap, in the menus) and saves the
screen as `screenshots/<game>_0001.bmp` and so on. It also works on the game picker and its list of custom WADs
(`screenshots/picker_0001.bmp`), unless it is bound to a direction of the analog stick.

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
| Square (Controls page) | Unbind the selected control |
| Triangle (Controls page) | Reset all controls to defaults |

### Stick and button turn settings

Options > Controls also has the stick's dead zone at the top and, under "Thumbstick Turn Settings", what shapes turning
with the stick: turn speed, edge speed and edge ramp (the faster turn at the edge of the stick), and precision zone and
precision speed (a slower range for fine aiming).

"Button Turn Settings" is for turning with buttons: a slow start speed (so a tap aims) and how long it lasts, how long
the turn takes to ramp up, and the full speeds while running and walking. The speeds are Doom's own; for its sudden
step up as well, set the start time to 0.14 and the ramp time to 0.

"Reset to defaults" (or Triangle anywhere on the page) restores the original layout and settings, after asking.

## HUD

**Options > HUD** (widescreen only) chooses what is on the screen while you play:

- **Classic**: Doom's status bar (the default).
- **Minimal 1**: health and armor in the bottom left corner, ammo and the keys you have in the bottom right one.
- **Minimal 2**: the same with the status bar's face beside the health.
- **Off**: nothing.

Without the status bar the view is the original's full-screen one: the horizon is in the middle of the screen and the
weapon sits lower. The automap always has the status bar.

## Settings

Most settings are in the menus. A few more are in `chocolate-doom.cfg` in the game folder (created on the first run):

| Setting | Default | Meaning |
|---|---|---|
| `psp_widescreen` | 1 | 1: 3D view across the full 480x272 screen. 0: classic 4:3 picture. |
| `psp_uncapped_fps` | 1 | 1: up to 60 fps with smooth movement. 0: Doom's original 35 fps. |
| `aspect_ratio_correct` | 1 | 0: stretch the 4:3 picture to the full screen width. |
| `smooth_pixel_scaling` | 1 | 0: sharp (unfiltered) scaling of the menus and status bar. |
| `vanilla_savegame_limit` | 0 | 1: stop with an error, as the original did, when a save is larger than its limit. Off because Freedoom's larger maps can exceed it. |
| `psp_ultrasound_rate` | 22050 | 44100: the Ultrasound music at twice the sample rate, for twice the processor time. |
| `psp_media_engine` | 1 | Where the Gravis and AdLib music is played. 1: on the media engine on a PSP-1000, on the main processor on later models. 2: on the media engine on every model (set by keeping it on in the menu). 0: always on the main processor, also on a PSP-1000. |

Sound effect and music volumes are stored per game in `settings/<game>.cfg`; everything else is shared.

## Cheats

**Options > Cheats** lists Doom's classic cheat codes; Cross uses the selected one. For **Warp to level** and **Change
music**, choose the level or song with left and right first. As in the original, most don't work in Nightmare.

## Files

Everything lives in `ms0:/PSP/GAME/BUTTERDOOM/`:

| Path | Contents |
|---|---|
| `EBOOT.PBP` | The game |
| `*.wad` | Game data (`doom1.wad` comes with the release) |
| `music/<game>/` | Music packs |
| `ultrasound/` | Instruments for the Gravis Ultrasound music |
| `saves/<game>/` | Saved games |
| `settings/<game>.cfg` | Per-game volumes |
| `default.cfg`, `chocolate-doom.cfg` | Controls and other settings |
| `launcher/` | Optional tile pictures |
| `screenshots/` | Screenshots |
| `last_game.txt` | The last game chosen on the picker |
| `doompsp_log.txt` | Log of the last run (`doompsp_log_prev.txt`: the one before). Please include it in bug reports. |

## Known limitations

- No multiplayer.
- At 60 fps, scrolling wall textures, flickering lights and the automap still move at 35 fps.
- Quit Game returns to the picker only on ARK-4; elsewhere it may exit to the XMB.

## Building from source

The build uses the [pspdev](https://github.com/pspdev/pspdev) toolchain (release v20241201) with its SDL2 and
SDL2_mixer packages:

```
./build.sh          # EBOOT.PBP and dist/
./build.sh clean
./build.sh release  # the release zip
```

`release` needs the unmodified shareware v1.9 `doom1.wad` (its checksum is verified) at `../assets/wads/DOOM1.WAD`, or give
its path with `SHAREWARE_WAD=<path>`, and the Ultrasound patches in `../assets/ultrasound`, or `ULTRASOUND_DIR=<path>`.
Neither is kept in the repository.

`build.ps1` runs the same build in WSL from Windows. The version number is `BUTTER_VERSION` in the `Makefile`.

The SC-55 Music Maker is in `tools/sc55-music`; `python sc55_music.py --build-only` builds it there.

## License and credits

Butter Doom is free software under the GNU General Public License, version 2 (see `COPYING.md`). Its source code is
available at: https://github.com/light-freeze/Butter-Doom-PSP

- [Chocolate Doom](https://www.chocolate-doom.org/) by Simon Howard and contributors (see `AUTHORS`), based on the
  Doom source code released by id Software.
- AdLib emulation: DBOPL from [DOSBox](https://www.dosbox.com/), in the version of
  [DOSBox Staging](https://www.dosbox-staging.org/), © The DOSBox Team, GNU GPL version 2 or later.
- Brightness levels from [Crispy Doom](https://github.com/fabiangreffrath/crispy-doom).
- Running code on the media engine: based on [psp-media-engine-mist](https://github.com/mcidclan/psp-media-engine-mist)
  and psp-media-engine-custom-core by mcidclan (m-c/d), MIT License:

  > Copyright (c) 2026 m-c/d
  >
  > Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
  > documentation files (the "Software"), to deal in the Software without restriction, including without limitation
  > the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
  > permit persons to whom the Software is furnished to do so, subject to the following conditions:
  >
  > The above copyright notice and this permission notice shall be included in all copies or substantial portions of
  > the Software.
  >
  > THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
  > THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
  > AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
  > TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
  > SOFTWARE.
- [SDL2](https://www.libsdl.org/), SDL2_mixer, libpng, zlib, libogg/libvorbis, libmodplug and the
  [pspdev](https://github.com/pspdev) PSP SDK.

The release also contains data that isn't covered by the GPL:

- `doom1.wad`: the Doom shareware version 1.9, © id Software, distributed unmodified under id Software's agreement
  in `DOOM1-LICENSE.txt`. You may give copies of it to others, but not charge for them.
- `ultrasound/`: the Ultrasound instruments are Eric A. Welsh's **EAWPATS** patch set, converted to smaller files and
  without its pistol sound, on the terms in `ultrasound/EAWPATS-LICENSE.txt`. Give credit if you use them; they are
  not to be sold.

DOOM is a registered trademark of id Software LLC, a ZeniMax Media company. Butter Doom is not affiliated with or
endorsed by id Software, ZeniMax or Bethesda. The full games (The Ultimate Doom, Doom II, Final Doom) need your own
copies.

SC-55 music maker for Butter Doom
=================================

Turns the music of a Doom WAD into MP3 files for Butter Doom, played on an
emulated Roland SC-55, the sound module Doom's music was written with. It is
most useful for custom WADs, which have no ready-made music packs. The songs
loop without a gap, at the speed the game plays them.

You need the ROM files of an SC-55
----------------------------------

The emulator runs the SC-55's own software and instrument recordings. They
belong to Roland and are NOT included: you need the files read from your own
SC-55. Without them, Butter Doom still plays every WAD's music by itself, as
Gravis Ultrasound or AdLib music.

Put the files in the "roms" folder beside this file. Their names don't
matter, as the program recognises them by their contents. These models work:

  SC-55        versions 1.00, 1.10, 1.20, 1.21 and 2.00 (5 files each)
  SC-55mk2     version 1.01 (5 files)
  CM-300/SCC-1 versions 1.10 and 1.20 (5 files each)

With several sets there, the original SC-55 is used, version 1.21 first.

Two downloads, the same program
-------------------------------

  ...-windows.zip   with sc55-music.exe, ready to run on 64-bit Windows.
  ...-source.zip    no EXE. A Python script builds the program on your own
                    computer from source code you can read. For Windows and
                    Linux, with Python 3.8 or later (https://www.python.org).

The script, sc55_music.py, is short enough to read first. The first time it
runs it asks, then downloads the source code of the emulator and of the MP3
encoder from their own sites, and a C++ compiler from the Python Package Index
(about 100 MB in all). It checks each against a known SHA-256, and compiles
them with main.cpp. Nothing is installed: delete the folder and it's all gone.

On Windows the script makes exactly the same sc55-music.exe as the one in the
other download. To check that one, build your own and compare:

  python sc55_music.py --build-only
  certutil -hashfile sc55-music.exe SHA256

Making the music
----------------

1. Drop one or more WAD files on sc55-music.exe, or on make-music.bat if you
   have the source download. On Linux: python3 sc55_music.py <wad>
2. Wait. A whole game takes a few minutes, depending on the computer.
3. The songs are in music/<WAD name>/ beside the program. Copy that folder into
   PSP/GAME/BUTTERDOOM/music/ on the memory stick.

If the WAD you drop is in the game's folder on the memory stick, the songs go
straight to the right place there.

Songs that are already in the folder are left alone. Use --overwrite to make
them again. In Butter Doom, set Options > Sound > Music to MP3.

Options
-------

  sc55-music [options] <wad> [<wad> ...]
  python sc55_music.py [options] <wad> [<wad> ...]

  --roms <folder>   where the ROM files are
  --romset <name>   which SC-55 to use, such as mk1-v1.21 or mk2-v1.01
  --out <folder>    where to make the <WAD name> folder
  --song <name>     only this song, such as d_e1m1 (can be repeated)
  --bitrate <kbps>  96 to 320 (default 192, about 1.4 MB a minute)
  --gain <dB>       loudness (default 5.5)
  --jobs <n>        songs to convert at the same time
  --overwrite       make songs again that are already there

The music of a game belongs to its makers. The files are for your own use.

License and credits
-------------------

The SC-55 music maker is free software under the GNU General Public License,
version 2 or later (LICENSE.txt). Its source code, with the script that builds
it, is the source download, and the tools/sc55-music folder of
https://github.com/light-freeze/Butter-Doom-PSP

- Nuked SC-55 by nukeykt and contributors, in jcmoyer's version 0.7.0
  (https://github.com/jcmoyer/Nuked-SC55), GNU GPL version 2 or later.
- LAME 3.100 (https://lame.sourceforge.io), GNU LGPL (LAME-LICENSE.txt).
- Built with Zig's C++ compiler (https://ziglang.org).

Not affiliated with or endorsed by Roland or id Software. Roland and SC-55 are
trademarks of Roland Corporation.

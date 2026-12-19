#!/usr/bin/env python3
"""Pack the SC-55 music maker into its two release zips: one with the Windows
program, and one with only the source and the Python script that builds it.

Usage: package.py <output folder>

Run "sc55_music.py --build-only" on Windows first. Never overwrites a zip, and
dates every entry 1980-01-01, so the same files always give the same zips.
"""
import os
import sys
import zipfile

import sc55_music

TOP = "SC-55 Music Maker/"


def read(*path):
    with open(os.path.join(sc55_music.HERE, *path), "rb") as f:
        return f.read()


def crlf(data):
    return data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


def pack(path, files):
    with zipfile.ZipFile(path, "x") as z:
        for name, data in files:
            info = zipfile.ZipInfo(TOP + name, (1980, 1, 1, 0, 0, 0))
            info.create_system = 0
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    print(path)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if not sc55_music.PROGRAM.endswith(".exe") or not sc55_music.up_to_date():
        sys.exit("Run sc55_music.py --build-only on Windows first.")
    common = [
        ("README.txt", crlf(read("README.txt"))),
        ("LICENSE.txt", crlf(read(
            "build", "Nuked-SC55-" + sc55_music.NUKED, "LICENSE"))),
        ("LAME-LICENSE.txt", crlf(read(
            "build", sc55_music.LAME_DIR, "COPYING"))),
        ("roms/put your SC-55 ROM files here.txt",
         b"Put the files read from your own SC-55 in this folder.\r\n"
         b"README.txt says which models work.\r\n"),
    ]
    base = os.path.join(sys.argv[1],
                        "SC55-Music-Maker-" + sc55_music.VERSION)
    pack(base + "-windows.zip",
         [("sc55-music.exe", read("sc55-music.exe"))] + common)
    pack(base + "-source.zip",
         [(name, read(name))
          for name in ("make-music.bat", "sc55_music.py", "main.cpp")]
         + common)


if __name__ == "__main__":
    main()

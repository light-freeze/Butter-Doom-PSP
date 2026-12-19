#!/usr/bin/env python3
"""Pack dist/, the shareware WAD and the Ultrasound patches into a release zip
(make release).

Usage: make_release.py <dist folder> <doom1.wad> <patch folder> <output zip>

Stops unless doom1.wad is the unmodified Doom shareware version 1.9, and
never overwrites an existing zip. The patch folder holds .pat files, map.txt
and EAWPATS-LICENSE.txt. Every entry is dated 1980-01-01 00:00, so
the same files always give the same zip.
"""
import hashlib
import os
import sys
import zipfile

SHAREWARE_SIZE = 4196020
SHAREWARE_SHA1 = "5b2e249b9c5133ec987b3ea77596381dc0d6bc1d"

GAME = "PSP/GAME/BUTTERDOOM/"
FOLDERS = ["PSP/", "PSP/GAME/", GAME, GAME + "music/",
           GAME + "ultrasound/"] + [
    GAME + "music/" + game + "/"
    for game in ("doom", "doom2", "tnt", "plutonia")]
# EAWPATS' terms allow its pistol for non-commercial use only, so it stays out.
# Doom II's D_EVIL plays it low, as a boom: the low tom is the closest match.
PISTOL, PISTOL_PROGRAM, PISTOL_SUBSTITUTE = "i127", 127, "d41"

DOCS = ["README.md", "COPYING.md", "AUTHORS"]


def read(path):
    with open(path, "rb") as f:
        return f.read()


def add(z, name, data=b""):
    info = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
    info.create_system = 0
    if name.endswith("/"):
        info.external_attr = 0x10       # a folder
    else:
        info.compress_type = zipfile.ZIP_DEFLATED
    z.writestr(info, data)


def read_patches(folder):
    names = sorted(os.listdir(folder)) if os.path.isdir(folder) else []
    patches = [n for n in names if n.endswith(".pat") and n != PISTOL + ".pat"]
    if not patches:
        sys.exit("release: no Ultrasound patches in %s" % folder)
    files = [(n, read(os.path.join(folder, n)))
             for n in patches + ["EAWPATS-LICENSE.txt"]]

    lines = []
    for line in read(os.path.join(folder, "map.txt")).decode().splitlines():
        fields = line.split(",")
        if int(fields[0]) == PISTOL_PROGRAM:
            fields[5] = PISTOL_SUBSTITUTE
        if fields[5] + ".pat" not in patches:
            sys.exit("release: map.txt names %s.pat, not found" % fields[5])
        lines.append(",".join(fields))
    files.append(("map.txt", ("\n".join(lines) + "\n").encode()))
    return [(GAME + "ultrasound/" + name, data) for name, data in files]


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    dist, wad_path, patch_dir, out = sys.argv[1:]

    if not os.path.isfile(wad_path):
        sys.exit("release: %s not found" % wad_path)
    wad = read(wad_path)
    sha1 = hashlib.sha1(wad).hexdigest()
    if len(wad) != SHAREWARE_SIZE or sha1 != SHAREWARE_SHA1:
        sys.exit("release: %s is not the unmodified shareware v1.9 WAD\n"
                 "  found    %d bytes, SHA-1 %s\n"
                 "  expected %d bytes, SHA-1 %s"
                 % (wad_path, len(wad), sha1, SHAREWARE_SIZE, SHAREWARE_SHA1))

    # Everything is read before the zip is made, so a missing file leaves
    # no half-written one.
    files = [(GAME + "EBOOT.PBP", read(os.path.join(dist, GAME, "EBOOT.PBP"))),
             (GAME + "doom1.wad", wad),
             (GAME + "DOOM1-LICENSE.txt",
              read(os.path.join(dist, "DOOM1-LICENSE.txt")))]
    files += [(name, read(os.path.join(dist, name))) for name in DOCS]
    files += read_patches(patch_dir)

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    try:
        z = zipfile.ZipFile(out, "x")
    except FileExistsError:
        sys.exit("release: %s already exists" % out)
    with z:
        for name in FOLDERS:
            add(z, name)
        for name, data in files:
            add(z, name, data)
    print("release: %s" % out)


if __name__ == "__main__":
    main()

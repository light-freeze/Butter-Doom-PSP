#!/usr/bin/env python3
"""Pack dist/ and the shareware WAD into a release zip (make release).

Usage: make_release.py <dist folder> <doom1.wad> <output zip>

Stops unless doom1.wad is the unmodified Doom shareware version 1.9, and
never overwrites an existing zip. Every entry is dated 1980-01-01 00:00, so
the same files always give the same zip.
"""
import hashlib
import os
import sys
import zipfile

SHAREWARE_SIZE = 4196020
SHAREWARE_SHA1 = "5b2e249b9c5133ec987b3ea77596381dc0d6bc1d"

GAME = "PSP/GAME/DOOM/"
FOLDERS = ["PSP/", "PSP/GAME/", GAME, GAME + "music/"] + [
    GAME + "music/" + game + "/"
    for game in ("doom", "doom2", "tnt", "plutonia")]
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


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    dist, wad_path, out = sys.argv[1:]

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

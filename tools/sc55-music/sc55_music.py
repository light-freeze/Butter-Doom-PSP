#!/usr/bin/env python3
"""SC-55 music maker for Butter Doom, built from source on your own computer.

Usage: python sc55_music.py [--yes] [options] <wad> [<wad> ...]
       python sc55_music.py [--yes] --build-only

The music is made by main.cpp, beside this script. The first time, this script
downloads what that needs, each in one exact version with a known SHA-256, and
compiles it:

  Nuked SC-55   the emulator, as source code from GitHub
  LAME          the MP3 encoder, as source code from SourceForge
  Zig           a C++ compiler, from the Python Package Index (PyPI)

Everything stays in this folder: the downloads in "build", and the program,
sc55-music, beside this script. Nothing is installed. After that the script
just runs the program with the options you give it; README.txt lists them.

--yes         don't ask before downloading
--build-only  make the program and show its SHA-256, without running it
"""
import concurrent.futures
import glob
import hashlib
import os
import subprocess
import sys
import tarfile
import urllib.request

VERSION = "1.0.0"

NUKED = "02f6e3d7bad89af33514bd48211bb950f8ad0e6b"      # 0.7.0
LAME = "3.100"
ZIG = "0.15.2"

DOWNLOADS = [
    ("nuked-sc55.tar.gz",
     "https://github.com/jcmoyer/Nuked-SC55/archive/" + NUKED + ".tar.gz",
     "9d13dd907c5131f202f39b4e8b380526b4544ada709340f7f62ed1e2046bde21"),
    ("lame.tar.gz",
     "https://downloads.sourceforge.net/project/lame/lame/%s/lame-%s.tar.gz"
     % (LAME, LAME),
     "ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e"),
]

# The ziglang packages on PyPI, one for each kind of computer. pip refuses
# any other file.
ZIG_SHA256 = [
    "acae2a9ce67ed249ad68d42c21bc73b5f9d51a33ba5ea42f609f78683e8d9bb7",
    "47af4f85e3e59bd672126cc026d3a01b516cad24b9a9ea075abfe8532f4c6bc1",
    "04eb9c4135ef431487b920c73312cd3a5e754019839024eeed3521772d1585a2",
    "806316453d1ede7174ed3fefb8e5348154629089c3bb5fe812dfd0e172fac130",
    "edc0aa60ec964a4cf462d40f68d7de242ddf37fd9a80f2afaee6397059463230",
    "ad43a4692311512ab55cc918596c814ff44fb811b1299fa9a57cc4e2bf315c6b",
    "85faefbd4cfe420de92aaa8f8300bec2b9afe8d1f1d8c5abf71bf92754682536",
    "978ebcc3c6c9624cbc999dd8dcb65427e7474650d9709a889aace8e325705ce2",
    "d3fe40825e18238e986b305cbf3a4d93a50461b893339e31c81b0d6c73f33937",
    "b174f7ebb9d1f2210d32d1420333120f6117ebee3de8b3e221e6ebb0c3beec4b",
    "ca80dc9c70dbdfdd9ee51d000de3501a95d33d9782ab9ab9b56f700484ebcd83",
    "a81ebfc61e1b7aa43a33add23f93b98954d757434f894eb21bd40b176b6688aa",
]

HERE = os.path.dirname(os.path.abspath(__file__))
BUILD = os.path.join(HERE, "build")
WINDOWS = os.name == "nt"
PROGRAM = os.path.join(HERE, "sc55-music" + (".exe" if WINDOWS else ""))

NUKED_SRC = "Nuked-SC55-" + NUKED + "/src"
LAME_DIR = "lame-" + LAME

# What the two projects' own build systems would generate.
NUKED_CONFIG = """#pragma once
#define NUKED_ENABLE_ASIO 0
#define NUKED_ENABLE_DECODER2 1
#define NUKED_VERSION "0.7.0"
#define NUKED_SOURCE "jcmoyer/Nuked-SC55"
#include <cstdio>
void Cfg_WriteVersionInfo(FILE* file);
"""
LAME_CONFIG = """#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PACKAGE "lame"
#define USE_FAST_LOG 1
#include <stdint.h>
typedef float ieee754_float32_t;
typedef double ieee754_float64_t;
"""


def sha256(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", newline="\n") as f:
        f.write(text)


def download(name, url, expected):
    path = os.path.join(BUILD, name)
    if not os.path.exists(path) or sha256(path) != expected:
        print("Downloading " + url)
        request = urllib.request.Request(url, headers={"User-Agent": "curl"})
        with urllib.request.urlopen(request, timeout=60) as response:
            data = response.read()
        found = hashlib.sha256(data).hexdigest()
        if found != expected:
            sys.exit("%s isn't the expected file (SHA-256 %s). Nothing was "
                     "built." % (url, found))
        with open(path, "wb") as f:
            f.write(data)
    with tarfile.open(path) as tar:
        # Only plain files and folders that stay inside build/.
        for member in tar.getmembers():
            target = os.path.abspath(os.path.join(BUILD, member.name))
            if ((member.isfile() or member.isdir())
                    and target.startswith(BUILD + os.sep)
                    and not os.path.exists(target)):
                if hasattr(tarfile, "data_filter"):
                    tar.extract(member, BUILD, filter="data")
                else:
                    tar.extract(member, BUILD)


def get_zig():
    folder = os.path.join(BUILD, "zig-" + ZIG)
    zig = os.path.join(folder, "ziglang", "zig" + (".exe" if WINDOWS else ""))
    if not os.path.exists(zig):
        print("Downloading the Zig compiler (about 95 MB) from PyPI")
        wanted = os.path.join(BUILD, "zig.txt")
        write(wanted, "ziglang==" + ZIG
              + "".join(" --hash=sha256:" + h for h in ZIG_SHA256) + "\n")
        result = subprocess.run(
            [sys.executable, "-m", "pip", "install", "--quiet",
             "--disable-pip-version-check", "--no-deps", "--only-binary",
             ":all:", "--require-hashes", "--target", folder, "-r", wanted])
        if result.returncode != 0 or not os.path.exists(zig):
            sys.exit("Couldn't get the compiler. This needs Python's pip.")
    return zig


def compile_all(zig):
    # The same for every Windows PC, so that everybody gets the same program.
    target = ["-target", "x86_64-windows-gnu"] if WINDOWS else []
    flags = target + ["-O3", "-w", "-fno-sanitize=all",
                      "-ffile-prefix-map=%s=." % BUILD]
    c_flags = flags + ["-DHAVE_CONFIG_H", "-Igen-lame",
                       "-I" + LAME_DIR + "/include",
                       "-I" + LAME_DIR + "/libmp3lame",
                       "-I" + LAME_DIR + "/mpglib",
                       "-I" + NUKED_SRC + "/backend/sha"]
    cpp_flags = flags + ["-std=c++23", "-Igen-nuked", "-Igen-nuked/backend",
                         "-I" + NUKED_SRC, "-I" + NUKED_SRC + "/backend",
                         "-I" + LAME_DIR + "/include",
                         '-DTOOL_VERSION="%s"' % VERSION]
    env = dict(os.environ,
               ZIG_GLOBAL_CACHE_DIR=os.path.join(BUILD, "cache"),
               ZIG_LOCAL_CACHE_DIR=os.path.join(BUILD, "cache"))

    write(os.path.join(BUILD, "gen-nuked/backend/config.h"), NUKED_CONFIG)
    write(os.path.join(BUILD, "gen-lame/config.h"), LAME_CONFIG)
    with open(os.path.join(HERE, "main.cpp"), encoding="utf-8") as f:
        write(os.path.join(BUILD, "main.cpp"), f.read())
    os.makedirs(os.path.join(BUILD, "obj"), exist_ok=True)

    sources = ["main.cpp"]
    for pattern in ("/backend/*.cpp", "/backend/decoder2/*.cpp",
                    "/backend/sha/*.c", "/common/*.cpp"):
        sources += glob.glob(os.path.join(BUILD, NUKED_SRC + pattern))
    sources += glob.glob(os.path.join(BUILD, LAME_DIR + "/libmp3lame/*.c"))
    sources = sorted(os.path.relpath(os.path.join(BUILD, s), BUILD)
                     .replace(os.sep, "/") for s in sources)
    objects = ["obj/" + s.replace("/", "_") + ".o" for s in sources]

    def run(command):
        result = subprocess.run(command, cwd=BUILD, env=env,
                                stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT)
        return result.returncode, result.stdout.decode("utf-8", "replace")

    def compile_one(job):
        source, obj = job
        cpp = source.endswith(".cpp")
        return run([zig, "c++" if cpp else "cc"]
                   + (cpp_flags if cpp else c_flags)
                   + ["-c", source, "-o", obj])

    print("Compiling %d files; this takes a minute or two" % len(sources))
    with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 2) as pool:
        for source, (code, output) in zip(
                sources, pool.map(compile_one, zip(sources, objects))):
            if code != 0:
                sys.exit("%s\nCompiling %s failed." % (output, source))

    program = "new-" + os.path.basename(PROGRAM)
    code, output = run([zig, "c++"] + target + ["-O3", "-s"] + objects
                       + (["-municode", "-lshlwapi"] if WINDOWS
                          else ["-pthread"]) + ["-o", program])
    if code != 0:
        sys.exit("%s\nLinking failed." % output)
    os.replace(os.path.join(BUILD, program), PROGRAM)


def recipe():
    """Changes when the program has to be made again."""
    return sha256(os.path.join(HERE, "main.cpp")) + sha256(__file__)


def up_to_date():
    try:
        with open(os.path.join(BUILD, "built.txt")) as f:
            return f.read().split() == [recipe(), sha256(PROGRAM)]
    except OSError:
        return False


def main():
    args = sys.argv[1:]
    yes = "--yes" in args
    build_only = "--build-only" in args
    args = [a for a in args if a not in ("--yes", "--build-only")]

    if sys.version_info < (3, 8):
        sys.exit("This needs Python 3.8 or later.")
    if not args and not build_only:
        sys.exit(__doc__)

    # A program that this script didn't make here is made again.
    if not up_to_date():
        if not yes and not os.path.exists(os.path.join(BUILD, "built.txt")):
            print("The first time, this downloads the source code of Nuked "
                  "SC-55 and LAME and the Zig\ncompiler (about 100 MB in all) "
                  "into\n  %s\nand builds the music maker from them." % BUILD)
            try:
                input("Press Enter to go on, or Ctrl+C to stop. ")
            except (KeyboardInterrupt, EOFError):
                sys.exit("\nStopped. Nothing was downloaded.")
        os.makedirs(BUILD, exist_ok=True)
        for name, url, expected in DOWNLOADS:
            download(name, url, expected)
        compile_all(get_zig())
        write(os.path.join(BUILD, "built.txt"),
              recipe() + "\n" + sha256(PROGRAM) + "\n")

    if build_only:
        print("%s\nSHA-256 %s" % (PROGRAM, sha256(PROGRAM)))
        return 0
    sys.stdout.flush()
    return subprocess.run([PROGRAM] + args).returncode


if __name__ == "__main__":
    sys.exit(main())

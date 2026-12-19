#!/usr/bin/env bash
# Build DoomPSP. Run inside WSL, or via build.ps1 from Windows.
#   ./build.sh          -> EBOOT.PBP and dist/PSP/GAME/BUTTERDOOM/EBOOT.PBP
#   ./build.sh clean
set -e
export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$HOME/.local/bin:$PSPDEV/bin:$PATH"
# make and libmpc3 were unpacked to ~/.local without sudo.
export LD_LIBRARY_PATH="$HOME/.local/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
cd "$(dirname "$0")"
if [ $# -eq 0 ]; then
    make -j"$(nproc)" && make dist
else
    make "$@"
fi

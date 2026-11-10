#!/bin/sh
# Writes the EBOOT's DATA.PSAR (psp_art.h): a text header listing the named
# PNGs from <art dir> with their sizes, then the PNG files back to back.
# Pictures missing from <art dir> are left out.
#   gen_art.sh <art dir> <out> <name>...
set -e
dir=$1
out=$2
shift 2

tmp="$out.tmp"

echo BUTTERART > "$tmp"
for n in "$@"; do
    if [ -f "$dir/$n.png" ]; then
        echo "$n $(wc -c < "$dir/$n.png" | tr -d ' ')" >> "$tmp"
    fi
done
echo END >> "$tmp"
for n in "$@"; do
    if [ -f "$dir/$n.png" ]; then
        cat "$dir/$n.png" >> "$tmp"
    fi
done

mv "$tmp" "$out"

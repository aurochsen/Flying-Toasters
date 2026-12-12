#!/bin/sh
# Build FlyingToasters.scr with the mingw-w64 cross compiler.
set -e
cd "$(dirname "$0")"
python3 make_sprites.py
x86_64-w64-mingw32-gcc -O2 -Wall -mwindows -static -o FlyingToasters.scr main.c -lgdi32 -luser32 -lwinmm -lcomctl32 -ladvapi32
x86_64-w64-mingw32-strip FlyingToasters.scr
if command -v makensis >/dev/null 2>&1; then makensis -V1 installer.nsi; fi

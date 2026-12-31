#!/bin/sh
# Builds the demo. usage: build.sh pc|arm
cd "$(dirname "$0")"
sh build_core.sh $1 || exit 1
ZIG=${ZIG:-$([ -x .tools/Scripts/python ] && echo ".tools/Scripts/python -m ziglang" || echo zig)}
Z="$ZIG c++"
F="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-sanitize=all -include miyoo/roster.h -Iupstream/src -Imiyoo"
S="miyoo/main.cpp miyoo/render.cpp miyoo/menus.cpp miyoo/audio.cpp miyoo/gfx.cpp"
mkdir -p dist/v2
if [ "$1" = arm ]; then
  $Z -target arm-linux-musleabihf -mcpu=cortex_a7 $F -static -s $S miyoo/plat_miyoo.cpp build/obj_arm/*.o -o dist/v2/pokesurvivor
  $ZIG cc -target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7 -O2 -s -fno-sanitize=all miyoo/snd_helper.c -o dist/v2/snd_helper
else
  $Z -target x86_64-windows-gnu $F $S miyoo/plat_win.cpp build/obj_pc/*.o -lgdi32 -luser32 -lwinmm -o dist/v2/pokesurvivor_pc.exe
fi

#!/bin/sh
# Builds the demo. usage: build.sh pc|arm
cd "$(dirname "$0")"
sh build_core.sh $1 || exit 1
Z=".tools/Scripts/python -m ziglang c++"
F="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-sanitize=all -include miyoo/roster.h -Iupstream/src -Imiyoo"
S="miyoo/main.cpp miyoo/render.cpp miyoo/menus.cpp miyoo/audio.cpp miyoo/gfx.cpp"
# monocypher.c is plain C
M=monocypher; [ "$1" = arm ] && MT="-target arm-linux-musleabihf -mcpu=cortex_a7" || MT="-target x86_64-windows-gnu"
[ -f build/obj_$1/$M.o ] || .tools/Scripts/python -m ziglang cc $MT -O2 -fno-sanitize=all -Iupstream/src -c upstream/src/core/$M.c -o build/obj_$1/$M.o
[ -f build/obj_$1/stb_vorbis.o ] || .tools/Scripts/python -m ziglang cc $MT -O2 -fno-sanitize=all -c miyoo/stb_vorbis.c -o build/obj_$1/stb_vorbis.o
mkdir -p dist/v2
if [ "$1" = arm ]; then
  $Z -target arm-linux-musleabihf -mcpu=cortex_a7 $F -static -s $S miyoo/plat_miyoo.cpp build/obj_arm/*.o -o dist/v2/pokesurvivor
  .tools/Scripts/python -m ziglang cc -target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7 -O2 -s -fno-sanitize=all miyoo/snd_helper.c -o dist/v2/snd_helper
else
  $Z -target x86_64-windows-gnu $F $S miyoo/plat_win.cpp build/obj_pc/*.o -lgdi32 -luser32 -lwinmm -o dist/v2/pokesurvivor_pc.exe
fi

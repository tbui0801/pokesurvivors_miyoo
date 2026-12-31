#!/bin/sh
# Builds the version with the 3DS screens. usage: build3.sh pc|arm  -> dist/v3
cd "$(dirname "$0")"
ZIG=${ZIG:-$([ -x .tools/Scripts/python ] && echo ".tools/Scripts/python -m ziglang" || echo zig)}; export ZIG   # Windows: in .tools; else the zig on the path
$(command -v python3 || echo python) miyoo/ui3ds/port.py || exit 1
sh build_core.sh $1 || exit 1
if [ "$1" = arm ]; then T="-target arm-linux-musleabihf -mcpu=cortex_a7"; else T="-target x86_64-windows-gnu"; fi
O=build/obj3_$1; mkdir -p $O dist/v3
F="-std=c++17 -O2 -fno-exceptions -fno-rtti -fno-sanitize=all -w -include miyoo/roster.h -Imiyoo/shim -Ibuild/ui3ds -Iupstream/src -Imiyoo -Imiyoo/ui3ds"
export T O F
U=build/ui3ds/platform/3ds
P=plat_win; [ "$1" = arm ] && P=plat_miyoo
rm -f $O/failed
for f in $U/app.cpp $U/app_shop.cpp $U/app_ficha.cpp $U/app_gift.cpp $U/app_news.cpp $U/render.cpp $U/minimap.cpp $U/gfx.cpp $U/hw3ds.cpp $U/saver3ds.cpp \
         miyoo/shim/sw2d.cpp miyoo/ui3ds/stubs.cpp miyoo/ui3ds/hud.cpp miyoo/ui3ds/main.cpp miyoo/audio.cpp miyoo/$P.cpp; do
  o=$O/$(basename $f .cpp).o
  [ -f $o ] && [ -z "$(find $f miyoo/*.h miyoo/shim/*.h miyoo/ui3ds/*.h $U/*.h -newer $o)" ] || echo $f
done | xargs -P 5 -I{} sh -c '$ZIG c++ $T $F -c $1 -o $O/$(basename $1 .cpp).o || touch $O/failed' _ {}
[ -f $O/failed ] && exit 1
if [ "$1" = arm ]; then
  $ZIG c++ $T -static -s $O/*.o build/obj_arm/*.o -o dist/v3/pokesurvivor && $ZIG cc -target arm-linux-gnueabihf.2.28 -mcpu=cortex_a7 -O2 -s -fno-sanitize=all miyoo/snd_helper.c -o dist/v3/snd_helper
else
  $ZIG c++ $T $O/*.o build/obj_pc/*.o -Wl,--no-dynamicbase -lgdi32 -luser32 -lwinmm -o dist/v3/pokesurvivor_pc.exe
fi

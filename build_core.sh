#!/bin/sh
# Compiles the game core. usage: build_core.sh pc|arm
cd "$(dirname "$0")"
ZIG=${ZIG:-$([ -x .tools/Scripts/python ] && echo ".tools/Scripts/python -m ziglang" || echo zig)}   # Windows: in .tools; else the zig on the path
Z="$ZIG c++"
if [ "$1" = arm ]; then T="-target arm-linux-musleabihf -mcpu=cortex_a7"; else T="-target x86_64-windows-gnu"; fi
O=build/obj_$1; mkdir -p $O
export Z T O
for f in upstream/src/core/*.cpp upstream/src/gen/gamedata.cpp; do
  case $f in *relay_client*|*/delta.cpp|*cloudsync*|*/update.cpp) continue;; esac
  o=$O/$(basename $f .cpp).o
  [ $o -nt $f ] && [ $o -nt miyoo/roster.h ] || echo $f
done | xargs -P 6 -I{} sh -c 'o=$O/$(basename $1 .cpp).o; $Z $T -std=c++17 -O2 -fno-exceptions -fno-rtti -fno-sanitize=all -w -include miyoo/roster.h -Iupstream/src -Imiyoo -c $1 -o $o || echo FAIL $1' _ {}
# plain C libraries
for f in upstream/src/core/monocypher.c miyoo/stb_vorbis.c; do
  o=$O/$(basename $f .c).o
  [ -f $o ] || $ZIG cc $T -O2 -fno-sanitize=all -Iupstream/src -c $f -o $o || exit 1
done

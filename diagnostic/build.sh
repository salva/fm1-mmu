#!/bin/sh
set -eu
cd "$(dirname "$0")"
base=/home/salva/g/ml/tmp/g1-mm7I4yrQ
sdk=${JIELI_SDK:-${AC79_SDK:-$base/sdk}}
tc=${JIELI_TOOLCHAIN:-$base/jieli-linux-toolchains-20260730.1}
bsp=${FM1_BSP:-../../h1/base/bsp}
case "$*" in
    '') variant=base; hmem=0 ;;
    --hmem) variant=hmem; hmem=1 ;;
    *) echo "usage: sh build.sh [--hmem]" >&2; exit 2 ;;
esac
out=build/$variant
mkdir -p "$out"
export TMPDIR="$PWD/$out"
cc=$tc/pi32v2/bin/clang
"$cc" -target pi32v2 -c "$bsp/chip/crt0.S" -o "$out/crt0.o"
"$cc" -target pi32v2 -Os -fno-builtin -Wall -Wno-unused-function \
    -I"$bsp/chip" -I"$bsp/boards/fm1" -I"$sdk/include_lib/driver/cpu/wl82/asm" \
    -DREAD_HMEM=$hmem -c snapshot.c -o "$out/snapshot.o"
"$tc/pi32v2/bin/ld" -T "$bsp/examples/hwtest/app.ld" \
    "$out/crt0.o" "$out/snapshot.o" -o "$out/app.elf"
"$tc/common/bin/objdump" -h -t "$out/app.elf" > "$out/layout.txt"
# The raw image needs only XIP text (including rodata). Fail on RAM payloads.
awk '
    $NF == "_start" && $1 == "02000120" { entry = 1 }
    $2 == ".text" && $4 == "0000000002000120" { xip = 1 }
    $2 != ".text" && $NF == "DATA" && $3 != "00000000" { extra = 1 }
    END { if (!entry || !xip || extra) { print "Unexpected image layout"; exit 1 } }
' "$out/layout.txt"
"$tc/common/bin/objcopy" -O binary -j .text "$out/app.elf" "$out/app.bin"
wc -c "$out/app.bin"

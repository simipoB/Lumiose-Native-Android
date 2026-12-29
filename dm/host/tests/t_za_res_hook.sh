#!/bin/bash
# t_za_res_hook.sh <ndk> <qemu-aarch64> <Legends: Z-A's main.patched.bin>; run from dm/host/tests
set -e; O=$(mktemp -d); trap 'rm -r $O' EXIT; printf '#include <stdio.h>\n#include <stdint.h>\n#define LOG(...) (printf(__VA_ARGS__), puts(""))\n' > $O/log.h
for f in wraps arc_look; do sed 's/^#include "dm.h"/#include "log.h"/' ../$f.c > $O/$f.c; done
$1/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android31-clang -static -O2 -Wall -I$O -I.. -o $O/t t_za_res_hook.c $O/wraps.c -fno-builtin -fno-stack-protector ../dt.c ../dt_asm.S ../za_res.c ../za_look.c $O/arc_look.c -lm
timeout 60 $2 $O/t $3

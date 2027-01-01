#!/bin/bash
# t_res_up.c on lavapipe.   GAME=<title id> bash t_res_up.sh    (after the PC renderer of that game was built in dm/pc: make GAME=<title id> native gr)
#   Twice: as it is, and with DM_NR_RES_UP=0, where the test wants to see the fault; once more with the memory's limit where this tree has it
set -u; cd "$(dirname "$0")/../../pc" || exit 1; GAME=${GAME:-$(ls -d out/pc-*/grobj 2>/dev/null | head -1 | sed 's|out/pc-\(.*\)/grobj|\1|')}; O=out/pc-$GAME; W=$(mktemp -d)
[ -d "$O/grobj" ] || { echo "no PC renderer: make GAME=... native gr in dm/pc first"; exit 1; }
export VK_ICD_FILENAMES=${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}
GD=$(python3 ../games/game.py dirs $GAME | tr ' ' '\n' | sed 's/^/-I/' | tr '\n' ' '); M=; grep -q "^float nr_res_mem" ../gfx/native/nr_tex.c && M=-DRES_MEM
gcc -O1 -g -fPIC -w ${SAN:-} $M -include compat/pc_compat.h -Icompat -Iout/vkinc -I../gfx/nvn -I../gfx/nvn/include -I$O/gen $GD -I../gfx/native -I../gfx/golden ../gfx/tests/t_res_up.c -o "$W/t" \
    $O/grobj/*.o $(ls $O/nobj/*.o | grep -v 'nr_shim\|nr_tex.o') $(ls $O/obj/*.o | grep -v 'golden\|_frames\|nvn_vk.o') -lz -lm -ldl -lpthread -lstdc++ -Wl,-z,muldefs || exit 1
rc=0
run() { timeout ${T:-80} "$W/t" "$@" 2> "$W/log" || rc=1; grep -h "back up\|RED\|Sanitizer\|VUID" "$W/log" | sort | uniq -c | cut -c1-260 | head -${LOG:-6}; }
run; DM_NR_RES_UP=0 run; [ -n "$M" ] && run mem
[ -n "${KEEPLOG:-}" ] && cp "$W/log" "$KEEPLOG"; rm -rf "$W"; [ $rc = 0 ] && echo "ALL RIGHT" || echo "FAILED"; exit $rc

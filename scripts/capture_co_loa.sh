#!/usr/bin/env bash
# Fixed-camera diagnostic captures of Thành Cổ Loa (CO_LOA).
set -euo pipefail
out=${1:-/tmp/co-loa}
mkdir -p "$out"
shift || true
filter="$*"
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=3
shot() {
    local name=$1 eye=$2 target=$3 log="$out/$1.log"
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    echo "$name"
    ./build/wuxing --map CO_LOA --render-vfx 999 --warmup 30 --size 1280,720 \
        --origin "$target" --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "CAPTURE: map=CO_LOA " "$log"
    test -s "$out/$name.png"
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then
        echo "SHADER/RUNTIME WARNINGS in $name" >&2
    fi
}
shot overview     "240,185,295"    "0,4,10"
shot spawn_wharf  "48,14,248"      "14,5,176"
shot rampart_wall "36,15,152"      "-2,6,112"
shot gieng_ngoc   "18,12,26"       "0,5,-10"
shot den_thuong   "24,14,-2"       "4,6,-24"
shot foundry      "-62,11,76"      "-84,4,60"
shot mechanism    "-74,10,-8"      "-94,4,-22"
shot mach_trang   "136,11,158"     "146,4,132"
shot dam_ca       "216,18,38"      "156,5,6"

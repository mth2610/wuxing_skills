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
# Approach, craft road and casting court at walking height, then two object studies.
shot landing      "2,4.05,219"      "-12,5.1,211"
shot outer_gate   "2,4.05,210"      "2,6,178"
shot middle_gate  "1.6,4.05,144"    "0,6,113"
shot craft_road   "0,4.05,75"       "-27,4.8,62"
shot ma_tre       "-21,4.05,76"     "-26,5.5,58.5"
shot drum         "-27.80,5.22,63.99" "-27.96,3.65,63.10"
shot drum_side    "-26.24,3.67,63.46" "-28,3.46,62.99"
shot inner_gate   "0,4.05,60"       "0,5,36"
shot inner_cast   "-13,4.05,7"      "-30,4.25,5"
shot court_drum   "-4.9,4.05,23.4"  "-6.5,3.46,21"
shot paddy        "-184,4.05,218"   "-220,3.1,192"
shot farm_tools   "-23.4,4.44,63.98" "-23.4,3.22,62.5"
shot west_lane    "-67,4.05,65"      "-77,3.8,54"

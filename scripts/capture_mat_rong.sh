#!/usr/bin/env bash
# High, fixed camera photographs along the SW to NE passage and story route.
set -euo pipefail
out=${1:-/tmp/mat-rong}
mkdir -p "$out"
shift || true
filter="$*"
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=3 WUXING_BAI_DAU_PHASE=1
shot() {
    local name=$1 map=$2 eye=$3 target=$4 log="$out/$1.log"
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    echo "$name"
    ./build/wuxing --map "$map" --render-vfx 999 --warmup 40 --size 1280,720 \
        --origin "$target" --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "CAPTURE: map=$map " "$log"
    grep -q "CAPTURE: eye=.* shadow=1 output=" "$log"
    grep -q 'simulation_frame=40' "$log"
    grep -q 'render=1280x720 quality=3' "$log"
    test -s "$out/$name.png"
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then return 1; fi
}
shot mouth NUI_MAT_RONG -18,24,18 -10,26,10
shot inscription NUI_MAT_RONG -5.8,23.5,6.58 -7.62,23.36,4.76
shot passage NUI_MAT_RONG -7,23.7,7 1,24.8,-1
shot eye NUI_MAT_RONG 4.8,23.7,-4.8 12,24,-12
shot river NUI_MAT_RONG 12,24,-12 52,13,-50
shot stairs NUI_MAT_RONG -34,15,34 -20,23,20
shot ridge NUI_MAT_RONG 47,39,-47 0,26,0
shot story LAM_KINH -20,45,-165 -20,44,-178
shot hollow LAM_KINH -23.5,44.4,-195 -20,45,-184
shot shelter LAM_KINH -20,45.2,-211 -20,45.3,-222

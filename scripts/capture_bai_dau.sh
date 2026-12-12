#!/usr/bin/env bash
# Fixed morning references, other story phases, and an unsaved gameplay replay.
set -euo pipefail
out=${1:-/tmp/bai_dau}
mkdir -p "$out"
shift || true
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=3
capture() {
    local name=$1 phase=$2 eye=$3 target=$4 size=${5:-1280,720} debug=${6:-0}
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    printf 'Capturing %s\n' "$name"
    local log="$out/$name.log"
    # 999 is the background plate sentinel used by render_vfx_matrix.sh.
    WUXING_BAI_DAU_PHASE="$phase" WUXING_BAI_DAU_DEBUG="$debug" ./build/wuxing \
       --map LAM_KINH --render-vfx 999 --warmup 40 --size "$size" --origin "$target" \
       --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "LAM_KINH_CAPTURE: phase=$phase" "$log"
    grep -q "CAPTURE: visible=0 render=${size/,/x} quality=3" "$log"
    grep -q 'shadow=1 output=' "$log"
    grep -q 'simulation_frame=40' "$log"
    if [[ "$name" == fallback ]]; then
        grep -q 'regional elevation unavailable' "$log"
    elif grep -q 'regional elevation unavailable' "$log"; then
        echo "Expected regional terrain for $name" >&2
        return 1
    fi
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then return 1; fi
}
filter="$*"
capture dinh 1 31,7,-5 17,2,-18
capture road 1 78,6,61 94,1,60
capture river 1 -52,4,-17 -69,1,-29
capture hill 1 -43,17,-74 7,2,-16
capture stream 1 -19,5,-41 -29,0.6,-47
capture workshop 1 0,3,-27 -7,1.7,-37
capture rice 1 68,3,16 93,1,5
capture cake 1 45,3,26 54,1.8,19
capture home 1 14,3,44 20,1.5,36
capture dinh360 1 31,7,-5 17,2,-18 640,360
WUXING_BAI_DAU_NO_DEM=1 capture fallback 1 31,7,-5 17,2,-18
capture dawn 0 31,7,-5 17,2,-18
capture noon 2 0,3,-27 -7,1.7,-37
capture afternoon 3 -19,5,-41 -29,0.6,-47
capture dusk 4 -52,4,-17 -69,1,-29
WUXING_BAI_DAU_INTERIOR=1 capture night 5 0,3,-27 -7,1.7,-37
capture midnight 6 17.8,2,26 2,2,-18.8
capture shadow 1 31,7,-5 17,2,-18 1280,720 9
capture clouds 1 31,7,-5 17,2,-18 1280,720 7
capture light 1 31,7,-5 17,2,-18 1280,720 3
capture light360 1 31,7,-5 17,2,-18 640,360 3
if [[ -z "$filter" || " $filter " == *" replay "* ]]; then
    WUXING_NET_DEBUG_POS=1 ./build/wuxing --bai-dau --benchmark-visible --benchmark-replay --size 1280,720 \
      --explore-frames 480 --out "$out/replay.png" >"$out/replay.log" 2>&1
    grep 'GAMEPLAY_BENCHMARK: .*map=LAM_KINH' "$out/replay.log"
    grep -F '[DBG frame]' "$out/replay.log"
    python3 scripts/summarize_frame_profile.py --metric delivered "$out/replay.log"
fi
if [[ " $filter " == *" benchmark "* ]]; then
    for i in 1 2 3; do
        ./build/wuxing --map LAM_KINH --render-vfx 999 --benchmark-visible \
          --benchmark-seconds 60 --profile-start-frame 90 --size 1280,720 \
          --origin 17,2,-18 --eye 31,7,-5 --target 17,2,-18 \
          --out "$out/courtyard$i.png" >"$out/courtyard$i.log" 2>&1
        grep -q "CAPTURE: visible=1 render=1280x720 quality=3" "$out/courtyard$i.log"
    done
    python3 scripts/summarize_frame_profile.py --metric delivered "$out"/courtyard[123].log
fi
if [[ " $filter " == *" walkthrough "* ]]; then
    # The verifier simulates multiple story ticks per rendered frame. Apply
    # each requested phase immediately and keep all checkpoint writes local.
    WUXING_BAI_DAU_PHASE=1 ./build/wuxing --bai-dau-verify "$out/episode" --size 1280,720 >"$out/episode.log" 2>&1
fi
if [[ " $filter " == *" controls "* ]]; then
    for map in PHU_QUOC SONG_QUAO MAU_SON LY_SON NINH_THUAN; do
        printf 'Control %s\n' "$map"
        WUXING_MAP_SCALE=moba ./build/wuxing --map "$map" --render-vfx 999 \
          --warmup 40 --size 640,360 --origin 6,0,4.4 --eye 11,3,10 --target 6,1,4.4 \
          --out "$out/$map.png" >"$out/$map.log" 2>&1
        grep -q "CAPTURE: map=$map " "$out/$map.log"
        if grep -E '^ERROR:|^WARNING: SHADER:' "$out/$map.log"; then exit 1; fi
    done
fi

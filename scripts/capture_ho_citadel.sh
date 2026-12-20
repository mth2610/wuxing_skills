#!/usr/bin/env bash
# Fixed-camera diagnostic captures of Thành nhà Hồ (HO_CITADEL).
set -euo pipefail
out=${1:-/tmp/ho-citadel}
mkdir -p "$out"
shift || true
filter="$*"
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=3
shot() {
    local name=$1 eye=$2 target=$3 log="$out/$1.log"
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    echo "$name"
    ./build/wuxing --map HO_CITADEL --render-vfx 999 --warmup 30 --size 1280,720 \
        --origin "$target" --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "CAPTURE: map=HO_CITADEL " "$log"
    test -s "$out/$name.png"
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then
        echo "SHADER/RUNTIME WARNINGS in $name" >&2
    fi
}
shot overview     "-260,155,280"  "0,8,20"
shot south_gate   "-8,12,158"     "0,7,110"
shot dragon_stair "16,10,32"      "0,5,0"
shot an_ton       "-134,14,34"    "-162,5,4"
shot binh_khuong  "138,10,34"     "160,5,16"
shot nam_giao     "54,18,214"     "14,4,182"
shot east_gate    "146,12,8"      "110,6,0"
shot story_vault  "-152,12,-104"  "-172,6,-128"

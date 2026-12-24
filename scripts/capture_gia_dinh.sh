#!/usr/bin/env bash
# Fixed-camera diagnostic captures of Thành Gia Định (GIA_DINH).
set -euo pipefail
out=${1:-/tmp/gia-dinh}
mkdir -p "$out"
shift || true
filter="$*"
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=3
shot() {
    local name=$1 eye=$2 target=$3 log="$out/$1.log"
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    echo "$name"
    ./build/wuxing --map GIA_DINH --render-vfx 999 --warmup 30 --size 1280,720 \
        --origin "$target" --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "CAPTURE: map=GIA_DINH " "$log"
    test -s "$out/$name.png"
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then
        echo "SHADER/RUNTIME WARNINGS in $name" >&2
    fi
}
shot overview     "-210,130,230"  "20,6,20"
shot south_gate   "-8,10,126"     "0,6,78"
shot bat_quai     "30,18,36"      "0,5,-8"
shot ben_nghe     "6,14,186"      "36,4,142"
shot ba_son       "218,16,-84"    "158,4,-56"
shot dinh_lang    "196,14,22"     "146,5,54"
shot water_shrine "182,11,94"     "148,5,80"
shot gate_walk    "-2,4.55,115"   "0,7,76"
shot rampart      "23,4.5,106"    "0,5,80"
shot market_walk  "13,4.48,139"   "37,5,133"
shot quay         "5,5,161"       "36,3.2,159"
shot courtyard    "-4,4.5,28"     "1,5,-9"
shot east_road    "110,4.5,1"     "151,4.4,0"

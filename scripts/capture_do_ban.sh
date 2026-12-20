#!/usr/bin/env bash
# Fixed-camera diagnostic captures of Thành Đồ Bàn (DO_BAN).
set -euo pipefail
out=${1:-/tmp/do-ban}
mkdir -p "$out"
shift || true
filter="$*"
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=3
shot() {
    local name=$1 eye=$2 target=$3 log="$out/$1.log"
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    echo "$name"
    ./build/wuxing --map DO_BAN --render-vfx 999 --warmup 30 --size 1280,720 \
        --origin "$target" --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "CAPTURE: map=DO_BAN " "$log"
    test -s "$out/$name.png"
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then
        echo "SHADER/RUNTIME WARNINGS in $name" >&2
    fi
}
shot overview         "-240,145,270"    "0,8,0"
shot canh_tien        "28,16,24"        "0,12,0"
shot canh_tien_east   "24,13,20"        "0,11,-2"
shot south_gate       "-4,10,126"       "0,6,84"
shot ho_ban_nguyet    "16,12,72"        "0,5,52"
shot weaving          "46,10,44"        "58,5,24"
shot go_sanh          "-132,12,150"     "-148,4,128"
shot shadowless_tower "-136,14,-90"     "-158,10,-112"

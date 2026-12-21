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
shot ho_ban_nguyet    "5,10,67"         "13,3.6,53"
shot weaving          "54,8,36"         "56,4.3,25"
shot go_sanh          "-132,12,150"     "-148,4,128"
shot shadowless_tower "-136,14,-90"     "-158,10,-112"
# Sightlines and footing along the river, gates, bathing court and workshops.
shot river_axis       "0,4.85,269"      "0,5,199"
shot outer_south      "0,4.85,221"      "0,5,189"
shot elephants        "0,4.85,132"      "0,6.9,86"
shot bath_pair        "0,28,77"         "0,3.1,55"
shot bath_steps       "10,5.4,60"       "12,2.65,52"
shot east_approach    "48,4.85,0"       "0,9,0"
shot tower_door       "23,6.25,0"       "0,12,0"
shot stone_vine       "10,8,8"          "4,10,3.6"
shot craft_lane       "-78,4.85,134"    "-149,5,130"
shot kiln_fire        "-151,4.85,113"   "-155,4.5,119"
shot kiln_back        "-153,5.4,141"    "-155,4.6,130"
shot ceramics         "-146,4.85,133"   "-146,4.35,130"
shot loom             "53,4.85,31"      "51,4.25,27.5"
shot west_bridge      "-80,4.85,0.72"   "-120,5,0.72"
shot kiln_side        "-146,6.4,121"    "-155,4.2,124"
shot guardian         "-6,5.2,115"      "-11.7,5.05,111"
shot tan_khai         "72,4.85,224"      "72,5.5,190"
shot court_gate       "0,4.85,80"        "0,7,44"

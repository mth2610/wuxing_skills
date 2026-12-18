#!/usr/bin/env bash
# Fixed morning references, other story phases, and an unsaved gameplay replay.
set -euo pipefail
out=${1:-/tmp/bai_dau}
mkdir -p "$out"
shift || true
export WUXING_TUNING=none WUXING_MAP_SCALE=open_world
export WUXING_GFX_QUALITY=${WUXING_BAI_DAU_QUALITY:-3}
case "$WUXING_GFX_QUALITY" in
    3) static_size=2048 ;;
    4) static_size=4096 ;;
    *) echo "WUXING_BAI_DAU_QUALITY must be 3 (High) or 4 (Ultra)" >&2; exit 2 ;;
esac
capture() {
    local name=$1 phase=$2 eye=$3 target=$4 size=${5:-1280,720} debug=${6:-0}
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    printf 'Capturing %s\n' "$name"
    local zone log="$out/$name.log"
    # 999 is the background plate sentinel used by render_vfx_matrix.sh.
    WUXING_BAI_DAU_PHASE="$phase" WUXING_BAI_DAU_DEBUG="$debug" ./build/wuxing \
       --map LAM_KINH --render-vfx 999 --warmup 40 --size "$size" --origin "$target" \
       --eye "$eye" --target "$target" --out "$out/$name.png" >"$log" 2>&1
    grep -q "LAM_KINH_CAPTURE: phase=$phase" "$log"
    grep -q "CAPTURE: visible=0 render=${size/,/x} quality=$WUXING_GFX_QUALITY" "$log"
    grep -q 'shadow=1 output=' "$log"
    if [[ -z "${WUXING_SHADOW_RES:-}" ]]; then
        grep -q 'ENV_SHADOW: ready, 2048x2048 capture target' "$log"
    fi
    if [[ -z "${WUXING_SHADOW_STATIC_RES:-}" ]]; then
        grep -q "ENV_SHADOW: static cache captured .* (${static_size}x${static_size})" "$log"
    fi
    if [[ "${WUXING_GTAO:-1}" != 0 ]]; then
        grep -Eq 'GTAO: [0-9]+x[0-9]+ linear depth grid' "$log"
    fi
    grep -q 'simulation_frame=40' "$log"
    case "$name" in
        road_exit|road_bend|road_hill) zone=dau_lang ;;
        road_bamboo|road_farms) zone=xom_tre ;;
        road_grove) zone=rung_truc ;;
        road_bank) zone=ben_song ;;
        road_rise) zone=xom_go ;;
        road_gate) zone=cua_rung ;;
        tea_post) zone=quan_tra ;;
        wayside) zone=dinh_nghi ;;
        market_post) zone=cho_duong ;;
        wood_bridge|white_bridge|ngo_mon|palace|thai_mieu|royal_plan|palace_steps|gate_dusk) zone=thanh_lam_kinh ;;
        dragon_cave|dragon_shrine) zone=hang_mat_rong ;;
        *) zone= ;;
    esac
    if [[ -n "$zone" ]]; then
        grep -Fq "WORLD_STREAM: LOAD zone=$zone " "$log"
        grep -Eq 'NATURE_STATS: visible=[1-9]' "$log"
    fi
    if [[ "$name" == road_* ]]; then
        grep -Eq 'LAM_KINH_WOODLAND: roadside=[1-9]' "$log"
        grep -Eq 'LAM_KINH_VERGE: shrubs=[1-9][0-9]* rocks=[1-9]' "$log"
    fi
    case "$name" in
        banyan*|bark*|branch*|bamboo|forest|leaves|river_banyan|guava)
            grep -Fq '[assets/textures/tree_bark_material.png] File loaded successfully' "$log" ;;
    esac
    if [[ "$name" == fallback ]]; then
        grep -q 'regional elevation unavailable' "$log"
    elif grep -q 'regional elevation unavailable' "$log"; then
        echo "Expected regional terrain for $name" >&2
        return 1
    fi
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then return 1; fi
}
filter="$*"
if [[ " $filter " == *" approach "* ]]; then
    filter="$filter road_exit road_bend road_hill road_bamboo road_farms road_grove road_bank road_rise road_gate"
fi
if [[ -n "$filter" ]]; then
    capture road_exit 1 160,6,60 175,3,60
    capture road_bend 1 375,5,75 391,2,91
    capture road_hill 1 519,10,181 536,8,180
    capture road_bamboo 1 865,2,180 882,-1,180
    capture road_farms 1 1140,4,120 1156,2,120
    capture road_grove 1 1640,2,90 1656,0,90
    capture road_bank 1 1930,1,88 1946,-2,92
    capture road_rise 1 2315,5,120 2331,3,120
    capture road_gate 1 2670,15,180 2686,13,180
fi
if [[ " $filter " == *" lam_kinh "* ]]; then
    filter="$filter dragon_cave dragon_shrine tea_post wayside market_post wood_bridge white_bridge ngo_mon palace thai_mieu"
fi
if [[ -n "$filter" ]]; then
    capture dragon_cave 1 -20,45,-165 -20,44,-178
    capture dragon_shrine 1 -25,47,-211 -20,45,-222
    capture tea_post 1 707,5,184 720,2,170
    capture wayside 1 1336,6,115 1320,2,130
    capture market_post 1 2486,17,188 2500,13,170
    capture wood_bridge 1 2824,20,244 2835,16,250
    capture white_bridge 1 2950,18,240 2970,15,225
    capture ngo_mon 1 2970,15,206 2970,16,186
    capture palace 1 2983,21,174 2970,17,127
    # The north roof now occupies the previous shrine camera at z=80.
    capture thai_mieu 3 2962,20,69 2970,17,46
    capture royal_plan 1 2970,222,151 2970,13,116
    capture palace_steps 1 2963,15,139 2970,17,119
    capture gate_dusk 4 2982,16,204 2970,16,186
fi
if [[ " $filter " == *" terrain "* ]]; then
    filter="$filter trail ford rice road river stream workshop hill dusk meadows"
fi
capture trail 1 84,2.6,60 89,0.55,60
capture ford 1 -24,2.6,-44 -28,0.45,-47
capture gravel 1 -25,1.24,-45 -26.4,0.12,-46.5
capture litter 1 -22.8,1.55,-41 -24.6,0.42,-42.5
capture dinh 1 31,7,-5 17,2,-18
if [[ " $filter " == *" trees "* ]]; then
    filter="$filter banyan bark branches bamboo forest leaves banyan_far banyan_lod river_banyan guava"
fi
if [[ " $filter " == *" tree_materials "* ]]; then
    filter="$filter branches branch_normals branch_roughness bamboo forest"
fi
if [[ " $filter " == *" bark_styles "* ]]; then
    bark_id=0
    for style in furrowed plated peeling banded mossy; do
        bark_id=$((bark_id + 1))
        filter="$filter bark_$style"
        WUXING_BAI_DAU_BARK=$bark_id capture "bark_$style" 1 4,1.65,-15.8 2,1.8,-18.8
        grep -q "LANDMARK_TREE: seed=831 lod=0 .* indexed=1 bark=$bark_id$" "$out/bark_$style.log"
    done
fi
if [[ -n "$filter" ]]; then
    capture banyan 1 9,4,-6 2,4,-18.8
    capture bark 1 4,1.65,-15.8 2,1.8,-18.8
    capture branches 1 4.5,3.8,-15.5 2,3.7,-18.8
    capture branch_normals 1 4.5,3.8,-15.5 2,3.7,-18.8 1280,720 2
    capture branch_roughness 1 4.5,3.8,-15.5 2,3.7,-18.8 1280,720 11
    capture bamboo 1 8,2.2,42 6,2.8,39
    capture forest 1 1,3,62 -2,3,59
    capture leaves 1 7,6,-13.7 5,5.9,-16
    capture banyan_far 1 12,11,12 2,4,-18.8
    capture banyan_lod 1 22,19,38 2,4,-18.8
    capture river_banyan 3 -53,3,-29 -60.6,3,-35.3
    capture guava 1 -45,15.3,-71 -52.14,15.1,-75
fi
capture road 1 78,6,61 94,1,60
capture river 1 -52,4,-17 -69,1,-29
capture hill 1 -43,17,-74 7,2,-16
capture stream 1 -19,5,-41 -29,0.6,-47
capture field 1 -4,2.3,48 -14,0.45,49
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
if [[ " $filter " == *" tree_benchmark "* ]]; then
    for i in 1 2 3; do
        log="$out/banyan$i.log"
        WUXING_BAI_DAU_PHASE=1 ./build/wuxing --map LAM_KINH --render-vfx 999 --benchmark-visible \
          --benchmark-seconds "${WUXING_TREE_SECONDS:-25}" --profile-start-frame 90 --size 1280,720 \
          --origin 2,4,-18.8 --eye 9,4,-6 --target 2,4,-18.8 \
          --out "$out/banyan$i.png" >"$log" 2>&1
        grep -q "CAPTURE: visible=1 render=1280x720 quality=$WUXING_GFX_QUALITY" "$log"
        grep -q 'LAM_KINH_CAPTURE: phase=1' "$log"
        grep -q 'CAPTURE: eye=9.000,4.000,-6.000 target=2.000,4.000,-18.800 shadow=1' "$log"
        grep -m1 'NATURE_STATS: visible=[1-9]' "$log"
    done
    python3 scripts/summarize_frame_profile.py --metric delivered "$out"/banyan[123].log
fi
if [[ " $filter " == *" benchmark "* ]]; then
    for i in 1 2 3; do
        ./build/wuxing --map LAM_KINH --render-vfx 999 --benchmark-visible \
          --benchmark-seconds 60 --profile-start-frame 90 --size 1280,720 \
          --origin 17,2,-18 --eye 31,7,-5 --target 17,2,-18 \
          --out "$out/courtyard$i.png" >"$out/courtyard$i.log" 2>&1
        grep -q "CAPTURE: visible=1 render=1280x720 quality=$WUXING_GFX_QUALITY" "$out/courtyard$i.log"
    done
    python3 scripts/summarize_frame_profile.py --metric delivered "$out"/courtyard[123].log
fi
if [[ " $filter " == *" field_benchmark "* ]]; then
    # Alternate the order to expose clock drift. Keep the window visible.
    logs=()
    for mode in baseline dense full full dense baseline; do
        name="field_${mode}_${#logs[@]}"
        log="$out/$name.log"
        WUXING_BAI_DAU_MEADOW="$mode" WUXING_BAI_DAU_PHASE=1 ./build/wuxing \
            --map LAM_KINH --render-vfx 999 --benchmark-visible \
            --benchmark-seconds "${WUXING_FIELD_SECONDS:-20}" --profile-start-frame 90 --size 1280,720 \
            --origin -14,0.45,49 --eye -4,2.3,48 --target -14,0.45,49 \
            --out "$out/$name.png" >"$log" 2>&1
        grep -q "CAPTURE: visible=1 render=1280x720 quality=$WUXING_GFX_QUALITY" "$log"
        grep -q 'LAM_KINH_CAPTURE: phase=1' "$log"
        grep -q 'CAPTURE: eye=-4.000,2.300,48.000 target=-14.000,0.450,49.000 shadow=1' "$log"
        grep -E 'NATURE_STATS: visible=[1-9]|LAM_KINH_FLORA:|MEADOW_CURVES:' "$log"
        grep -Eq 'NATURE_STATS: visible=[1-9]' "$log"
        if [[ "$mode" == dense ]]; then grep -q 'MEADOW_CURVES:' "$log"; fi
        logs+=("$log")
    done
    python3 scripts/summarize_frame_profile.py --metric delivered "${logs[@]}"
fi
if [[ " $filter " == *" walkthrough "* ]]; then
    # The verifier simulates multiple story ticks per rendered frame. Apply
    # each requested phase immediately and keep all checkpoint writes local.
    WUXING_BAI_DAU_PHASE=1 ./build/wuxing --bai-dau-verify "$out/episode" --size 1280,720 >"$out/episode.log" 2>&1
fi
if [[ " $filter " == *" controls "* ]]; then
    # Each DEM has its own playable centre. The small arena's default
    # camera sees only sky or the cloud deck on these landscapes.
    while read -r map target eye; do
        printf 'Control %s\n' "$map"
        WUXING_MAP_SCALE=moba ./build/wuxing --map "$map" --render-vfx 999 \
          --warmup 40 --size 640,360 --origin "$target" --eye "$eye" --target "$target" \
          --out "$out/$map.png" >"$out/$map.log" 2>&1
        grep -q "CAPTURE: map=$map " "$out/$map.log"
        if grep -E '^ERROR:|^WARNING: SHADER:' "$out/$map.log"; then exit 1; fi
    done <<'VIEWS'
PHU_QUOC 97.22,1,144 118,15,162
SONG_QUAO 94,5.35,150 104,12,162
MAU_SON 135,3.5,112.5 152,14,132
LY_SON 144,3,105 162,13,124
NINH_THUAN 94.1,1,150 104,9.5,162
VIEWS
fi

# Compare playable ground at blade height. The landscape panoramas above
# include a cliff void and a frozen lake where vegetation cannot grow.
for mode in meadows meadows_world; do
    while read -r map target eye; do
        scale=moba
        name="near_$map"
        if [[ "$mode" == meadows_world ]]; then name="world_$map"; fi
        if [[ " $filter " != *" $mode "* && " $filter " != *" $name "* ]]; then continue; fi
        if [[ "$mode" == meadows_world ]]; then
            scale=open_world
            # Scale the terrain anchor and retain the camera offset in metres.
            read -r target eye < <(awk -v t="$target" -v e="$eye" 'BEGIN {
                split(t, a, ","); split(e, b, ",");
                printf "%g,%g,%g %g,%g,%g\n", 4*a[1], 2.2*a[2], 4*a[3],
                       b[1]+3*a[1], b[2]+1.2*a[2], b[3]+3*a[3]
            }')
        fi
        printf 'Meadow %s\n' "$map"
        WUXING_MAP_SCALE="$scale" ./build/wuxing --map "$map" --render-vfx 999 \
          --warmup 40 --size 1280,720 --origin "$target" --eye "$eye" --target "$target" \
          --out "$out/$name.png" >"$out/$name.log" 2>&1
        grep -q "CAPTURE: map=$map " "$out/$name.log"
        grep -q "CAPTURE: visible=0 render=1280x720 quality=$WUXING_GFX_QUALITY" "$out/$name.log"
        grep -q 'simulation_frame=40' "$out/$name.log"
        if grep -E '^ERROR:|^WARNING: SHADER:' "$out/$name.log"; then exit 1; fi
    done <<'VIEWS'
PHU_QUOC 115,2.6,125 120,5.5,131
MAU_SON 169,14.2,76 174,17.5,82
LY_SON 144,5.9,69 149,9.6,75
NINH_THUAN 151,1,221 156,4.2,227
SONG_QUAO 94,5.6,150 99,9.1,156
VIEWS
done

# Inspect deposits close to the ground. Use WUXING_MAP_SKIP=debris with
# the same filter for a terrain-only control, leaving the vegetation intact.
while read -r map target eye; do
    name="detail_$map"
    if [[ " $filter " != *" debris "* && " $filter " != *" $name "* ]]; then continue; fi
    printf 'Debris %s\n' "$map"
    WUXING_MAP_SCALE=moba ./build/wuxing --map "$map" --render-vfx 999 \
      --warmup 40 --size 1280,720 --origin "$target" --eye "$eye" --target "$target" \
      --out "$out/$name.png" >"$out/$name.log" 2>&1
    grep -q "CAPTURE: map=$map " "$out/$name.log"
    grep -q "CAPTURE: visible=0 render=1280x720 quality=$WUXING_GFX_QUALITY" "$out/$name.log"
    grep -q 'simulation_frame=40' "$out/$name.log"
    if [[ "${WUXING_MAP_SKIP:-}" == *debris* ]]; then
        if grep -q 'MAP_DEBRIS:' "$out/$name.log"; then exit 1; fi
    else
        grep -Eq 'MAP_DEBRIS: .*stones=[1-9]' "$out/$name.log"
        grep -q 'maps/toolkit/shaders/debris.fs' "$out/$name.log"
    fi
    if grep -E '^ERROR:|^WARNING: SHADER:' "$out/$name.log"; then exit 1; fi
done <<'VIEWS'
MAU_SON 79.63,15.89,56.47 80.25,17.54,58.16
LY_SON 126.66,4.94,95.19 128.21,6.59,94.28
PHU_QUOC 161.3,4.57,154.7 162.8,6.95,156.3
NINH_THUAN 138.64,0.45,215.04 139.4,1.62,216.8
SONG_QUAO 108.68,2.99,147.68 109.5,4.35,148.7
VIEWS

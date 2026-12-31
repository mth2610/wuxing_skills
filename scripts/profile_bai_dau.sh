#!/usr/bin/env bash
# Bãi Dâu (LAM_KINH) performance benchmark harness across 4 fixed views + optional replay.
# Usage: bash scripts/profile_bai_dau.sh [out_dir] [filter...]
# Env: WUXING_PROFILE_PASS_MARK=1 enables RLVK_PASS_MARK=1 per-pass GPU breakdown.
set -euo pipefail

BIN="./build/wuxing"
if [[ ! -x "$BIN" ]]; then
    printf 'Binary not found at %s. Please build first.\n' "$BIN" >&2
    exit 1
fi

OUT_DIR="${1:-/tmp/bai_dau_profile}"
mkdir -p "$OUT_DIR"
shift || true
filter="$*"

export WUXING_TUNING="${WUXING_TUNING:-none}"
export WUXING_GFX_QUALITY="${WUXING_GFX_QUALITY:-3}"
export WUXING_MAP_SCALE=open_world
export WUXING_RENDER_SCALE="${WUXING_RENDER_SCALE:-1}"
export WUXING_BAI_DAU_PHASE="${WUXING_BAI_DAU_PHASE:-1}"
export RLVK_PROFILE="${RLVK_PROFILE:-1}"
export RLVK_UNCAPPED_PRESENT="${RLVK_UNCAPPED_PRESENT:-1}"
if [[ "${WUXING_PROFILE_PASS_MARK:-0}" == "1" ]]; then
    export RLVK_PASS_MARK=1
elif [[ "${RLVK_PASS_MARK:-0}" == "0" ]]; then
    unset RLVK_PASS_MARK
fi

# WUXING_PROFILE_MAP=1 splits geometry and timing by group. Leave a full
# second 120-frame window after shader compilation and optional ID readback.
if [[ "${WUXING_PROFILE_MAP:-0}" == "1" ]]; then
    export RLVK_PASS_MARK=1
    WUXING_PROFILE_WARMUP="${WUXING_PROFILE_WARMUP:-245}"
fi
WARMUP="${WUXING_PROFILE_WARMUP:-130}"
START_FRAME="${WUXING_PROFILE_START_FRAME:-65}"
SECONDS_BUDGET="${WUXING_PROFILE_SECONDS:-0}"

logs=()
measure_view() {
    local name=$1 origin=$2 eye=$3
    if [[ -n "$filter" && " $filter " != *" $name "* ]]; then return; fi
    local log="$OUT_DIR/$name.log"
    local args=(--map LAM_KINH --render-vfx 999 --benchmark-visible
        --profile-start-frame "$START_FRAME" --size 1280,720
        --origin "$origin" --eye "$eye" --target "$origin"
        --out "$OUT_DIR/$name.png")
    if [[ "$SECONDS_BUDGET" != "0" ]]; then
        args+=(--benchmark-seconds "$SECONDS_BUDGET")
    else
        args+=(--warmup "$WARMUP")
    fi
    "$BIN" "${args[@]}" >"$log" 2>&1
    if ! grep -q 'FRAME_PROFILE:' "$log"; then
        printf 'Bãi Dâu profile missing FRAME_PROFILE in %s\n' "$log" >&2
        return 1
    fi
    logs+=("$log")
}

measure_view courtyard 17,2,-18    31,7,-5
measure_view field     -14,0.45,49 -4,2.3,48
measure_view hill      7,2,-16     -43,17,-74
measure_view river     -69,1,-29   -52,4,-17

if [[ " $filter " == *" replay "* ]]; then
    log="$OUT_DIR/replay.log"
    "$BIN" --bai-dau --benchmark-visible --benchmark-replay --size 1280,720 \
        --explore-frames 480 --out "$OUT_DIR/replay.png" >"$log" 2>&1
    logs+=("$log")
fi

if [[ "${#logs[@]}" -eq 0 ]]; then
    printf 'No views matched filter: %s\n' "$filter" >&2
    exit 2
fi

if [[ "${WUXING_PROFILE_MAP:-0}" == "1" ]]; then
    python3 scripts/summarize_map_passes.py "${logs[@]}"
else
    python3 scripts/summarize_frame_profile.py --metric delivered "${logs[@]}"
fi

if [[ "${WUXING_PROFILE_PASS_MARK:-0}" == "1" && "${WUXING_PROFILE_MAP:-0}" != "1" ]]; then
    python3 - "${logs[@]}" <<'EOF'
import os, re, sys
for path in sys.argv[1:]:
    txt = open(path).read()
    blocks = txt.split("VKPASS drained ")
    if len(blocks) < 2: continue
    lines = blocks[-1].splitlines()
    tot = lines[0].split()[0]
    parts = []
    for l in lines[1:]:
        m = re.search(r"VKPASS\s+(\S+)\s+([0-9.]+)\s+ms\s+([0-9.]+)%", l)
        if m and float(m.group(2)) >= 0.35:
            parts.append(f"{m.group(1)}={float(m.group(2)):.2f}({float(m.group(3)):.0f}%)")
    fb1 = re.findall(r"VKPROFILE fb=1 .*", txt)
    fb16 = re.findall(r"VKPROFILE fb=16 .*", txt)
    print(f"{os.path.basename(path):16s} {tot:12s} | " + " ".join(parts))
    if fb1: print("  ", fb1[-1])
    if fb16: print("  ", fb16[-1])
EOF
fi
printf 'Profile logs and captures in %s\n' "$OUT_DIR"

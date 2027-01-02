#!/usr/bin/env bash
# Automated real-time layer-ablation FPS benchmark, jitter trace, and Ultra visual capture
# for the perf-optimizer skill. Run from repo root.
#
# Usage:
#   bash .agents/skills/perf-optimizer/scripts/bench_layers.sh [options]
#
# Options:
#   --seconds N       Seconds per benchmark run (default: 5)
#   --quality TIER    WUXING_GFX_QUALITY value: low|med|high|ultra (default: ultra)
#   --modes "..."     Space-separated name:hexmask list
#                     (default: "all_on:0x0 only_terrain:0x7FFE only_grass:0x7FF7 all_off:0x7FFF")
#   --jitter          Also run a 3s WUXING_FRAME_PROFILE=1 trace on all_on and print last 24 lines
#   --capture DIR     Capture 5 Ultra 1280x720 PNGs (dinh, field, hill, river, gameplay) into DIR
#   --out DIR         Directory for benchmark logs (default: /tmp/perf_bench)
set -euo pipefail

BIN="./build/wuxing"
if [[ ! -x "$BIN" ]]; then
    echo "Binary missing at $BIN — build first with: cmake --build build -j4" >&2
    exit 1
fi

SECONDS_PER_RUN=5
QUALITY="ultra"
MODES="all_on:0x0 only_terrain:0x7FFE only_grass:0x7FF7 all_off:0x7FFF"
RUN_JITTER=0
CAPTURE_DIR=""
OUT_DIR="/tmp/perf_bench"

while [[ $# -gt 0 ]]; do
    case "$1" in
        --seconds) SECONDS_PER_RUN="$2"; shift 2 ;;
        --quality) QUALITY="$2"; shift 2 ;;
        --modes)   MODES="$2"; shift 2 ;;
        --jitter)  RUN_JITTER=1; shift ;;
        --capture) CAPTURE_DIR="$2"; shift 2 ;;
        --out)     OUT_DIR="$2"; shift 2 ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done

mkdir -p "$OUT_DIR"

run_with_caffeinate() {
    if command -v caffeinate >/dev/null 2>&1; then
        caffeinate -u -t 600 "$@"
    else
        "$@"
    fi
}

if [[ -n "$CAPTURE_DIR" ]]; then
    mkdir -p "$CAPTURE_DIR"
    echo "=== Capturing 5 Ultra 1280x720 visual inspection PNGs into $CAPTURE_DIR ==="
    for cap in \
        "dinh:1:31,7,-5:17,2,-18" \
        "field:1:-4,2.3,48:-14,0.45,49" \
        "hill:1:-43,17,-74:7,2,-16" \
        "river:1:-52,4,-17:-69,1,-29"; do
        IFS=: read -r cname phase eye target <<< "$cap"
        log="$CAPTURE_DIR/${cname}.log"
        WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY="$QUALITY" \
            WUXING_BAI_DAU_PHASE="$phase" run_with_caffeinate \
            "$BIN" --map LAM_KINH --render-vfx 999 --warmup 40 --size 1280,720 \
            --origin "$target" --eye "$eye" --target "$target" \
            --out "$CAPTURE_DIR/${cname}.png" >"$log" 2>&1
        if grep -Eq '^ERROR:|^WARNING: SHADER:' "$log"; then
            echo "FAIL: shader/runtime error in $log" >&2
            grep -E '^ERROR:|^WARNING: SHADER:' "$log" >&2
            exit 1
        fi
        echo "Captured $cname -> $CAPTURE_DIR/${cname}.png"
    done

    log="$CAPTURE_DIR/gameplay.log"
    WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY="$QUALITY" \
        run_with_caffeinate "$BIN" --bai-dau --benchmark-visible --benchmark-replay \
        --size 1280,720 --explore-frames 120 --out "$CAPTURE_DIR/gameplay.png" >"$log" 2>&1
    if grep -Eq '^ERROR:|^WARNING: SHADER:' "$log"; then
        echo "FAIL: shader/runtime error in $log" >&2
        grep -E '^ERROR:|^WARNING: SHADER:' "$log" >&2
        exit 1
    fi
    echo "Captured gameplay -> $CAPTURE_DIR/gameplay.png"
    ls -lh "$CAPTURE_DIR"/*.png
    exit 0
fi

# Unset RLVK_PASS_MARK so real-time FPS is never distorted by queue drains.
unset RLVK_PASS_MARK

for spec in $MODES; do
    name="${spec%%:*}"
    mask="${spec##*:}"
    log="$OUT_DIR/bench_${name}.log"
    WUXING_GFX_QUALITY="$QUALITY" WUXING_DEV_HIDDEN_LAYERS="$mask" \
        run_with_caffeinate "$BIN" --bai-dau --benchmark-gameplay --benchmark-visible \
        --benchmark-seconds "$SECONDS_PER_RUN" >"$log" 2>&1
    echo "=== $name (quality=$QUALITY mask=$mask) ==="
    if grep -Eq '^ERROR:|^WARNING: SHADER:' "$log"; then
        grep -E '^ERROR:|^WARNING: SHADER:' "$log" >&2
    fi
    python3 scripts/summarize_frame_profile.py --metric delivered "$log"
done

if [[ "$RUN_JITTER" == "1" ]]; then
    log="$OUT_DIR/jitter_all_on.log"
    WUXING_GFX_QUALITY="$QUALITY" WUXING_DEV_HIDDEN_LAYERS=0x0 WUXING_FRAME_PROFILE=1 \
        run_with_caffeinate "$BIN" --bai-dau --benchmark-gameplay --benchmark-visible \
        --benchmark-seconds 3 >"$log" 2>&1
    echo "=== all_on FRAME_PROFILE / UPDATE_PROFILE tail ==="
    grep -E 'FRAME_PROFILE:|UPDATE_PROFILE:' "$log" | tail -n 24
fi

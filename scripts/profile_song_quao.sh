#!/usr/bin/env bash
set -euo pipefail

# Usage: bash scripts/profile_song_quao.sh OUT [center grazing ...]
BIN="./build/wuxing"
if [[ ! -x "$BIN" ]]; then
    printf 'Binary not found at %s. Please build first.\n' "$BIN" >&2
    exit 1
fi

# WUXING_PROFILE_MAP=1 splits geometry and timing by group. Leave a full
# second 120-frame window after shader compilation and optional ID readback.
if [[ "${WUXING_PROFILE_MAP:-0}" == "1" ]]; then
    export RLVK_PASS_MARK=1
    WUXING_PROFILE_WARMUP="${WUXING_PROFILE_WARMUP:-245}"
fi
WARMUP="${WUXING_PROFILE_WARMUP:-105}"
START_FRAME="${WUXING_PROFILE_START_FRAME:-65}"
OUT_DIR="${1:-/tmp/song_quao_profile}"
mkdir -p "$OUT_DIR"
shift || true
filter="$*"
# The backend checks presence, so even RLVK_PASS_MARK=0 drains every pass.
if [[ "${RLVK_PASS_MARK:-0}" == "0" ]]; then
    unset RLVK_PASS_MARK
else
    printf 'Serialized pass diagnostics enabled. Exclude this run from FPS comparisons.\n' >&2
    if (( WARMUP < 121 )); then WARMUP=121; fi
fi

export WUXING_TUNING="${WUXING_TUNING:-none}"
export WUXING_GFX_QUALITY="${WUXING_GFX_QUALITY:-3}"
export WUXING_MAP_SCALE=moba
export WUXING_RENDER_SCALE=1
export RLVK_PROFILE="${RLVK_PROFILE:-1}"
export RLVK_GPU_TRACE="${RLVK_GPU_TRACE:-1}"
export RLVK_UNCAPPED_PRESENT="${RLVK_UNCAPPED_PRESENT:-1}"
export WUXING_MEADOW_SUBMISSION_TRACE="${WUXING_MEADOW_SUBMISSION_TRACE:-1}"
export WUXING_VEGETATION_SHADOW_TRACE="${WUXING_VEGETATION_SHADOW_TRACE:-1}"

logs=()
measure_pass() {
    local label=$1 skip=$2 origin=$3 eye=$4
    if [[ -n "$filter" && " $filter " != *" $label "* ]]; then return; fi
    local log="$OUT_DIR/$label.log"
    if ! env WUXING_MAP=song_quao WUXING_SONGQUAO_SKIP="$skip" "$BIN" \
        --benchmark-visible --profile-start-frame "$START_FRAME" --warmup "$WARMUP" \
        --size 1280,720 --render-neutral-smoke --origin "$origin" --eye "$eye" \
        --out "$OUT_DIR/$label.png" > "$log" 2>&1; then
        printf 'Sông Quao profile failed, log at %s\n' "$log" >&2
        return 1
    fi
    if ! rg 'BENCHMARK_FRAMETIME' "$log" >/dev/null; then
        printf 'No frame timings in %s\n' "$log" >&2
        return 1
    fi
    logs+=("$log")
}

# World coordinates follow the current DEM. The native center is near Y=5m.
center="94,5.35,150"
eye="104,12,162"
measure_pass center "" "$center" "$eye"
measure_pass center_without_meadow meadow "$center" "$eye"
measure_pass center_without_vegetation_depth vegetationdepth "$center" "$eye"
measure_pass center_without_shadow_casters shadowcasters "$center" "$eye"
measure_pass center_without_flora flora "$center" "$eye"
measure_pass grazing "" "92,5.55,149" "91,6.4,152"
measure_pass canopy "" "76,9.5,134" "88,11,147"
measure_pass flowers "" "101.12,3.4,171" "104,6.8,177"
measure_pass shore "" "139.4,2.65,171.7" "137,5,176"
measure_pass panorama "" "94,5.35,150" "20,78,30"

if (( ${#logs[@]} == 0 )); then
    printf 'No matching Sông Quao views for %s\n' "$filter" >&2
    exit 1
fi
if [[ "${WUXING_PROFILE_MAP:-0}" == "1" ]]; then
    python3 scripts/summarize_map_passes.py "${logs[@]}"
else
    python3 scripts/summarize_frame_profile.py --metric delivered "${logs[@]}"
fi
printf 'Logs and frame captures at %s\n' "$OUT_DIR"

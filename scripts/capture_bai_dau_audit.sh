#!/usr/bin/env bash
# Reproducible diagnostic & A/B regression capture harness for Bãi Dâu riverbank village view.
# Usage:
#   scripts/capture_bai_dau_audit.sh <out_dir> [baseline|band|ao|debug|all]
set -euo pipefail

OUT=${1:-/tmp/bai_dau_audit}
MODE=${2:-baseline}
mkdir -p "$OUT"

SIZE=${WUXING_AUDIT_SIZE:-1280,720}
PHASE=${WUXING_BAI_DAU_PHASE:-1}
TM=${WUXING_TONEMAP_MODE:-2}

# Standard village riverbank view matching phan_tich_canh_lang.html framing:
# River foreground, grass & reeds bank, village thatched houses left-center,
# big broadleaf tree, bamboo groves right, hill background left.
ORIGIN=${WUXING_AUDIT_ORIGIN:--81.5,0.5,34.5}
EYE=${WUXING_AUDIT_EYE:--92.5,3.7,41.5}
TARGET=${WUXING_AUDIT_TARGET:--60.0,1.4,24.5}

PY=python3
for cand in .venv/bin/python3 /usr/bin/python3 /opt/homebrew/bin/python3 python3; do
    if { [ -x "$cand" ] || command -v "$cand" >/dev/null 2>&1; } && "$cand" -c "import PIL, numpy" 2>/dev/null; then
        PY="$cand"
        break
    fi
done

run_shot() {
    local name=$1
    shift
    local log="$OUT/$name.log"
    local shot_eye=$EYE
    local shot_target=$TARGET
    local envs=()
    while [[ $# -gt 0 ]]; do
        case "$1" in
            --eye) shot_eye=$2; shift 2 ;;
            --target) shot_target=$2; shift 2 ;;
            *) envs+=("$1"); shift ;;
        esac
    done
    printf 'Capturing %-24s -> %s.png\n' "$name" "$OUT/$name"
    env WUXING_TUNING=none WUXING_MAP_SCALE=open_world WUXING_GFX_QUALITY=4 \
        WUXING_BAI_DAU_PHASE="$PHASE" WUXING_TONEMAP_MODE="$TM" ${envs[@]+"${envs[@]}"} \
        ./build/wuxing --map LAM_KINH --render-vfx 999 --warmup 40 --size "$SIZE" \
        --origin "$ORIGIN" --eye "$shot_eye" --target "$shot_target" \
        --out "$OUT/$name.png" >"$log" 2>&1
    if grep -E '^ERROR:|^WARNING: SHADER:' "$log"; then
        echo "SHADER/RUNTIME ERROR in $name (see $log)" >&2
        return 1
    fi
}

case "$MODE" in
    baseline)
        run_shot A_baseline
        run_shot A_tm0 WUXING_TONEMAP_MODE=0
        ;;
    band)
        # Camera push/pull test with frozen wind to separate camera-locked vs world-locked bands
        run_shot band_pull_back WUXING_DEBUG_FREEZE_WIND=1 \
            --eye -90.5,3.5,39.5 --target -62.0,1.4,24.5
        run_shot band_mid       WUXING_DEBUG_FREEZE_WIND=1
        run_shot band_push_in   WUXING_DEBUG_FREEZE_WIND=1 \
            --eye -79.5,2.7,33.0 --target -62.0,1.4,24.5
        run_shot band_lod0      WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_LOCK_GRASS_LOD=0
        run_shot band_lod_vis   WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_VIEW=lod
        run_shot band_tier_vis  WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_VIEW=clump
        run_shot band_albedo    WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_VIEW=albedo
        ;;
    ao)
        # Passes A..G from section 3 of critique (always reverting to baseline A between changes)
        run_shot passA_control
        run_shot passB_no_gtao         WUXING_DEBUG_NO_GTAO=1
        run_shot passC_no_mat_ao       WUXING_DEBUG_NO_MAT_AO=1
        run_shot passD_no_grass_shadow WUXING_DEBUG_NO_GRASS_SHADOW=1
        run_shot passE_indirect_only   WUXING_DEBUG_INDIRECT_ONLY=1
        run_shot passF_hdr_pre_tonemap WUXING_DEBUG_NO_TONEMAP=1 WUXING_DEBUG_NO_GRADE=1
        run_shot passG_no_grade        WUXING_DEBUG_NO_GRADE=1
        run_shot pass_tm0_aces         WUXING_TONEMAP_MODE=0
        ;;
    debug)
        run_shot dbg_solid_white   WUXING_DEBUG_VIEW=solid_white WUXING_DEBUG_FREEZE_WIND=1
        run_shot dbg_albedo        WUXING_DEBUG_VIEW=albedo
        run_shot dbg_normal        WUXING_DEBUG_VIEW=normal
        run_shot dbg_shadow        WUXING_DEBUG_VIEW=shadow
        run_shot dbg_ao            WUXING_DEBUG_VIEW=ao
        run_shot dbg_graybox       WUXING_DEBUG_VIEW=graybox
        run_shot dbg_water_flat    WUXING_DEBUG_FLAT_WATER_NORMAL=1
        run_shot dbg_water_depth   WUXING_DEBUG_VIEW=water_depth
        run_shot dbg_water_reflect WUXING_DEBUG_VIEW=water_reflect
        ;;
    quick_diag)
        run_shot A_baseline_tm2
        run_shot A_baseline_tm0       WUXING_TONEMAP_MODE=0
        run_shot B_no_gtao            WUXING_DEBUG_NO_GTAO=1
        run_shot D_no_grass_shadow    WUXING_DEBUG_NO_GRASS_SHADOW=1
        run_shot band_lod0            WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_LOCK_GRASS_LOD=0
        run_shot band_lod_vis         WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_VIEW=lod
        run_shot band_tier_vis        WUXING_DEBUG_FREEZE_WIND=1 WUXING_DEBUG_VIEW=clump
        run_shot dbg_graybox          WUXING_DEBUG_VIEW=graybox WUXING_TONEMAP_MODE=0
        ;;
    all)
        "$0" "$OUT" baseline
        "$0" "$OUT" ao
        "$0" "$OUT" band
        "$0" "$OUT" debug
        ;;
    *)
        echo "Unknown mode: $MODE (expected baseline|band|ao|debug|all)" >&2
        exit 2
        ;;
esac

"$PY" scripts/eval_bai_dau_audit.py "$OUT"/*.png

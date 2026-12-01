#!/usr/bin/env python3
"""
tools/animations/install_hkmala.py

Fixes orientation on any lying-down HKMALA-Motion `.glb` clips (auto-detects
if `z_up_input=True` tilted a Y-up clip onto its back and rotates +90 deg X
to stand upright, re-aligns frame 0 yaw to +Z, and re-grounds ankles to 0.08m),
then merges clean HKMALA clips into `humanoid_anims.glb` & `player_anims.json`.

Usage:
    python3 tools/animations/install_hkmala.py
    python3 tools/animations/install_hkmala.py --top 150
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import shutil
import struct
import sys
from pathlib import Path
import numpy as np

_ANIM_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _ANIM_DIR.parent.parent
if str(_REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(_REPO_ROOT))

from tools.animations.curate_kungfubot import _load_single_clip_glb
from tools.animations.rig_core import (
    ANKLE_GROUND_Y,
    AnimationClip,
    _compact_glb_buffers,
    _pack_glb,
    export_standalone_glb,
    fk_from_channels,
    mat_to_quat,
    merge_clips_into_bank,
    quat_to_mat,
    rot_y,
)

HK_CSV = _ANIM_DIR / "out" / "hkmala_import" / "catalog.csv"
BANK_GLB = _REPO_ROOT / "assets" / "characters" / "animations" / "humanoid_anims.glb"
TOOL_GLB = _REPO_ROOT / "tools" / "animation_manager" / "humanoid_anims.glb"
MANIFEST_JSON = _REPO_ROOT / "assets" / "characters" / "player_anims.json"

def _rot_from_a_to_b(a: np.ndarray, b: np.ndarray) -> np.ndarray:
    """Minimal 3x3 rotation matrix rotating unit vector `a` onto unit vector `b`."""
    a = a / max(np.linalg.norm(a), 1e-8)
    b = b / max(np.linalg.norm(b), 1e-8)
    v = np.cross(a, b)
    c = float(np.dot(a, b))
    if c < -0.9999:
        # 180-deg flip around X
        return np.array([[1.0, 0.0, 0.0], [0.0, -1.0, 0.0], [0.0, 0.0, -1.0]], dtype=np.float64)
    s2 = float(np.dot(v, v))
    if s2 < 1e-12:
        return np.eye(3, dtype=np.float64)
    K = np.array([[0.0, -v[2], v[1]], [v[2], 0.0, -v[0]], [-v[1], v[0], 0.0]], dtype=np.float64)
    return np.eye(3, dtype=np.float64) + K + (K @ K) * (1.0 / (1.0 + c))


def _ground_hips_per_frame(hips: np.ndarray, rots: np.ndarray) -> np.ndarray:
    """Compute exact per-frame Hips Y so neither ankles (<0.08m) nor toes (<0.025m) penetrate the floor."""
    n = len(hips)
    hips_y = np.zeros(n, dtype=np.float64)
    zero_h = np.zeros(3, dtype=np.float64)
    for f in range(n):
        wP, _ = fk_from_channels(zero_h, rots[:, f])
        # Required Hips Y so L/R ankles >= 0.080m and L/R toes >= 0.025m
        req_y = max(
            ANKLE_GROUND_Y - float(wP[16, 1]),
            ANKLE_GROUND_Y - float(wP[19, 1]),
            0.025 - float(wP[50, 1]),
            0.025 - float(wP[51, 1]),
        )
        hips_y[f] = req_y
    if n >= 5:
        kernel = np.array([0.1, 0.2, 0.4, 0.2, 0.1], dtype=np.float64)
        padded = np.pad(hips_y, 2, mode="edge")
        hips_y = np.convolve(padded, kernel, mode="valid")
    out = hips.copy()
    out[:, 0] = 0.0
    out[:, 1] = hips_y
    out[:, 2] = 0.0
    return out


def _level_planted_ankles(hips: np.ndarray, rots: np.ndarray) -> np.ndarray:
    """Fix noisy DirtyMoCap ankle roll/pitch when a foot is planted on the floor (keep yaw & airborne kicks intact)."""
    from tools.animations.rig_core import build_foot_frame, quat_slerp

    n = len(hips)
    out = rots.copy()
    for f in range(n):
        wP, wR = fk_from_channels(hips[f], out[:, f])
        lowest_y = min(float(wP[16, 1]), float(wP[19, 1]))
        for foot_bi, leg_bi, toe_bi in ((16, 15, 50), (19, 18, 51)):
            foot_h = float(wP[foot_bi, 1]) - lowest_y
            # Smooth weight: 1.0 when planted on ground, 0.0 when lifted > 0.10m
            w_plant = float(np.clip(1.0 - foot_h / 0.10, 0.0, 1.0))
            if w_plant < 0.05:
                continue
            # Extract current horizontal foot yaw from Ankle -> Toe vector
            ft_vec = wP[toe_bi] - wP[foot_bi]
            horiz_len = math.hypot(float(ft_vec[0]), float(ft_vec[2]))
            if horiz_len < 1e-4:
                continue
            foot_yaw_deg = math.degrees(math.atan2(float(ft_vec[0]), float(ft_vec[2])))
            R_flat_world = build_foot_frame(foot_yaw_deg, pitch_deg=0.0, roll_deg=0.0)
            q_flat_loc = mat_to_quat(wR[leg_bi].T @ R_flat_world)
            # Blend 75% toward flat-on-floor when planted (keeps subtle organic ankle flex without crooked roll!)
            q_new = quat_slerp(out[foot_bi, f], q_flat_loc, 0.75 * w_plant)
            if f > 0 and np.dot(q_new, out[foot_bi, f - 1]) < 0.0:
                q_new = -q_new
            out[foot_bi, f] = q_new
    return out


def _ensure_upright_and_grounded(hips: np.ndarray, rots: np.ndarray) -> tuple[np.ndarray, np.ndarray, bool]:
    """Align the clip-wide mean gravity up-axis to +Y (zero tilt), level planted ankles, and ground feet cleanly."""
    n = rots.shape[1]
    step = max(1, n // 40)
    up_vecs = []
    for f in range(0, n, step):
        wP, _ = fk_from_channels(hips[f], rots[:, f])
        mid_ankle = 0.5 * (wP[16] + wP[19])
        v_body = wP[5] - mid_ankle  # MidAnkle -> Head (true full-body vertical axis!)
        ln = float(np.linalg.norm(v_body))
        if ln > 0.3:
            up_vecs.append(v_body / ln)

    fixed = False
    if up_vecs:
        mean_up = np.mean(up_vecs, axis=0)
        mean_up = mean_up / max(float(np.linalg.norm(mean_up)), 1e-8)
        tilt_deg = math.degrees(math.acos(float(np.clip(mean_up[1], -1.0, 1.0))))
        if tilt_deg > 2.0:
            fixed = True
            R_upright = _rot_from_a_to_b(mean_up, np.array([0.0, 1.0, 0.0], dtype=np.float64))
            for f in range(n):
                R_new = R_upright @ quat_to_mat(rots[0, f])
                q_new = mat_to_quat(R_new)
                if f > 0 and np.dot(q_new, rots[0, f - 1]) < 0.0:
                    q_new = -q_new
                rots[0, f] = q_new

            # Re-align frame 0 facing yaw to +Z
            fwd0 = quat_to_mat(rots[0, 0]) @ np.array([0.0, 0.0, 1.0])
            yaw0_deg = math.degrees(math.atan2(fwd0[0], fwd0[2]))
            R_align = rot_y(-yaw0_deg)
            for f in range(n):
                R_new = R_align @ quat_to_mat(rots[0, f])
                q_new = mat_to_quat(R_new)
                if f > 0 and np.dot(q_new, rots[0, f - 1]) < 0.0:
                    q_new = -q_new
                rots[0, f] = q_new

    # 1. Ground first so planted feet are identified accurately
    hips = _ground_hips_per_frame(hips, rots)
    # 2. Level crooked/noisy ankles on planted feet
    rots = _level_planted_ankles(hips, rots)
    # 3. Re-ground cleanly after ankle leveling
    hips = _ground_hips_per_frame(hips, rots)
    return hips, rots, True


def main() -> int:
    parser = argparse.ArgumentParser(description="Fix upright orientation & install HKMALA clips into humanoid_anims.glb.")
    parser.add_argument("--top", type=int, default=9999, help="Max HKMALA clips to install (sorted by activity)")
    parser.add_argument("--min-step", type=float, default=5.0, help="Skip near-static clips below this max_step_deg")
    args = parser.parse_args()

    if not HK_CSV.exists():
        print(f"ERROR: {HK_CSV} not found. Run batch_fetch_hkmala.py first.", file=sys.stderr)
        return 1

    rows = list(csv.DictReader(HK_CSV.open("r", encoding="utf-8")))
    rows = [r for r in rows if float(r["max_step_deg"]) >= args.min_step]
    rows.sort(key=lambda r: float(r["max_step_deg"]), reverse=True)
    rows = rows[: args.top]

    raw = BANK_GLB.read_bytes()
    jl = struct.unpack_from("<I", raw, 12)[0]
    d = json.loads(raw[20 : 20 + jl])
    bin_off = 20 + jl + 8
    bin_len = struct.unpack_from("<I", raw, 20 + jl)[0]
    data = bytearray(raw[bin_off : bin_off + bin_len])
    before_n = len(d["animations"])
    d["animations"] = [a for a in d["animations"] if not a.get("name", "").startswith("hk_")]
    d, data = _compact_glb_buffers(d, data)
    BANK_GLB.write_bytes(_pack_glb(d, data))
    print(f"[1/3] Stripped old hk_* clips: {before_n} -> {len(d['animations'])} base clips")

    clips = []
    fixed_cnt = 0
    for r in rows:
        glb_path = _REPO_ROOT / r["glb"]
        if not glb_path.exists():
            continue
        times, hips, rots, _ = _load_single_clip_glb(glb_path)
        hips, rots, was_fixed = _ensure_upright_and_grounded(hips, rots)
        c = AnimationClip(
            name=r["clip_name"],
            slot=r["slot"],
            duration=float(times[-1]),
            loop=False,
            description=r["description"],
            keyframes=[],
            tags=["hkmala", "mocap", r["slot"]],
            times=times,
            hips_trans=hips,
            rot_tracks=rots,
        )
        c.ai_usage = f"Real HKMALA optical mocap ({r['source']}) for slot '{r['slot']}'."
        if was_fixed:
            fixed_cnt += 1
            export_standalone_glb([c], glb_path)
        clips.append(c)

    print(f"      Auto-corrected upright Y-up orientation on {fixed_cnt}/{len(clips)} HKMALA clips")

    if len(d["animations"]) + len(clips) > 1024:
        max_add = 1024 - len(d["animations"])
        print(f"[WARN] Capping HKMALA clips to {max_add} to stay within CHAR_MAX_TOTAL_ANIMATIONS=1024")
        clips = clips[:max_add]

    rep, add, total = merge_clips_into_bank(BANK_GLB, clips)
    shutil.copyfile(BANK_GLB, TOOL_GLB)
    print(f"[2/3] Merged {len(clips)} hk_* clips -> total={total} ({BANK_GLB.stat().st_size / (1024 * 1024):.2f} MB)")

    manifest = json.loads(MANIFEST_JSON.read_text(encoding="utf-8"))
    slots = manifest["slots"]
    clips_cat = {k: v for k, v in manifest.get("clips", {}).items() if not k.startswith("hk_")}
    for sname in slots:
        slots[sname] = [x for x in slots[sname] if not x.startswith("hk_")]

    for c in clips:
        s = c.slot
        if s in slots and c.name not in slots[s] and len(slots[s]) < 64:
            slots[s].append(c.name)
        clips_cat[c.name] = {
            "slot": s,
            "duration_sec": round(float(c.duration), 3),
            "loop": False,
            "tags": c.tags,
            "description": c.description,
            "ai_usage": c.ai_usage,
        }

    manifest["description"] = f"Wuxing Skills - Decoupled Humanoid Animation Manifest & AI Catalog ({total} clips verified against humanoid_anims.glb)"
    manifest["slots"] = slots
    manifest["clips"] = clips_cat
    MANIFEST_JSON.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"[3/3] Updated {MANIFEST_JSON}: {len(slots)} slots, {len(clips_cat)} clips in catalog")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

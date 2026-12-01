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


def _ensure_upright_and_grounded(hips: np.ndarray, rots: np.ndarray) -> tuple[np.ndarray, np.ndarray, bool]:
    """Detect if clip is lying down in ANY horizontal direction (X/Z) and stand it upright (+Y)."""
    wP0, _ = fk_from_channels(hips[0], rots[:, 0])
    spine_vec = wP0[5] - wP0[0]  # Hips -> Head
    spine_len = float(np.linalg.norm(spine_vec))
    u_spine = spine_vec / max(spine_len, 1e-8)
    fixed = False

    if u_spine[1] < 0.55:
        fixed = True
        R_upright = _rot_from_a_to_b(u_spine, np.array([0.0, 1.0, 0.0], dtype=np.float64))

        for f in range(rots.shape[1]):
            R_new = R_upright @ quat_to_mat(rots[0, f])
            q_new = mat_to_quat(R_new)
            if f > 0 and np.dot(q_new, rots[0, f - 1]) < 0.0:
                q_new = -q_new
            rots[0, f] = q_new

        hips = (R_upright @ hips.T).T
        hips[:, 0] = 0.0
        hips[:, 2] = 0.0

        # Re-align frame 0 facing yaw to +Z
        fwd0 = quat_to_mat(rots[0, 0]) @ np.array([0.0, 0.0, 1.0])
        yaw0_deg = math.degrees(math.atan2(fwd0[0], fwd0[2]))
        R_align = rot_y(-yaw0_deg)
        for f in range(rots.shape[1]):
            R_new = R_align @ quat_to_mat(rots[0, f])
            q_new = mat_to_quat(R_new)
            if f > 0 and np.dot(q_new, rots[0, f - 1]) < 0.0:
                q_new = -q_new
            rots[0, f] = q_new

        # Re-ground lowest ankle to ANKLE_GROUND_Y (0.08m)
        min_ys = []
        for f in range(len(hips)):
            wP, _ = fk_from_channels(hips[f], rots[:, f])
            min_ys.append(min(wP[16, 1], wP[19, 1]))
        hips[:, 1] += ANKLE_GROUND_Y - float(np.min(min_ys))

    return hips, rots, fixed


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

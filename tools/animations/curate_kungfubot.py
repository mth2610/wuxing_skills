#!/usr/bin/env python3
"""
tools/animations/curate_kungfubot.py

Reads the 996 converted GLBs in `tools/animations/out/kungfu_bot/`, filters by
martial-arts category (sword, saber, spear_staff, taiji, fist, jump), trims
only dead/idle stillness at the start/end (preserving COMPLETE moves up to 4.5s,
and splitting long >4.5s routines at natural pause valleys), rejects static /
low-motion / glitchy clips, translates titles to English, and exports curated
`.glb` packs + `curated_catalog.csv`.

Usage:
    python3 tools/animations/curate_kungfubot.py --top 9999
    python3 tools/animations/curate_kungfubot.py --top 8 --preview
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import struct
import sys
from pathlib import Path
from typing import Dict, List, Tuple
import numpy as np

_ANIM_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _ANIM_DIR.parent.parent
if str(_REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(_REPO_ROOT))

from tools.animations.rig_core import (
    ANKLE_GROUND_Y,
    BONE_IDX,
    NUM_BONES,
    AnimationClip,
    export_standalone_glb,
    fk_from_channels,
    mat_to_quat,
    quat_to_mat,
    render_clip_strip,
    rot_y,
    verify_clip,
    write_png,
)

KUNG_FU_ROOT = _ANIM_DIR / "out" / "kungfu_bot"
CURATED_ROOT = _ANIM_DIR / "out" / "kungfu_curated"

# Major joints for kinetic energy scoring (skip fingers/toes)
_MAJOR_BONES = [0, 1, 2, 3, 6, 7, 8, 10, 11, 12, 14, 15, 17, 18]

TECHNIQUE_RULES = [
    ("云剑", "Cloud Sword (Yun Jian) flowing circular overhead wrist-sweep"),
    ("刺剑", "Linear Sword Thrust (Ci Jian) piercing forward strike"),
    ("劈剑", "Vertical Downward Sword Cleave (Pi Jian) chopping strike"),
    ("点剑", "Wrist-Flick Sword Point Strike (Dian Jian) precision tip drop"),
    ("崩剑", "Explosive Upward Sword Snap (Beng Jian) short-range deflect/counter"),
    ("撩剑", "Rising Underhand Sword Slash (Liao Jian) sweeping upward arc"),
    ("截剑", "Intercepting Sword Cut (Jie Jian) defensive parry-slash"),
    ("后腕花", "Reverse Wrist-Flower Sword Flourish (Wan Hua) circular spin"),
    ("42式太极剑", "42-Form Taiji Sword (Taijijian) fluid silk-reeling sword form"),
    ("初级剑", "Elementary Wushu Straight Sword (Jianshu) crisp slash-and-thrust combo"),
    ("第一套国际武术竞赛套路剑术", "International Competition Wushu Straight Sword (Jianshu) dynamic form"),
    ("第一套国际武术竞赛套路-南刀", "International Competition Southern Saber (Nandao) heavy fierce cleave"),
    ("第一套国际武术竞赛套路刀术", "International Competition Wushu Saber (Daoshu) rapid sweeping slash"),
    ("初级刀术", "Elementary Wushu Saber (Daoshu) sweeping cleave and guard combo"),
    ("劈刀", "Overhead Saber Cleave (Pi Dao) heavy downward chop"),
    ("扎刀", "Forward Saber Thrust (Zha Dao) piercing lunge"),
    ("挂刀", "Hanging Saber Parry-Sweep (Gua Dao) circular deflection"),
    ("第一套国际武术竞赛套路-枪术", "International Competition Wushu Spear (Qiangshu) piercing thrust and spin"),
    ("初级枪术", "Elementary Wushu Spear (Qiangshu) rapid thrust and intercept"),
    ("云枪", "Cloud Spear (Yun Qiang) circular overhead spear sweep"),
    ("第一套国际武术竞赛套路-南棍", "International Competition Southern Staff (Nangun) heavy sweeping strike"),
    ("第一套国际武术竞赛套路-棍术", "International Competition Wushu Staff (Gunshu) rapid two-handed spin strike"),
    ("初级棍术", "Elementary Wushu Staff (Gunshu) sweeping staff strike and block"),
    ("绞棍", "Coiling & Thrusting Staff (Jiao Gun / Chuo Gun) deflect-to-thrust"),
    ("点棍", "Pointing Staff Strike (Dian Gun) downward-forward tip slam"),
    ("42式太极拳", "42-Form Taiji Quan flowing internal palm and silk-reeling form"),
    ("太极拳", "Taiji Quan grounded internal palm deflection and weight-shift form"),
    ("第一套国际武术竞赛套路-长拳", "International Competition Long Fist (Changquan) extended strike combo"),
    ("第一套国际武术竞赛套路长拳", "International Competition Long Fist (Changquan) extended strike combo"),
    ("第一套国际武术竞赛套路-南拳", "International Competition Southern Fist (Nanquan) power-rooted strike"),
    ("长拳", "Wushu Long Fist (Changquan) fast extended punch and kick sequence"),
    ("少年规定拳", "Youth Compulsory Wushu Fist agile strike and stance transition"),
    ("原地后空翻", "Standing Backflip into 180-degree Flying Kick and Scorpion Stance"),
    ("侧空翻转体360", "Aerial Side-Flip 360-degree Twist and Whirlwind Kick to Horse Stance"),
    ("侧空翻", "Acrobatic Aerial Side-Flip (Aerial Cartwheel) evasive leap"),
    ("摆莲腿720", "720-degree Jumping Lotus Kick & 720-degree Whirlwind Kick to Horse Stance"),
    ("旋风脚360", "360-degree Aerial Whirlwind Spin Kick (Xuanfengjiao)"),
    ("旋子转体360", "360-degree Butterfly Twist (Xuanzi 360) aerial spinning leap"),
    ("腾空飞脚", "Soaring Flying Front Kick (Tengkong Feijiao)"),
]

SLOT_USAGE = {
    "sword_slash": "Use for Wushu/Wuxia sword slash combos, directional cuts, or martial skill strikes.",
    "sword_jump_slash": "Use for leaping/aerial sword skills, gap-closing slashes, or acrobatic finishers.",
    "kick": "Use for aerial martial kicks, spinning kick skills, or high-impact unarmed finishers.",
    "jump": "Use for acrobatic Khinh Cong leaps, evasive flips, or aerial dodge/jump transitions.",
    "punch": "Use for fast unarmed martial-arts punch combos, rushes, or staff/spear/fist strikes.",
    "palm": "Use for Taiji palm skills, Qi-push casts, or defensive deflection moves.",
}

CAT_DEFAULT = {
    "sword": "Wushu Straight Sword (Jianshu) dynamic slash and footwork sequence",
    "saber": "Wushu Saber (Daoshu) sweeping heavy cleave and torso-driven strike",
    "spear_staff": "Wushu Spear/Staff (Qiang/Gun) two-handed sweep, spin, and thrust",
    "taiji": "Taiji Quan fluid weight-transferring palm and silk-reeling movement",
    "fist": "Wushu Fist (Changquan/Nanquan) rapid martial-arts strike combination",
    "jump": "Acrobatic Wushu aerial leap, flip, or spinning mid-air maneuver",
}


def _translate_title(title: str, cat: str, dur: float, slot: str) -> Tuple[str, str]:
    base = None
    for zh, en in TECHNIQUE_RULES:
        if zh in title:
            base = en
            break
    if not base:
        base = CAT_DEFAULT.get(cat, "Wushu martial-arts combat motion")
    desc = f"{base} ({dur:.2f}s real human Wushu mocap, 60fps in-place)."
    usage = SLOT_USAGE.get(slot, f"Use for {cat} martial-arts action in slot {slot}.")
    return desc, usage


def _categorize(title: str, subset: str) -> str:
    if "剑" in title:
        return "sword"
    if "刀" in title:
        return "saber"
    if "枪" in title or "棍" in title:
        return "spear_staff"
    if "太极" in title:
        return "taiji"
    if "拳" in title:
        return "fist"
    if subset == "jump":
        return "jump"
    return "other"


def _load_single_clip_glb(glb_path: Path) -> Tuple[np.ndarray, np.ndarray, np.ndarray, dict]:
    with open(glb_path, "rb") as f:
        magic, ver, _ = struct.unpack("<4sII", f.read(12))
        assert magic == b"glTF" and ver == 2
        jlen, _ = struct.unpack("<I4s", f.read(8))
        gltf = json.loads(f.read(jlen).decode("utf-8"))
        blen, _ = struct.unpack("<I4s", f.read(8))
        bin_data = f.read(blen)

    def read_acc(acc_idx: int) -> np.ndarray:
        acc = gltf["accessors"][acc_idx]
        bv = gltf["bufferViews"][acc["bufferView"]]
        off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
        cnt = acc["count"]
        cols = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[acc["type"]]
        arr = np.frombuffer(bin_data, dtype=np.float32, count=cnt * cols, offset=off).astype(np.float64)
        return arr.reshape(cnt) if cols == 1 else arr.reshape(cnt, cols)

    anim = gltf["animations"][0]
    times = read_acc(anim["samplers"][0]["input"])
    n = len(times)
    hips_trans = np.zeros((n, 3), dtype=np.float64)
    hips_trans[:, 1] = 0.90
    rot_tracks = np.zeros((NUM_BONES, n, 4), dtype=np.float64)
    rot_tracks[:, :, 3] = 1.0

    nodes = gltf["nodes"]
    for ch in anim["channels"]:
        ni = ch["target"]["node"]
        bname = nodes[ni].get("name", "")
        bi = BONE_IDX.get(bname)
        if bi is None:
            continue
        arr = read_acc(anim["samplers"][ch["sampler"]]["output"])
        path = ch["target"]["path"]
        if path == "translation" and bi == 0:
            hips_trans = arr[:n]
        elif path == "rotation":
            rot_tracks[bi] = arr[:n]

    return times, hips_trans, rot_tracks, anim.get("extras") or {}


def _compute_quat_energy(rot_tracks: np.ndarray, fps: float = 60.0) -> np.ndarray:
    n = rot_tracks.shape[1]
    if n < 3:
        return np.zeros(n, dtype=np.float64)
    vel = np.zeros(n - 1, dtype=np.float64)
    for bi in _MAJOR_BONES:
        dots = np.clip(np.abs(np.sum(rot_tracks[bi, :-1] * rot_tracks[bi, 1:], axis=-1)), 0.0, 1.0)
        vel += 2.0 * np.arccos(dots) * fps
    energy = np.concatenate([[vel[0]], vel])
    win = max(5, int(round(fps * 0.25)) | 1)
    return np.convolve(energy, np.ones(win) / win, mode="same")


def _find_complete_phrase_window(
    energy: np.ndarray,
    fps: float,
    cat: str,
    min_dur: float = 1.0,
    max_dur: float = 4.5,
) -> Tuple[int, int]:
    """Preserve complete moves:
    - If clip <= max_dur: only trim dead stillness at start/end so the full move stays intact.
    - If clip > max_dur: pick the highest-energy phrase [2.0s..max_dur] and expand/snap
      its boundaries to real stillness/pause valleys so it starts & ends on clean transitions.
    """
    n = len(energy)
    total_dur = (n - 1) / max(fps, 1.0)
    idle_thr = 3.5 if cat == "taiji" else 6.0
    min_f = int(round(min_dur * fps))
    max_f = int(round(max_dur * fps))

    # 1. Short/medium clip: keep the whole performance, just trim leading/trailing stillness
    if total_dur <= max_dur:
        active = np.where(energy >= idle_thr)[0]
        if len(active) == 0:
            return 0, n - 1
        pad = int(round(0.15 * fps))
        i0 = max(0, int(active[0]) - pad)
        i1 = min(n - 1, int(active[-1]) + pad)
        if i1 - i0 < min_f:
            return 0, n - 1
        return i0, i1

    # 2. Long routine (> max_dur): find strongest ~3.0s core, then snap both edges to pause valleys
    core_f = max(min_f, min(n - 1, int(round(3.0 * fps))))
    csum = np.concatenate([[0.0], np.cumsum(energy)])
    scores = csum[core_f:] - csum[:-core_f]
    i0 = int(np.argmax(scores))
    i1 = min(n - 1, i0 + core_f)

    # Snap i0 & i1 to lowest-energy pause/transition within +/-0.6s (clamped to [min_dur, max_dur])
    snap_pad = int(round(0.60 * fps))
    s_lo = max(0, i0 - snap_pad)
    s_hi = min(i1 - min_f, i0 + snap_pad)
    if s_hi > s_lo:
        i0 = s_lo + int(np.argmin(energy[s_lo : s_hi + 1]))

    e_lo = max(i0 + min_f, i1 - snap_pad)
    e_hi = min(n - 1, min(i0 + max_f, i1 + snap_pad))
    if e_hi > e_lo:
        i1 = e_lo + int(np.argmin(energy[e_lo : e_hi + 1]))

    return i0, i1


def _max_joint_excursion_deg(rot_tracks: np.ndarray) -> float:
    """Measure the maximum rotation angle (deg) from frame 0 across all major joints."""
    max_deg = 0.0
    for bi in _MAJOR_BONES:
        q = rot_tracks[bi]
        dots = np.clip(np.abs(np.sum(q * q[0:1], axis=-1)), 0.0, 1.0)
        ang = float(np.degrees(2.0 * np.arccos(dots)).max())
        if ang > max_deg:
            max_deg = ang
    return max_deg


def _build_trimmed_clip(
    clip_name: str,
    slot: str,
    title: str,
    cat: str,
    times: np.ndarray,
    hips_trans: np.ndarray,
    rot_tracks: np.ndarray,
    i0: int,
    i1: int,
) -> AnimationClip:
    t_sub = (times[i0 : i1 + 1] - times[i0]).copy()
    h_sub = hips_trans[i0 : i1 + 1].copy()
    r_sub = rot_tracks[:, i0 : i1 + 1, :].copy()

    # Re-align frame 0 facing yaw to +Z
    R0 = quat_to_mat(r_sub[0, 0])
    fwd0 = R0 @ np.array([0.0, 0.0, 1.0])
    yaw0_deg = math.degrees(math.atan2(fwd0[0], fwd0[2]))
    R_align = rot_y(-yaw0_deg)
    for f in range(r_sub.shape[1]):
        R_new = R_align @ quat_to_mat(r_sub[0, f])
        q_new = mat_to_quat(R_new)
        if f > 0 and np.dot(q_new, r_sub[0, f - 1]) < 0.0:
            q_new = -q_new
        r_sub[0, f] = q_new

    # Re-ground lowest ankle in trimmed window to ANKLE_GROUND_Y (0.08m)
    min_ys = []
    for f in range(len(t_sub)):
        wP, _ = fk_from_channels(h_sub[f], r_sub[:, f])
        min_ys.append(min(wP[16, 1], wP[19, 1]))
    h_sub[:, 1] += ANKLE_GROUND_Y - float(np.min(min_ys))

    dur = float(t_sub[-1])
    desc, usage = _translate_title(title, cat, dur, slot)

    clip = AnimationClip(
        name=clip_name[:31],
        slot=slot,
        duration=dur,
        loop=False,
        description=desc,
        keyframes=[],
        tags=["kungfubot", "curated", cat, slot],
        times=t_sub,
        hips_trans=h_sub,
        rot_tracks=r_sub,
    )
    clip.ai_usage = usage
    return clip


def main() -> int:
    parser = argparse.ArgumentParser(description="Filter, phrase-trim, audit, and preview KungFuAthleteBot GLBs.")
    parser.add_argument("--cats", default="sword,saber,spear_staff,taiji,fist,jump", help="Comma-separated categories")
    parser.add_argument("--top", type=int, default=9999, help="Max clips per category (default all passing)")
    parser.add_argument("--min-dur", type=float, default=1.0, help="Min trimmed duration (s)")
    parser.add_argument("--max-dur", type=float, default=4.5, help="Max complete-phrase duration (s)")
    parser.add_argument("--max-step", type=float, default=26.0, help="Max allowed per-frame joint step (deg)")
    parser.add_argument("--min-swing", type=float, default=40.0, help="Min joint excursion (deg) to reject frozen poses")
    parser.add_argument("--preview", action="store_true", help="Render 3D preview contact sheets per category")
    args = parser.parse_args()

    wanted_cats = {c.strip() for c in args.cats.split(",") if c.strip()}
    cat_data = json.loads((KUNG_FU_ROOT / "catalog.json").read_text(encoding="utf-8"))

    by_cat: Dict[str, List[dict]] = {c: [] for c in wanted_cats}
    for entry in cat_data["clips"]:
        if entry.get("status") not in ("ok", "skipped"):
            continue
        cat = _categorize(entry.get("title", ""), entry.get("subset", ""))
        if cat in by_cat:
            by_cat[cat].append(entry)

    # Clean previous curated output so stale/rejected files never linger
    if CURATED_ROOT.exists():
        for old_glb in CURATED_ROOT.rglob("*.glb"):
            old_glb.unlink()
    CURATED_ROOT.mkdir(parents=True, exist_ok=True)
    summary_rows = []

    for cat in sorted(wanted_cats):
        entries = by_cat.get(cat, [])
        print(f"\n=== Category '{cat}' ({len(entries)} candidates) ===")
        scored: List[Tuple[float, AnimationClip, dict, str, str]] = []
        rejected_static = 0
        rejected_glitch = 0

        for entry in entries:
            glb_path = _REPO_ROOT / entry["glb"]
            if not glb_path.exists():
                continue
            times, hips, rots, _ = _load_single_clip_glb(glb_path)
            if len(times) < 36 or times[-1] < 0.8:
                continue

            fps = (len(times) - 1) / max(float(times[-1]), 1e-4)
            energy = _compute_quat_energy(rots, fps=fps)
            i0, i1 = _find_complete_phrase_window(energy, fps, cat, args.min_dur, args.max_dur)

            cid = entry["id"]
            sub_tag = entry["subset"][0]
            slot = entry.get("slot", "custom")
            if cat == "jump" and slot == "kick":
                slot = "jump"
            cname = f"kf_{cat[:3]}_{sub_tag}_{cid}"[:31]
            clip = _build_trimmed_clip(
                cname, slot, entry.get("title", ""), cat,
                times, hips, rots, i0, i1,
            )

            # Reject frozen / near-static poses
            swing_deg = _max_joint_excursion_deg(clip.rot_tracks)
            win_energy = float(np.mean(energy[i0 : i1 + 1]))
            min_energy = 6.0 if cat == "taiji" else 11.0
            if swing_deg < args.min_swing or win_energy < min_energy:
                rejected_static += 1
                continue

            audit = verify_clip(clip)
            max_step = float(audit["max_step_deg"])
            if max_step > args.max_step:
                rejected_glitch += 1
                continue

            hip_range = float(np.max(clip.hips_trans[:, 1]) - np.min(clip.hips_trans[:, 1]))
            score = win_energy + 15.0 * hip_range - 0.4 * max_step
            scored.append((score, clip, audit, f"[{i0/fps:.2f}s..{i1/fps:.2f}s]", entry.get("title", "")))

        scored.sort(key=lambda x: x[0], reverse=True)
        top_items = scored[: args.top]
        print(
            f"  Passed: {len(scored)} | Rejected static/low-motion: {rejected_static} | "
            f"Rejected glitch: {rejected_glitch} | Exporting: {len(top_items)}"
        )

        cat_dir = CURATED_ROOT / cat
        cat_dir.mkdir(parents=True, exist_ok=True)
        cat_clips: List[AnimationClip] = []

        for rank, (score, clip, audit, src_win, raw_title) in enumerate(top_items, 1):
            export_standalone_glb([clip], cat_dir / f"{clip.name}.glb")
            cat_clips.append(clip)
            if rank <= 10:
                print(
                    f"  #{rank:2d} {clip.name:18s} score={score:5.1f} dur={clip.duration:.2f}s "
                    f"maxStep={audit['max_step_deg']:4.1f}deg {src_win} | {clip.description[:52]}"
                )
            summary_rows.append([
                cat, rank, clip.name, clip.slot, round(clip.duration, 2),
                round(float(audit["max_step_deg"]), 1), round(score, 1),
                src_win, str((cat_dir / f"{clip.name}.glb").relative_to(_REPO_ROOT)),
                clip.description, clip.ai_usage, raw_title,
            ])

        if cat_clips:
            pack_path = cat_dir / f"{cat}_pack.glb"
            export_standalone_glb(cat_clips, pack_path)
            if args.preview:
                body_glb = _REPO_ROOT / "assets/characters/bodies/male_body.glb"
                weapon_glb = _REPO_ROOT / "assets/characters/equipment/weapons/kiem_thuan_thien.glb"
                rows = []
                for c in cat_clips[:12]:
                    hide_sword = cat not in ("sword", "saber")
                    if hide_sword and "taiji" not in c.tags:
                        c.tags.append("taiji")
                    rows.append(render_clip_strip(c, body_glb, weapon_glb, n_panels=6, panel_w=160, panel_h=190))
                    if hide_sword and "taiji" in c.tags:
                        c.tags.remove("taiji")
                sheet = np.concatenate(rows, axis=0)
                sheet_path = CURATED_ROOT / f"{cat}_sheet.png"
                write_png(sheet_path, sheet)

    csv_path = CURATED_ROOT / "curated_catalog.csv"
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow([
            "category", "rank", "clip_name", "slot", "duration_sec", "max_step_deg",
            "score", "source_window", "glb", "description", "ai_usage", "raw_title",
        ])
        w.writerows(summary_rows)
    print(f"\nDONE! Curated {len(summary_rows)} clean complete clips -> {CURATED_ROOT} ({csv_path})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

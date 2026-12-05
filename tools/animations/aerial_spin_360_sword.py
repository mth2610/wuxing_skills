#!/usr/bin/env python3
"""
tools/animations/aerial_spin_360_sword.py — Signature Wuxia 360° Aerial Spinning Sword Slash

Standalone, dedicated generator for a single showpiece animation: `sword_aerial_spin_360`
(Toàn Phong Phi Không Trảm — 360° Aerial Whirlwind Slash).

Choreography & Physics (1.35s @ 60 FPS = 82 frames):
  1. Deep Coiled Anticipation (0.00..0.24s): Explosive crouch (hips 0.62m), -52° wind-up.
  2. Soaring Launch & Asymmetric Tuck (0.24..0.44s): Parabolic leap (+0.65m height),
     banked martial aerial tilt (+16° roll), left knee tucked high, right leg trailing.
  3. Apex 360° Full-Extension Halo Cleave (0.44..0.76s): Full-arm + 0.85m blade carving a
     tilted 1.4m aerial ring, left Kiếm Quyết counter-sweeping, natural head spotting.
  4. Scissor Descent & Impact Finishing Cut (0.76..0.96s): Overshoot to 392° + crisp
     diagonal finishing slash synced with landing contact.
  5. Shock-Absorbing Crouch & Heroic Settle (0.96..1.35s): Deep compression (0.66m) ->
     elastic rise back to poised sword guard.

Usage:
    python3 tools/animations/aerial_spin_360_sword.py
    python3 tools/animations/aerial_spin_360_sword.py --preview /tmp/aerial_spin_360.png
    python3 tools/animations/aerial_spin_360_sword.py --install
"""

from __future__ import annotations

import argparse
from dataclasses import replace
import math
import sys
from pathlib import Path
import numpy as np

_ANIM_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _ANIM_DIR.parent.parent
if str(_REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(_REPO_ROOT))

from tools.animations.rig_core import (
    ANKLE_GROUND_Y,
    GAME_MIXAMO_52,
    AnimationClip,
    Keyframe,
    PoseSpec,
    euler_yxz,
    export_standalone_glb,
    mat_to_quat,
    merge_clips_into_bank,
    quat_slerp,
    render_clip_strip,
    rot_x,
    rot_y,
    sample_clip,
    solve_pose,
    v_norm,
    verify_clip,
    write_png,
)


def _smoothstep(value: float) -> float:
    u = float(np.clip(value, 0.0, 1.0))
    return u * u * (3.0 - 2.0 * u)


# Kinetic-chain phase lag (in 60fps frames): head spots early, wrist & blade whip last!
_AERIAL_LAG = {
    1:  0.8,   # Spine
    2:  1.6,   # Spine1
    3:  2.4,   # Spine2
    4: -1.0,   # Neck (leads turn)
    5: -1.5,   # Head (spots landing target early)
    6:  2.8,   # LeftShoulder
    7:  3.6,   # LeftArm
    8:  4.6,   # LeftForeArm
    9:  5.4,   # LeftHand (Kiếm Quyết trails)
    10: 2.8,   # RightShoulder
    11: 3.6,   # RightArm
    12: 4.8,   # RightForeArm
    13: 6.0,   # RightHand (sword whips last!)
}


def _apply_kinetic_lag(clip: AnimationClip) -> AnimationClip:
    n = clip.rot_tracks.shape[1]
    src = clip.rot_tracks.copy()
    dst = clip.rot_tracks.copy()
    for bi, lag in _AERIAL_LAG.items():
        for f in range(n):
            edge_w = min(_smoothstep(f / 5.0), _smoothstep((n - 1 - f) / 5.0))
            eff = float(np.clip(f - lag * edge_w, 0.0, n - 1.0))
            i0 = int(math.floor(eff))
            i1 = min(n - 1, i0 + 1)
            dst[bi, f] = quat_slerp(src[bi, i0], src[bi, i1], eff - i0)
    clip.rot_tracks = dst
    return clip


class AerialSpin360Clip(AnimationClip):
    """Parabolic-gravity + banked-aerial + pointed-toe 360° spinning sword slash sampler."""

    polish_root = False
    polish_bones = range(1, 14)

    def sample_pose(self, pose: PoseSpec, state: dict, time: float):
        body = rot_y(pose.hips_yaw)

        # True parabolic gravity boost during airborne window [0.24s .. 0.92s]
        t_takeoff, t_land = 0.24, 0.92
        air_u = 0.0
        if t_takeoff < time < t_land:
            s = (time - t_takeoff) / (t_land - t_takeoff)
            air_u = 4.0 * s * (1.0 - s)  # smooth parabola peaking 1.0 at mid-flight

        # Hips Y blends keyframed crouch/launch with crisp parabolic hang-time apex (~1.30m)
        hip_y = float(pose.hips_y + 0.08 * air_u)
        hips_rot = euler_yxz(pose.hips_yaw, pose.hips_pitch, pose.hips_roll)

        # Feet transform cleanly in body space during aerial spin; lift with parabolic arc
        feet = [body @ np.array(f, dtype=np.float64) for f in (pose.l_foot_pos, pose.r_foot_pos)]
        targets = {}
        air_weights = []

        for i, (side, thigh_idx) in enumerate((("l", 14), ("r", 17))):
            foot = feet[i].copy()
            if air_u > 0.0:
                foot[1] += 0.08 * air_u
            foot[1] = max(ANKLE_GROUND_Y, foot[1])
            yaw = getattr(pose, f"{side}_foot_yaw") + pose.hips_yaw

            # Only clamp hip_y to leg reach when actually planted near the ground
            hip_off = hips_rot @ np.array(GAME_MIXAMO_52[thigh_idx][3], dtype=np.float64)
            horiz = float(np.linalg.norm((foot - hip_off)[[0, 2]]))
            if foot[1] < 0.14:
                max_reach = 0.805
                ceiling = foot[1] - hip_off[1] + math.sqrt(max(0.0, max_reach * max_reach - horiz * horiz))
                hip_y = min(hip_y, ceiling)

            targets[f"{side}_foot_pos"] = tuple(foot)
            targets[f"{side}_foot_yaw"] = yaw
            air_weights.append(_smoothstep((foot[1] - 0.14) / 0.24))

        # Knee poles aligned cleanly with instep direction (prevents knee collapse on high tuck)
        for side, thigh_idx in (("l", 14), ("r", 17)):
            foot = np.array(targets[f"{side}_foot_pos"], dtype=np.float64)
            hip = np.array([0.0, hip_y, 0.0], dtype=np.float64) + hips_rot @ np.array(GAME_MIXAMO_52[thigh_idx][3], dtype=np.float64)
            fwd = rot_y(targets[f"{side}_foot_yaw"])[:, 2]
            axis = foot - hip
            bend = -axis[1] * fwd + np.array([0.0, float(np.dot(axis, fwd)), 0.0], dtype=np.float64)
            targets[f"{side}_knee_pole"] = tuple(hip + v_norm(bend))

        # Dynamic clavicle participation for powerful full-extension sword reach
        r_elev = float(np.clip((pose.r_hand_pos[1] - (hip_y + 0.18)) * 22.0, -8.0, 22.0))
        l_elev = float(np.clip((pose.l_hand_pos[1] - (hip_y + 0.18)) * 18.0, -8.0, 18.0))

        grounded = replace(
            pose,
            **targets,
            hips_y=hip_y,
            head_world_space=False,  # Head ALWAYS rotates naturally with spin & spots landing!
            r_shoulder_lift=pose.r_shoulder_lift + r_elev * 0.55,
            l_shoulder_lift=pose.l_shoulder_lift + l_elev * 0.45,
            feet_in_body_space=False,
            l_hand_pose="sword_finger",
            r_hand_pose="sword_grip",
        )

        hips, quats, _, _ = solve_pose(grounded, state=state)

        # Pointed acrobatic wuxia toes/insteps while airborne
        pointed_q = mat_to_quat(rot_x(32.0))
        for foot_idx, air_w in zip((16, 19), air_weights):
            if air_w > 1e-3:
                quats[foot_idx] = quat_slerp(quats[foot_idx], pointed_q, air_w * 0.90)
        for toe_idx, air_w in zip((50, 51), air_weights):
            quats[toe_idx] = mat_to_quat(rot_x(-90.0 - 18.0 * air_w))

        return hips, quats


def _kf(t: float, ease: str = "flow", **kwargs) -> Keyframe:
    base = PoseSpec(
        hips_y=0.830,
        hips_yaw=0.0,
        hips_pitch=5.0,
        hips_roll=0.0,
        torso_yaw=10.0,
        torso_pitch=5.0,
        torso_roll=0.0,
        head_yaw=0.0,
        head_pitch=-2.0,
        head_world_space=False,
        l_shoulder_lift=-4.0,
        l_shoulder_fwd=4.0,
        r_shoulder_lift=-4.0,
        r_shoulder_fwd=6.0,
        r_hand_pos=(-0.24, 1.00, 0.30),
        r_elbow_pole=(-0.58, 0.84, -0.10),
        blade_dir=(0.14, 0.20, 0.97),
        blade_edge=(0.0, 1.0, 0.0),
        l_hand_pos=(0.24, 1.18, 0.28),
        l_elbow_pole=(0.62, 0.94, -0.14),
        l_hand_dir=(0.10, 0.22, 0.97),
        l_hand_up=(0.0, 1.0, 0.0),
        l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.22),
        l_foot_yaw=10.0,
        r_foot_pos=(-0.20, ANKLE_GROUND_Y, -0.22),
        r_foot_yaw=-30.0,
        local_body_space=True,
        feet_in_body_space=True,
        l_hand_pose="sword_finger",
        r_hand_pose="sword_grip",
    )
    return Keyframe(t, replace(base, **kwargs), ease=ease)


def build_aerial_spin_360_clip(fps: int = 60) -> AerialSpin360Clip:
    clip = AerialSpin360Clip(
        name="sword_aerial_spin_360",
        slot="sword_jump_slash",
        duration=1.35,
        loop=False,
        tags=["sword", "aerial", "360", "spin", "whirlwind", "jump_slash", "wuxia", "finisher"],
        description=(
            "Toan Phong Phi Khong Tram (360-degree aerial spinning sword slash): deep coiled crouch "
            "exploding into a soaring banked 360-degree mid-air whirlwind with asymmetric wuxia knee tuck, "
            "full-extension circular blade halo, natural head spotting, and an impact-heavy diagonal landing cut."
        ),
        keyframes=[
            # 1. Poised ready stance
            _kf(0.00, "ease_in",
                hips_y=0.830, hips_yaw=-14.0, torso_yaw=10.0, head_yaw=4.0,
                r_hand_pos=(-0.24, 1.00, 0.30), blade_dir=(0.14, 0.20, 0.97),
                l_hand_pos=(0.24, 1.18, 0.28)),

            # 2. Deep coiled anticipation crouch (drawn bowstring before takeoff!)
            _kf(0.22, "heavy_drop",
                hips_y=0.635, hips_yaw=-54.0, hips_pitch=14.0, hips_roll=-7.0,
                torso_yaw=-30.0, torso_pitch=22.0, torso_roll=-6.0,
                head_yaw=56.0, head_pitch=-12.0,
                l_foot_pos=(0.22, ANKLE_GROUND_Y, 0.26), l_foot_yaw=16.0,
                r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.24), r_foot_yaw=-38.0,
                r_hand_pos=(-0.44, 0.72, -0.02), r_elbow_pole=(-0.62, 0.66, -0.32),
                blade_dir=(-0.78, -0.24, 0.58), blade_edge=(0.0, 1.0, 0.0),
                l_hand_pos=(0.04, 0.92, 0.38), l_elbow_pole=(0.50, 0.78, 0.04),
                l_hand_dir=(-0.35, 0.08, 0.93)),

            # 3. Explosive takeoff & rising aerial bank (left knee tucks high, right leg trails!)
            _kf(0.42, "snap",
                hips_y=1.140, hips_yaw=85.0, hips_pitch=10.0, hips_roll=15.0,
                torso_yaw=34.0, torso_pitch=8.0, torso_roll=10.0,
                head_yaw=20.0, head_pitch=-4.0,
                l_foot_pos=(0.16, 0.72, 0.28), l_foot_yaw=14.0,
                r_foot_pos=(-0.22, 0.42, -0.26), r_foot_yaw=-24.0,
                r_hand_pos=(-0.48, 1.44, 0.26), r_elbow_pole=(-0.72, 1.28, -0.10),
                blade_dir=(-0.62, 0.20, 0.76), blade_edge=(0.0, 0.95, 0.30),
                l_hand_pos=(0.44, 1.50, -0.04), l_elbow_pole=(0.66, 1.32, -0.26),
                l_hand_dir=(0.68, 0.40, -0.61)),

            # 4. Apex hang-time 360° full-extension horizontal-diagonal whirlwind cleave!
            _kf(0.64, "whip",
                hips_y=1.220, hips_yaw=225.0, hips_pitch=6.0, hips_roll=13.0,
                torso_yaw=42.0, torso_pitch=10.0, torso_roll=8.0,
                head_yaw=26.0, head_pitch=4.0,
                l_foot_pos=(0.18, 0.80, 0.30), l_foot_yaw=12.0,
                r_foot_pos=(-0.24, 0.50, -0.24), r_foot_yaw=-26.0,
                r_hand_pos=(-0.12, 1.40, 0.56), r_elbow_pole=(-0.60, 1.30, 0.08),
                blade_dir=(0.42, 0.04, 0.91), blade_edge=(0.0, 0.85, 0.52),
                l_hand_pos=(0.46, 1.56, -0.10), l_elbow_pole=(0.68, 1.38, -0.30),
                l_hand_dir=(0.72, 0.34, -0.60)),

            # 5. Scissor-leg descent whipping blade across front-left into landing cleave
            _kf(0.84, "snap",
                hips_y=0.980, hips_yaw=348.0, hips_pitch=10.0, hips_roll=-8.0,
                torso_yaw=32.0, torso_pitch=16.0, torso_roll=-6.0,
                head_yaw=-24.0, head_pitch=8.0,
                l_foot_pos=(0.18, 0.30, 0.32), l_foot_yaw=8.0,
                r_foot_pos=(-0.24, 0.24, -0.28), r_foot_yaw=-34.0,
                r_hand_pos=(0.24, 1.18, 0.48), r_elbow_pole=(-0.24, 1.14, 0.22),
                blade_dir=(0.70, -0.26, 0.66), blade_edge=(0.0, 0.92, -0.38),
                l_hand_pos=(0.42, 1.38, -0.12), l_elbow_pole=(0.64, 1.20, -0.28),
                l_hand_dir=(0.62, 0.44, -0.65)),

            # 6. Heavy shock-absorbing landing crouch + decisive low follow-through overshoot (388°)
            _kf(1.02, "heavy_drop",
                hips_y=0.665, hips_yaw=388.0, hips_pitch=14.0, hips_roll=-9.0,
                torso_yaw=26.0, torso_pitch=20.0, torso_roll=-6.0,
                head_yaw=-38.0, head_pitch=2.0,
                l_foot_pos=(0.20, ANKLE_GROUND_Y, 0.34), l_foot_yaw=6.0,
                r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.30), r_foot_yaw=-42.0,
                r_hand_pos=(0.28, 0.78, 0.44), r_elbow_pole=(-0.12, 0.86, 0.18),
                blade_dir=(0.74, -0.28, 0.61), blade_edge=(0.0, 0.90, -0.44),
                l_hand_pos=(0.38, 1.16, -0.08), l_elbow_pole=(0.66, 0.98, -0.24),
                l_hand_dir=(0.56, 0.48, -0.67)),

            # 7. Smooth recovery transition (prevents left-arm pole snap)
            _kf(1.18, "flow",
                hips_y=0.770, hips_yaw=370.0, hips_pitch=8.0, hips_roll=-3.0,
                torso_yaw=16.0, torso_pitch=10.0, torso_roll=-2.0,
                head_yaw=-14.0, head_pitch=0.0,
                l_foot_pos=(0.19, ANKLE_GROUND_Y, 0.28), l_foot_yaw=8.0,
                r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.26), r_foot_yaw=-36.0,
                r_hand_pos=(-0.04, 0.92, 0.38), r_elbow_pole=(-0.44, 0.86, 0.02),
                blade_dir=(0.42, -0.02, 0.91), blade_edge=(0.0, 0.98, -0.18),
                l_hand_pos=(0.32, 1.18, 0.12), l_elbow_pole=(0.64, 0.96, -0.18),
                l_hand_dir=(0.32, 0.32, 0.89)),

            # 8. Elastic recoil & rise back to poised Wuxia sword guard (360°)
            _kf(1.35, "ease_out",
                hips_y=0.830, hips_yaw=360.0, hips_pitch=5.0, hips_roll=0.0,
                torso_yaw=10.0, torso_pitch=5.0, torso_roll=0.0,
                head_yaw=0.0, head_pitch=-2.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.22), l_foot_yaw=10.0,
                r_foot_pos=(-0.20, ANKLE_GROUND_Y, -0.22), r_foot_yaw=-30.0,
                r_hand_pos=(-0.24, 1.00, 0.30), blade_dir=(0.14, 0.20, 0.97),
                l_hand_pos=(0.24, 1.18, 0.28)),
        ],
        smooth_passes=2,
    )
    clip.ai_usage = (
        "Use for high-spectacle 360-degree aerial spinning sword slash, jump-attack finisher "
        "(CHAR_ANIM_SWORD_JUMP_SLASH), or signature wuxia whirlwind cleave."
    )
    sample_clip(clip, fps=fps)
    return _apply_kinetic_lag(clip)


def main() -> int:
    parser = argparse.ArgumentParser(description="Generate signature 360° aerial spinning sword slash.")
    parser.add_argument("--fps", type=int, default=60)
    parser.add_argument("--out", type=Path, default=_ANIM_DIR / "out/aerial_spin_360/sword_aerial_spin_360.glb")
    parser.add_argument("--preview", type=Path, default=None, help="Optional PNG contact sheet path")
    parser.add_argument("--install", action="store_true", help="Install into humanoid_anims.glb")
    args = parser.parse_args()

    clip = build_aerial_spin_360_clip(fps=args.fps)
    audit = verify_clip(clip)
    status = "PASS" if audit["ok"] else "FAIL"
    print(
        f"[{status}] {clip.name} slot={clip.slot} dur={clip.duration:.2f}s f={audit['frames']} "
        f"footY={audit['stance_y']} tipMinY={audit['blade_tip_min_y']:.2f}m "
        f"tipMaxZ={audit['blade_tip_max_z']:+.2f}m maxStep={audit['max_step_deg']:.1f}deg"
    )
    for err in audit["errors"][:8]:
        print(f"  ERR: {err}")

    export_standalone_glb([clip], args.out)
    print(f"Exported standalone GLB -> {args.out}")

    if args.preview is not None:
        body_glb = _REPO_ROOT / "assets/characters/bodies/humanoid/male_body.glb"
        weapon_glb = _REPO_ROOT / "assets/characters/equipment/weapons/kiem_thuan_thien.glb"
        strip = render_clip_strip(clip, body_glb, weapon_glb, n_panels=10, panel_w=200, panel_h=240)
        write_png(args.preview, strip)
        print(f"Rendered 10-panel 3D preview sheet ({strip.shape[1]}x{strip.shape[0]}) -> {args.preview}")

    if not audit["ok"]:
        return 2

    if args.install:
        bank_path = _REPO_ROOT / "assets/characters/animations/humanoid_anims.glb"
        tool_path = _REPO_ROOT / "tools/animation_manager/humanoid_anims.glb"
        rep, add, total = merge_clips_into_bank(bank_path, [clip])
        merge_clips_into_bank(tool_path, [clip])
        print(f"Installed into {bank_path}: replaced={rep}, added={add}, total_clips={total}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""
tools/animations/taiji_sword_anims.py — 10-Clip Mixamo-Calibrated Taiji Swordsmanship (Thái Cực Kiếm Pháp)

Combat-only Taiji Sword forms (no idle/walk) engineered to match real Mixamo mocap dynamics:
  - True Kinetic-Chain Phase Lag (post-sample SLERP shift):
      Head leads (-1.5f) -> Hips/Legs drive (0f) -> Spine/Chest trail (+1..3f) ->
      Shoulders (+3.5f) -> Arms (+4.5f) -> Forearms (+6f) -> Wrists/Blade whip last (+7.5f)
  - Natural Head Tracking: head_world_space=False so 360° spins & torso turns rotate the head
    organically with martial spotting (never gimbal-locked at world 0°)
  - Real Mixamo Anticipation -> Whip/Snap -> Overshoot -> Elastic Settle timing warps
  - Active Martial Footwork: real stepping, pivot turns, Cung Bộ / Hư Bộ / Phốc Bộ / Độc Lập Bộ
    with dynamic ankle pitch/roll & soft knees (Hips Y in Mixamo range 0.69..0.89m)
  - Authentic Wuxia Hands: RightHand = sword_grip, LeftHand = sword_finger (Kiếm Quyết)

Run:
    python3 tools/animations/generate_animations.py --weapon taiji_sword
    python3 tools/animations/generate_animations.py --weapon taiji_sword --install
"""

from __future__ import annotations

from dataclasses import replace
import math
from typing import List
import numpy as np

from .rig_core import (
    ANKLE_GROUND_Y,
    GAME_MIXAMO_52,
    AnimationClip,
    Keyframe,
    PoseSpec,
    euler_yxz,
    mat_to_quat,
    quat_slerp,
    rot_x,
    rot_y,
    sample_clip,
    solve_pose,
    v_norm,
)


def _smoothstep(value: float) -> float:
    u = float(np.clip(value, 0.0, 1.0))
    return u * u * (3.0 - 2.0 * u)


# Per-bone kinetic-chain phase lag (in 60fps frames).
# Negative = leads the motion (eyes/head spot into the turn); positive = trails & whips!
_KINETIC_LAG_FRAMES = {
    1:  1.0,   # Spine
    2:  2.0,   # Spine1
    3:  3.0,   # Spine2
    4: -1.0,   # Neck (leads turn slightly)
    5: -1.5,   # Head (martial spotting)
    6:  3.5,   # LeftShoulder
    7:  4.5,   # LeftArm
    8:  6.0,   # LeftForeArm
    9:  7.0,   # LeftHand (Kiếm Quyết follows through)
    10: 3.5,   # RightShoulder
    11: 4.5,   # RightArm
    12: 6.0,   # RightForeArm
    13: 7.5,   # RightHand (sword wrist whips last!)
}


def _apply_kinetic_chain_lag(clip: AnimationClip) -> AnimationClip:
    """Apply fractional-frame SLERP phase lag so hips drive, spine follows, and wrist whips last."""
    n = clip.rot_tracks.shape[1]
    if n < 12:
        return clip
    src = clip.rot_tracks.copy()
    dst = clip.rot_tracks.copy()

    for bone_idx, lag_f in _KINETIC_LAG_FRAMES.items():
        for f in range(n):
            # Smoothly taper lag to 0 at start & end (first/last 6 frames) so endpoints stay crisp
            edge_w = min(_smoothstep(f / 6.0), _smoothstep((n - 1 - f) / 6.0))
            eff_f = float(np.clip(f - lag_f * edge_w, 0.0, n - 1.0))
            i0 = int(math.floor(eff_f))
            i1 = min(n - 1, i0 + 1)
            frac = eff_f - i0
            dst[bone_idx, f] = quat_slerp(src[bone_idx, i0], src[bone_idx, i1], frac)

    clip.rot_tracks = dst
    return clip


class TaijiSwordClip(AnimationClip):
    """Mixamo-calibrated Taiji Swordsmanship sampler with active footwork & organic weight shift."""

    polish_root = False
    polish_bones = range(1, 14)

    def sample_pose(self, pose: PoseSpec, state: dict, time: float):
        is_spin = pose.feet_in_body_space
        body = rot_y(pose.hips_yaw) if is_spin else np.eye(3)

        # Subtle organic breathing / weight-cadence wave
        phase = math.pi * time / max(self.duration, 1e-3)
        breath_y = 0.005 * math.sin(2.0 * phase)

        hips_pitch = pose.hips_pitch * 0.85
        hips_roll = pose.hips_roll
        hips_rot = euler_yxz(pose.hips_yaw, hips_pitch, hips_roll)

        # Keep hips rooted inside real Mixamo sword mocap range [0.67..0.89m]
        hip_y = float(np.clip(pose.hips_y + breath_y, 0.67, 0.89))

        feet = [body @ np.array(f, dtype=np.float64) for f in (pose.l_foot_pos, pose.r_foot_pos)]
        targets = {}
        air_weights = []

        for i, (side, thigh_idx) in enumerate((("l", 14), ("r", 17))):
            foot = feet[i].copy()
            yaw = getattr(pose, f"{side}_foot_yaw") + (pose.hips_yaw if is_spin else 0.0)
            foot[1] = max(ANKLE_GROUND_Y, foot[1])

            # Leg-reach ceiling (0.805m) guarantees soft martial knees on planted feet
            hip_off = hips_rot @ np.array(GAME_MIXAMO_52[thigh_idx][3], dtype=np.float64)
            horiz = float(np.linalg.norm((foot - hip_off)[[0, 2]]))
            if foot[1] < 0.16:
                max_reach = 0.805
                ceiling = foot[1] - hip_off[1] + math.sqrt(max(0.0, max_reach * max_reach - horiz * horiz))
                hip_y = min(hip_y, ceiling)

            targets[f"{side}_foot_pos"] = tuple(foot)
            targets[f"{side}_foot_yaw"] = yaw
            air_weights.append(_smoothstep((foot[1] - 0.13) / 0.28))

        # Solve knee pole naturally along instep direction
        for side, thigh_idx in (("l", 14), ("r", 17)):
            foot = np.array(targets[f"{side}_foot_pos"], dtype=np.float64)
            hip = np.array([0.0, hip_y, 0.0], dtype=np.float64) + hips_rot @ np.array(GAME_MIXAMO_52[thigh_idx][3], dtype=np.float64)
            fwd = rot_y(targets[f"{side}_foot_yaw"])[:, 2]
            axis = foot - hip
            bend = -axis[1] * fwd + np.array([0.0, float(np.dot(axis, fwd)), 0.0], dtype=np.float64)
            targets[f"{side}_knee_pole"] = tuple(hip + v_norm(bend))

        # Mixamo-style clavicle participation following hand height & reach
        r_arm_elev = float(np.clip((pose.r_hand_pos[1] - 1.02) * 20.0, -8.0, 18.0))
        l_arm_elev = float(np.clip((pose.l_hand_pos[1] - 1.02) * 16.0, -8.0, 15.0))
        r_arm_reach = float(np.clip((pose.r_hand_pos[2] - 0.25) * 22.0, -10.0, 16.0))

        grounded = replace(
            pose,
            **targets,
            hips_y=hip_y,
            hips_pitch=hips_pitch,
            hips_roll=hips_roll,
            head_world_space=False,  # CRITICAL: Head rotates naturally with body (fixes 360° owl-head!)
            r_shoulder_lift=pose.r_shoulder_lift + r_arm_elev * 0.55,
            r_shoulder_fwd=pose.r_shoulder_fwd + r_arm_reach * 0.45,
            l_shoulder_lift=pose.l_shoulder_lift + l_arm_elev * 0.45,
            feet_in_body_space=False,
            l_hand_pose="sword_finger",
            r_hand_pose="sword_grip",
        )

        hips, quats, _, _ = solve_pose(grounded, state=state)

        # Expressive ankle pitch on lifted/stepping feet
        lifted_foot_q = mat_to_quat(rot_x(20.0))
        for foot_idx, air_w in zip((16, 19), air_weights):
            if air_w > 1e-3:
                quats[foot_idx] = quat_slerp(quats[foot_idx], lifted_foot_q, air_w * 0.85)

        for toe_idx, air_w in zip((50, 51), air_weights):
            quats[toe_idx] = mat_to_quat(rot_x(-90.0 - 12.0 * air_w))

        return hips, quats


def _kf(t: float, ease: str = "flow", tension: float = 0.0, **kwargs) -> Keyframe:
    base = PoseSpec(
        hips_y=0.820,
        hips_yaw=-18.0,
        hips_pitch=4.5,
        hips_roll=0.0,
        torso_yaw=12.0,
        torso_pitch=5.0,
        torso_roll=0.0,
        head_yaw=6.0,
        head_pitch=-2.0,
        head_world_space=False,
        l_shoulder_lift=-4.0,
        l_shoulder_fwd=4.0,
        r_shoulder_lift=-4.0,
        r_shoulder_fwd=5.0,
        r_hand_pos=(-0.24, 0.98, 0.30),
        r_elbow_pole=(-0.58, 0.82, -0.10),
        blade_dir=(0.14, 0.24, 0.96),
        blade_edge=(0.0, 1.0, 0.0),
        l_hand_pos=(0.24, 1.18, 0.28),
        l_elbow_pole=(0.62, 0.94, -0.14),
        l_hand_dir=(0.08, 0.22, 0.97),
        l_hand_up=(0.0, 1.0, 0.0),
        l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.22),
        l_foot_yaw=10.0,
        r_foot_pos=(-0.20, ANKLE_GROUND_Y, -0.22),
        r_foot_yaw=-34.0,
        l_hand_pose="sword_finger",
        r_hand_pose="sword_grip",
    )
    return Keyframe(t, replace(base, **kwargs), ease=ease, tension=tension)


def _build_taiji_sword_clip(
    name: str,
    slot: str,
    duration: float,
    tags: List[str],
    description: str,
    keyframes: List[Keyframe],
    fps: int = 60,
    ai_usage: str = "",
) -> TaijiSwordClip:
    clip = TaijiSwordClip(
        name=name,
        slot=slot,
        duration=duration,
        loop=False,
        tags=tags,
        description=description,
        keyframes=keyframes,
        smooth_passes=2,
    )
    clip.ai_usage = ai_usage
    sample_clip(clip, fps=fps)
    return _apply_kinetic_chain_lag(clip)


# ==============================================================================
# 10 THÁI CỰC KIẾM PHÁP (TAIJI SWORDSMANSHIP) COMBAT FORMS
# ==============================================================================

def build_all_taiji_sword_clips(fps: int = 60) -> List[TaijiSwordClip]:
    clips: List[TaijiSwordClip] = []

    # 1. Tiên Nhân Chỉ Lộ — Immortal Points the Way (Opening Form)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_tianchi_draw",
        slot="sword_idle",
        duration=1.55,
        tags=["taiji_sword", "sword", "draw", "opening", "ceremonial"],
        description="Immortal Points the Way: coiled Dantian gather stepping smoothly into a rooted Bow Stance as the right sword glides forward and left Kiem Quyet opens wide.",
        ai_usage="Use for Taiji sword stance intro, combat start flourish, or calm weapon draw transition.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in_out", hips_y=0.840, hips_yaw=-10.0, torso_yaw=6.0, head_yaw=4.0,
                r_hand_pos=(-0.18, 0.96, 0.24), blade_dir=(0.40, -0.15, 0.90), l_hand_pos=(0.18, 0.98, 0.24)),
            _kf(0.45, "heavy_drop", hips_y=0.775, hips_yaw=-34.0, torso_yaw=-14.0, hips_roll=-4.0, head_yaw=28.0,
                l_foot_pos=(0.16, 0.14, 0.16), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.24),
                r_hand_pos=(-0.08, 1.10, 0.34), blade_dir=(0.58, 0.32, 0.75),
                l_hand_pos=(0.06, 1.12, 0.34), l_hand_dir=(-0.18, 0.36, 0.91)),
            _kf(0.95, "whip", hips_y=0.755, hips_yaw=22.0, torso_yaw=20.0, torso_pitch=8.0, hips_roll=4.5, head_yaw=-18.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.34), l_foot_yaw=6.0, r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.30), r_foot_yaw=-42.0,
                r_hand_pos=(-0.10, 1.24, 0.58), blade_dir=(0.04, 0.18, 0.98),
                l_hand_pos=(0.40, 1.40, -0.02), l_hand_dir=(0.65, 0.55, 0.52)),
            _kf(1.18, "ease_out", hips_y=0.775, hips_yaw=16.0, torso_yaw=16.0, head_yaw=-12.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.32), r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.28),
                r_hand_pos=(-0.12, 1.22, 0.54), blade_dir=(0.06, 0.16, 0.98),
                l_hand_pos=(0.36, 1.36, 0.04)),
            _kf(1.55, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0,
                r_hand_pos=(-0.24, 0.98, 0.30), blade_dir=(0.14, 0.22, 0.96), l_hand_pos=(0.24, 1.18, 0.28)),
        ],
    ))

    # 2. Tam Hoàn Sáo Nguyệt — Three Rings Around the Moon (Figure-8 Silk-Reel Slash)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_san_huan_tao_yue",
        slot="sword_slash",
        duration=1.65,
        tags=["taiji_sword", "sword", "slash", "silk_reel", "combo", "figure8"],
        description="Three Rings Around the Moon: agile figure-8 Taiji silk-reeling sword weave with waist-driven anticipation, snappy whip arcs, and active stepping weight shift.",
        ai_usage="Use for flowing multi-arc Taiji sword combo, mid-range sweeping skill, or graceful chained slash.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-18.0, torso_yaw=12.0, head_yaw=6.0),
            _kf(0.32, "heavy_drop", hips_y=0.750, hips_yaw=-54.0, torso_yaw=-24.0, torso_pitch=9.0, hips_roll=-6.0, head_yaw=42.0,
                l_foot_pos=(0.22, ANKLE_GROUND_Y, 0.18), r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.22),
                r_hand_pos=(-0.44, 1.18, 0.14), blade_dir=(-0.62, 0.26, 0.74), blade_spin_deg=-25.0,
                l_hand_pos=(0.14, 1.10, 0.36)),
            _kf(0.54, "snap", hips_y=0.735, hips_yaw=4.0, torso_yaw=10.0, torso_pitch=7.0, hips_roll=1.0, head_yaw=-6.0,
                l_foot_pos=(0.20, 0.13, 0.28), r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.24),
                r_hand_pos=(-0.04, 1.26, 0.48), blade_dir=(0.12, 0.28, 0.95), blade_spin_deg=0.0,
                l_hand_pos=(0.30, 1.24, 0.16)),
            _kf(0.76, "whip", hips_y=0.745, hips_yaw=48.0, torso_yaw=28.0, torso_pitch=6.0, hips_roll=6.5, head_yaw=-36.0,
                l_foot_pos=(0.20, ANKLE_GROUND_Y, 0.34), l_foot_yaw=22.0, r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.24),
                r_hand_pos=(0.28, 1.24, 0.42), blade_dir=(0.68, 0.22, 0.70), blade_spin_deg=28.0,
                l_hand_pos=(0.40, 1.32, -0.10)),
            _kf(1.02, "snap", hips_y=0.755, hips_yaw=-6.0, torso_yaw=-8.0, torso_pitch=8.0, hips_roll=-1.0, head_yaw=10.0,
                l_foot_pos=(0.20, ANKLE_GROUND_Y, 0.28), r_foot_pos=(-0.22, 0.12, -0.18),
                r_hand_pos=(-0.08, 1.10, 0.48), blade_dir=(-0.08, 0.02, 0.99), blade_spin_deg=12.0,
                l_hand_pos=(0.32, 1.36, 0.10)),
            _kf(1.24, "whip", hips_y=0.760, hips_yaw=-44.0, torso_yaw=-24.0, hips_roll=-5.5, head_yaw=34.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.24), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.22),
                r_hand_pos=(-0.40, 1.04, 0.34), blade_dir=(-0.60, -0.10, 0.79), blade_spin_deg=0.0,
                l_hand_pos=(0.26, 1.38, 0.22)),
            _kf(1.65, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 3. Đại Khôi Tinh — Big Dipper Rising Strike
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_da_kui_xing",
        slot="sword_slash",
        duration=1.45,
        tags=["taiji_sword", "sword", "slash", "rising", "launcher", "wuxia"],
        description="Big Dipper Strike: drops deeply into coiled anticipation then whips upward into a dynamic rising cut with right-leg crane lift and high overhead Kiem Quyet.",
        ai_usage="Use for rising diagonal launcher slash, upward Taiji sword flourish, or Beat 2/3 combo strike.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-16.0, torso_yaw=10.0, head_yaw=6.0),
            _kf(0.38, "heavy_drop", hips_y=0.715, hips_yaw=-50.0, torso_yaw=-22.0, torso_pitch=16.0, hips_roll=-6.5, head_yaw=38.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.24), r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.26),
                r_hand_pos=(-0.36, 0.74, 0.16), blade_dir=(-0.36, -0.58, 0.73),
                l_hand_pos=(0.12, 1.00, 0.36)),
            _kf(0.68, "snap", hips_y=0.820, hips_yaw=8.0, torso_yaw=14.0, torso_pitch=0.0, hips_roll=2.5, head_yaw=-8.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.26), r_foot_pos=(-0.18, 0.18, 0.02),
                r_hand_pos=(-0.06, 1.30, 0.50), blade_dir=(0.10, 0.36, 0.93),
                l_hand_pos=(0.30, 1.36, 0.16)),
            _kf(0.92, "whip", hips_y=0.865, hips_yaw=34.0, torso_yaw=26.0, torso_pitch=-8.0, hips_roll=5.5, head_yaw=-26.0, head_pitch=-10.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.26), r_foot_pos=(-0.16, 0.26, 0.14),
                r_hand_pos=(0.12, 1.56, 0.42), blade_dir=(0.24, 0.74, 0.63), blade_edge=(0.0, 0.6, 0.8),
                l_hand_pos=(0.38, 1.50, -0.06)),
            _kf(1.12, "ease_out", hips_y=0.840, hips_yaw=24.0, torso_yaw=20.0, head_yaw=-18.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.26), r_foot_pos=(-0.18, ANKLE_GROUND_Y, 0.06),
                r_hand_pos=(0.06, 1.46, 0.40), blade_dir=(0.20, 0.60, 0.77)),
            _kf(1.45, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 4. Yến Tử Sao Thủy — Swallow Skims the Water (Low Rooted Sweep)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_yan_zi_chao_shui",
        slot="sword_slash",
        duration=1.55,
        tags=["taiji_sword", "sword", "slash", "low_sweep", "acrobatic", "aoe"],
        description="Swallow Skims the Water: drops rapidly into a low Phoc Bo stance (hips 0.69m) and whips the sword horizontally across knee height before springing back to guard.",
        ai_usage="Use for low sweeping crowd-control slash, dodging high projectiles while cutting, or Water/Taiji sword skill.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
            _kf(0.36, "heavy_drop", hips_y=0.715, hips_yaw=-54.0, torso_yaw=-24.0, torso_pitch=18.0, hips_roll=-7.0, head_yaw=42.0,
                l_foot_pos=(0.26, ANKLE_GROUND_Y, 0.28), l_foot_yaw=24.0, r_foot_pos=(-0.28, ANKLE_GROUND_Y, -0.22), r_foot_yaw=-42.0,
                r_hand_pos=(-0.44, 0.80, 0.08), blade_dir=(-0.72, -0.22, 0.66),
                l_hand_pos=(0.22, 1.16, 0.26)),
            _kf(0.66, "snap", hips_y=0.690, hips_yaw=0.0, torso_yaw=8.0, torso_pitch=20.0, hips_roll=1.0, head_yaw=-6.0,
                l_foot_pos=(0.28, ANKLE_GROUND_Y, 0.30), l_foot_yaw=28.0, r_foot_pos=(-0.28, ANKLE_GROUND_Y, -0.22), r_foot_yaw=-42.0,
                r_hand_pos=(-0.06, 0.70, 0.48), blade_dir=(0.12, -0.10, 0.99),
                l_hand_pos=(0.34, 1.24, 0.08)),
            _kf(0.92, "whip", hips_y=0.700, hips_yaw=48.0, torso_yaw=30.0, torso_pitch=16.0, hips_roll=7.5, head_yaw=-38.0,
                l_foot_pos=(0.28, ANKLE_GROUND_Y, 0.30), l_foot_yaw=28.0, r_foot_pos=(-0.26, ANKLE_GROUND_Y, -0.22), r_foot_yaw=-36.0,
                r_hand_pos=(0.30, 0.74, 0.44), blade_dir=(0.76, -0.06, 0.65), blade_edge=(0.0, 0.2, 0.98),
                l_hand_pos=(0.40, 1.32, -0.16)),
            _kf(1.55, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 5. Tả Hữu Lan Tảo — Left & Right Sweeping Wave (Two-Beat Combo)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_zuo_you_lan_sao",
        slot="sword_slash",
        duration=1.65,
        tags=["taiji_sword", "sword", "slash", "combo", "horizontal", "two_beat"],
        description="Left and Right Sweeping Wave: waist-driven double horizontal Taiji sword sweep cutting sharply right-to-left then reversing with elastic recoil left-to-right.",
        ai_usage="Use for dual-hit horizontal combo slash, sustained Taiji sword pressure, or broad frontal cleave.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-18.0, torso_yaw=10.0, head_yaw=8.0),
            _kf(0.32, "heavy_drop", hips_y=0.755, hips_yaw=-54.0, torso_yaw=-24.0, hips_roll=-6.0, head_yaw=44.0,
                r_hand_pos=(-0.46, 1.08, 0.14), blade_dir=(-0.72, 0.08, 0.69), l_hand_pos=(0.16, 1.14, 0.32)),
            _kf(0.54, "snap", hips_y=0.745, hips_yaw=4.0, torso_yaw=8.0, hips_roll=1.0, head_yaw=-8.0,
                l_foot_pos=(0.20, 0.12, 0.28), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.22),
                r_hand_pos=(-0.02, 1.12, 0.50), blade_dir=(0.08, 0.08, 0.99), l_hand_pos=(0.30, 1.20, 0.14)),
            _kf(0.76, "whip", hips_y=0.755, hips_yaw=48.0, torso_yaw=28.0, hips_roll=6.0, head_yaw=-38.0,
                l_foot_pos=(0.20, ANKLE_GROUND_Y, 0.32), l_foot_yaw=18.0, r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.24),
                r_hand_pos=(0.30, 1.12, 0.40), blade_dir=(0.72, 0.08, 0.69), l_hand_pos=(0.40, 1.24, -0.10)),
            _kf(1.02, "snap", hips_y=0.750, hips_yaw=-6.0, torso_yaw=-8.0, hips_roll=-1.0, head_yaw=10.0,
                r_hand_pos=(-0.06, 1.14, 0.50), blade_dir=(-0.08, 0.10, 0.99), l_hand_pos=(0.30, 1.28, 0.10)),
            _kf(1.24, "whip", hips_y=0.760, hips_yaw=-48.0, torso_yaw=-26.0, hips_roll=-5.5, head_yaw=38.0,
                r_hand_pos=(-0.42, 1.14, 0.34), blade_dir=(-0.68, 0.12, 0.72), l_hand_pos=(0.24, 1.32, 0.24)),
            _kf(1.65, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 6. Vân Kiếm Toàn Phong — Cloud Sword 360° Silk-Reel Spin (Head Rotates Organically!)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_yun_jian_360",
        slot="sword_slash",
        duration=1.70,
        tags=["taiji_sword", "sword", "whirlwind", "360", "cloud_sword", "aoe", "finisher"],
        description="Cloud Sword 360 Whirlwind: full 360-degree spinning pivot cut with natural head spotting, overhead Yun Jian blade arc, and wide horizontal finishing sweep.",
        ai_usage="Use for AoE 360 Taiji sword finisher, crowd-clearing whirlwind skill, or spectacular combo climax.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=0.0, torso_yaw=-14.0, head_yaw=14.0,
                local_body_space=True, feet_in_body_space=True,
                r_hand_pos=(-0.26, 1.02, 0.28), blade_dir=(0.14, 0.18, 0.97), blade_spin_deg=0.0),
            _kf(0.32, "heavy_drop", hips_y=0.755, hips_yaw=-32.0, torso_yaw=-24.0, hips_roll=-4.5, head_yaw=24.0,
                local_body_space=True, feet_in_body_space=True,
                r_hand_pos=(-0.38, 1.16, 0.18), blade_dir=(-0.45, 0.24, 0.86), blade_spin_deg=-20.0,
                l_hand_pos=(0.20, 1.16, 0.32)),
            _kf(0.64, "snap", hips_y=0.785, hips_yaw=95.0, torso_yaw=28.0, hips_roll=5.0, head_yaw=18.0,
                local_body_space=True, feet_in_body_space=True,
                l_foot_pos=(0.14, ANKLE_GROUND_Y, 0.10), r_foot_pos=(-0.18, 0.17, -0.10),
                r_hand_pos=(-0.16, 1.46, 0.30), blade_dir=(0.35, 0.26, 0.90), blade_spin_deg=90.0,
                l_hand_pos=(0.32, 1.32, 0.16)),
            _kf(0.96, "whip", hips_y=0.775, hips_yaw=225.0, torso_yaw=32.0, hips_roll=5.5, head_yaw=22.0,
                local_body_space=True, feet_in_body_space=True,
                l_foot_pos=(0.14, 0.15, 0.10), r_foot_pos=(-0.18, ANKLE_GROUND_Y, -0.06),
                r_hand_pos=(-0.34, 1.20, 0.38), blade_dir=(-0.30, 0.16, 0.94), blade_spin_deg=210.0,
                l_hand_pos=(0.34, 1.24, 0.04)),
            _kf(1.28, "whip", hips_y=0.755, hips_yaw=365.0, torso_yaw=26.0, hips_roll=-3.0, head_yaw=-14.0,
                local_body_space=True, feet_in_body_space=True,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.26), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.22),
                r_hand_pos=(0.22, 1.12, 0.44), blade_dir=(0.56, 0.10, 0.82), blade_spin_deg=360.0,
                l_hand_pos=(0.36, 1.28, -0.06)),
            _kf(1.70, "ease_out", hips_y=0.820, hips_yaw=360.0, torso_yaw=10.0, head_yaw=4.0,
                local_body_space=True, feet_in_body_space=True,
                r_hand_pos=(-0.24, 0.98, 0.30), blade_dir=(0.14, 0.20, 0.97), blade_spin_deg=360.0),
        ],
    ))

    # 7. Chỉ Nam Châm — Needle Pointing South (Coiled Fa Jin Piercing Thrust)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_zhi_nan_zhen",
        slot="sword_thrust",
        duration=1.35,
        tags=["taiji_sword", "sword", "thrust", "pierce", "fajin", "linear"],
        description="Needle Pointing South: coiled rear-leg load followed by an explosive Fa Jin linear lunge-thrust with deep Bow Stance and elastic recoil.",
        ai_usage="Use for Taiji piercing sword thrust (CHAR_ANIM_SWORD_THRUST), Beat 3 combo lunge, or precision strike.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-16.0, torso_yaw=10.0, head_yaw=6.0),
            _kf(0.36, "heavy_drop", hips_y=0.745, hips_yaw=-50.0, torso_yaw=-18.0, hips_roll=-6.0, head_yaw=44.0,
                l_foot_pos=(0.16, 0.14, 0.22), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.26),
                r_hand_pos=(-0.28, 1.04, 0.02), blade_dir=(0.06, 0.06, 0.99),
                l_hand_pos=(0.14, 1.18, 0.38)),
            _kf(0.64, "snap", hips_y=0.725, hips_yaw=34.0, torso_yaw=28.0, torso_pitch=14.0, hips_roll=6.5, head_yaw=-36.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.38), l_foot_yaw=4.0, r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.34), r_foot_yaw=-48.0,
                r_hand_pos=(-0.06, 1.10, 0.64), blade_dir=(0.00, 0.04, 1.00),
                l_hand_pos=(0.40, 1.24, -0.18), l_hand_dir=(0.45, 0.25, -0.86)),
            _kf(0.86, "ease_out", hips_y=0.750, hips_yaw=26.0, torso_yaw=22.0, torso_pitch=10.0, head_yaw=-26.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.36), r_foot_pos=(-0.24, ANKLE_GROUND_Y, -0.32),
                r_hand_pos=(-0.08, 1.12, 0.58), blade_dir=(0.02, 0.06, 0.99),
                l_hand_pos=(0.36, 1.22, -0.10)),
            _kf(1.35, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 8. Phượng Hoàng Điểm Đầu — Phoenix Nods Its Head (Crane Stance Point Strike)
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_feng_huang_dian_tou",
        slot="sword_thrust",
        duration=1.50,
        tags=["taiji_sword", "sword", "dian_jian", "crane_stance", "wrist_flick", "precision"],
        description="Phoenix Nods Its Head: springs into a high one-legged crane balance (Doc Lap Bo) then drops cleanly into a crisp downward-forward Dian Jian wrist-flick strike.",
        ai_usage="Use for graceful precision sword-point strike, crane-stance flourish, or counter-attack after evade.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-14.0, torso_yaw=10.0, head_yaw=6.0),
            _kf(0.42, "ease_out", hips_y=0.880, hips_yaw=-28.0, torso_yaw=-12.0, hips_roll=-5.0, head_yaw=24.0, head_pitch=-6.0,
                l_foot_pos=(0.14, ANKLE_GROUND_Y, 0.08), r_foot_pos=(-0.14, 0.42, 0.22),
                r_hand_pos=(-0.16, 1.50, 0.20), blade_dir=(0.10, 0.68, 0.72),
                l_hand_pos=(0.26, 1.40, 0.28)),
            _kf(0.76, "snap", hips_y=0.765, hips_yaw=24.0, torso_yaw=20.0, torso_pitch=12.0, hips_roll=4.5, head_yaw=-22.0, head_pitch=6.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.14), r_foot_pos=(-0.16, ANKLE_GROUND_Y, 0.34), r_foot_yaw=-10.0,
                r_hand_pos=(-0.06, 1.14, 0.58), blade_dir=(0.02, -0.34, 0.94),
                l_hand_pos=(0.36, 1.36, 0.00)),
            _kf(1.00, "ease_out", hips_y=0.790, hips_yaw=18.0, torso_yaw=14.0, head_yaw=-14.0,
                l_foot_pos=(0.16, ANKLE_GROUND_Y, 0.16), r_foot_pos=(-0.16, ANKLE_GROUND_Y, 0.30),
                r_hand_pos=(-0.10, 1.16, 0.50), blade_dir=(0.04, -0.22, 0.97)),
            _kf(1.50, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 9. Tả Hữu Quải Kiếm — Circular Taiji Deflect & Riposte Parry
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_gua_jian_parry",
        slot="sword_parry",
        duration=1.25,
        tags=["taiji_sword", "sword", "parry", "deflect", "hua_jin", "counter"],
        description="Left and Right Gua Jian Parry: snappy circular Taiji Hua Jin deflection neutralizing incoming force off the blade flat and whipping immediately into a counter-cut.",
        ai_usage="Use for sword parry, projectile deflection (Kim Cang / Taiji deflect), or defensive counter window.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.820, hips_yaw=-16.0, torso_yaw=10.0, head_yaw=6.0),
            _kf(0.28, "snap", hips_y=0.755, hips_yaw=34.0, torso_yaw=24.0, hips_roll=5.0, head_yaw=-30.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.26), r_foot_pos=(-0.22, 0.12, -0.18),
                r_hand_pos=(0.20, 1.32, 0.38), blade_dir=(-0.44, 0.66, 0.61), blade_edge=(1.0, 0.0, 0.0),
                l_hand_pos=(0.04, 1.24, 0.32)),
            _kf(0.56, "whip", hips_y=0.770, hips_yaw=-8.0, torso_yaw=-4.0, hips_roll=0.0, head_yaw=6.0,
                r_hand_pos=(-0.08, 1.26, 0.44), blade_dir=(0.04, 0.44, 0.90), blade_edge=(0.5, 0.86, 0.0),
                l_hand_pos=(0.20, 1.28, 0.26)),
            _kf(0.82, "snap", hips_y=0.765, hips_yaw=-38.0, torso_yaw=-22.0, hips_roll=-5.0, head_yaw=32.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.22), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.24),
                r_hand_pos=(-0.36, 1.20, 0.46), blade_dir=(0.24, 0.32, 0.92), blade_edge=(0.0, 1.0, 0.0),
                l_hand_pos=(0.32, 1.30, 0.14)),
            _kf(1.25, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    # 10. Thái Cực Hợp Kiếm — Taiji Yin-Yang Qi Convergence Cast
    clips.append(_build_taiji_sword_clip(
        name="tj_sword_he_taiji_cast",
        slot="sword_cast",
        duration=1.75,
        tags=["taiji_sword", "sword", "cast", "yin_yang", "qi", "ultimate"],
        description="Taiji Sword Qi Convergence: traces a flowing Yin-Yang circle in front of the chest with opposing sword and left Kiem Quyet arcs, then snaps forward projecting Qi.",
        ai_usage="Use for Taiji sword skill casting, Yin-Yang formation summon, sword aura buff, or Taiji ultimate opener.",
        fps=fps,
        keyframes=[
            _kf(0.00, "ease_in", hips_y=0.825, hips_yaw=-10.0, torso_yaw=8.0, head_yaw=4.0),
            _kf(0.42, "heavy_drop", hips_y=0.760, hips_yaw=-32.0, torso_yaw=-16.0, hips_roll=-4.5, head_yaw=26.0,
                r_hand_pos=(-0.18, 1.38, 0.36), blade_dir=(0.40, 0.36, 0.84),
                l_hand_pos=(0.22, 0.96, 0.36), l_hand_dir=(-0.14, -0.06, 0.99)),
            _kf(0.86, "whip", hips_y=0.750, hips_yaw=30.0, torso_yaw=20.0, hips_roll=4.5, head_yaw=-24.0,
                l_foot_pos=(0.18, 0.12, 0.28), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.22),
                r_hand_pos=(0.16, 1.02, 0.42), blade_dir=(-0.28, 0.42, 0.86),
                l_hand_pos=(0.06, 1.36, 0.36), l_hand_dir=(0.16, 0.30, 0.94)),
            _kf(1.22, "snap", hips_y=0.770, hips_yaw=10.0, torso_yaw=14.0, torso_pitch=8.0, head_yaw=-10.0,
                l_foot_pos=(0.18, ANKLE_GROUND_Y, 0.32), r_foot_pos=(-0.22, ANKLE_GROUND_Y, -0.26),
                r_hand_pos=(-0.10, 1.24, 0.56), blade_dir=(0.04, 0.24, 0.97),
                l_hand_pos=(0.16, 1.26, 0.50), l_hand_dir=(-0.06, 0.22, 0.97)),
            _kf(1.75, "ease_out", hips_y=0.820, hips_yaw=-16.0, torso_yaw=12.0, head_yaw=6.0),
        ],
    ))

    return clips

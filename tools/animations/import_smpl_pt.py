#!/usr/bin/env python3
"""
tools/animations/import_smpl_pt.py — SMPL / GVHMR (.pt, .npz, .pkl) -> GAME_MIXAMO_52 .GLB Converter

Converts real martial-arts motion data from:
  - KungFuAthleteBot (https://github.com/NPCLEI/KungFuAthleteBot / HuggingFace LuluCao/KungfuAthleteBot)
    specifically `gvhmr_pred.pt` (`smpl_params_global`: global_orient, body_pose, transl)
  - Any GVHMR / SMPL / SMPL-H / AMASS `.pt`, `.npz`, or `.pkl` file

Features:
  - Zero-dependency pure-Python PyTorch `.pt` reader fallback (works even without `pip install torch`!)
  - Exact closed-form SMPL-22 -> GAME_MIXAMO_52 bind-pose change-of-basis retargeting
  - Automatic 30fps -> 60fps SLERP resampling + light monocular jitter smoothing
  - Automatic initial-yaw alignment (+Z forward) + FK ankle-grounding (ANKLE_GROUND_Y = 0.08m)
  - In-place Hips X/Z locking (engine standard) while preserving full parabolic jump Y
  - Wuxia 5-finger hand pose presets (`fist`, `taiji_palm`, `sword_grip`, `sword_finger`, `relaxed`)
  - Single-file or batch-directory conversion, 3D preview sheet, and direct `--install` to humanoid_anims.glb

Examples:
    # Convert one KungFuAthleteBot gvhmr_pred.pt file:
    python3 tools/animations/import_smpl_pt.py path/to/gvhmr_pred.pt --name kungfu_tornado_kick --slot kick

    # Batch convert a folder of .pt/.npz files with sword grip & Kiếm Quyết:
    python3 tools/animations/import_smpl_pt.py path/to/smpl_folder/ --r-hand sword_grip --l-hand sword_finger --slot sword_slash

    # Convert + render 3D preview sheet + install into humanoid_anims.glb:
    python3 tools/animations/import_smpl_pt.py clip.pt --name wushu_spin_kick --slot kick --preview /tmp/preview.png --install
"""

from __future__ import annotations

import argparse
import io
import math
import pickle
import re
import sys
import zipfile
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple
import numpy as np

_ANIM_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _ANIM_DIR.parent.parent
if str(_REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(_REPO_ROOT))

from tools.animations.rig_core import (
    ANKLE_GROUND_Y,
    GAME_MIXAMO_52,
    HAND_POSES,
    NUM_BONES,
    AnimationClip,
    apply_hand_poses_to_clip,
    export_standalone_glb,
    fk_from_channels,
    mat_to_quat,
    merge_clips_into_bank,
    quat_slerp,
    quat_to_mat,
    render_clip_strip,
    rot_y,
    verify_clip,
    write_png,
)


# ==============================================================================
# 1. SMPL-22 -> GAME_MIXAMO_52 EXACT MAPPING & BIND-POSE CHANGE OF BASIS
# ==============================================================================

# (smpl_joint_idx, game_mixamo_52_bone_idx)
# SMPL joint 0 = global_orient (Pelvis); joints 1..21 = body_pose[0..20]
SMPL_TO_MIXAMO: List[Tuple[int, int]] = [
    ( 0,  0),  # Pelvis     -> mixamorig:Hips
    ( 1, 14),  # L_Hip      -> mixamorig:LeftUpLeg
    ( 2, 17),  # R_Hip      -> mixamorig:RightUpLeg
    ( 3,  1),  # Spine1     -> mixamorig:Spine
    ( 4, 15),  # L_Knee     -> mixamorig:LeftLeg
    ( 5, 18),  # R_Knee     -> mixamorig:RightLeg
    ( 6,  2),  # Spine2     -> mixamorig:Spine1
    ( 7, 16),  # L_Ankle    -> mixamorig:LeftFoot
    ( 8, 19),  # R_Ankle    -> mixamorig:RightFoot
    ( 9,  3),  # Spine3     -> mixamorig:Spine2
    (10, 50),  # L_Foot     -> mixamorig:LeftToeBase
    (11, 51),  # R_Foot     -> mixamorig:RightToeBase
    (12,  4),  # Neck       -> mixamorig:Neck
    (13,  6),  # L_Collar   -> mixamorig:LeftShoulder
    (14, 10),  # R_Collar   -> mixamorig:RightShoulder
    (15,  5),  # Head       -> mixamorig:Head
    (16,  7),  # L_Shoulder -> mixamorig:LeftArm
    (17, 11),  # R_Shoulder -> mixamorig:RightArm
    (18,  8),  # L_Elbow    -> mixamorig:LeftForeArm
    (19, 12),  # R_Elbow    -> mixamorig:RightForeArm
    (20,  9),  # L_Wrist    -> mixamorig:LeftHand
    (21, 13),  # R_Wrist    -> mixamorig:RightHand
]


def _precompute_mixamo_rest_world() -> Tuple[np.ndarray, np.ndarray]:
    """Return (rest_local_R[52,3,3], rest_world_R[52,3,3]) for GAME_MIXAMO_52."""
    rest_loc = np.zeros((NUM_BONES, 3, 3), dtype=np.float64)
    rest_w = np.zeros((NUM_BONES, 3, 3), dtype=np.float64)
    for bi, _, parent, _, q_rest in GAME_MIXAMO_52:
        R_loc = quat_to_mat(np.array(q_rest, dtype=np.float64))
        rest_loc[bi] = R_loc
        rest_w[bi] = R_loc if parent < 0 else (rest_w[parent] @ R_loc)
    return rest_loc, rest_w


_REST_LOC_R, _REST_WORLD_R = _precompute_mixamo_rest_world()


def _rodrigues(aa: np.ndarray) -> np.ndarray:
    """Convert (..., 3) axis-angle rotation vectors to (..., 3, 3) rotation matrices."""
    aa = np.asarray(aa, dtype=np.float64)
    orig_shape = aa.shape[:-1]
    flat = aa.reshape(-1, 3)
    theta = np.linalg.norm(flat, axis=-1, keepdims=True)
    small = theta[:, 0] < 1e-8
    axis = np.where(theta > 1e-8, flat / np.maximum(theta, 1e-8), 0.0)

    x, y, z = axis[:, 0], axis[:, 1], axis[:, 2]
    c = np.cos(theta[:, 0])
    s = np.sin(theta[:, 0])
    omc = 1.0 - c

    R = np.zeros((flat.shape[0], 3, 3), dtype=np.float64)
    R[:, 0, 0] = c + x * x * omc
    R[:, 0, 1] = x * y * omc - z * s
    R[:, 0, 2] = x * z * omc + y * s
    R[:, 1, 0] = y * x * omc + z * s
    R[:, 1, 1] = c + y * y * omc
    R[:, 1, 2] = y * z * omc - x * s
    R[:, 2, 0] = z * x * omc - y * s
    R[:, 2, 1] = z * y * omc + x * s
    R[:, 2, 2] = c + z * z * omc
    if np.any(small):
        R[small] = np.eye(3)
    return R.reshape(*orig_shape, 3, 3)


# ==============================================================================
# 2. ZERO-DEPENDENCY PYTORCH .PT / .NPZ / .PKL LOADER
# ==============================================================================

_DTYPE_MAP = {
    "FloatStorage": np.float32,
    "DoubleStorage": np.float64,
    "HalfStorage": np.float16,
    "LongStorage": np.int64,
    "IntStorage": np.int32,
    "ShortStorage": np.int16,
    "ByteStorage": np.uint8,
    "BoolStorage": np.bool_,
}


class _StorageRef:
    def __init__(self, key: str, dtype: Any, count: int):
        self.key = key
        self.dtype = dtype
        self.count = count


def _load_pt_without_torch(path: Path) -> Any:
    """Pure-Python loader for standard PyTorch ZIP `.pt` archives containing tensors/dicts."""
    with zipfile.ZipFile(path, "r") as zf:
        names = zf.namelist()
        pkl_name = next((n for n in names if n.endswith("data.pkl")), None)
        if pkl_name is None:
            raise RuntimeError(f"{path} is not a ZIP PyTorch archive; install torch or convert to .npz")
        prefix = pkl_name[: -len("data.pkl")]
        raw_pkl = zf.read(pkl_name)

        def _rebuild_tensor(storage, storage_offset, size, stride, *args, **kwargs):
            if not isinstance(storage, _StorageRef):
                return np.asarray(storage)
            data_path = f"{prefix}data/{storage.key}"
            raw = zf.read(data_path)
            arr = np.frombuffer(raw, dtype=storage.dtype)
            if len(size) == 0:
                return arr[storage_offset].item() if arr.size > storage_offset else 0.0
            total = 1
            for s in size:
                total *= int(s)
            sl = arr[storage_offset : storage_offset + total]
            return sl.reshape(tuple(int(s) for s in size)).copy()

        class _TorchStubUnpickler(pickle.Unpickler):
            def persistent_load(self, saved_id):
                if isinstance(saved_id, tuple) and len(saved_id) >= 5 and saved_id[0] == "storage":
                    storage_cls, key, _loc, count = saved_id[1], str(saved_id[2]), saved_id[3], int(saved_id[4])
                    dtype = _DTYPE_MAP.get(getattr(storage_cls, "__name__", str(storage_cls)), np.float32)
                    return _StorageRef(key, dtype, count)
                return saved_id

            def find_class(self, module, name):
                if module == "torch._utils" and name in ("_rebuild_tensor_v2", "_rebuild_tensor"):
                    return _rebuild_tensor
                if module == "torch" and name in _DTYPE_MAP:
                    return type(name, (), {})
                if module == "collections" and name == "OrderedDict":
                    from collections import OrderedDict
                    return OrderedDict
                return super().find_class(module, name)

        return _TorchStubUnpickler(io.BytesIO(raw_pkl)).load()


def load_smpl_file(path: Path) -> Tuple[np.ndarray, np.ndarray, np.ndarray, float]:
    """Load SMPL `(global_orient[N,3], body_pose[N,63+], transl[N,3], src_fps)` from .pt/.npz/.pkl."""
    suffix = path.suffix.lower()
    raw: Any = None

    if suffix == ".npz":
        z = np.load(path, allow_pickle=True)
        raw = {k: z[k] for k in z.files}
    elif suffix == ".pkl":
        with open(path, "rb") as f:
            raw = pickle.load(f)
    elif suffix in (".pt", ".pth"):
        try:
            import torch  # type: ignore
            raw = torch.load(str(path), map_location="cpu", weights_only=False)
        except ImportError:
            raw = _load_pt_without_torch(path)
    else:
        raise ValueError(f"Unsupported motion file format: {path}")

    def _to_np(x):
        if x is None:
            return None
        if hasattr(x, "detach"):
            return x.detach().cpu().numpy()
        return np.asarray(x)

    # Unwrap KungFuAthleteBot / GVHMR dict layouts
    src_fps = 30.0
    if isinstance(raw, dict):
        if "fps" in raw:
            fps_v = _to_np(raw["fps"])
            src_fps = float(fps_v.flat[0]) if fps_v.size > 0 else 30.0
        elif "mocap_framerate" in raw:
            fps_v = _to_np(raw["mocap_framerate"])
            src_fps = float(fps_v.flat[0]) if fps_v.size > 0 else 30.0

        # Prefer GVHMR world-space `smpl_params_global`, fallback to `smpl_params_incam` or top-level
        params = raw.get("smpl_params_global") or raw.get("smpl_params_incam") or raw
    else:
        raise ValueError(f"Unexpected root object type {type(raw)} in {path}")

    if "poses" in params and "body_pose" not in params:
        # AMASS format: poses (N, 72 or 156), trans (N, 3)
        poses = _to_np(params["poses"]).astype(np.float64)
        global_orient = poses[:, :3]
        body_pose = poses[:, 3:66]
        transl = _to_np(params.get("trans", params.get("transl")))
    else:
        global_orient = _to_np(params.get("global_orient")).astype(np.float64)
        body_pose = _to_np(params.get("body_pose")).astype(np.float64)
        transl = _to_np(params.get("transl", params.get("trans")))

    if global_orient is None or body_pose is None:
        raise ValueError(f"Missing SMPL global_orient/body_pose keys in {path} (keys={list(params.keys())})")

    n = global_orient.shape[0]
    body_pose = body_pose.reshape(n, -1)[:, :63]
    if transl is None:
        transl = np.zeros((n, 3), dtype=np.float64)
        transl[:, 1] = 0.90
    else:
        transl = transl.astype(np.float64).reshape(n, 3)

    return global_orient, body_pose, transl, src_fps


# ==============================================================================
# 3. RETARGETING, RESAMPLING, GROUNDING & SMOOTHING
# ==============================================================================

def _sanitize_clip_name(raw_name: str) -> str:
    clean = raw_name.strip().lower()
    clean = re.sub(r"[^a-z0-9]+", "_", clean).strip("_")
    return clean[:31] if clean else "smpl_clip"


def _resample_tracks(
    hips_src: np.ndarray,
    quats_src: np.ndarray,
    src_fps: float,
    dst_fps: int,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Resample (N, 3) hips and (52, N, 4) quaternions from src_fps to dst_fps using SLERP."""
    n_src = hips_src.shape[0]
    duration = max(1.0 / dst_fps, (n_src - 1) / max(src_fps, 1.0))
    n_dst = max(2, int(round(duration * dst_fps)) + 1)
    times = np.linspace(0.0, duration, n_dst, dtype=np.float64)

    hips_dst = np.zeros((n_dst, 3), dtype=np.float64)
    quats_dst = np.zeros((NUM_BONES, n_dst, 4), dtype=np.float64)

    for fi, t in enumerate(times):
        u = (t / duration) * (n_src - 1) if duration > 1e-6 else 0.0
        i0 = int(math.floor(u))
        i1 = min(n_src - 1, i0 + 1)
        frac = u - i0
        hips_dst[fi] = (1.0 - frac) * hips_src[i0] + frac * hips_src[i1]
        for bi in range(NUM_BONES):
            quats_dst[bi, fi] = quat_slerp(quats_src[bi, i0], quats_src[bi, i1], frac)

    return times, hips_dst, quats_dst


def _smooth_quats(quats: np.ndarray, passes: int = 2) -> np.ndarray:
    """Gentle 3-tap SLERP smoothing to remove monocular GVHMR frame-to-frame jitter."""
    out = quats.copy()
    n = out.shape[1]
    if n < 5 or passes <= 0:
        return out
    for _ in range(passes):
        prev = out.copy()
        for bi in range(NUM_BONES):
            for f in range(1, n - 1):
                mid = quat_slerp(prev[bi, f - 1], prev[bi, f + 1], 0.5)
                out[bi, f] = quat_slerp(prev[bi, f], mid, 0.35)
    return out


def convert_smpl_to_clip(
    global_orient: np.ndarray,
    body_pose: np.ndarray,
    transl: np.ndarray,
    src_fps: float,
    name: str,
    slot: str = "custom",
    dst_fps: int = 60,
    align_yaw: bool = True,
    in_place: bool = True,
    z_up_input: bool = False,
    smooth_passes: int = 2,
    l_hand_pose: str = "relaxed",
    r_hand_pose: str = "relaxed",
    tags: Optional[List[str]] = None,
    description: str = "",
) -> AnimationClip:
    """Convert SMPL-22 arrays into an audited GAME_MIXAMO_52 AnimationClip."""
    n_src = global_orient.shape[0]
    aa_all = np.zeros((n_src, 22, 3), dtype=np.float64)
    aa_all[:, 0, :] = global_orient
    aa_all[:, 1:, :] = body_pose.reshape(n_src, 21, 3)

    R_smpl = _rodrigues(aa_all)  # (N, 22, 3, 3)
    hips_src = transl.copy()

    # Optional Z-up (AMASS) -> Y-up (glTF/GVHMR) conversion
    if z_up_input:
        R_z2y = np.array([[1.0, 0.0, 0.0], [0.0, 0.0, 1.0], [0.0, -1.0, 0.0]], dtype=np.float64)
        R_smpl[:, 0] = np.einsum("ij,njk->nik", R_z2y, R_smpl[:, 0])
        hips_src = (R_z2y @ hips_src.T).T

    # Optional initial-facing alignment so frame 0 faces +Z
    if align_yaw:
        fwd0 = R_smpl[0, 0] @ np.array([0.0, 0.0, 1.0])
        yaw0_deg = math.degrees(math.atan2(fwd0[0], fwd0[2]))
        R_align = rot_y(-yaw0_deg)
        R_smpl[:, 0] = np.einsum("ij,njk->nik", R_align, R_smpl[:, 0])
        hips_src = (R_align @ hips_src.T).T

    # Exact closed-form SMPL -> GAME_MIXAMO_52 bind-pose change of basis
    quats_src = np.zeros((NUM_BONES, n_src, 4), dtype=np.float64)
    for bi, _, _, _, q_rest in GAME_MIXAMO_52:
        qr = np.array(q_rest, dtype=np.float64)
        quats_src[bi, :, :] = qr / max(np.linalg.norm(qr), 1e-8)

    for smpl_j, mix_b in SMPL_TO_MIXAMO:
        parent_b = GAME_MIXAMO_52[mix_b][2]
        R_parent_rest_T = np.eye(3) if parent_b < 0 else _REST_WORLD_R[parent_b].T
        R_bone_rest = _REST_WORLD_R[mix_b]
        for f in range(n_src):
            R_loc = R_parent_rest_T @ R_smpl[f, smpl_j] @ R_bone_rest
            q = mat_to_quat(R_loc)
            if f > 0 and np.dot(q, quats_src[mix_b, f - 1]) < 0.0:
                q = -q
            quats_src[mix_b, f] = q

    # Resample to 60 fps + smooth monocular jitter
    times, hips_60, quats_60 = _resample_tracks(hips_src, quats_src, src_fps, dst_fps)
    quats_60 = _smooth_quats(quats_60, passes=smooth_passes)

    # Enforce in-place root (Hips X=0, Z=0) if requested
    if in_place:
        hips_60[:, 0] = 0.0
        hips_60[:, 2] = 0.0

    # Automatic FK ankle grounding: align 5th-percentile lowest ankle Y to ANKLE_GROUND_Y (0.080m)
    min_ankle_ys = np.zeros(len(times), dtype=np.float64)
    for f in range(len(times)):
        wP, _ = fk_from_channels(hips_60[f], quats_60[:, f])
        min_ankle_ys[f] = min(wP[16, 1], wP[19, 1])
    ground_ref = float(np.min(min_ankle_ys))
    hips_60[:, 1] += ANKLE_GROUND_Y - ground_ref

    clip = AnimationClip(
        name=_sanitize_clip_name(name),
        slot=slot,
        duration=float(times[-1]),
        loop=False,
        description=description or f"SMPL/GVHMR martial-arts motion imported as {name}.",
        keyframes=[],
        tags=tags or ["smpl", "kungfu", slot],
        times=times,
        hips_trans=hips_60,
        rot_tracks=quats_60,
    )
    clip.ai_usage = f"Real human mocap/video-reconstructed martial arts clip for slot '{slot}'."
    apply_hand_poses_to_clip(clip, l_pose=l_hand_pose, r_pose=r_hand_pose)
    return clip


def _compute_motion_energy(body_pose: np.ndarray, global_orient: np.ndarray, src_fps: float) -> np.ndarray:
    """Per-frame kinetic energy score (rad/s) emphasizing hips, spine, arms, and legs."""
    n = body_pose.shape[0]
    if n < 2:
        return np.zeros(n, dtype=np.float64)
    all_aa = np.concatenate([global_orient.reshape(n, 3), body_pose.reshape(n, -1)[:, :63]], axis=1)
    vel = np.linalg.norm(np.diff(all_aa, axis=0), axis=1) * max(src_fps, 1.0)
    energy = np.concatenate([[vel[0]], vel])
    win = max(3, int(round(src_fps * 0.25)) | 1)
    kernel = np.ones(win, dtype=np.float64) / win
    return np.convolve(energy, kernel, mode="same")


def _find_best_window(
    energy: np.ndarray,
    src_fps: float,
    min_dur: float = 1.2,
    max_dur: float = 2.2,
) -> Tuple[int, int]:
    """Find the highest-action window [i0, i1] within [min_dur, max_dur] seconds."""
    n = len(energy)
    if n <= int(round(max_dur * src_fps)):
        return 0, n - 1
    target_f = int(round(((min_dur + max_dur) * 0.5) * src_fps))
    target_f = max(int(round(min_dur * src_fps)), min(n - 1, target_f))
    csum = np.concatenate([[0.0], np.cumsum(energy)])
    scores = csum[target_f:] - csum[:-target_f]
    best_i0 = int(np.argmax(scores))
    best_i1 = min(n - 1, best_i0 + target_f)

    # Snap start/end (+/-0.25s) to local low-energy transition points for cleaner cuts
    pad = int(round(0.25 * src_fps))
    s_lo, s_hi = max(0, best_i0 - pad), min(best_i1 - int(round(min_dur * src_fps)), best_i0 + pad)
    if s_hi > s_lo:
        best_i0 = s_lo + int(np.argmin(energy[s_lo : s_hi + 1]))
    e_lo = max(best_i0 + int(round(min_dur * src_fps)), best_i1 - pad)
    e_hi = min(n - 1, min(best_i0 + int(round(max_dur * src_fps)), best_i1 + pad))
    if e_hi > e_lo:
        best_i1 = e_lo + int(np.argmin(energy[e_lo : e_hi + 1]))
    return best_i0, best_i1


def _auto_slice_windows(
    energy: np.ndarray,
    src_fps: float,
    min_dur: float = 1.2,
    max_dur: float = 2.2,
    max_slices: int = 4,
) -> List[Tuple[int, int]]:
    """Extract up to `max_slices` non-overlapping high-energy combat windows from a long routine."""
    n = len(energy)
    if n <= int(round(max_dur * src_fps)):
        return [(0, n - 1)]

    work = energy.copy()
    mean_e = float(np.mean(energy))
    windows: List[Tuple[int, int]] = []
    min_f = int(round(min_dur * src_fps))

    for _ in range(max_slices):
        i0, i1 = _find_best_window(work, src_fps, min_dur=min_dur, max_dur=max_dur)
        if i1 - i0 < min_f:
            break
        if float(np.mean(work[i0 : i1 + 1])) < mean_e * 0.55:
            break
        windows.append((i0, i1))
        buf = int(round(0.15 * src_fps))
        work[max(0, i0 - buf) : min(n, i1 + buf + 1)] = 0.0

    windows.sort(key=lambda w: w[0])
    return windows or [(0, n - 1)]


def main() -> int:
    parser = argparse.ArgumentParser(description="Convert SMPL/GVHMR (.pt/.npz/.pkl) martial-arts clips to GAME_MIXAMO_52 .GLB")
    parser.add_argument("input_path", type=Path, help="Input .pt/.npz/.pkl file or directory")
    parser.add_argument("--name", default="", help="Output clip name (<=31 chars; defaults to filename)")
    parser.add_argument("--slot", default="custom", help="Target slot in player_anims.json (e.g. kick, punch, sword_slash, dodge)")
    parser.add_argument("--fps", type=int, default=60, help="Output FPS (default 60)")
    parser.add_argument("--src-fps", type=float, default=0.0, help="Override source FPS (0 = auto-detect, default 30)")
    parser.add_argument("--start", type=float, default=None, help="Manual trim start time in seconds (e.g. 1.2)")
    parser.add_argument("--end", type=float, default=None, help="Manual trim end time in seconds (e.g. 3.2)")
    parser.add_argument("--auto-trim", action="store_true", help="Automatically extract the single highest-action window [min-dur..max-dur]")
    parser.add_argument("--auto-slice", type=int, default=0, metavar="N", help="Automatically split long routines into up to N distinct combat clips")
    parser.add_argument("--min-dur", type=float, default=1.2, help="Min duration (s) for auto-trim/slice (default 1.2)")
    parser.add_argument("--max-dur", type=float, default=2.2, help="Max duration (s) for auto-trim/slice (default 2.2)")
    parser.add_argument("--speed", type=float, default=1.0, help="Playback speed multiplier (e.g. 1.25 for snappier combat)")
    parser.add_argument("--smooth", type=int, default=2, help="SLERP smoothing passes (default 2)")
    parser.add_argument("--l-hand", choices=sorted(HAND_POSES.keys()), default="relaxed", help="Left hand pose preset")
    parser.add_argument("--r-hand", choices=sorted(HAND_POSES.keys()), default="relaxed", help="Right hand pose preset")
    parser.add_argument("--z-up", action="store_true", help="Convert Z-up input (e.g. raw AMASS) to Y-up")
    parser.add_argument("--no-align-yaw", action="store_true", help="Keep original facing yaw")
    parser.add_argument("--keep-root-xz", action="store_true", help="Keep horizontal root motion instead of in-place")
    parser.add_argument("--out-dir", type=Path, default=_ANIM_DIR / "out/smpl_import", help="Output directory")
    parser.add_argument("--preview", type=Path, default=None, help="Optional PNG 3D preview sheet path")
    parser.add_argument("--install", action="store_true", help="Install converted clip(s) into humanoid_anims.glb")
    args = parser.parse_args()

    if args.input_path.is_dir():
        files = sorted(
            p for p in args.input_path.rglob("*")
            if p.suffix.lower() in (".pt", ".pth", ".npz", ".pkl")
        )
    else:
        files = [args.input_path]

    if not files:
        print(f"ERROR: No .pt/.npz/.pkl files found at {args.input_path}", file=sys.stderr)
        return 1

    clips: List[AnimationClip] = []
    for p in files:
        g_orient, b_pose, transl, detected_fps = load_smpl_file(p)
        src_fps = args.src_fps if args.src_fps > 0 else detected_fps
        n_total = g_orient.shape[0]
        base_name = args.name if (args.name and len(files) == 1) else p.stem

        # Determine trim / slice frame windows
        if args.start is not None or args.end is not None:
            i0 = max(0, int(round((args.start or 0.0) * src_fps)))
            i1 = min(n_total - 1, int(round(args.end * src_fps))) if args.end is not None else (n_total - 1)
            if i1 <= i0 + 2:
                print(f"ERROR: Invalid trim range [{args.start}..{args.end}] for {p.name}", file=sys.stderr)
                return 1
            windows = [(i0, i1)]
        elif args.auto_slice > 0:
            energy = _compute_motion_energy(b_pose, g_orient, src_fps)
            windows = _auto_slice_windows(energy, src_fps, min_dur=args.min_dur, max_dur=args.max_dur, max_slices=args.auto_slice)
        elif args.auto_trim:
            energy = _compute_motion_energy(b_pose, g_orient, src_fps)
            windows = [_find_best_window(energy, src_fps, min_dur=args.min_dur, max_dur=args.max_dur)]
        else:
            windows = [(0, n_total - 1)]

        eff_src_fps = src_fps * max(0.1, float(args.speed))

        for wi, (i0, i1) in enumerate(windows):
            cname = f"{base_name[:27]}_{wi + 1:02d}" if len(windows) > 1 else base_name
            clip = convert_smpl_to_clip(
                g_orient[i0 : i1 + 1],
                b_pose[i0 : i1 + 1],
                transl[i0 : i1 + 1],
                src_fps=eff_src_fps,
                name=cname,
                slot=args.slot,
                dst_fps=args.fps,
                align_yaw=not args.no_align_yaw,
                in_place=not args.keep_root_xz,
                z_up_input=args.z_up,
                smooth_passes=args.smooth,
                l_hand_pose=args.l_hand,
                r_hand_pose=args.r_hand,
            )
            audit = verify_clip(clip)
            status = "PASS" if audit["ok"] else "WARN"
            t0_s, t1_s = i0 / src_fps, i1 / src_fps
            print(
                f"  [{status}] {clip.name:28s} src={p.name} [{t0_s:.2f}s..{t1_s:.2f}s] -> "
                f"{audit['frames']}f @{args.fps}fps ({clip.duration:.2f}s) footY={audit['stance_y']} "
                f"maxStep={audit['max_step_deg']:.1f}deg"
            )
            for err in audit["errors"][:3]:
                print(f"         NOTE: {err}")

            out_glb = args.out_dir / f"{clip.name}.glb"
            export_standalone_glb([clip], out_glb)
            clips.append(clip)

    if len(clips) > 1:
        pack_path = args.out_dir / "smpl_import_pack.glb"
        export_standalone_glb(clips, pack_path)
        print(f"Exported {len(clips)} clips + combined pack -> {pack_path}")
    else:
        print(f"Exported standalone GLB -> {args.out_dir / (clips[0].name + '.glb')}")

    if args.preview is not None:
        body_glb = _REPO_ROOT / "assets/characters/bodies/humanoid/male_body.glb"
        weapon_glb = _REPO_ROOT / "assets/characters/equipment/weapons/kiem_thuan_thien.glb" if args.r_hand == "sword_grip" else None
        rows = [render_clip_strip(c, body_glb, weapon_glb, n_panels=8, panel_w=180, panel_h=220) for c in clips]
        sheet = np.concatenate(rows, axis=0)
        write_png(args.preview, sheet)
        print(f"Rendered 3D preview sheet ({sheet.shape[1]}x{sheet.shape[0]}) -> {args.preview}")

    if args.install:
        bank_path = _REPO_ROOT / "assets/characters/animations/humanoid_anims.glb"
        tool_path = _REPO_ROOT / "tools/animation_manager/humanoid_anims.glb"
        rep, add, total = merge_clips_into_bank(bank_path, clips)
        merge_clips_into_bank(tool_path, clips)
        print(f"Installed into {bank_path}: replaced={rep}, added={add}, total_clips={total}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())

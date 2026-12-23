#!/usr/bin/env python3
"""
gen_face_morphs.py — Pure Python/NumPy sparse face-morph generator.

Reads male_body.glb and female_body.glb directly, computes 11 anatomically
smooth, zero-neck-seam facial morph channels in head-relative coordinates, and
exports compact sparse binary delta banks ("WFM1"):
  - assets/characters/morphs/male_face_morphs.bin
  - assets/characters/morphs/female_face_morphs.bin

Total runtime memory / disk footprint is < 350 KB combined, zero extra draw calls.
"""

import json
import math
import struct
import sys
from pathlib import Path
import numpy as np

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE.parent))
from grooming.core import HeadSurfaceSampler, FACE_PROFILES  # noqa: E402

CHANNELS = [
    "faceWidth",   # 0: lateral face / temple breadth
    "jawWidth",    # 1: gonial jaw angle width (square vs tapered)
    "chinLength",  # 2: chin vertical drop & slight forward tip
    "cheekbone",   # 3: zygomatic prominence vs hollow cheeks
    "eyeSize",     # 4: orbital vertical opening scale
    "eyeSlant",    # 5: outer eye corner tilt (phượng vs gentle droop)
    "noseLength",  # 6: bridge/tip vertical & forward adjustment
    "noseWidth",   # 7: alar base breadth
    "mouthWidth",  # 8: oral commissure horizontal stretch
    "browHeight",  # 9: supraorbital ridge raise/lower
    "elderGaunt",  # 10: aged gaunt cheeks + subtle brow/jaw soften
]


def load_prim0(glb_path: Path):
    data = glb_path.read_bytes()
    jlen = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20 + jlen])
    blob = data[20 + jlen + 8:]
    pr = gltf["meshes"][0]["primitives"][0]
    a = gltf["accessors"][pr["attributes"]["POSITION"]]
    bv = gltf["bufferViews"][a["bufferView"]]
    off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    pos = np.frombuffer(blob, dtype=np.float32, count=a["count"] * 3, offset=off).reshape(-1, 3).astype(np.float64)
    return pos


def gauss(d, sigma):
    return np.exp(-0.5 * (d / max(sigma, 1e-6)) ** 2)


def smoothstep(a, b, x):
    t = np.clip((x - a) / max(b - a, 1e-9), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def build_morph_deltas(pos: np.ndarray, head: HeadSurfaceSampler, profile_name: str):
    lm = head.landmarks
    prof = FACE_PROFILES[profile_name]

    x = pos[:, 0]
    y = pos[:, 1]
    z = pos[:, 2]
    ax = np.abs(x)
    sgn_x = np.sign(x)

    # Strict neck-seam zeroing: delta == 0.0 at y <= chin_y - 0.015
    neck_fade = smoothstep(lm.chin_y - 0.014, lm.chin_y + 0.018, y)
    # Front-face emphasis (don't distort back of skull on facial feature sliders)
    front_fade = smoothstep(lm.center[2] - 0.025, lm.center[2] + 0.040, z)
    skull_fade = 1.0 - smoothstep(lm.skull_top_y - 0.015, lm.skull_top_y + 0.005, y)
    head_mask = neck_fade * skull_fade

    # Key anatomical Y heights & Z depths
    brow_y = lm.y(prof.brow_y_frac)
    eye_y = lm.y(0.5 * (prof.eye_upper_y_frac + prof.eye_lower_y_frac))
    eye_x = lm.x(0.5 * (prof.eye_x0_frac + prof.eye_x1_frac))
    cheek_y = lm.y(prof.cheek_y_frac)
    nose_y = lm.y(0.39)
    lip_y = lm.y(prof.lip_upper_y_frac)
    jaw_y = lm.y(0.18)
    chin_y = lm.y(prof.chin_bot_y_frac + 0.02)

    s = lm.scale
    deltas = []

    # 0. faceWidth: lateral expansion across cheeks & temples
    d = np.zeros_like(pos)
    w = head_mask * gauss(y - cheek_y, 0.075 * s) * smoothstep(0.012 * s, 0.055 * s, ax)
    d[:, 0] = sgn_x * (0.011 * s) * w
    deltas.append(d)

    # 1. jawWidth: gonial angle width (lower sides)
    d = np.zeros_like(pos)
    w = neck_fade * gauss(y - jaw_y, 0.044 * s) * smoothstep(0.010 * s, 0.050 * s, ax) * smoothstep(lm.center[2] - 0.03, lm.center[2] + 0.02, z)
    d[:, 0] = sgn_x * (0.013 * s) * w
    d[:, 2] = (0.003 * s) * w * smoothstep(0.04 * s, 0.075 * s, ax)
    deltas.append(d)

    # 2. chinLength: vertical drop & slight forward projection
    d = np.zeros_like(pos)
    w = neck_fade * gauss(y - chin_y, 0.030 * s) * gauss(ax, 0.038 * s) * front_fade
    d[:, 1] = -(0.009 * s) * w
    d[:, 2] = (0.007 * s) * w
    deltas.append(d)

    # 3. cheekbone: zygomatic prominence forward & out
    d = np.zeros_like(pos)
    w = head_mask * front_fade * gauss(y - (cheek_y + 0.012 * s), 0.028 * s) * gauss(ax - 0.052 * s, 0.024 * s)
    d[:, 0] = sgn_x * (0.007 * s) * w
    d[:, 2] = (0.009 * s) * w
    deltas.append(d)

    # 4. eyeSize: vertical orbital opening expansion around eye line
    d = np.zeros_like(pos)
    w_eye = head_mask * front_fade * gauss(ax - eye_x, 0.022 * s) * gauss(y - eye_y, 0.018 * s)
    ey_sign = np.tanh((y - eye_y) / (0.006 * s))
    d[:, 1] = (0.0055 * s) * w_eye * ey_sign
    d[:, 2] = (0.0018 * s) * w_eye
    deltas.append(d)

    # 5. eyeSlant: tilt outer eye corner upward/downward
    d = np.zeros_like(pos)
    outer_w = smoothstep(eye_x - 0.008 * s, eye_x + 0.022 * s, ax) * gauss(ax - (eye_x + 0.014 * s), 0.020 * s)
    w_sl = head_mask * front_fade * outer_w * gauss(y - eye_y, 0.020 * s)
    d[:, 1] = (0.0065 * s) * w_sl
    deltas.append(d)

    # 6. noseLength: vertical tip shift + subtle bridge forward projection
    d = np.zeros_like(pos)
    w_nose = head_mask * front_fade * gauss(ax, 0.018 * s) * gauss(y - nose_y, 0.026 * s)
    d[:, 1] = -(0.0075 * s) * w_nose
    d[:, 2] = (0.0055 * s) * w_nose
    deltas.append(d)

    # 7. noseWidth: alar base breadth
    d = np.zeros_like(pos)
    w_nw = head_mask * front_fade * gauss(y - (nose_y - 0.010 * s), 0.018 * s) * gauss(ax - 0.014 * s, 0.016 * s)
    d[:, 0] = sgn_x * (0.0065 * s) * w_nw
    deltas.append(d)

    # 8. mouthWidth: horizontal stretch around lips
    d = np.zeros_like(pos)
    w_m = head_mask * front_fade * gauss(y - lip_y, 0.018 * s) * smoothstep(0.008 * s, 0.028 * s, ax) * gauss(ax - 0.024 * s, 0.022 * s)
    d[:, 0] = sgn_x * (0.0085 * s) * w_m
    deltas.append(d)

    # 9. browHeight: supraorbital ridge raise/lower
    d = np.zeros_like(pos)
    w_b = head_mask * front_fade * gauss(y - brow_y, 0.020 * s) * gauss(ax - eye_x, 0.032 * s)
    d[:, 1] = (0.0075 * s) * w_b
    d[:, 2] = (0.0022 * s) * w_b
    deltas.append(d)

    # 10. elderGaunt: subtle cheek hollowing + slight brow/jaw soften + slight nose/chin age drop
    d = np.zeros_like(pos)
    w_hollow = head_mask * front_fade * gauss(y - (cheek_y - 0.018 * s), 0.030 * s) * gauss(ax - 0.046 * s, 0.022 * s)
    w_sag = neck_fade * front_fade * gauss(y - jaw_y, 0.032 * s) * gauss(ax - 0.032 * s, 0.028 * s)
    d[:, 0] = -sgn_x * (0.0065 * s) * w_hollow
    d[:, 2] = -(0.0075 * s) * w_hollow - (0.002 * s) * w_sag
    d[:, 1] = -(0.0035 * s) * w_sag - (0.0025 * s) * (head_mask * front_fade * gauss(y - nose_y, 0.020 * s) * gauss(ax, 0.018 * s))
    deltas.append(d)

    return deltas


def write_bin(out_path: Path, prim_index: int, base_vert_count: int, deltas, eps: float = 1e-4):
    out_path.parent.mkdir(parents=True, exist_ok=True)
    buf = bytearray()
    buf += b"WFM1"
    buf += struct.pack("<III", prim_index, base_vert_count, len(deltas))
    total_entries = 0
    for d in deltas:
        mag = np.linalg.norm(d, axis=1)
        idxs = np.nonzero(mag >= eps)[0]
        total_entries += len(idxs)
        buf += struct.pack("<I", len(idxs))
        for vi in idxs:
            buf += struct.pack("<Ifff", int(vi), float(d[vi, 0]), float(d[vi, 1]), float(d[vi, 2]))
    out_path.write_bytes(buf)
    return len(buf), total_entries


def main():
    jobs = [
        ("male",   REPO / "assets/characters/bodies/humanoid/male_body.glb",   REPO / "assets/characters/morphs/male_face_morphs.bin"),
        ("female", REPO / "assets/characters/bodies/humanoid/female_body.glb", REPO / "assets/characters/morphs/female_face_morphs.bin"),
    ]
    for prof, glb, out in jobs:
        head = HeadSurfaceSampler(glb)
        pos = load_prim0(glb)
        deltas = build_morph_deltas(pos, head, prof)
        # Hard assert zero neck seam & finite values
        seam_mask = pos[:, 1] <= (head.landmarks.chin_y - 0.015)
        for ci, d in enumerate(deltas):
            assert np.isfinite(d).all(), f"NaN/Inf in {prof} channel {CHANNELS[ci]}"
            max_seam = float(np.max(np.linalg.norm(d[seam_mask], axis=1))) if np.any(seam_mask) else 0.0
            assert max_seam == 0.0, f"Neck seam leaked {max_seam:.6f}m in {prof} ch {CHANNELS[ci]}"
            max_d = float(np.max(np.linalg.norm(d, axis=1)))
            assert max_d > 0.002 and max_d < 0.025, f"Unexpected delta {max_d:.5f}m in {prof} ch {CHANNELS[ci]}"
        nbytes, nentries = write_bin(out, 0, len(pos), deltas)
        print(f"[FACE_MORPH] {prof:6s} -> {out.name} | verts={len(pos)} channels={len(deltas)} entries={nentries} size={nbytes/1024:.1f} KiB | neck_seam=0.000m")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""
gen_face_details.py — 3D-space -> exact UV-island face detail decal rasterizer.

Because male_body.glb and female_body.glb use packed/scattered UV islands, painting
a naive 2D face mask misses the face. Instead, this script rasterizes every
front-face triangle into its EXACT TEXCOORD_0 UV position and evaluates procedural
3D facial details (wrinkles, scar, weathering, blush/lip tint, gaunt age hollows)
using barycentric 3D (x, y, z) coordinates from FaceLandmarks.

Pure Python + NumPy (no Pillow). Outputs compact PNGs under assets/characters/face_details/.
"""

import json
import math
import struct
import sys
import zlib
from pathlib import Path
import numpy as np

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
sys.path.insert(0, str(HERE.parent))
from grooming.core import HeadSurfaceSampler, FACE_PROFILES  # noqa: E402

DETAILS = [
    (1, "elder"),     # Crow's feet, forehead creases, nasolabial folds, under-eye lines
    (2, "scar"),      # Diagonal healed blade scar across left cheek/brow
    (3, "weathered"), # Sun-tanned farmer cheeks, nose bridge & brow shadow
    (4, "blush"),     # Soft natural cheek blush & warm lip tint
    (5, "gaunt"),     # Shadowed temples, hollow cheeks & deep age sockets
]


def save_rgba_png(path: Path, rgba: np.ndarray):
    """Write an (H, W, 4) uint8 RGBA array as a valid zlib-compressed PNG."""
    h, w, _ = rgba.shape
    raw = b"".join(b"\x00" + rgba[y].tobytes() for y in range(h))

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)
    return len(png)


def load_prim0_full(glb_path: Path):
    data = glb_path.read_bytes()
    jlen = struct.unpack_from("<I", data, 12)[0]
    g = json.loads(data[20:20 + jlen])
    blob = data[20 + jlen + 8:]
    pr = g["meshes"][0]["primitives"][0]

    def racc(idx):
        a = g["accessors"][idx]
        bv = g["bufferViews"][a["bufferView"]]
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        dt = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}[a["componentType"]]
        cnt = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        arr = np.frombuffer(blob, dtype=dt, count=a["count"] * cnt, offset=off)
        return arr.reshape(-1, cnt).astype(np.float64) if cnt > 1 else arr

    pos = racc(pr["attributes"]["POSITION"])
    nrm = racc(pr["attributes"]["NORMAL"])
    uv = racc(pr["attributes"]["TEXCOORD_0"])
    idx = racc(pr["indices"]).astype(np.int32).reshape(-1, 3)
    return pos, nrm, uv, idx


def gauss(d, s):
    return math.exp(-0.5 * (d / max(s, 1e-6)) ** 2)


def eval_detail(detail_name: str, px: float, py: float, pz: float, lm, prof):
    s = lm.scale
    ax = abs(px)
    brow_y = lm.y(prof.brow_y_frac)
    eye_y = lm.y(0.5 * (prof.eye_upper_y_frac + prof.eye_lower_y_frac))
    eye_x = lm.x(0.5 * (prof.eye_x0_frac + prof.eye_x1_frac))
    cheek_y = lm.y(prof.cheek_y_frac)
    nose_y = lm.y(0.39)
    lip_y = lm.y(prof.lip_upper_y_frac)
    fore_y = lm.y(0.76)

    if pz < lm.center[2] + 0.012:
        return 0.0, 0.0, 0.0, 0.0

    r, g, b, a = 0.0, 0.0, 0.0, 0.0

    if detail_name == "elder":
        # Forehead horizontal creases
        fy = (py - fore_y) / (0.012 * s)
        f_env = gauss(ax, 0.042 * s) * gauss(py - fore_y, 0.022 * s)
        f_line = (0.5 + 0.5 * math.cos(fy * 2.0 * math.pi)) ** 4
        # Nasolabial folds (smile lines from nose wings to outer lips)
        t_nl = np.clip((nose_y - py) / max(nose_y - lip_y + 0.018 * s, 1e-4), 0.0, 1.0)
        nl_x = 0.017 * s + 0.021 * s * t_nl
        nl = gauss(ax - nl_x, 0.0028 * s) * gauss(py - (0.5 * (nose_y + lip_y)), 0.028 * s)
        # Crow's feet & under-eye creases
        cf = gauss(ax - (eye_x + 0.022 * s), 0.011 * s) * gauss(py - eye_y, 0.011 * s)
        cf_l = (0.5 + 0.5 * math.cos((py - eye_y) / (0.0042 * s) * 2.0 * math.pi)) ** 3
        ue = gauss(ax - eye_x, 0.019 * s) * gauss(py - (eye_y - 0.014 * s), 0.0038 * s)
        shade = min(1.0, 0.42 * f_env * f_line + 0.60 * nl + 0.44 * cf * cf_l + 0.42 * ue)
        r, g, b, a = 0.24, 0.16, 0.12, shade * 0.58

    elif detail_name == "scar":
        # Diagonal blade scar over left cheek/outer brow
        dx = px - (0.026 * s)
        dy = py - (cheek_y + 0.012 * s)
        along = dx * 0.55 + dy * 0.83
        perp = -dx * 0.83 + dy * 0.55
        if abs(along) <= 0.044 * s:
            t_env = math.cos(along / (0.044 * s) * math.pi * 0.5)
            core = gauss(perp, 0.0018 * s) * t_env
            edge = gauss(abs(perp) - 0.0030 * s, 0.0016 * s) * t_env
            if core > edge:
                r, g, b, a = 0.56, 0.24, 0.22, min(0.76, core * 0.78)
            else:
                r, g, b, a = 0.88, 0.74, 0.66, min(0.32, edge * 0.34)

    elif detail_name == "weathered":
        cheek = gauss(ax - 0.044 * s, 0.026 * s) * gauss(py - (cheek_y + 0.002 * s), 0.024 * s)
        nose = gauss(ax, 0.016 * s) * gauss(py - (nose_y + 0.014 * s), 0.022 * s)
        brow_s = gauss(ax, 0.052 * s) * gauss(py - brow_y, 0.016 * s)
        w = min(1.0, 0.65 * cheek + 0.52 * nose + 0.45 * brow_s)
        r, g, b, a = 0.44, 0.26, 0.16, w * 0.36

    elif detail_name == "blush":
        cheek = gauss(ax - 0.042 * s, 0.022 * s) * gauss(py - cheek_y, 0.016 * s)
        lip = gauss(ax, 0.018 * s) * gauss(py - lip_y, 0.0075 * s)
        if lip >= cheek:
            r, g, b, a = 0.76, 0.26, 0.28, min(0.50, lip * 0.50)
        else:
            r, g, b, a = 0.88, 0.44, 0.42, min(0.34, cheek * 0.34)

    elif detail_name == "gaunt":
        hollow = gauss(ax - 0.046 * s, 0.020 * s) * gauss(py - (cheek_y - 0.018 * s), 0.024 * s)
        socket = gauss(ax - eye_x, 0.020 * s) * gauss(py - (eye_y - 0.008 * s), 0.014 * s)
        temple = gauss(ax - 0.068 * s, 0.018 * s) * gauss(py - (brow_y + 0.010 * s), 0.022 * s)
        w = min(1.0, 0.72 * hollow + 0.65 * socket + 0.50 * temple)
        r, g, b, a = 0.18, 0.14, 0.15, w * 0.50

    return r, g, b, a


def rasterize_detail(size: int, pos, nrm, uv, idx, head: HeadSurfaceSampler, prof, detail_name: str):
    lm = head.landmarks
    img = np.zeros((size, size, 4), dtype=np.uint8)
    written = 0

    for tri in idx:
        a_i, b_i, c_i = int(tri[0]), int(tri[1]), int(tri[2])
        p0, p1, p2 = pos[a_i], pos[b_i], pos[c_i]
        if max(p0[1], p1[1], p2[1]) < lm.chin_y - 0.005:
            continue
        if max(p0[2], p1[2], p2[2]) < lm.center[2] + 0.012:
            continue
        if max(nrm[a_i, 2], nrm[b_i, 2], nrm[c_i, 2]) < -0.05:
            continue

        t0, t1, t2 = uv[a_i] * (size - 1), uv[b_i] * (size - 1), uv[c_i] * (size - 1)
        min_x = max(0, int(math.floor(min(t0[0], t1[0], t2[0]))) - 1)
        max_x = min(size - 1, int(math.ceil(max(t0[0], t1[0], t2[0]))) + 1)
        min_y = max(0, int(math.floor(min(t0[1], t1[1], t2[1]))) - 1)
        max_y = min(size - 1, int(math.ceil(max(t0[1], t1[1], t2[1]))) + 1)
        if max_x - min_x > 80 or max_y - min_y > 80:
            continue

        denom = (t1[1] - t2[1]) * (t0[0] - t2[0]) + (t2[0] - t1[0]) * (t0[1] - t2[1])
        if abs(denom) < 1e-6:
            continue
        inv_d = 1.0 / denom

        for py_i in range(min_y, max_y + 1):
            for px_i in range(min_x, max_x + 1):
                w0 = ((t1[1] - t2[1]) * (px_i - t2[0]) + (t2[0] - t1[0]) * (py_i - t2[1])) * inv_d
                w1 = ((t2[1] - t0[1]) * (px_i - t2[0]) + (t0[0] - t2[0]) * (py_i - t2[1])) * inv_d
                w2 = 1.0 - w0 - w1
                if w0 < -0.08 or w1 < -0.08 or w2 < -0.08:
                    continue
                wp = w0 * p0 + w1 * p1 + w2 * p2
                r, g, b, al = eval_detail(detail_name, float(wp[0]), float(wp[1]), float(wp[2]), lm, prof)
                if al <= 0.01:
                    continue
                ua = int(round(al * 255.0))
                if ua > img[py_i, px_i, 3]:
                    img[py_i, px_i, 0] = int(np.clip(r * 255.0, 0, 255))
                    img[py_i, px_i, 1] = int(np.clip(g * 255.0, 0, 255))
                    img[py_i, px_i, 2] = int(np.clip(b * 255.0, 0, 255))
                    img[py_i, px_i, 3] = min(255, ua)
                    written += 1
    return img, written


def main():
    size = 512
    out_dir = REPO / "assets/characters/face_details"
    total_bytes = 0
    for prof_name, glb in [
        ("male",   REPO / "assets/characters/bodies/humanoid/male_body.glb"),
        ("female", REPO / "assets/characters/bodies/humanoid/female_body.glb"),
    ]:
        head = HeadSurfaceSampler(glb)
        prof = FACE_PROFILES[prof_name]
        pos, nrm, uv, idx = load_prim0_full(glb)
        for did, dname in DETAILS:
            rgba, written = rasterize_detail(size, pos, nrm, uv, idx, head, prof, dname)
            assert written > 50, f"Too few pixels ({written}) written for {prof_name}_{dname}"
            out_p = out_dir / f"{prof_name}_{dname}.png"
            nb = save_rgba_png(out_p, rgba)
            total_bytes += nb
            print(f"[FACE_DETAIL] {out_p.name:24s} | px={written:5d} | {nb/1024:.1f} KiB")
    print(f"[FACE_DETAIL] Total size: {total_bytes/1024:.1f} KiB")


if __name__ == "__main__":
    main()

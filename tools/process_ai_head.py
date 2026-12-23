#!/usr/bin/env python3
"""process_ai_head.py — Convert a raw AI-generated bust/head GLB into Wuxing's
engine-standard MODULAR_SLOT_HEAD format (Tier 2 & Tier 3).

Pure Python + NumPy (no Blender / Pillow required).

Pipeline:
  1. Read raw GLB mesh primitives (positions, normals, UVs, indices, embedded textures).
  2. Optional yaw alignment (--yaw) and chest/shoulder trim (--neck-trim).
  3. Center X=0 and fit vertically/depth-wise onto male_body.glb or female_body.glb.
  4. Build smooth Mixamo Neck->Head skin weights & copy exact IBM = inv(globalRest).
  5. Preserve up to 3 primitives:
       prim[0]: MAT_Head_Skin   (face skin albedo + optional normal)
       prim[1]: MAT_Head_Eyes   (existing eye mesh, or generated glossy spheres via --auto-eyes)
       prim[2]: MAT_Head_Lashes (optional alpha-cutout eyelashes/brows)
  6. Export:
       assets/characters/equipment/head/<id>.glb
       assets/characters/morphs/<id>_morphs.bin      (WFM1, 11 channels, neck_seam=0.000m)
       assets/characters/face_details/<id>_*.png     (UV-aligned 512x512 RGBA decals)
  7. Validate bone count, IBM error, primitive count (<= 3), normals, and neck seam.
"""
from __future__ import annotations

import argparse
import json
import math
import os
import struct
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
BODY_PATHS = {
    "male": ROOT / "assets/characters/bodies/humanoid/male_body.glb",
    "female": ROOT / "assets/characters/bodies/humanoid/female_body.glb",
}
BODY_SPECS = {
    "male":   {"chin_y": 1.5864, "top_y": 1.8400, "neck_cut_y": 1.5450, "center_z": 0.0493, "forehead_z": 0.1531, "half_w": 0.0965},
    "female": {"chin_y": 1.6072, "top_y": 1.8401, "neck_cut_y": 1.5650, "center_z": 0.0389, "forehead_z": 0.1439, "half_w": 0.0948},
}


# ---------------------------------------------------------------------------
# Minimal PNG writer (stdlib zlib + struct)
# ---------------------------------------------------------------------------
def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def encode_png_rgba(img: np.ndarray) -> bytes:
    h, w, c = img.shape
    assert c == 4 and img.dtype == np.uint8
    raw = np.concatenate([np.zeros((h, 1), dtype=np.uint8), img.reshape(h, w * 4)], axis=1).tobytes()
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", zlib.compress(raw, 6)) + _png_chunk(b"IEND", b"")


def make_eye_texture_png(size: int = 256) -> bytes:
    """Procedural crisp Wuxia iris/sclera texture with subtle limbal ring & catchlight tint."""
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    u = xx / float(size - 1) - 0.5
    v = yy / float(size - 1) - 0.5
    r = np.sqrt(u * u + v * v)
    ang = np.arctan2(v, u)

    img = np.zeros((size, size, 4), dtype=np.uint8)
    # Warm off-white sclera with soft pink edge tint
    sclera = np.clip(1.0 - np.clip((r - 0.30) / 0.25, 0.0, 1.0) * 0.12, 0.0, 1.0)
    img[..., 0] = (242 * sclera).astype(np.uint8)
    img[..., 1] = (236 * sclera).astype(np.uint8)
    img[..., 2] = (232 * sclera).astype(np.uint8)
    img[..., 3] = 255

    # Dark chestnut-obsidian iris with radial fibers
    iris_r = 0.24
    iris_mask = r <= iris_r
    fibers = 0.5 + 0.5 * np.sin(ang * 28.0 + r * 20.0)
    grad = np.clip(1.0 - r / iris_r, 0.0, 1.0)
    limbal = np.exp(-(((r - iris_r) / 0.022) ** 2))
    ir_r = np.clip(0.10 + 0.24 * grad * (0.65 + 0.35 * fibers) - 0.08 * limbal, 0.02, 1.0)
    ir_g = np.clip(0.07 + 0.16 * grad * (0.65 + 0.35 * fibers) - 0.06 * limbal, 0.02, 1.0)
    ir_b = np.clip(0.06 + 0.11 * grad * (0.65 + 0.35 * fibers) - 0.05 * limbal, 0.02, 1.0)
    img[iris_mask, 0] = (ir_r[iris_mask] * 255).astype(np.uint8)
    img[iris_mask, 1] = (ir_g[iris_mask] * 255).astype(np.uint8)
    img[iris_mask, 2] = (ir_b[iris_mask] * 255).astype(np.uint8)

    # Crisp dark pupil
    pupil_mask = r <= 0.095
    img[pupil_mask, :3] = (14, 12, 14)

    # Soft painted secondary catchlight (complemented by live specular highlight)
    sp = ((u + 0.075) ** 2 + (v + 0.085) ** 2) < (0.032 ** 2)
    img[sp, :3] = 252
    return encode_png_rgba(img)


# ---------------------------------------------------------------------------
# GLB parsing helpers
# ---------------------------------------------------------------------------
def read_glb(path: Path) -> Tuple[dict, bytes]:
    data = path.read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"Not a valid GLB file: {path}")
    jlen = struct.unpack_from("<I", data, 12)[0]
    j = json.loads(data[20:20 + jlen].decode("utf-8"))
    boff = 20 + jlen
    if boff + 8 > len(data):
        return j, b""
    blen, btype = struct.unpack_from("<II", data, boff)
    if btype != 0x004E4942:
        return j, b""
    return j, data[boff + 8:boff + 8 + blen]


COMP_DTYPE = {
    5120: np.int8, 5121: np.uint8,
    5122: np.int16, 5123: np.uint16,
    5125: np.uint32, 5126: np.float32,
}
TYPE_COLS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


def read_accessor(j: dict, b: bytes, idx: int) -> np.ndarray:
    acc = j["accessors"][idx]
    bv = j["bufferViews"][acc["bufferView"]]
    dt = np.dtype(COMP_DTYPE[acc["componentType"]]).newbyteorder("<")
    cols = TYPE_COLS[acc["type"]]
    off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = bv.get("byteStride")
    count = acc["count"]
    if stride and stride != cols * dt.itemsize:
        out = np.empty((count, cols), dtype=dt)
        for i in range(count):
            out[i] = np.frombuffer(b, dtype=dt, count=cols, offset=off + i * stride)
        return out
    arr = np.frombuffer(b, dtype=dt, count=count * cols, offset=off)
    return arr.reshape(count, cols) if cols > 1 else arr.copy()


def extract_image_bytes(j: dict, b: bytes, mat_idx: Optional[int], key: str) -> Optional[Tuple[bytes, str]]:
    if mat_idx is None or mat_idx >= len(j.get("materials", [])):
        return None
    mat = j["materials"][mat_idx]
    pbr = mat.get("pbrMetallicRoughness", {})
    tex_info = pbr.get(key) if key != "normalTexture" else mat.get("normalTexture")
    if not tex_info:
        return None
    tex = j["textures"][tex_info["index"]]
    img = j["images"][tex["source"]]
    if "bufferView" not in img:
        return None
    bv = j["bufferViews"][img["bufferView"]]
    off = bv.get("byteOffset", 0)
    return b[off:off + bv["byteLength"]], img.get("mimeType", "image/png")


# ---------------------------------------------------------------------------
# Reference skeleton extraction from male_body.glb / female_body.glb
# ---------------------------------------------------------------------------
def extract_body_skeleton(body_path: Path) -> Tuple[List[dict], List[int], np.ndarray, Dict[str, int]]:
    j, b = read_glb(body_path)
    skin = j["skins"][0]
    joints = skin["joints"]
    ibms = read_accessor(j, b, skin["inverseBindMatrices"]).astype(np.float32)  # (N, 16)
    node_defs = []
    name_to_jidx: Dict[str, int] = {}
    node_to_jidx = {ni: ji for ji, ni in enumerate(joints)}
    for ji, ni in enumerate(joints):
        nd = j["nodes"][ni]
        name = nd.get("name", f"bone_{ji}")
        name_to_jidx[name] = ji
        children = [node_to_jidx[c] for c in nd.get("children", []) if c in node_to_jidx]
        node_defs.append({
            "name": name,
            "translation": [float(x) for x in nd.get("translation", [0.0, 0.0, 0.0])],
            "rotation": [float(x) for x in nd.get("rotation", [0.0, 0.0, 0.0, 1.0])],
            "scale": [float(x) for x in nd.get("scale", [1.0, 1.0, 1.0])],
            "children": children,
        })
    return node_defs, joints, ibms, name_to_jidx


def _quat_to_mat(q: List[float]) -> np.ndarray:
    x, y, z, w = q
    return np.array([
        [1 - 2*(y*y + z*z), 2*(x*y - z*w),     2*(x*z + y*w),     0],
        [2*(x*y + z*w),     1 - 2*(x*x + z*z), 2*(y*z - x*w),     0],
        [2*(x*z - y*w),     2*(y*z + x*w),     1 - 2*(x*x + y*y), 0],
        [0,                 0,                 0,                 1],
    ], dtype=np.float64)


def compute_node_global_mats(node_defs: List[dict]) -> List[np.ndarray]:
    n = len(node_defs)
    parent = [-1] * n
    for i, nd in enumerate(node_defs):
        for c in nd["children"]:
            parent[c] = i
    locals_m = []
    for nd in node_defs:
        m = _quat_to_mat(nd["rotation"])
        s = nd["scale"]
        m[:3, 0] *= s[0]
        m[:3, 1] *= s[1]
        m[:3, 2] *= s[2]
        m[:3, 3] = nd["translation"]
        locals_m.append(m)
    globals_m: List[Optional[np.ndarray]] = [None] * n

    def resolve(i: int) -> np.ndarray:
        if globals_m[i] is not None:
            return globals_m[i]  # type: ignore
        if parent[i] < 0:
            globals_m[i] = locals_m[i]
        else:
            globals_m[i] = resolve(parent[i]) @ locals_m[i]
        return globals_m[i]  # type: ignore

    return [resolve(i) for i in range(n)]


# ---------------------------------------------------------------------------
# Geometry normalization, eye spheres & weights
# ---------------------------------------------------------------------------
def rot_y(pts: np.ndarray, yaw_deg: float) -> np.ndarray:
    if abs(yaw_deg) < 1e-4:
        return pts
    r = math.radians(yaw_deg)
    c, s = math.cos(r), math.sin(r)
    m = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]], dtype=np.float32)
    return pts @ m.T


def compute_smooth_normals(pos: np.ndarray, idx: np.ndarray) -> np.ndarray:
    nrm = np.zeros_like(pos, dtype=np.float32)
    tris = idx.reshape(-1, 3)
    a, b, c = pos[tris[:, 0]], pos[tris[:, 1]], pos[tris[:, 2]]
    fn = np.cross(b - a, c - a)
    np.add.at(nrm, tris[:, 0], fn)
    np.add.at(nrm, tris[:, 1], fn)
    np.add.at(nrm, tris[:, 2], fn)
    ln = np.linalg.norm(nrm, axis=1, keepdims=True)
    nrm = np.where(ln > 1e-9, nrm / np.maximum(ln, 1e-9), np.array([0, 0, 1], dtype=np.float32))
    return nrm.astype(np.float32)


def trim_bottom_triangles(pos: np.ndarray, nrm: np.ndarray, uv: np.ndarray, idx: np.ndarray, frac: float):
    if frac <= 1e-4:
        return pos, nrm, uv, idx
    ymin, ymax = float(pos[:, 1].min()), float(pos[:, 1].max())
    cut = ymin + (ymax - ymin) * frac
    tris = idx.reshape(-1, 3)
    keep = (pos[tris, 1].mean(axis=1)) >= cut
    if keep.sum() < 12:
        return pos, nrm, uv, idx
    kept = tris[keep].reshape(-1)
    uniq, inv = np.unique(kept, return_inverse=True)
    return pos[uniq], nrm[uniq], uv[uniq], inv.astype(np.uint32)


def make_eyeball_mesh(eye_l: np.ndarray, eye_r: np.ndarray, radius: float = 0.0125, stacks: int = 10, slices: int = 16):
    all_p, all_n, all_uv, all_i = [], [], [], []
    base = 0
    for c in (eye_l, eye_r):
        for st in range(stacks + 1):
            v = st / float(stacks)
            phi = v * math.pi  # 0 (+Z iris pole) .. pi (-Z back)
            for sl in range(slices + 1):
                u = sl / float(slices)
                th = u * 2.0 * math.pi
                lx = math.sin(phi) * math.cos(th)
                ly = math.sin(phi) * math.sin(th)
                lz = math.cos(phi)
                all_p.append(c + np.array([lx, ly, lz], dtype=np.float32) * radius)
                all_n.append(np.array([lx, ly, lz], dtype=np.float32))
                # Planar front UV centered on iris pole (+Z)
                all_uv.append([0.5 + 0.48 * lx, 0.5 - 0.48 * ly])
        ring = slices + 1
        for st in range(stacks):
            for sl in range(slices):
                a = base + st * ring + sl
                b = a + 1
                c_i = a + ring
                d = c_i + 1
                all_i.extend([a, b, d, a, d, c_i])
        base += (stacks + 1) * ring
    return (
        np.array(all_p, dtype=np.float32),
        np.array(all_n, dtype=np.float32),
        np.array(all_uv, dtype=np.float32),
        np.array(all_i, dtype=np.uint32),
    )


def build_head_weights(pos: np.ndarray, head_ji: int, neck_ji: int, neck_y: float, blend_h: float = 0.035):
    n = len(pos)
    joints = np.zeros((n, 4), dtype=np.uint8)
    weights = np.zeros((n, 4), dtype=np.float32)
    t = np.clip((pos[:, 1] - neck_y) / max(blend_h, 1e-4), 0.0, 1.0)
    # Smoothstep across lower neck seam so turning the head never tears open
    w_head = t * t * (3.0 - 2.0 * t)
    w_neck = 1.0 - w_head
    joints[:, 0] = head_ji
    joints[:, 1] = neck_ji
    weights[:, 0] = w_head
    weights[:, 1] = w_neck
    return joints, weights


# ---------------------------------------------------------------------------
# Sparse WFM1 morph generator (identical binary schema to character/face_morph.c)
# ---------------------------------------------------------------------------
def _gauss(d2: np.ndarray, sigma: float) -> np.ndarray:
    return np.exp(-d2 / max(2.0 * sigma * sigma, 1e-8))


def generate_morph_bin(pos: np.ndarray, spec: dict, out_path: Path) -> Tuple[int, float]:
    h = spec["top_y"] - spec["chin_y"]
    hw = spec["half_w"]
    cy = spec["chin_y"]
    cz = spec["center_z"]
    fz = spec["forehead_z"]

    x, y, z = pos[:, 0], pos[:, 1], pos[:, 2]
    ax = np.abs(x)
    ny = (y - cy) / h
    # Strictly zero on lower neck seam
    neck_gate = np.clip((y - (spec["neck_cut_y"] + 0.020)) / 0.035, 0.0, 1.0)
    front_gate = np.clip((z - cz) / max(fz - cz, 0.04), 0.0, 1.0)
    sx = np.sign(x)

    eye_y = cy + 0.56 * h
    eye_x = 0.34 * hw
    nose_y = cy + 0.36 * h
    mouth_y = cy + 0.19 * h
    brow_y = cy + 0.65 * h

    channels: List[np.ndarray] = []
    # 0: face width
    d = np.zeros_like(pos)
    d[:, 0] = sx * 0.014 * _gauss(((ny - 0.42) / 0.30) ** 2, 0.7) * front_gate
    channels.append(d * neck_gate[:, None])
    # 1: jaw width
    d = np.zeros_like(pos)
    d[:, 0] = sx * 0.018 * _gauss(((ny - 0.18) / 0.18) ** 2 + ((ax - 0.70 * hw) / (0.45 * hw)) ** 2, 0.8) * front_gate
    channels.append(d * neck_gate[:, None])
    # 2: chin length/projection
    d = np.zeros_like(pos)
    m = _gauss(((x / (0.38 * hw)) ** 2 + ((ny - 0.05) / 0.12) ** 2), 0.75) * front_gate
    d[:, 1] = -0.015 * m
    d[:, 2] = 0.010 * m
    channels.append(d * neck_gate[:, None])
    # 3: cheekbones
    d = np.zeros_like(pos)
    m = _gauss((((ax - 0.62 * hw) / (0.28 * hw)) ** 2 + ((ny - 0.44) / 0.12) ** 2), 0.7) * front_gate
    d[:, 0] = sx * 0.010 * m
    d[:, 2] = 0.012 * m
    channels.append(d * neck_gate[:, None])
    # 4: eye scale
    d = np.zeros_like(pos)
    ex = ax - eye_x
    ey = y - eye_y
    m = _gauss((ex / (0.18 * hw)) ** 2 + (ey / (0.075 * h)) ** 2, 0.75) * front_gate
    d[:, 1] = ey * 0.45 * m
    d[:, 0] = sx * ex * 0.20 * m
    channels.append(d * neck_gate[:, None])
    # 5: eye slant (outer corner lift)
    d = np.zeros_like(pos)
    m = _gauss((((ax - 0.50 * hw) / (0.16 * hw)) ** 2 + ((y - eye_y) / (0.07 * h)) ** 2), 0.7) * front_gate
    d[:, 1] = 0.008 * m
    channels.append(d * neck_gate[:, None])
    # 6: nose length
    d = np.zeros_like(pos)
    m = _gauss(((x / (0.16 * hw)) ** 2 + ((y - nose_y) / (0.11 * h)) ** 2), 0.7) * front_gate
    d[:, 1] = -0.010 * m
    d[:, 2] = 0.014 * m
    channels.append(d * neck_gate[:, None])
    # 7: nose width
    d = np.zeros_like(pos)
    m = _gauss((((ax - 0.14 * hw) / (0.12 * hw)) ** 2 + ((y - (nose_y - 0.02 * h)) / (0.06 * h)) ** 2), 0.7) * front_gate
    d[:, 0] = sx * 0.008 * m
    channels.append(d * neck_gate[:, None])
    # 8: mouth corner smile
    d = np.zeros_like(pos)
    m = _gauss((((ax - 0.26 * hw) / (0.14 * hw)) ** 2 + ((y - mouth_y) / (0.06 * h)) ** 2), 0.7) * front_gate
    d[:, 1] = 0.008 * m
    channels.append(d * neck_gate[:, None])
    # 9: brow height
    d = np.zeros_like(pos)
    m = _gauss((((ax - eye_x) / (0.28 * hw)) ** 2 + ((y - brow_y) / (0.06 * h)) ** 2), 0.75) * front_gate
    d[:, 1] = 0.009 * m
    channels.append(d * neck_gate[:, None])
    # 10: age (hollow cheeks + slight brow drop)
    d = np.zeros_like(pos)
    cheek = _gauss((((ax - 0.56 * hw) / (0.24 * hw)) ** 2 + ((ny - 0.28) / 0.14) ** 2), 0.75) * front_gate
    brow_m = _gauss((((ax - eye_x) / (0.28 * hw)) ** 2 + ((y - brow_y) / (0.06 * h)) ** 2), 0.75) * front_gate
    d[:, 0] -= sx * 0.006 * cheek
    d[:, 2] -= 0.011 * cheek
    d[:, 1] -= 0.006 * brow_m
    channels.append(d * neck_gate[:, None])

    neck_mask = pos[:, 1] <= (spec["neck_cut_y"] + 0.010)
    max_neck = max((float(np.linalg.norm(ch[neck_mask], axis=1).max()) if neck_mask.any() else 0.0) for ch in channels)

    buf = bytearray()
    buf += b"WFM1"
    buf += struct.pack("<III", 0, len(pos), len(channels))
    total_entries = 0
    for ch in channels:
        mag = np.linalg.norm(ch, axis=1)
        vis = np.nonzero(mag > 1.5e-4)[0]
        buf += struct.pack("<I", len(vis))
        for vi in vis:
            dx, dy, dz = ch[vi]
            buf += struct.pack("<Ifff", int(vi), float(dx), float(dy), float(dz))
        total_entries += len(vis)

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(buf))
    return total_entries, max_neck


# ---------------------------------------------------------------------------
# UV-aligned 512x512 RGBA face detail decal generator (matches face_detail.c)
# ---------------------------------------------------------------------------
def _eval_detail_rgba(slug: str, p: np.ndarray, spec: dict) -> Tuple[np.ndarray, np.ndarray]:
    h = spec["top_y"] - spec["chin_y"]
    hw = spec["half_w"]
    cy = spec["chin_y"]
    cz = spec["center_z"]
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    ax = np.abs(x)
    ny = (y - cy) / h
    front = np.clip((z - (cz + 0.02)) / 0.05, 0.0, 1.0)
    rgb = np.zeros(p.shape[:-1] + (3,), dtype=np.float32)
    a = np.zeros(p.shape[:-1], dtype=np.float32)

    if slug == "elder":
        fore = np.exp(-((x / (0.55 * hw)) ** 2)) * (np.exp(-(((ny - 0.78) / 0.015) ** 2)) + np.exp(-(((ny - 0.84) / 0.014) ** 2)))
        crows = np.exp(-((((ax - 0.62 * hw) / (0.14 * hw)) ** 2) + ((ny - 0.56) / 0.032) ** 2)) * (0.5 + 0.5 * np.sin((ny - 0.56) * 260.0))
        naso = np.exp(-((((ax - (0.18 + (0.34 - ny) * 0.62) * hw) / (0.045 * hw)) ** 2))) * np.clip(1.0 - np.abs(ny - 0.28) / 0.14, 0.0, 1.0)
        m = np.clip((0.50 * fore + 0.45 * crows + 0.55 * naso) * front, 0.0, 0.62)
        rgb[..., 0], rgb[..., 1], rgb[..., 2] = 0.28, 0.18, 0.14
        a = m
    elif slug == "scar":
        d = (x - (-0.015 + (ny - 0.46) * 0.18)) / (0.032 * hw)
        seg = np.exp(-(d * d)) * np.clip(1.0 - np.abs(ny - 0.46) / 0.22, 0.0, 1.0) * front
        rgb[..., 0], rgb[..., 1], rgb[..., 2] = 0.58, 0.30, 0.28
        a = np.clip(seg * 0.78, 0.0, 0.78)
    elif slug == "weathered":
        cheeks = np.exp(-((((ax - 0.44 * hw) / (0.36 * hw)) ** 2) + ((ny - 0.40) / 0.22) ** 2))
        m = np.clip(cheeks * 0.34 * front, 0.0, 0.36)
        rgb[..., 0], rgb[..., 1], rgb[..., 2] = 0.46, 0.28, 0.18
        a = m
    elif slug == "blush":
        blush = np.exp(-((((ax - 0.45 * hw) / (0.20 * hw)) ** 2) + ((ny - 0.40) / 0.095) ** 2))
        lips = np.exp(-(((x / (0.25 * hw)) ** 2) + ((ny - 0.19) / 0.032) ** 2))
        m = np.clip((blush * 0.36 + lips * 0.48) * front, 0.0, 0.55)
        rgb[..., 0], rgb[..., 1], rgb[..., 2] = 0.80, 0.30, 0.32
        a = m
    elif slug == "gaunt":
        hollow = np.exp(-((((ax - 0.54 * hw) / (0.20 * hw)) ** 2) + ((ny - 0.28) / 0.13) ** 2))
        under_eye = np.exp(-((((ax - 0.34 * hw) / (0.18 * hw)) ** 2) + ((ny - 0.50) / 0.045) ** 2))
        m = np.clip((hollow * 0.42 + under_eye * 0.40) * front, 0.0, 0.50)
        rgb[..., 0], rgb[..., 1], rgb[..., 2] = 0.26, 0.22, 0.22
        a = m
    return rgb, a


def generate_face_details(pos: np.ndarray, uv: np.ndarray, idx: np.ndarray, spec: dict, head_id: str, out_dir: Path, res: int = 512):
    out_dir.mkdir(parents=True, exist_ok=True)
    tris = idx.reshape(-1, 3)
    front_mask = pos[tris, 2].mean(axis=1) > (spec["center_z"] + 0.01)
    ft = tris[front_mask]

    # Rasterize 3D (x,y,z) per UV texel once for all 5 detail PNGs
    pos_buf = np.zeros((res, res, 3), dtype=np.float32)
    occ = np.zeros((res, res), dtype=bool)
    u_px = uv[:, 0] * (res - 1)
    v_px = (1.0 - uv[:, 1]) * (res - 1)  # flip V to image top-down (matches raylib LoadImage)
    for a, b, c in ft:
        ax, ay = u_px[a], v_px[a]
        bx, by = u_px[b], v_px[b]
        cx, cy = u_px[c], v_px[c]
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-6:
            continue
        x0, x1 = max(0, int(math.floor(min(ax, bx, cx)))), min(res - 1, int(math.ceil(max(ax, bx, cx))))
        y0, y1 = max(0, int(math.floor(min(ay, by, cy)))), min(res - 1, int(math.ceil(max(ay, by, cy))))
        if x1 < x0 or y1 < y0:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1, dtype=np.float32), np.arange(y0, y1 + 1, dtype=np.float32))
        w1 = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / den
        w2 = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / den
        w3 = 1.0 - w1 - w2
        inside = (w1 >= -1e-4) & (w2 >= -1e-4) & (w3 >= -1e-4)
        if not inside.any():
            continue
        p_tri = w1[..., None] * pos[a] + w2[..., None] * pos[b] + w3[..., None] * pos[c]
        sub_occ = occ[y0:y1 + 1, x0:x1 + 1]
        sub_pos = pos_buf[y0:y1 + 1, x0:x1 + 1]
        sub_pos[inside] = p_tri[inside]
        sub_occ[inside] = True

    for slug in ("elder", "scar", "weathered", "blush", "gaunt"):
        rgba = np.zeros((res, res, 4), dtype=np.uint8)
        rgb, al = _eval_detail_rgba(slug, pos_buf, spec)
        m = occ & (al > 0.004)
        rgba[m, 0] = np.clip(rgb[m, 0] * 255.0, 0, 255).astype(np.uint8)
        rgba[m, 1] = np.clip(rgb[m, 1] * 255.0, 0, 255).astype(np.uint8)
        rgba[m, 2] = np.clip(rgb[m, 2] * 255.0, 0, 255).astype(np.uint8)
        rgba[m, 3] = np.clip(al[m] * 255.0, 0, 255).astype(np.uint8)
        (out_dir / f"{head_id}_{slug}.png").write_bytes(encode_png_rgba(rgba))


# ---------------------------------------------------------------------------
# Minimal GLB writer (exact Mixamo skeleton + <= 3 skinned primitives)
# ---------------------------------------------------------------------------
def write_glb(out_path: Path, prims: List[dict], node_defs: List[dict], ibms: np.ndarray, images_raw: List[Tuple[bytes, str, str]]):
    bin_buf = bytearray()
    buffer_views = []
    accessors = []

    def add_view(raw: bytes, target: Optional[int] = None) -> int:
        while len(bin_buf) % 4 != 0:
            bin_buf.append(0)
        off = len(bin_buf)
        bin_buf.extend(raw)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(raw)}
        if target is not None:
            bv["target"] = target
        buffer_views.append(bv)
        return len(buffer_views) - 1

    def add_acc(arr: np.ndarray, comp: int, typ: str, target: Optional[int] = None, minmax: bool = False) -> int:
        arr_c = np.ascontiguousarray(arr)
        bv = add_view(arr_c.tobytes(), target)
        acc = {"bufferView": bv, "componentType": comp, "count": int(arr_c.shape[0]), "type": typ}
        if minmax:
            acc["min"] = [float(x) for x in arr_c.min(axis=0)]
            acc["max"] = [float(x) for x in arr_c.max(axis=0)]
        accessors.append(acc)
        return len(accessors) - 1

    images_json, textures_json = [], []
    for img_bytes, mime, name in images_raw:
        bv = add_view(img_bytes)
        images_json.append({"bufferView": bv, "mimeType": mime, "name": name})
        textures_json.append({"source": len(images_json) - 1})

    ibm_acc = add_acc(ibms.astype(np.float32), 5126, "MAT4")

    materials_json = []
    meshes_prims = []
    for pi, pr in enumerate(prims):
        attrs = {
            "POSITION":   add_acc(pr["pos"].astype(np.float32), 5126, "VEC3", 34962, minmax=True),
            "NORMAL":     add_acc(pr["nrm"].astype(np.float32), 5126, "VEC3", 34962),
            "TEXCOORD_0": add_acc(pr["uv"].astype(np.float32),  5126, "VEC2", 34962),
            "JOINTS_0":   add_acc(pr["joints"].astype(np.uint8), 5121, "VEC4", 34962),
            "WEIGHTS_0":  add_acc(pr["weights"].astype(np.float32), 5126, "VEC4", 34962),
        }
        idx_arr = pr["idx"].astype(np.uint32)
        if pr["pos"].shape[0] <= 65535:
            idx_acc = add_acc(idx_arr.astype(np.uint16), 5123, "SCALAR", 34963)
        else:
            idx_acc = add_acc(idx_arr, 5125, "SCALAR", 34963)

        mat: dict = {
            "name": pr["mat_name"],
            "doubleSided": pr.get("double_sided", False),
            "pbrMetallicRoughness": {
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "metallicFactor": 0.0,
                "roughnessFactor": pr.get("roughness", 0.55),
            },
        }
        if pr.get("base_tex_idx") is not None:
            mat["pbrMetallicRoughness"]["baseColorTexture"] = {"index": pr["base_tex_idx"]}
        if pr.get("normal_tex_idx") is not None:
            mat["normalTexture"] = {"index": pr["normal_tex_idx"]}
        if pr.get("alpha_mode"):
            mat["alphaMode"] = pr["alpha_mode"]
            if pr["alpha_mode"] == "MASK":
                mat["alphaCutoff"] = pr.get("alpha_cutoff", 0.45)

        materials_json.append(mat)
        meshes_prims.append({"attributes": attrs, "indices": idx_acc, "material": pi})

    nodes_json = []
    for nd in node_defs:
        nodes_json.append({
            "name": nd["name"],
            "translation": nd["translation"],
            "rotation": nd["rotation"],
            "scale": nd["scale"],
            "children": nd["children"],
        })
    mesh_node_idx = len(nodes_json)
    nodes_json.append({"name": "ModularHead", "mesh": 0, "skin": 0})
    n_bones = len(node_defs)
    # Find bone roots (nodes not listed as children of any bone)
    is_child = set()
    for nd in node_defs:
        is_child.update(nd["children"])
    roots = [i for i in range(n_bones) if i not in is_child]

    gltf = {
        "asset": {"version": "2.0", "generator": "wuxing_process_ai_head"},
        "scene": 0,
        "scenes": [{"nodes": roots + [mesh_node_idx]}],
        "nodes": nodes_json,
        "meshes": [{"name": "ModularHeadMesh", "primitives": meshes_prims}],
        "skins": [{"inverseBindMatrices": ibm_acc, "joints": list(range(n_bones))}],
        "materials": materials_json,
        "textures": textures_json,
        "images": images_json,
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_buf)}],
    }

    j_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(j_bytes) % 4 != 0:
        j_bytes += b" "
    while len(bin_buf) % 4 != 0:
        bin_buf.append(0)
    total = 12 + 8 + len(j_bytes) + 8 + len(bin_buf)
    header = struct.pack("<III", 0x46546C67, 2, total)
    j_hdr = struct.pack("<II", len(j_bytes), 0x4E4F534A)
    b_hdr = struct.pack("<II", len(bin_buf), 0x004E4942)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + j_hdr + j_bytes + b_hdr + bytes(bin_buf))


# ---------------------------------------------------------------------------
# Main processing & validation
# ---------------------------------------------------------------------------
def process_head(input_glb: Path, head_id: str, body: str, yaw_deg: float = 0.0,
                 neck_trim: float = 0.0, target_height: Optional[float] = None,
                 auto_eyes: bool = False, write_details: bool = True,
                 out_root: Optional[Path] = None) -> dict:
    spec = BODY_SPECS[body]
    body_path = BODY_PATHS[body]
    node_defs, _, body_ibms, name_to_jidx = extract_body_skeleton(body_path)
    head_ji = name_to_jidx.get("mixamorig:Head", 0)
    neck_ji = name_to_jidx.get("mixamorig:Neck", head_ji)

    j_in, b_in = read_glb(input_glb)
    raw_prims = []
    for m in j_in.get("meshes", []):
        for pr in m.get("primitives", []):
            if "POSITION" not in pr.get("attributes", {}):
                continue
            pos = read_accessor(j_in, b_in, pr["attributes"]["POSITION"]).astype(np.float32)
            nrm = (read_accessor(j_in, b_in, pr["attributes"]["NORMAL"]).astype(np.float32)
                   if "NORMAL" in pr["attributes"] else None)
            uv = (read_accessor(j_in, b_in, pr["attributes"]["TEXCOORD_0"]).astype(np.float32)
                  if "TEXCOORD_0" in pr["attributes"] else np.zeros((len(pos), 2), dtype=np.float32))
            if "indices" in pr:
                idx = read_accessor(j_in, b_in, pr["indices"]).astype(np.uint32).reshape(-1)
            else:
                idx = np.arange(len(pos), dtype=np.uint32)
            mat_idx = pr.get("material")
            mat_name = j_in["materials"][mat_idx].get("name", "") if mat_idx is not None else ""
            raw_prims.append({
                "pos": rot_y(pos, yaw_deg),
                "nrm": rot_y(nrm, yaw_deg) if nrm is not None else compute_smooth_normals(rot_y(pos, yaw_deg), idx),
                "uv": uv,
                "idx": idx,
                "mat_idx": mat_idx,
                "mat_name": mat_name.lower(),
            })
    if not raw_prims:
        raise ValueError(f"No valid mesh primitives found in {input_glb}")

    # Classify primitives: skin (largest), optional eyes, optional lashes
    skin_pr = max(raw_prims, key=lambda p: len(p["pos"]))
    eye_pr = next((p for p in raw_prims if p is not skin_pr and ("eye" in p["mat_name"] or "iris" in p["mat_name"])), None)
    lash_pr = next((p for p in raw_prims if p is not skin_pr and p is not eye_pr and ("lash" in p["mat_name"] or "brow" in p["mat_name"])), None)

    if neck_trim > 0.0:
        skin_pr["pos"], skin_pr["nrm"], skin_pr["uv"], skin_pr["idx"] = trim_bottom_triangles(
            skin_pr["pos"], skin_pr["nrm"], skin_pr["uv"], skin_pr["idx"], neck_trim
        )

    # Fit transform derived from skin bounding box -> body target head box
    p_min = skin_pr["pos"].min(axis=0)
    p_max = skin_pr["pos"].max(axis=0)
    src_h = max(float(p_max[1] - p_min[1]), 1e-4)
    desired_h = target_height if target_height is not None else (spec["top_y"] - spec["neck_cut_y"])
    scale = desired_h / src_h
    src_cx = 0.5 * float(p_min[0] + p_max[0])
    src_cz = 0.5 * float(p_min[2] + p_max[2])
    offset = np.array([-src_cx * scale, spec["neck_cut_y"] - float(p_min[1]) * scale, spec["center_z"] - src_cz * scale], dtype=np.float32)

    def xform(pr: dict):
        pr["pos"] = pr["pos"] * scale + offset
        ln = np.linalg.norm(pr["nrm"], axis=1, keepdims=True)
        pr["nrm"] = np.where(ln > 1e-8, pr["nrm"] / np.maximum(ln, 1e-8), np.array([0, 0, 1], dtype=np.float32)).astype(np.float32)

    xform(skin_pr)
    if eye_pr:
        xform(eye_pr)
    if lash_pr:
        xform(lash_pr)

    images_raw: List[Tuple[bytes, str, str]] = []
    out_prims: List[dict] = []

    skin_tex = extract_image_bytes(j_in, b_in, skin_pr["mat_idx"], "baseColorTexture")
    skin_nrm = extract_image_bytes(j_in, b_in, skin_pr["mat_idx"], "normalTexture")
    skin_tex_idx = None
    skin_nrm_idx = None
    if skin_tex:
        skin_tex_idx = len(images_raw)
        images_raw.append((skin_tex[0], skin_tex[1], f"{head_id}_skin"))
    if skin_nrm:
        skin_nrm_idx = len(images_raw)
        images_raw.append((skin_nrm[0], skin_nrm[1], f"{head_id}_normal"))

    j0, w0 = build_head_weights(skin_pr["pos"], head_ji, neck_ji, spec["neck_cut_y"])
    out_prims.append({
        "mat_name": "MAT_Head_Skin",
        "pos": skin_pr["pos"], "nrm": skin_pr["nrm"], "uv": skin_pr["uv"], "idx": skin_pr["idx"],
        "joints": j0, "weights": w0,
        "roughness": 0.56, "base_tex_idx": skin_tex_idx, "normal_tex_idx": skin_nrm_idx,
    })

    if eye_pr is not None or auto_eyes:
        eye_tex = extract_image_bytes(j_in, b_in, eye_pr["mat_idx"], "baseColorTexture") if eye_pr else None
        eye_tex_idx = len(images_raw)
        if eye_tex:
            images_raw.append((eye_tex[0], eye_tex[1], f"{head_id}_eyes"))
        else:
            images_raw.append((make_eye_texture_png(256), "image/png", f"{head_id}_eyes"))
        if eye_pr is None:
            h_m = spec["top_y"] - spec["chin_y"]
            eye_y = spec["chin_y"] + 0.56 * h_m
            eye_x = 0.34 * spec["half_w"]
            # Seat eyeballs slightly inside measured front surface at eye height
            band = skin_pr["pos"][(np.abs(skin_pr["pos"][:, 1] - eye_y) < 0.025) & (np.abs(skin_pr["pos"][:, 0]) < spec["half_w"] * 0.7)]
            front_z = float(np.percentile(band[:, 2], 92)) if len(band) > 10 else spec["forehead_z"] - 0.015
            ep, en, euv, eidx = make_eyeball_mesh(
                np.array([ eye_x, eye_y, front_z - 0.010], dtype=np.float32),
                np.array([-eye_x, eye_y, front_z - 0.010], dtype=np.float32),
                radius=0.0122,
            )
            eye_pr = {"pos": ep, "nrm": en, "uv": euv, "idx": eidx}
        je, we = build_head_weights(eye_pr["pos"], head_ji, neck_ji, spec["neck_cut_y"])
        out_prims.append({
            "mat_name": "MAT_Head_Eyes",
            "pos": eye_pr["pos"], "nrm": eye_pr["nrm"], "uv": eye_pr["uv"], "idx": eye_pr["idx"],
            "joints": je, "weights": we,
            "roughness": 0.06, "base_tex_idx": eye_tex_idx,
        })

    if lash_pr is not None:
        lash_tex = extract_image_bytes(j_in, b_in, lash_pr["mat_idx"], "baseColorTexture")
        lash_tex_idx = None
        if lash_tex:
            lash_tex_idx = len(images_raw)
            images_raw.append((lash_tex[0], lash_tex[1], f"{head_id}_lashes"))
        jl, wl = build_head_weights(lash_pr["pos"], head_ji, neck_ji, spec["neck_cut_y"])
        out_prims.append({
            "mat_name": "MAT_Head_Lashes",
            "pos": lash_pr["pos"], "nrm": lash_pr["nrm"], "uv": lash_pr["uv"], "idx": lash_pr["idx"],
            "joints": jl, "weights": wl,
            "roughness": 0.60, "base_tex_idx": lash_tex_idx,
            "alpha_mode": "MASK", "alpha_cutoff": 0.45, "double_sided": True,
        })

    base_out = out_root if out_root is not None else ROOT / "assets/characters"
    head_glb = base_out / "equipment/head" / f"{head_id}.glb"
    morph_bin = base_out / "morphs" / f"{head_id}_morphs.bin"
    detail_dir = base_out / "face_details"

    # Compute IBM error check against reference body IBMs
    globals_m = compute_node_global_mats(node_defs)
    ibm_err = 0.0
    for i, gm in enumerate(globals_m):
        re_inv = np.linalg.inv(gm).T.reshape(-1)  # glTF column-major
        ibm_err = max(ibm_err, float(np.abs(re_inv - body_ibms[i]).max()))

    write_glb(head_glb, out_prims, node_defs, body_ibms, images_raw)
    morph_entries, max_neck = generate_morph_bin(skin_pr["pos"], spec, morph_bin)
    if write_details:
        generate_face_details(skin_pr["pos"], skin_pr["uv"], skin_pr["idx"], spec, head_id, detail_dir)

    return {
        "head_glb": str(head_glb),
        "morph_bin": str(morph_bin),
        "prims": len(out_prims),
        "skin_verts": int(len(skin_pr["pos"])),
        "skin_tris": int(len(skin_pr["idx"]) // 3),
        "bones": len(node_defs),
        "ibm_err": ibm_err,
        "morph_entries": morph_entries,
        "neck_seam_m": max_neck,
        "size_kib": head_glb.stat().st_size / 1024.0,
    }


def _make_synthetic_bust_glb(path: Path):
    """Creates a minimal UV-mapped bust sphere-cap GLB for --self-test."""
    stacks, slices = 18, 24
    pos, uv, idx = [], [], []
    for st in range(stacks + 1):
        v = st / float(stacks)
        phi = v * math.pi
        for sl in range(slices + 1):
            u = sl / float(slices)
            th = u * 2.0 * math.pi
            x = 0.10 * math.sin(phi) * math.sin(th)
            y = 0.14 * math.cos(phi)
            z = 0.12 * math.sin(phi) * math.cos(th)
            pos.append([x, y, z])
            uv.append([u, v])
    ring = slices + 1
    for st in range(stacks):
        for sl in range(slices):
            a = st * ring + sl
            idx.extend([a, a + ring, a + 1, a + 1, a + ring, a + ring + 1])
    P = np.array(pos, dtype=np.float32)
    UV = np.array(uv, dtype=np.float32)
    I = np.array(idx, dtype=np.uint16)
    N = compute_smooth_normals(P, I)
    skin_png = encode_png_rgba(np.full((64, 64, 4), [228, 198, 178, 255], dtype=np.uint8))

    bb = bytearray()
    def view(raw, tgt=None):
        while len(bb) % 4: bb.append(0)
        o = len(bb); bb.extend(raw)
        bv = {"buffer": 0, "byteOffset": o, "byteLength": len(raw)}
        if tgt: bv["target"] = tgt
        return bv
    bvs = [view(P.tobytes(), 34962), view(N.tobytes(), 34962), view(UV.tobytes(), 34962), view(I.tobytes(), 34963), view(skin_png)]
    gltf = {
        "asset": {"version": "2.0"},
        "scene": 0, "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}]}],
        "materials": [{"name": "AI_Skin", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "textures": [{"source": 0}],
        "images": [{"bufferView": 4, "mimeType": "image/png"}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(P), "type": "VEC3", "min": P.min(0).tolist(), "max": P.max(0).tolist()},
            {"bufferView": 1, "componentType": 5126, "count": len(N), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": len(UV), "type": "VEC2"},
            {"bufferView": 3, "componentType": 5123, "count": len(I), "type": "SCALAR"},
        ],
        "bufferViews": bvs,
        "buffers": [{"byteLength": len(bb)}],
    }
    jb = json.dumps(gltf).encode("utf-8")
    while len(jb) % 4: jb += b" "
    while len(bb) % 4: bb.append(0)
    tot = 12 + 8 + len(jb) + 8 + len(bb)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, tot) + struct.pack("<II", len(jb), 0x4E4F534A) + jb + struct.pack("<II", len(bb), 0x004E4942) + bytes(bb))


def main() -> int:
    ap = argparse.ArgumentParser(description="Convert raw AI-generated head/bust GLB into Wuxing engine format.")
    ap.add_argument("--input", type=Path, help="Raw AI-generated head/bust .glb")
    ap.add_argument("--id", help="Output archetype ID (e.g. head_m_hero)")
    ap.add_argument("--body", choices=["male", "female"], default="male")
    ap.add_argument("--yaw", type=float, default=0.0, help="Rotate input around +Y in degrees so face points +Z")
    ap.add_argument("--neck-trim", type=float, default=0.0, help="Trim bottom fraction if bust has shoulders")
    ap.add_argument("--target-height", type=float, default=None)
    ap.add_argument("--auto-eyes", action="store_true", help="Generate glossy eye spheres if input lacks eye mesh")
    ap.add_argument("--no-details", action="store_true", help="Skip generating 512x512 face_details PNGs")
    ap.add_argument("--self-test", action="store_true", help="Run synthetic head pipeline validation in temp dir")
    args = ap.parse_args()

    if args.self_test:
        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            raw = tdp / "raw_bust.glb"
            _make_synthetic_bust_glb(raw)
            res = process_head(raw, "test_head_m", "male", auto_eyes=True, write_details=True, out_root=tdp / "out")
            assert res["prims"] == 2, f"expected skin+eyes, got {res['prims']}"
            assert res["bones"] == 52, f"expected 52 Mixamo bones, got {res['bones']}"
            assert res["ibm_err"] < 1e-4, f"IBM err too high: {res['ibm_err']}"
            assert res["neck_seam_m"] == 0.0, f"neck seam moved: {res['neck_seam_m']}"
            assert res["morph_entries"] > 100
            pngs = list((tdp / "out/face_details").glob("test_head_m_*.png"))
            assert len(pngs) == 5, f"expected 5 detail PNGs, got {len(pngs)}"
            print("SELF-TEST PASS:", json.dumps(res, indent=2))
        return 0

    if not args.input or not args.id:
        ap.error("--input and --id are required (or pass --self-test)")
    res = process_head(args.input, args.id, args.body, yaw_deg=args.yaw,
                       neck_trim=args.neck_trim, target_height=args.target_height,
                       auto_eyes=args.auto_eyes, write_details=not args.no_details)
    print("OK:", json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

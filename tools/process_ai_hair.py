#!/usr/bin/env python3
"""process_ai_hair.py — Convert a raw AI-generated or Blender hair/wig GLB into
Wuxing's engine-standard 28-bone MODULAR_SLOT_HAIR format.

Pure Python + NumPy (no Blender / Pillow required). Reuses tools/grooming/core.py
so the exported 28-bone skeleton (20 Mixamo + 8 cloth_hair_*) and IBM match the
engine byte-for-byte.
"""
from __future__ import annotations

import argparse
import json
import math
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
from grooming.core import FACE_PROFILES, HeadSurfaceSampler, build_skeleton  # noqa: E402

BODY_PATHS = {
    "male":   ROOT / "assets/characters/bodies/humanoid/male_body.glb",
    "female": ROOT / "assets/characters/bodies/humanoid/female_body.glb",
}

COMP_DTYPE = {
    5120: np.int8, 5121: np.uint8,
    5122: np.int16, 5123: np.uint16,
    5125: np.uint32, 5126: np.float32,
}
TYPE_COLS = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT4": 16}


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


def extract_image(j: dict, b: bytes, mat_idx: Optional[int], key: str) -> Optional[Tuple[bytes, str]]:
    if mat_idx is None or mat_idx >= len(j.get("materials", [])):
        return None
    mat = j["materials"][mat_idx]
    tex_info = mat.get("normalTexture") if key == "normalTexture" else mat.get("pbrMetallicRoughness", {}).get(key)
    if not tex_info:
        return None
    tex = j["textures"][tex_info["index"]]
    img = j["images"][tex["source"]]
    if "bufferView" not in img:
        return None
    bv = j["bufferViews"][img["bufferView"]]
    off = bv.get("byteOffset", 0)
    return b[off:off + bv["byteLength"]], img.get("mimeType", "image/png")


def _quat_to_mat3(q: List[float]) -> np.ndarray:
    x, y, z, w = q
    return np.array([
        [1 - 2*(y*y + z*z), 2*(x*y - z*w),     2*(x*z + y*w)],
        [2*(x*y + z*w),     1 - 2*(x*x + z*z), 2*(y*z - x*w)],
        [2*(x*z - y*w),     2*(y*z + x*w),     1 - 2*(x*x + y*y)],
    ], dtype=np.float32)


def _node_local_mat(nd: dict) -> np.ndarray:
    if "matrix" in nd:
        return np.array(nd["matrix"], dtype=np.float32).reshape(4, 4).T
    m = np.eye(4, dtype=np.float32)
    r = _quat_to_mat3(nd.get("rotation", [0.0, 0.0, 0.0, 1.0]))
    s = np.array(nd.get("scale", [1.0, 1.0, 1.0]), dtype=np.float32)
    m[:3, :3] = r * s[None, :]
    m[:3, 3] = np.array(nd.get("translation", [0.0, 0.0, 0.0]), dtype=np.float32)
    return m


def mesh_world_matrices(j: dict) -> Dict[int, np.ndarray]:
    """Compute world transform matrix for every node referencing a mesh (fixes Z-up Blender exports)."""
    nodes = j.get("nodes", [])
    mesh_mats: Dict[int, np.ndarray] = {}
    def walk(ni: int, parent_m: np.ndarray):
        nd = nodes[ni]
        wm = parent_m @ _node_local_mat(nd)
        if "mesh" in nd and nd["mesh"] not in mesh_mats:
            mesh_mats[nd["mesh"]] = wm
        for ci in nd.get("children", []):
            walk(ci, wm)
    scene_idx = j.get("scene", 0)
    roots = j.get("scenes", [{"nodes": list(range(len(nodes)))}])[scene_idx].get("nodes", [])
    for ri in roots:
        walk(ri, np.eye(4, dtype=np.float32))
    return mesh_mats


def resize_image_if_needed(raw: bytes, mime: str, max_tex: int, to_jpeg: bool = False) -> Tuple[bytes, str]:
    if not shutil.which("sips"):
        return raw, mime
    w = h = 0
    if mime == "image/png" and len(raw) >= 24:
        w, h = struct.unpack(">II", raw[16:24])
    need_resize = (max_tex > 0 and (max(w, h) == 0 or max(w, h) > max_tex))
    if not need_resize and not (to_jpeg and mime != "image/jpeg"):
        return raw, mime
    in_ext = ".png" if "png" in mime else ".jpg"
    out_mime = "image/jpeg" if to_jpeg else mime
    out_ext = ".jpg" if to_jpeg else in_ext
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / f"in{in_ext}"
        dst = Path(td) / f"out{out_ext}"
        src.write_bytes(raw)
        cmd = ["sips"]
        if max_tex > 0:
            cmd += ["-Z", str(max_tex)]
        if to_jpeg:
            cmd += ["-s", "format", "jpeg", "-s", "formatOptions", "82"]
        cmd += [str(src), "--out", str(dst)]
        res = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        if res.returncode == 0 and dst.exists():
            return dst.read_bytes(), out_mime
    return raw, mime


def cluster_decimate(pos: np.ndarray, nrm: np.ndarray, uv: np.ndarray, idx: np.ndarray,
                     target_tris: int) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Crack-free spatial vertex clustering (pure NumPy, zero deps).
    Positions are welded strictly by 3D cell (gx,gy,gz) so UV chart borders
    never rip open cracks, while UVs stay split per chart bucket (gu,gv)."""
    tris = idx.reshape(-1, 3)
    if target_tris <= 0 or len(tris) <= target_tris:
        return pos, nrm, uv, idx
    pmin = pos.min(axis=0)
    span = max(float((pos.max(axis=0) - pmin).max()), 1e-4)
    lo, hi = span / 220.0, span / 10.0
    best = (pos, nrm, uv, idx)
    for _ in range(12):
        mid = 0.5 * (lo + hi)
        gx = np.floor((pos[:, 0] - pmin[0]) / mid).astype(np.int64)
        gy = np.floor((pos[:, 1] - pmin[1]) / mid).astype(np.int64)
        gz = np.floor((pos[:, 2] - pmin[2]) / mid).astype(np.int64)
        # 1) Welded 3D position centroid per spatial cell (ZERO seam cracks!)
        s_keys = np.column_stack([gx, gy, gz])
        _, s_inv = np.unique(s_keys, axis=0, return_inverse=True)
        ns = int(s_inv.max()) + 1
        s_pos = np.zeros((ns, 3), dtype=np.float32)
        s_cnt = np.zeros((ns, 1), dtype=np.float32)
        np.add.at(s_pos, s_inv, pos)
        np.add.at(s_cnt, s_inv, 1.0)
        s_pos /= np.maximum(s_cnt, 1.0)

        # 2) Keep UV chart buckets separate so textures never smear across islands
        gu = np.floor(uv[:, 0] * 16.0).astype(np.int64)
        gv = np.floor(uv[:, 1] * 16.0).astype(np.int64)
        uv_keys = np.column_stack([s_inv, gu, gv])
        _, first_idx, inv = np.unique(uv_keys, axis=0, return_index=True, return_inverse=True)
        # Drop triangles that collapsed in 3D space (s_inv)
        st = s_inv[tris]
        good = (st[:, 0] != st[:, 1]) & (st[:, 1] != st[:, 2]) & (st[:, 0] != st[:, 2])
        cnt = int(good.sum())
        if cnt < 100:
            hi = mid
            continue

        nv = len(first_idx)
        c_pos = s_pos[s_inv[first_idx]]
        c_uv = np.zeros((nv, 2), dtype=np.float32)
        c_cnt = np.zeros((nv, 1), dtype=np.float32)
        np.add.at(c_uv, inv, uv)
        np.add.at(c_cnt, inv, 1.0)
        c_uv /= np.maximum(c_cnt, 1.0)
        c_idx = inv[tris[good]].astype(np.uint32).reshape(-1)
        c_nrm = compute_smooth_normals(c_pos, c_idx)
        used, uinv = np.unique(c_idx, return_inverse=True)
        best = (c_pos[used], c_nrm[used], c_uv[used], uinv.astype(np.uint32))
        if cnt > target_tris:
            lo = mid
        else:
            hi = mid
        if abs(cnt - target_tris) / float(target_tris) < 0.12:
            break
    return best


def find_dark_hair_uv(raw: bytes, mime: str) -> Tuple[float, float]:
    """Find a clean dark-hair (u, v) patch inside any AI hair texture via sips->BMP (zero Pillow)."""
    if not raw or not shutil.which("sips"):
        return (0.20, 0.15)
    ext = ".jpg" if "jpeg" in mime else ".png"
    try:
        with tempfile.TemporaryDirectory() as td:
            src = Path(td) / f"in{ext}"
            bmp = Path(td) / "t.bmp"
            src.write_bytes(raw)
            r = subprocess.run(["sips", "-Z", "32", "-s", "format", "bmp", str(src), "--out", str(bmp)],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            if r.returncode != 0 or not bmp.exists():
                return (0.20, 0.15)
            b = bmp.read_bytes()
            pix_off = struct.unpack_from("<I", b, 10)[0]
            w, h = struct.unpack_from("<ii", b, 18)
            bpp = struct.unpack_from("<H", b, 28)[0] // 8
            h_abs = abs(h)
            stride = ((w * bpp + 3) // 4) * 4
            best_score = 1e9
            best_uv = (0.20, 0.15)
            for ry in range(2, h_abs - 2):
                row_y = (h_abs - 1 - ry) if h > 0 else ry
                for rx in range(2, w - 2):
                    o = pix_off + row_y * stride + rx * bpp
                    if o + 3 > len(b):
                        continue
                    bl, gr, rd = b[o] / 255.0, b[o + 1] / 255.0, b[o + 2] / 255.0
                    lum = 0.299 * rd + 0.587 * gr + 0.114 * bl
                    sat = max(rd, gr, bl) - min(rd, gr, bl)
                    # Prefer neutral dark charcoal hair (lum ~0.10..0.22, low gold/yellow saturation)
                    if 0.06 < lum < 0.28 and sat < 0.08:
                        score = abs(lum - 0.15) + sat * 2.0
                        if score < best_score:
                            best_score = score
                            best_uv = (rx / float(w - 1), ry / float(h_abs - 1))
            return best_uv
    except Exception:
        return (0.20, 0.15)


def build_scalp_under_cap(head: HeadSurfaceSampler, profile_name: str, uv_center: Tuple[float, float]):
    """Tight skull-hugging hairline/scalp under-cap so parted AI wigs never reveal
    a shiny bald dome or hollow black air gap between forehead/temples and the wig."""
    lm = head.landmarks
    prof = FACE_PROFILES[profile_name]
    n_phi, n_v = 40, 10
    pts = np.zeros((n_v, n_phi, 3), dtype=np.float32)
    uvs = np.zeros((n_v, n_phi, 2), dtype=np.float32)
    uc, vc = uv_center
    for iv in range(n_v):
        v = iv / float(n_v - 1)
        for ip in range(n_phi):
            phi = (ip / float(n_phi)) * 2.0 * math.pi
            phi_s = phi - 2.0 * math.pi if phi > math.pi else phi
            c, s = math.cos(phi_s), math.sin(phi_s)
            front_w, back_w = max(0.0, c), max(0.0, -c)
            widow = -0.055 * math.exp(-((phi_s / 0.24) ** 2))
            temple = 0.095 * math.exp(-(((abs(phi_s) - 0.64) / 0.26) ** 2))
            ear = 0.150 * math.exp(-(((abs(phi_s) - 1.40) / 0.26) ** 2))
            elev_bot = (prof.hairline_front_elev - 0.04) * (front_w ** 1.1) - 0.58 * (back_w ** 0.85) + widow + temple + ear
            elev = elev_bot * (1.0 - v) + 1.54 * v
            d_vec = np.array([math.cos(elev) * s, math.sin(elev), math.cos(elev) * c], dtype=np.float64)
            vol = lm.m(0.0022 + 0.0022 * math.sin(v * math.pi * 0.85))
            pt, _ = head.sample_skull_dir(d_vec, offset=vol)
            pts[iv, ip] = pt.astype(np.float32)
            # Sample tiny dark hair patch so it blends identically with the AI hair texture & dye
            uvs[iv, ip] = [np.clip(uc + (ip / float(n_phi) - 0.5) * 0.04, 0.01, 0.99),
                           np.clip(vc + (v - 0.5) * 0.04, 0.01, 0.99)]
    pos = pts.reshape(-1, 3)
    uv = uvs.reshape(-1, 2)
    idx = []
    for iv in range(n_v - 1):
        for ip in range(n_phi):
            ip2 = (ip + 1) % n_phi
            a = iv * n_phi + ip
            b = iv * n_phi + ip2
            c_i = (iv + 1) * n_phi + ip
            d_i = (iv + 1) * n_phi + ip2
            idx.extend([a, c_i, b, b, c_i, d_i])
    idx_arr = np.array(idx, dtype=np.uint32)
    nrm = compute_smooth_normals(pos, idx_arr)
    return pos, nrm, uv, idx_arr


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
    return np.where(ln > 1e-9, nrm / np.maximum(ln, 1e-9), np.array([0, 1, 0], dtype=np.float32)).astype(np.float32)


def trim_bottom(pos: np.ndarray, nrm: np.ndarray, uv: np.ndarray, idx: np.ndarray, frac: float):
    if frac <= 1e-4:
        return pos, nrm, uv, idx
    ymin, ymax = float(pos[:, 1].min()), float(pos[:, 1].max())
    cut = ymin + (ymax - ymin) * frac
    tris = idx.reshape(-1, 3)
    keep = pos[tris, 1].mean(axis=1) >= cut
    if keep.sum() < 12:
        return pos, nrm, uv, idx
    kept = tris[keep].reshape(-1)
    uniq, inv = np.unique(kept, return_inverse=True)
    return pos[uniq], nrm[uniq], uv[uniq], inv.astype(np.uint32)


def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    if edge1 >= edge0:
        t = np.clip((x - edge0) / max(edge1 - edge0, 1e-6), 0.0, 1.0)
    else:
        t = np.clip((edge0 - x) / max(edge0 - edge1, 1e-6), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def build_hair_weights(pos: np.ndarray, bidx: Dict[str, int], lm, is_accessory: bool):
    n = len(pos)
    # MUST be uint8 (glTF UNSIGNED_BYTE=5121) — character_model.c reads boneIndices as unsigned char!
    joints = np.zeros((n, 4), dtype=np.uint8)
    weights = np.zeros((n, 4), dtype=np.float32)
    b_head = bidx["mixamorig:Head"]
    if is_accessory or "cloth_hair_c_01" not in bidx:
        joints[:, 0] = b_head
        weights[:, 0] = 1.0
        return joints, weights

    y = pos[:, 1]
    x = pos[:, 0]
    z = pos[:, 2]
    jaw_y = float(lm.chin_y)
    # Upper crown / buns rigidly follow Head; hanging strands sway smoothly on cloth_hair_* bones
    drop = smoothstep(jaw_y + 0.03, jaw_y - 0.14, y)
    deep = smoothstep(jaw_y - 0.10, jaw_y - 0.34, y)
    front_side = (z > float(lm.center[2]) - 0.01)

    b_bang_l = bidx.get("cloth_hair_bang_l", b_head)
    b_bang_r = bidx.get("cloth_hair_bang_r", b_head)
    b_c1 = bidx.get("cloth_hair_c_01", b_head)
    b_c2 = bidx.get("cloth_hair_c_02", b_c1)
    b_l1 = bidx.get("cloth_hair_l_01", b_c1)
    b_l2 = bidx.get("cloth_hair_l_02", b_l1)
    b_r1 = bidx.get("cloth_hair_r_01", b_c1)
    b_r2 = bidx.get("cloth_hair_r_02", b_r1)

    for i in range(n):
        d = float(drop[i])
        if d < 1e-3:
            joints[i, 0] = b_head
            weights[i, 0] = 1.0
            continue
        if front_side[i]:
            sb = b_bang_l if x[i] >= 0.0 else b_bang_r
            sw = d * 0.72
            joints[i, 0], joints[i, 1] = b_head, sb
            weights[i, 0], weights[i, 1] = 1.0 - sw, sw
        else:
            dp = float(deep[i])
            if x[i] > 0.045:
                b1, b2 = b_l1, b_l2
            elif x[i] < -0.045:
                b1, b2 = b_r1, b_r2
            else:
                b1, b2 = b_c1, b_c2
            w_h = 1.0 - d
            w_1 = d * (1.0 - dp)
            w_2 = d * dp
            s_w = max(w_h + w_1 + w_2, 1e-6)
            joints[i, 0], joints[i, 1], joints[i, 2] = b_head, b1, b2
            weights[i, 0], weights[i, 1], weights[i, 2] = w_h / s_w, w_1 / s_w, w_2 / s_w
    return joints, weights


def write_hair_glb(out_path: Path, prims: List[dict], bones: list, images_raw: List[Tuple[bytes, str, str]]) -> float:
    bin_buf = bytearray()
    buffer_views = []
    accessors = []

    def add_view(raw: bytes, target: Optional[int] = None) -> int:
        while len(bin_buf) % 4:
            bin_buf.append(0)
        off = len(bin_buf)
        bin_buf.extend(raw)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(raw)}
        if target is not None:
            bv["target"] = target
        buffer_views.append(bv)
        return len(buffer_views) - 1

    def add_acc(arr: np.ndarray, comp: int, typ: str, target: Optional[int] = None, minmax: bool = False) -> int:
        ac = np.ascontiguousarray(arr)
        bv = add_view(ac.tobytes(), target)
        acc = {"bufferView": bv, "componentType": comp, "count": int(ac.shape[0]), "type": typ}
        if minmax:
            acc["min"] = [float(x) for x in ac.min(axis=0)]
            acc["max"] = [float(x) for x in ac.max(axis=0)]
        accessors.append(acc)
        return len(accessors) - 1

    images_json, textures_json = [], []
    for raw, mime, name in images_raw:
        bv = add_view(raw)
        images_json.append({"bufferView": bv, "mimeType": mime, "name": name})
        textures_json.append({"source": len(images_json) - 1})

    # Reuse precomputed exact global rest transforms from tools/grooming/core.py
    n_b = len(bones)
    ibms = np.zeros((n_b, 16), dtype=np.float32)
    ibm_err = 0.0
    for i, bn in enumerate(bones):
        gm = bn["world"]
        inv = np.linalg.inv(gm)
        ibm_err = max(ibm_err, float(np.abs(gm @ inv - np.eye(4)).max()))
        ibms[i] = inv.T.reshape(-1).astype(np.float32)
    ibm_acc = add_acc(ibms, 5126, "MAT4")

    materials_json, meshes_prims = [], []
    for pi, pr in enumerate(prims):
        col_rgba = np.full((len(pr["pos"]), 4), 255, dtype=np.uint8)
        attrs = {
            "POSITION":   add_acc(pr["pos"].astype(np.float32), 5126, "VEC3", 34962, minmax=True),
            "NORMAL":     add_acc(pr["nrm"].astype(np.float32), 5126, "VEC3", 34962),
            "TEXCOORD_0": add_acc(pr["uv"].astype(np.float32),  5126, "VEC2", 34962),
            "COLOR_0":    add_acc(col_rgba, 5121, "VEC4", 34962),
            "JOINTS_0":   add_acc(pr["joints"].astype(np.uint8), 5121, "VEC4", 34962),
            "WEIGHTS_0":  add_acc(pr["weights"].astype(np.float32), 5126, "VEC4", 34962),
        }
        accessors[-3]["normalized"] = True
        idx_arr = pr["idx"].astype(np.uint32)
        idx_acc = add_acc(idx_arr.astype(np.uint16), 5123, "SCALAR", 34963) if len(pr["pos"]) <= 65535 else add_acc(idx_arr, 5125, "SCALAR", 34963)

        mat: dict = {
            "name": pr["mat_name"],
            "doubleSided": pr.get("double_sided", False),
            "pbrMetallicRoughness": {
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "metallicFactor": pr.get("metallic", 0.0),
                "roughnessFactor": pr.get("roughness", 0.65),
            },
        }
        if pr.get("base_tex_idx") is not None:
            mat["pbrMetallicRoughness"]["baseColorTexture"] = {"index": pr["base_tex_idx"]}
        if pr.get("normal_tex_idx") is not None:
            mat["normalTexture"] = {"index": pr["normal_tex_idx"]}
        if pr.get("alpha_mode"):
            mat["alphaMode"] = pr["alpha_mode"]
            if pr["alpha_mode"] == "MASK":
                mat["alphaCutoff"] = pr.get("alpha_cutoff", 0.42)
        materials_json.append(mat)
        meshes_prims.append({"attributes": attrs, "indices": idx_acc, "material": pi})

    children_map: List[List[int]] = [[] for _ in range(n_b)]
    roots = []
    for i, bn in enumerate(bones):
        if bn["parent"] >= 0:
            children_map[bn["parent"]].append(i)
        else:
            roots.append(i)

    nodes_json = []
    for i, bn in enumerate(bones):
        nd = {
            "name": bn["name"],
            "translation": [float(x) for x in bn["tr"]],
            "rotation": [float(x) for x in bn["rot"]],
        }
        if children_map[i]:
            nd["children"] = children_map[i]
        nodes_json.append(nd)
    mesh_node_idx = len(nodes_json)
    nodes_json.append({"name": "ModularHair_Mesh", "mesh": 0, "skin": 0})
    arm_node_idx = len(nodes_json)
    nodes_json.append({"name": "ModularHair_Armature", "children": [mesh_node_idx] + roots})

    gltf = {
        "asset": {"version": "2.0", "generator": "wuxing_process_ai_hair"},
        "scene": 0,
        "scenes": [{"name": "Scene", "nodes": [arm_node_idx]}],
        "nodes": nodes_json,
        "meshes": [{"name": "ModularHairMesh", "primitives": meshes_prims}],
        "skins": [{"name": "ModularHair_Armature", "inverseBindMatrices": ibm_acc, "joints": list(range(n_b))}],
        "materials": materials_json,
        "textures": textures_json,
        "images": images_json,
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(bin_buf)}],
    }

    j_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(j_bytes) % 4:
        j_bytes += b" "
    while len(bin_buf) % 4:
        bin_buf.append(0)
    total = 12 + 8 + len(j_bytes) + 8 + len(bin_buf)
    header = struct.pack("<III", 0x46546C67, 2, total)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + struct.pack("<II", len(j_bytes), 0x4E4F534A) + j_bytes + struct.pack("<II", len(bin_buf), 0x004E4942) + bytes(bin_buf))
    return ibm_err


def process_hair(input_glb: Path, hair_id: str, body: str, yaw_deg: float = 0.0,
                 trim_frac: float = 0.0, scale_mult: float = 1.0,
                 explicit_scale: Optional[float] = None,
                 scale_xyz: Optional[Tuple[float, float, float]] = None,
                 pitch_deg: float = 0.0,
                 offset_y: float = 0.0, offset_z: float = 0.0,
                 neck_clear: bool = True, add_scalp_cap: bool = True,
                 keep_alpha: bool = False, max_tex: int = 512,
                 jpeg_albedo: bool = True, drop_normal: bool = True,
                 target_tris: int = 12000, out_root: Optional[Path] = None) -> dict:
    head = HeadSurfaceSampler(BODY_PATHS[body])
    lm = head.landmarks
    bones, bidx = build_skeleton(lm, include_hair_springs=True)

    j_in, b_in = read_glb(input_glb)
    mesh_mats = mesh_world_matrices(j_in)
    raw_prims = []
    for mi, m in enumerate(j_in.get("meshes", [])):
        wm = mesh_mats.get(mi, np.eye(4, dtype=np.float32))
        rot3 = wm[:3, :3]
        nrm_mat = np.linalg.inv(rot3).T if abs(np.linalg.det(rot3)) > 1e-8 else np.eye(3, dtype=np.float32)
        for pr in m.get("primitives", []):
            if "POSITION" not in pr.get("attributes", {}):
                continue
            pos_l = read_accessor(j_in, b_in, pr["attributes"]["POSITION"]).astype(np.float32)
            pos = rot_y(pos_l @ rot3.T + wm[:3, 3][None, :], yaw_deg)
            idx = (read_accessor(j_in, b_in, pr["indices"]).astype(np.uint32).reshape(-1)
                   if "indices" in pr else np.arange(len(pos), dtype=np.uint32))
            if "NORMAL" in pr["attributes"]:
                nrm_l = read_accessor(j_in, b_in, pr["attributes"]["NORMAL"]).astype(np.float32)
                nrm = rot_y(nrm_l @ nrm_mat.T, yaw_deg)
            else:
                nrm = compute_smooth_normals(pos, idx)
            uv = (read_accessor(j_in, b_in, pr["attributes"]["TEXCOORD_0"]).astype(np.float32)
                  if "TEXCOORD_0" in pr["attributes"] else np.zeros((len(pos), 2), dtype=np.float32))
            mat_idx = pr.get("material")
            mat_obj = j_in["materials"][mat_idx] if mat_idx is not None else {}
            mat_name = mat_obj.get("name", "").lower()
            is_acc = any(k in mat_name for k in ("gold", "jade", "pin", "crown", "ribbon", "metal", "jewel"))
            if trim_frac > 0.0 and not is_acc:
                pos, nrm, uv, idx = trim_bottom(pos, nrm, uv, idx, trim_frac)
            if target_tris > 0 and not is_acc and (len(idx) // 3) > target_tris:
                pos, nrm, uv, idx = cluster_decimate(pos, nrm, uv, idx, target_tris)
            raw_prims.append({
                "pos": pos, "nrm": nrm, "uv": uv, "idx": idx,
                "mat_idx": mat_idx, "mat_obj": mat_obj, "is_acc": is_acc,
            })
    if not raw_prims:
        raise ValueError(f"No valid mesh primitives found in {input_glb}")

    # Put primary hair primitive first (MAT_Wuxia_Ink_Hair -> mat[0] tinting)
    raw_prims.sort(key=lambda p: (1 if p["is_acc"] else 0, -len(p["pos"])))
    raw_prims = raw_prims[:3]

    # Measure primary wig width across X to fit naturally onto the target skull
    main_p = raw_prims[0]["pos"]
    x_span = max(float(np.percentile(main_p[:, 0], 98) - np.percentile(main_p[:, 0], 2)), 1e-4)
    target_w = float(lm.skull_half_w) * 2.18 * scale_mult
    uni_scale = explicit_scale if explicit_scale is not None else (target_w / x_span)
    s_vec = np.array(scale_xyz if scale_xyz is not None else (uni_scale, uni_scale, uni_scale), dtype=np.float32)
    cx = 0.5 * float(main_p[:, 0].min() + main_p[:, 0].max())
    cz = float(np.percentile(main_p[:, 2], 50))
    top_y = float(np.percentile(main_p[:, 1], 98))
    piv = np.array([cx, top_y * 0.90, cz], dtype=np.float32)
    pr_rad = math.radians(pitch_deg)
    pc, ps = math.cos(pr_rad), math.sin(pr_rad)

    def xform_pts(arr: np.ndarray, is_nrm: bool = False) -> np.ndarray:
        if is_nrm:
            q = arr / np.maximum(s_vec[None, :], 1e-4)
            if abs(pitch_deg) > 1e-4:
                y2 = q[:, 1] * pc - q[:, 2] * ps
                z2 = q[:, 1] * ps + q[:, 2] * pc
                q = np.column_stack([q[:, 0], y2, z2])
            ln = np.linalg.norm(q, axis=1, keepdims=True)
            return np.where(ln > 1e-8, q / np.maximum(ln, 1e-8), np.array([0, 1, 0], dtype=np.float32)).astype(np.float32)
        q = (arr - piv[None, :]) * s_vec[None, :]
        if abs(pitch_deg) > 1e-4:
            y2 = q[:, 1] * pc - q[:, 2] * ps
            z2 = q[:, 1] * ps + q[:, 2] * pc
            q = np.column_stack([q[:, 0], y2, z2])
        return q.astype(np.float32)

    main_q = xform_pts(main_p, is_nrm=False)
    q_top = float(np.percentile(main_q[:, 1], 98))
    q_cz = float(np.percentile(main_q[:, 2], 50))
    target_top = float(lm.skull_top_y) + 0.022 + offset_y
    target_cz = float(lm.center[2]) - 0.006 + offset_z
    offset = np.array([0.0, target_top - q_top, target_cz - q_cz], dtype=np.float32)

    images_raw: List[Tuple[bytes, str, str]] = []
    out_prims: List[dict] = []
    for pi, pr in enumerate(raw_prims):
        pos = xform_pts(pr["pos"], is_nrm=False) + offset[None, :]
        if neck_clear and not pr["is_acc"]:
            # Push lower center-back hair cleanly behind the neck & chest (prevents throat poke-through)
            chin_y = float(lm.chin_y)
            below = pos[:, 1] < chin_y
            if below.any():
                cx_mask = np.clip(1.0 - np.abs(pos[:, 0]) / 0.11, 0.0, 1.0)
                y_ramp = np.clip((chin_y - pos[:, 1]) / 0.12, 0.0, 1.0)
                min_back_z = -0.055 * y_ramp + 0.01 * (1.0 - y_ramp)
                need = below & (cx_mask > 0.05) & (pos[:, 2] > min_back_z)
                push = (pos[:, 2] - min_back_z) * cx_mask * y_ramp
                pos[need, 2] -= push[need]
        nrm = xform_pts(pr["nrm"], is_nrm=True)
        uv = pr["uv"]
        idx = pr["idx"]

        base_tex = extract_image(j_in, b_in, pr["mat_idx"], "baseColorTexture")
        norm_tex = None if drop_normal else extract_image(j_in, b_in, pr["mat_idx"], "normalTexture")
        bt_idx, nt_idx = None, None
        dark_uv = (0.20, 0.15)
        if base_tex:
            src_alpha = pr["mat_obj"].get("alphaMode")
            use_jpg = jpeg_albedo and not (keep_alpha or src_alpha in ("MASK", "BLEND"))
            raw_b, mime_b = resize_image_if_needed(base_tex[0], base_tex[1], max_tex, to_jpeg=use_jpg)
            dark_uv = find_dark_hair_uv(raw_b, mime_b)
            bt_idx = len(images_raw)
            images_raw.append((raw_b, mime_b, f"{hair_id}_p{pi}_albedo"))
        if norm_tex:
            raw_n, mime_n = resize_image_if_needed(norm_tex[0], norm_tex[1], max_tex, to_jpeg=False)
            nt_idx = len(images_raw)
            images_raw.append((raw_n, mime_n, f"{hair_id}_p{pi}_normal"))

        if pi == 0 and add_scalp_cap:
            cap_p, cap_n, cap_uv, cap_i = build_scalp_under_cap(head, body, dark_uv)
            base_v = len(pos)
            pos = np.vstack([pos, cap_p])
            nrm = np.vstack([nrm, cap_n])
            uv = np.vstack([uv, cap_uv])
            idx = np.concatenate([idx, cap_i + base_v])

        j_arr, w_arr = build_hair_weights(pos, bidx, lm, is_accessory=pr["is_acc"])
        src_alpha = pr["mat_obj"].get("alphaMode")
        alpha_mode = "MASK" if (keep_alpha and not pr["is_acc"]) or src_alpha in ("MASK", "BLEND") else None
        out_prims.append({
            "mat_name": "MAT_Wuxia_Ink_Hair" if pi == 0 else (pr["mat_obj"].get("name") or f"MAT_Hair_Acc_{pi}"),
            "pos": pos, "nrm": nrm, "uv": uv, "idx": idx,
            "joints": j_arr, "weights": w_arr,
            "roughness": 0.30 if pr["is_acc"] else 0.68,
            "metallic": 0.55 if pr["is_acc"] else 0.0,
            "base_tex_idx": bt_idx, "normal_tex_idx": nt_idx,
            "alpha_mode": alpha_mode, "alpha_cutoff": 0.42,
            "double_sided": not pr["is_acc"],
        })

    base_out = out_root if out_root is not None else ROOT / "assets/characters/equipment/hair"
    out_glb = base_out / f"{hair_id}.glb"
    ibm_err = write_hair_glb(out_glb, out_prims, bones, images_raw)
    return {
        "out_glb": str(out_glb),
        "bones": len(bones),
        "prims": len(out_prims),
        "verts": int(sum(len(p["pos"]) for p in out_prims)),
        "tris": int(sum(len(p["idx"]) // 3 for p in out_prims)),
        "ibm_err": ibm_err,
        "alpha_mode": out_prims[0]["alpha_mode"],
        "size_kib": out_glb.stat().st_size / 1024.0,
    }


def _make_synthetic_wig_glb(path: Path):
    """Minimal UV wig dome + dangling back card for --self-test."""
    pos, uv, idx = [], [], []
    stacks, slices = 10, 18
    for st in range(stacks + 1):
        v = st / float(stacks)
        phi = v * math.pi * 0.72  # open bottom dome
        for sl in range(slices + 1):
            u = sl / float(slices)
            th = u * 2.0 * math.pi
            x = 0.11 * math.sin(phi) * math.sin(th)
            y = 0.12 * math.cos(phi) - (0.18 * v if math.cos(th) < -0.2 else 0.0)
            z = 0.12 * math.sin(phi) * math.cos(th)
            pos.append([x, y, z])
            uv.append([u, v])
    ring = slices + 1
    for st in range(stacks):
        for sl in range(slices):
            a = st * ring + sl
            idx.extend([a, a + 1, a + ring, a + 1, a + ring + 1, a + ring])
    P = np.array(pos, dtype=np.float32)
    UV = np.array(uv, dtype=np.float32)
    I = np.array(idx, dtype=np.uint16)
    N = compute_smooth_normals(P, I)
    bb = bytearray()
    def view(raw, tgt=None):
        while len(bb) % 4: bb.append(0)
        o = len(bb); bb.extend(raw)
        bv = {"buffer": 0, "byteOffset": o, "byteLength": len(raw)}
        if tgt: bv["target"] = tgt
        return bv
    bvs = [view(P.tobytes(), 34962), view(N.tobytes(), 34962), view(UV.tobytes(), 34962), view(I.tobytes(), 34963)]
    gltf = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2}, "indices": 3, "material": 0}]}],
        "materials": [{"name": "AI_Hair", "alphaMode": "MASK"}],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": len(P), "type": "VEC3", "min": P.min(0).tolist(), "max": P.max(0).tolist()},
            {"bufferView": 1, "componentType": 5126, "count": len(N), "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": len(UV), "type": "VEC2"},
            {"bufferView": 3, "componentType": 5123, "count": len(I), "type": "SCALAR"},
        ],
        "bufferViews": bvs, "buffers": [{"byteLength": len(bb)}],
    }
    jb = json.dumps(gltf).encode("utf-8")
    while len(jb) % 4: jb += b" "
    while len(bb) % 4: bb.append(0)
    tot = 12 + 8 + len(jb) + 8 + len(bb)
    path.write_bytes(struct.pack("<III", 0x46546C67, 2, tot) + struct.pack("<II", len(jb), 0x4E4F534A) + jb + struct.pack("<II", len(bb), 0x004E4942) + bytes(bb))


def main() -> int:
    ap = argparse.ArgumentParser(description="Convert raw AI/Blender hair GLB into Wuxing 28-bone format.")
    ap.add_argument("--input", type=Path)
    ap.add_argument("--id")
    ap.add_argument("--body", choices=["male", "female"], default="male")
    ap.add_argument("--yaw", type=float, default=0.0)
    ap.add_argument("--trim-bottom", type=float, default=0.0)
    ap.add_argument("--scale-mult", type=float, default=1.0)
    ap.add_argument("--scale", type=float, default=None, help="Explicit uniform scale override")
    ap.add_argument("--pitch", type=float, default=0.0, help="Pitch wig forward (+deg) around skull center")
    ap.add_argument("--offset-y", type=float, default=0.0)
    ap.add_argument("--offset-z", type=float, default=0.0)
    ap.add_argument("--no-scalp-cap", action="store_true", help="Disable skull-hugging hairline under-cap")
    ap.add_argument("--no-neck-clear", action="store_true", help="Disable automatic chest/neck pushback")
    ap.add_argument("--keep-alpha", action="store_true")
    ap.add_argument("--max-tex", type=int, default=512, help="Downscale embedded textures above this size via sips")
    ap.add_argument("--png-albedo", action="store_true", help="Keep albedo as PNG instead of JPEG q82")
    ap.add_argument("--keep-normal", action="store_true", help="Keep embedded normal map (larger GLB)")
    ap.add_argument("--target-tris", type=int, default=10000, help="Target triangle count via UV-safe clustering (0=skip)")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()

    if args.self_test:
        with tempfile.TemporaryDirectory() as td:
            tdp = Path(td)
            raw = tdp / "raw_wig.glb"
            _make_synthetic_wig_glb(raw)
            res = process_hair(raw, "test_hair_m", "male", out_root=tdp / "out")
            assert res["bones"] == 28, f"expected 28 bones, got {res['bones']}"
            assert res["ibm_err"] < 1e-6, f"IBM err too high: {res['ibm_err']}"
            assert res["alpha_mode"] == "MASK"
            print("SELF-TEST PASS:", json.dumps(res, indent=2))
        return 0

    if not args.input or not args.id:
        ap.error("--input and --id are required (or pass --self-test)")
    res = process_hair(args.input, args.id, args.body, yaw_deg=args.yaw,
                       trim_frac=args.trim_bottom, scale_mult=args.scale_mult,
                       explicit_scale=args.scale, pitch_deg=args.pitch,
                       offset_y=args.offset_y, offset_z=args.offset_z,
                       neck_clear=not args.no_neck_clear,
                       add_scalp_cap=not args.no_scalp_cap,
                       keep_alpha=args.keep_alpha, max_tex=args.max_tex,
                       jpeg_albedo=not args.png_albedo,
                       drop_normal=not args.keep_normal,
                       target_tris=args.target_tris)
    print("OK:", json.dumps(res, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

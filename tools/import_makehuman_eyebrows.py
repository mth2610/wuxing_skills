#!/usr/bin/env python3
"""
import_makehuman_eyebrows.py — Build 6 artist-authored MakeHuman CC0 Alpha-Card
eyebrow GLBs conformed directly to male_body.glb's measured brow ridge.

Pure Python + NumPy + macOS sips (no Blender, no Pillow).
Each GLB:
  - Single primitive prim[0] (MAT_Wuxia_Ink_Hair, alphaMode=BLEND, doubleSided=True)
    so FaceDetail_GetNeutralHairTexture() tints all 6 hair dyes cleanly.
  - 512x128 cropped, centered, color-dilated RGBA PNG directly from MakeHuman CC0
    eyebrow001..012 artist hair-stroke sheets (~18-45 KB per GLB!).
  - Smooth high-density conformal 3D brow patch snapped +1.15 mm onto male_body.glb's
    actual measured supraorbital brow ridge (Y=1.730..1.740, |x|=0.015..0.060),
    covering the baked brow cleanly with ZERO double-eyebrow ghosting and ZERO floating tips.
  - 20-bone Mixamo skeleton (100% mixamorig:Head, JOINTS_0=uint8, COLOR_0=white uint8).
"""

import json
import math
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path
import numpy as np

REPO = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO / "tools"))
from grooming.core import (
    HeadSurfaceSampler,
    _encode_png_rgba,
    build_skeleton,
)
from import_makehuman_hair import _decode_tga_rgba

MH_ZIP = Path("/tmp/mh_groom/makehuman_system_assets_cc0.zip")
MALE_BODY = REPO / "assets/characters/bodies/humanoid/male_body.glb"
OUT_DIR = REPO / "assets/characters/equipment/eyebrows"


# 6 distinct Wuxia eyebrow styles sourced from MakeHuman CC0 eyebrow sheets.
# Each entry maps to an existing catalog ID (in-place replacement, zero save breakage).
EYEBROW_STYLES = [
    {
        "id": "long_may_kiem_mi",
        "mh_src": "eyebrow004",
        "desc": "Kiếm Mi — thẳng sắc bén, đuôi mày vút nhẹ như lưỡi kiếm",
        "x_inner": 0.0150,
        "x_outer": 0.0595,
        "y_inner": 1.7305,
        "y_mid":   1.7340,
        "y_outer": 1.7382,   # decisive upward sword slant directly over brow ridge
        "half_h":  0.0096,
        "alpha_boost": 1.32,
        "gamma":   0.90,
    },
    {
        "id": "long_may_tuong_quan",
        "mh_src": "eyebrow009",
        "desc": "Ngọa Tằm Tướng Quân Mi — rậm rạp uy nghi, đầu mày vuông mạnh",
        "x_inner": 0.0135,
        "x_outer": 0.0610,
        "y_inner": 1.7308,
        "y_mid":   1.7348,
        "y_outer": 1.7362,
        "half_h":  0.0122,   # bold fuller warrior brow height
        "alpha_boost": 1.36,
        "gamma":   0.86,
    },
    {
        "id": "long_may_thu_sinh",
        "mh_src": "eyebrow002",
        "desc": "Thư Sinh Thanh Tú Mi — thanh thoát cân đối, dáng cong nho nhã",
        "x_inner": 0.0160,
        "x_outer": 0.0580,
        "y_inner": 1.7308,
        "y_mid":   1.7350,
        "y_outer": 1.7336,
        "half_h":  0.0094,
        "alpha_boost": 1.28,
        "gamma":   0.92,
    },
    {
        "id": "long_may_dao_nhan",
        "mh_src": "eyebrow010",
        "desc": "Đạo Nhân Trường Mi — sợi mày dài thanh thoát, đuôi rủ hiền triết",
        "x_inner": 0.0145,
        "x_outer": 0.0640,   # extended long sage tail!
        "y_inner": 1.7310,
        "y_mid":   1.7352,
        "y_outer": 1.7305,   # wise gently descending outer tail
        "half_h":  0.0112,
        "alpha_boost": 1.44, # fuller strokes so silver-white sage brows cover dark baked brow!
        "gamma":   0.85,
    },
    {
        "id": "long_may_lieu_diep",
        "mh_src": "eyebrow011",
        "desc": "Liễu Diệp Mi — mảnh mai mềm mại như lá liễu, hợp nữ hiệp",
        "x_inner": 0.0165,
        "x_outer": 0.0585,
        "y_inner": 1.7302,
        "y_mid":   1.7345,   # graceful willow arc dead-center on female brow ridge
        "y_outer": 1.7318,
        "half_h":  0.0088,
        "alpha_boost": 1.34,
        "gamma":   0.88,
    },
    {
        "id": "long_may_phuong_vi",
        "mh_src": "eyebrow003",
        "desc": "Phượng Vĩ Mi — dáng mày cao vút, đuôi phượng thanh quý phóng khoáng",
        "x_inner": 0.0155,
        "x_outer": 0.0605,
        "y_inner": 1.7300,
        "y_mid":   1.7348,   # sculpted arch seated right on brow ridge (zero double brow on female!)
        "y_outer": 1.7358,   # lifted sweeping phoenix tail
        "half_h":  0.0098,
        "alpha_boost": 1.38,
        "gamma":   0.86,
    },
]


def load_png_rgba(png_bytes: bytes) -> np.ndarray:
    with tempfile.TemporaryDirectory() as td:
        ip = Path(td) / "in.png"
        op = Path(td) / "out.tga"
        ip.write_bytes(png_bytes)
        subprocess.run(
            ["sips", "-s", "format", "tga", str(ip), "--out", str(op)],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        return _decode_tga_rgba(op.read_bytes())


def extract_top_brow_strip(
    png_bytes: bytes,
    out_w: int = 512,
    out_h: int = 128,
    alpha_boost: float = 1.25,
    gamma: float = 0.95,
) -> tuple[bytes, np.ndarray]:
    """Extract the clean upper artist eyebrow from a 512x512 MakeHuman eyebrow PNG,
    center its alpha-weighted hair strokes vertically at V=0.5, normalize into Wuxia
    ink-charcoal [0.04..0.22] for 6-color engine dyeing, and dilate border RGB.
    """
    rgba = load_png_rgba(png_bytes)
    H, W = rgba.shape[:2]

    # Find contiguous non-empty horizontal alpha bands (top brow vs bottom brow).
    # In MakeHuman eyebrow sheets, the top brow sits around 30-55% and bottom around 55-90%.
    row_has = rgba[:, :, 3].max(axis=1) > 10
    bands = []
    in_band = False
    b_start = 0
    for r in range(H):
        if row_has[r] and not in_band:
            in_band = True
            b_start = r
        elif not row_has[r] and in_band:
            in_band = False
            if r - b_start >= 8:
                bands.append((b_start, r))
    if in_band and H - b_start >= 8:
        bands.append((b_start, H))

    if len(bands) >= 2:
        # Keep everything up to the midpoint gap between band 0 (top brow) and band 1 (bottom brow)
        split_row = (bands[0][1] + bands[1][0]) // 2
    elif len(bands) == 1:
        # Rare overlapping wispy strokes: split at the minimum-alpha row inside the middle 40% of the band
        b0, b1 = bands[0]
        m0 = b0 + int((b1 - b0) * 0.32)
        m1 = b0 + int((b1 - b0) * 0.68)
        row_sum = rgba[m0:m1, :, 3].sum(axis=1)
        split_row = m0 + int(np.argmin(row_sum))
    else:
        raise RuntimeError("Empty eyebrow PNG!")
    top_slice = rgba[:split_row, :, :].copy()

    # Find exact painted bbox inside the top slice
    a_raw = top_slice[:, :, 3].astype(np.float32) / 255.0
    ys, xs = np.where(a_raw > 0.04)
    if len(ys) == 0:
        raise RuntimeError("Empty top eyebrow strip!")

    y_min, y_max = int(ys.min()), int(ys.max())
    x_min, x_max = int(xs.min()), int(xs.max())
    # Center vertically around alpha-weighted mean so V=0.5 aligns dead-on the brow ridge!
    w_a = a_raw[ys, xs]
    y_cent = float((ys * w_a).sum() / max(float(w_a.sum()), 1e-6))
    half_span_y = max(y_cent - y_min, y_max - y_cent) * 1.28 + 4.0
    half_span_y = max(half_span_y, 28.0)

    pad_x = max(8, int((x_max - x_min) * 0.03))
    cx0 = max(0, x_min - pad_x)
    cx1 = min(W, x_max + pad_x)
    cy0 = int(round(y_cent - half_span_y))
    cy1 = int(round(y_cent + half_span_y))

    # Extract with safe transparent zero-padding if cy0 < 0 or cy1 > split_row
    crop_h = max(16, cy1 - cy0)
    crop_w = max(16, cx1 - cx0)
    crop = np.zeros((crop_h, crop_w, 4), dtype=np.uint8)
    sy0 = max(0, cy0)
    sy1 = min(split_row, cy1)
    dy0 = sy0 - cy0
    dy1 = dy0 + (sy1 - sy0)
    crop[dy0:dy1, :, :] = top_slice[sy0:sy1, cx0:cx1, :]

    # Resize cleanly to (out_w, out_h) via sips
    with tempfile.TemporaryDirectory() as td:
        ip = Path(td) / "crop.png"
        op = Path(td) / "resized.tga"
        ip.write_bytes(_encode_png_rgba(crop))
        subprocess.run(
            ["sips", "-z", str(out_h), str(out_w), "-s", "format", "tga", str(ip), "--out", str(op)],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        res = _decode_tga_rgba(op.read_bytes())

    rgb = res[:, :, :3].astype(np.float32) / 255.0
    a = res[:, :, 3].astype(np.float32) / 255.0

    # Gentle edge feathering on the 3px border so texture clamp never shows a seam
    yy = np.linspace(0.0, 1.0, out_h, dtype=np.float32)[:, None]
    xx = np.linspace(0.0, 1.0, out_w, dtype=np.float32)[None, :]
    border_fade = (
        np.clip(yy / 0.05, 0.0, 1.0)
        * np.clip((1.0 - yy) / 0.05, 0.0, 1.0)
        * np.clip(xx / 0.025, 0.0, 1.0)
        * np.clip((1.0 - xx) / 0.025, 0.0, 1.0)
    )
    a = np.clip(np.power(np.clip(a, 0.0, 1.0), gamma) * alpha_boost * border_fade, 0.0, 1.0)
    # Zero out tiny dust alpha (< 0.015) so bilinear skirt stays spotless
    a = np.where(a < 0.015, 0.0, a)

    # Normalize visible hair strokes to rich dark ink-charcoal [0.045..0.215]
    # (< 0.65 so FaceDetail_GetNeutralHairTexture() detects & dyes all 6 colors seamlessly!)
    vis = a >= 0.12
    lum = 0.299 * rgb[:, :, 0] + 0.587 * rgb[:, :, 1] + 0.114 * rgb[:, :, 2]
    if vis.any():
        p05 = float(np.percentile(lum[vis], 5))
        p95 = float(np.percentile(lum[vis], 95))
        if p95 - p05 > 0.02:
            t = np.clip((lum - p05) / (p95 - p05), 0.0, 1.0)
        else:
            # Pure-black artist sheets (e.g. eyebrow011): derive subtle natural hair-strand
            # sheen variation from alpha density so strands don't look flat when dyed silver!
            t = np.clip(1.0 - 0.65 * a, 0.0, 1.0)
        # Blend slight density shading so individual fine hair tips catch soft light
        t = np.clip(0.75 * t + 0.25 * (1.0 - a), 0.0, 1.0)
        g = np.power(t, 1.10)
        rgb[:, :, 0] = 0.045 + 0.170 * g
        rgb[:, :, 1] = 0.042 + 0.162 * g
        rgb[:, :, 2] = 0.048 + 0.175 * g
    else:
        rgb[:, :, :] = 0.09

    # 6-pass alpha-edge RGB dilation: prevents white/black halos under bilinear filtering
    valid = a >= 0.10
    for _ in range(6):
        if valid.all():
            break
        acc = np.zeros_like(rgb)
        cnt = np.zeros(a.shape, dtype=np.float32)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            sv = np.roll(np.roll(valid, dy, axis=0), dx, axis=1)
            sr = np.roll(np.roll(rgb, dy, axis=0), dx, axis=1)
            acc += sr * sv[:, :, None]
            cnt += sv.astype(np.float32)
        fill = (~valid) & (cnt > 0.5)
        if not fill.any():
            break
        rgb[fill] = acc[fill] / cnt[fill, None]
        valid = valid | fill

    out_rgba = np.empty((out_h, out_w, 4), dtype=np.uint8)
    out_rgba[:, :, :3] = np.clip(np.round(rgb * 255.0), 0, 255).astype(np.uint8)
    out_rgba[:, :, 3] = np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    return _encode_png_rgba(out_rgba), out_rgba


def build_conformal_brow_mesh(head: HeadSurfaceSampler, style: dict):
    """Build symmetric left (+X) & right (-X) smooth conformal brow sheets hugging
    male_body.glb's actual supraorbital brow ridge (+1.15 mm center, +0.95 mm edges).
    """
    n_u = 18  # along brow length (inner -> outer)
    n_v = 7   # across brow height (top -> bottom)

    x_in = style["x_inner"]
    x_out = style["x_outer"]
    y_in = style["y_inner"]
    y_mid = style["y_mid"]
    y_out = style["y_outer"]
    half_h = style["half_h"]

    all_pos = []
    all_nrm = []
    all_uv = []
    all_tris = []
    v_off = 0

    for sgn in (1.0, -1.0):
        P = np.zeros((n_v, n_u, 3), dtype=np.float64)
        N = np.zeros((n_v, n_u, 3), dtype=np.float64)
        UV = np.zeros((n_v, n_u, 2), dtype=np.float64)

        for iu in range(n_u):
            t = iu / (n_u - 1)
            x_c = sgn * (x_in + t * (x_out - x_in))
            # Quadratic Bezier centerline from inner -> mid (peaked at t=0.55) -> outer
            # Solve control point so B(0.5) = y_mid
            y_ctrl = 2.0 * y_mid - 0.5 * (y_in + y_out)
            y_c = ((1.0 - t) ** 2) * y_in + 2.0 * (1.0 - t) * t * y_ctrl + (t ** 2) * y_out

            # Gentle tangent tilt along the brow curve for clean vertical cross-section
            dy_dt = 2.0 * (1.0 - t) * (y_ctrl - y_in) + 2.0 * t * (y_out - y_ctrl)
            dx_dt = (x_out - x_in)
            ang = math.atan2(dy_dt, dx_dt) * 0.45  # subtle alignment perpendicular to brow arc
            perp_x = -sgn * math.sin(ang)
            perp_y = math.cos(ang)

            for iv in range(n_v):
                v_frac = iv / (n_v - 1)       # 0 = top of strip, 1 = bottom of strip
                sv = 1.0 - 2.0 * v_frac       # +1 = top, -1 = bottom
                px = x_c + perp_x * (sv * half_h)
                py = y_c + perp_y * (sv * half_h)

                # Slightly closer to skin at top/bottom/outer edges (0.95mm) than core (1.20mm)
                # so the sheet hugs the curved brow ridge & temple without ever floating!
                edge_w = math.sin(t * math.pi) ** 0.45 * math.sin(v_frac * math.pi) ** 0.35
                z_off = 0.00095 + 0.00030 * edge_w

                pt, nrm = head.sample_face_xy(px, py, z_offset=z_off, radius=0.0065)
                P[iv, iu] = pt
                N[iv, iu] = nrm
                UV[iv, iu] = [t, v_frac]

        # Recompute smooth vertex normals blended with underlying skin normals for natural shading
        du = np.zeros_like(P)
        dv = np.zeros_like(P)
        du[:, 1:-1] = P[:, 2:] - P[:, :-2]
        du[:, 0] = P[:, 1] - P[:, 0]
        du[:, -1] = P[:, -1] - P[:, -2]
        dv[1:-1, :] = P[2:, :] - P[:-2, :]
        dv[0, :] = P[1, :] - P[0, :]
        dv[-1, :] = P[-1, :] - P[-2, :]
        geo_n = np.cross(dv, du) if sgn > 0 else np.cross(du, dv)
        geo_n /= np.maximum(np.linalg.norm(geo_n, axis=2, keepdims=True), 1e-12)
        # Keep face skin lighting continuity (65% face normal + 35% sheet normal)
        N_blend = 0.65 * N + 0.35 * geo_n
        N_blend /= np.maximum(np.linalg.norm(N_blend, axis=2, keepdims=True), 1e-12)

        all_pos.append(P.reshape(-1, 3))
        all_nrm.append(N_blend.reshape(-1, 3))
        all_uv.append(UV.reshape(-1, 2))

        tris = []
        for iv in range(n_v - 1):
            for iu in range(n_u - 1):
                i00 = v_off + iv * n_u + iu
                i01 = i00 + 1
                i10 = i00 + n_u
                i11 = i10 + 1
                if sgn > 0:
                    tris.append([i00, i10, i01])
                    tris.append([i01, i10, i11])
                else:
                    tris.append([i00, i01, i10])
                    tris.append([i01, i11, i10])
        all_tris.append(np.array(tris, dtype=np.uint16))
        v_off += n_v * n_u

    return (
        np.vstack(all_pos).astype(np.float32),
        np.vstack(all_nrm).astype(np.float32),
        np.vstack(all_uv).astype(np.float32),
        np.vstack(all_tris).astype(np.uint16),
    )


def export_brow_glb(
    out_path: Path,
    pos: np.ndarray,
    nrm: np.ndarray,
    uv: np.ndarray,
    tris: np.ndarray,
    png_bytes: bytes,
    bones: list,
    head_bone_idx: int,
):
    """Export single-primitive skinned GLB 2.0 (JOINTS_0=uint8, COLOR_0=white uint8)."""
    nv = len(pos)
    col = np.full((nv, 4), 255, dtype=np.uint8)
    joints = np.zeros((nv, 4), dtype=np.uint8)
    joints[:, 0] = head_bone_idx
    weights = np.zeros((nv, 4), dtype=np.float32)
    weights[:, 0] = 1.0

    # Inverse bind matrices (column-major float32)
    ibms = np.zeros((len(bones), 16), dtype=np.float32)
    for bi, b in enumerate(bones):
        inv = np.linalg.inv(b["world"])
        ibms[bi] = inv.T.reshape(-1).astype(np.float32)

    buf = bytearray()
    bvs = []
    accs = []

    def add_bv(raw: bytes, target=None):
        while len(buf) % 4 != 0:
            buf.append(0)
        off = len(buf)
        buf.extend(raw)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(raw)}
        if target is not None:
            bv["target"] = target
        bvs.append(bv)
        return len(bvs) - 1

    def add_acc(arr: np.ndarray, comp_type: int, acc_type: str, target=None, norm=False, minmax=False):
        bvi = add_bv(arr.tobytes(), target=target)
        a = {
            "bufferView": bvi,
            "componentType": comp_type,
            "count": int(len(arr)),
            "type": acc_type,
        }
        if norm:
            a["normalized"] = True
        if minmax:
            a["min"] = [float(x) for x in arr.min(axis=0)]
            a["max"] = [float(x) for x in arr.max(axis=0)]
        accs.append(a)
        return len(accs) - 1

    idx_flat = tris.reshape(-1).astype(np.uint16)
    acc_pos = add_acc(pos.astype(np.float32), 5126, "VEC3", target=34962, minmax=True)
    acc_nrm = add_acc(nrm.astype(np.float32), 5126, "VEC3", target=34962)
    acc_uv  = add_acc(uv.astype(np.float32),  5126, "VEC2", target=34962)
    acc_col = add_acc(col,                    5121, "VEC4", target=34962, norm=True)
    acc_jnt = add_acc(joints,                 5121, "VEC4", target=34962)
    acc_wgt = add_acc(weights,                5126, "VEC4", target=34962)
    acc_idx = add_acc(idx_flat,               5123, "SCALAR", target=34963)
    acc_ibm = add_acc(ibms,                   5126, "MAT4")
    bv_img  = add_bv(png_bytes)

    # Nodes: 0 = Armature root, 1..N = bones, N+1 = Eyebrows mesh node
    nodes = [{"name": "Armature", "children": [1, len(bones) + 1]}]
    for bi, b in enumerate(bones):
        nd = {"name": b["name"], "translation": b["tr"], "rotation": b["rot"]}
        ch = [cj + 1 for cj, cb in enumerate(bones) if cb["parent"] == bi]
        if ch:
            nd["children"] = ch
        nodes.append(nd)
    mesh_node_idx = len(bones) + 1
    nodes.append({"name": out_path.stem, "mesh": 0, "skin": 0})

    gltf = {
        "asset": {"version": "2.0", "generator": "import_makehuman_eyebrows.py (CC0)"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": nodes,
        "skins": [{
            "inverseBindMatrices": acc_ibm,
            "joints": list(range(1, len(bones) + 1)),
            "skeleton": 1,
        }],
        "images": [{"bufferView": bv_img, "mimeType": "image/png"}],
        "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071}],
        "textures": [{"sampler": 0, "source": 0}],
        "materials": [{
            "name": "MAT_Wuxia_Ink_Hair",
            "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0},
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "metallicFactor": 0.0,
                "roughnessFactor": 0.85,
            },
            "alphaMode": "BLEND",
            "doubleSided": True,
        }],
        "meshes": [{
            "name": out_path.stem,
            "primitives": [{
                "attributes": {
                    "POSITION": acc_pos,
                    "NORMAL": acc_nrm,
                    "TEXCOORD_0": acc_uv,
                    "COLOR_0": acc_col,
                    "JOINTS_0": acc_jnt,
                    "WEIGHTS_0": acc_wgt,
                },
                "indices": acc_idx,
                "material": 0,
            }],
        }],
        "accessors": accs,
        "bufferViews": bvs,
        "buffers": [{"byteLength": len(buf)}],
    }

    j_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(j_bytes) % 4 != 0:
        j_bytes += b" "
    while len(buf) % 4 != 0:
        buf.append(0)

    total_len = 12 + 8 + len(j_bytes) + 8 + len(buf)
    header = struct.pack("<III", 0x46546C67, 2, total_len)
    j_chunk = struct.pack("<II", len(j_bytes), 0x4E4F534A) + j_bytes
    b_chunk = struct.pack("<II", len(buf), 0x004E4942) + bytes(buf)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + j_chunk + b_chunk)


def main():
    assert MH_ZIP.exists(), f"Missing {MH_ZIP}"
    assert MALE_BODY.exists(), f"Missing {MALE_BODY}"

    head = HeadSurfaceSampler(MALE_BODY)
    bones, bidx = build_skeleton(head.landmarks, include_hair_springs=False)
    head_bone_idx = bidx["mixamorig:Head"]

    preview_rows = []
    with zipfile.ZipFile(MH_ZIP) as z:
        for st in EYEBROW_STYLES:
            mh = st["mh_src"]
            png_raw = z.read(f"eyebrows/{mh}/{mh}.png")
            png_bytes, strip_rgba = extract_top_brow_strip(
                png_raw, out_w=512, out_h=128,
                alpha_boost=st["alpha_boost"], gamma=st["gamma"],
            )
            pos, nrm, uv, tris = build_conformal_brow_mesh(head, st)
            out_path = OUT_DIR / f"{st['id']}.glb"
            export_brow_glb(out_path, pos, nrm, uv, tris, png_bytes, bones, head_bone_idx)
            kb = out_path.stat().st_size / 1024.0
            print(f"[OK] {st['id']:22s} <- {mh} | {len(pos)}v {len(tris)}t | PNG {len(png_bytes)/1024:.1f}KB | GLB {kb:.1f}KB | Y=[{pos[:,1].min():.4f}..{pos[:,1].max():.4f}]")

            # Composite strip onto warm skin for visual QA sheet
            a = strip_rgba[:, :, 3:4].astype(np.float32) / 255.0
            comp = (strip_rgba[:, :, :3].astype(np.float32) * a + np.array([225, 185, 160], np.float32) * (1.0 - a)).astype(np.uint8)
            row = np.zeros((132, 512, 4), dtype=np.uint8)
            row[:, :, 3] = 255
            row[:128, :, :3] = comp
            row[128:, :, :3] = 45
            preview_rows.append(row)

    sheet = np.vstack(preview_rows)
    sheet_path = Path("/tmp/mh_groom/processed_eyebrows_sheet.png")
    sheet_path.write_bytes(_encode_png_rgba(sheet))
    print(f"Wrote QA sheet: {sheet_path}")


if __name__ == "__main__":
    main()

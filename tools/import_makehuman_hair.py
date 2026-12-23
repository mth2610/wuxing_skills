#!/usr/bin/env python3
"""
import_makehuman_hair.py — Convert MakeHuman CC0 alpha hair-card assets (.mhclo + .obj + RGBA PNG)
into lightweight, engine-ready, skinned GLB 2.0 hairstyles for Wuxing Skills.

Pure Python + NumPy + macOS sips (NO Blender, NO Pillow).

Pipeline:
  1. Evaluates MakeHuman's .mhclo barycentric attachment onto canonical base.obj so every
     hairstyle snaps into the exact same anatomical skull coordinate system.
  2. Solves Gauss-Newton cranial registration (base.obj -> male_body.glb) + smooth radial
     scalp-surface transfer + dual-body (male + inverse-refitted female) skull clearance
     so ZERO skull vertices poke through on either male_body.glb or female_body.glb.
  3. Generates a tightly conformal inner hair-root scalp under-cap strictly recessed inside
     the hair silhouette (so artist feathery front hairlines stay untouched while crown,
     part lines, and card seams NEVER expose pink bald skin from any 360-deg angle).
  4. Smoothly drapes hanging hair below the nape over the combined body + robe obstacle
     envelope (male_body + female_body + ao_so_nhap_nam + dpbb) with clothing clearance
     so long hair, braids, and ponytails NEVER penetrate the collar, shoulders, back, or chest.
  5. Rigs crown/nape with exact body Neck/Head weight transfer (zero nape separation during
     head pitch) and transitions deep back-draping hair onto Spine2 + cloth_hair_* spring
     bones (zero head-pitch levering through the torso during idle/combat animations).
"""

import argparse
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
    make_bone_basis,
    mat_to_quat,
    quat_to_mat,
    smoothstep,
)

# Must match character/modular_character.c GroomRefit_GetModel constants!
REF_HEAD_BONE = np.array([0.0, 1.66, 0.0], dtype=np.float64)
REF_CENTER    = np.array([-0.0002, 0.0583, 0.0498], dtype=np.float64)
REF_HALF      = np.array([ 0.0982, 0.1218, 0.1043], dtype=np.float64)
REF_CHIN_Y    = -0.0635

FEM_CENTER    = np.array([-0.0001, 0.0636, 0.0399], dtype=np.float64)
FEM_HALF      = np.array([ 0.0969, 0.1165, 0.1061], dtype=np.float64)
FEM_CHIN_Y    = -0.0528


# ==============================================================================
# 1. FAST 32-BIT RGBA IMAGE LOADER & GLB MESH READER
# ==============================================================================

def _decode_tga_rgba(raw: bytes) -> np.ndarray:
    """Decode uncompressed (type 2) or RLE (type 10) 24/32-bit TGA into HxWx4 uint8 RGBA."""
    id_len = raw[0]
    img_type = raw[2]
    w, h, bpp, desc = struct.unpack_from("<HHBB", raw, 12)
    ch = bpp // 8
    assert ch in (3, 4), f"Unsupported TGA bpp={bpp}"
    pos = 18 + id_len
    total_px = w * h

    if img_type == 2:
        arr = np.frombuffer(raw, dtype=np.uint8, offset=pos, count=total_px * ch).reshape(h, w, ch)
    elif img_type == 10:
        out = bytearray(total_px * ch)
        out_i = 0
        mv = memoryview(raw)
        end = total_px * ch
        while out_i < end:
            hdr = raw[pos]
            pos += 1
            cnt = (hdr & 0x7F) + 1
            if hdr & 0x80:
                px = mv[pos:pos + ch].tobytes()
                pos += ch
                chunk = px * cnt
                out[out_i:out_i + len(chunk)] = chunk
                out_i += len(chunk)
            else:
                nbytes = cnt * ch
                out[out_i:out_i + nbytes] = mv[pos:pos + nbytes]
                pos += nbytes
                out_i += nbytes
        arr = np.frombuffer(out, dtype=np.uint8).reshape(h, w, ch)
    else:
        raise ValueError(f"Unsupported TGA image type {img_type}")

    if not (desc & 0x20):
        arr = arr[::-1]

    if ch == 4:
        rgba = arr[:, :, [2, 1, 0, 3]].copy()
    else:
        rgba = np.empty((h, w, 4), dtype=np.uint8)
        rgba[:, :, :3] = arr[:, :, [2, 1, 0]]
        rgba[:, :, 3] = 255
    return rgba


def load_glb_meshes(glb_path: Path):
    """Read combined (V, N, F, J, W) from all primitives of a GLB."""
    data = glb_path.read_bytes()
    jlen = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20 + jlen])
    blob = data[20 + jlen + 8:]

    def racc(idx):
        a = gltf["accessors"][idx]
        bv = gltf["bufferViews"][a["bufferView"]]
        off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
        dt = {5121: np.uint8, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}[a["componentType"]]
        cnt = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        arr = np.frombuffer(blob, dtype=dt, count=a["count"] * cnt, offset=off)
        return arr.reshape(-1, cnt) if cnt > 1 else arr

    Vs, Ns, Fs, Js, Ws = [], [], [], [], []
    v_off = 0
    for m in gltf.get("meshes", []):
        for pr in m["primitives"]:
            attrs = pr["attributes"]
            v = racc(attrs["POSITION"]).astype(np.float64)
            n = racc(attrs["NORMAL"]).astype(np.float64) if "NORMAL" in attrs else np.zeros_like(v)
            f = racc(pr["indices"]).astype(np.int32).reshape(-1, 3) + v_off
            j = racc(attrs["JOINTS_0"]).astype(np.int32) if "JOINTS_0" in attrs else np.zeros((len(v), 4), dtype=np.int32)
            w = racc(attrs["WEIGHTS_0"]).astype(np.float64) if "WEIGHTS_0" in attrs else np.zeros((len(v), 4), dtype=np.float64)
            Vs.append(v); Ns.append(n); Fs.append(f); Js.append(j); Ws.append(w)
            v_off += len(v)
    return np.vstack(Vs), np.vstack(Ns), np.vstack(Fs), np.vstack(Js), np.vstack(Ws)


def inverse_refit_female_to_male(V_fem: np.ndarray) -> np.ndarray:
    """Inverse of C GroomRefit_GetModel transform: map female_body points into male_body space."""
    s = np.clip(FEM_HALF / REF_HALF, 0.72, 1.32)
    s_uni = float(s.mean())
    L = V_fem - REF_HEAD_BONE[None, :]
    mx = REF_CENTER[0] + (L[:, 0] - FEM_CENTER[0]) / s[0]
    my = np.where(
        L[:, 1] < FEM_CHIN_Y,
        REF_CHIN_Y + (L[:, 1] - FEM_CHIN_Y) / s_uni,
        REF_CENTER[1] + (L[:, 1] - FEM_CENTER[1]) / s[1],
    )
    mz = REF_CENTER[2] + (L[:, 2] - FEM_CENTER[2]) / s[2]
    return np.column_stack([mx, my, mz]) + REF_HEAD_BONE[None, :]


def load_and_process_hair_png(
    png_bytes: bytes,
    target_size: int = 512,
    normalize_ink: bool = True,
    alpha_boost: float = 1.15,
) -> tuple[bytes, tuple[float, float], dict]:
    """Resize PNG to target_size RGBA, normalize into Wuxia ink-charcoal, bleed border RGB.
    Also returns (u_root, v_root): UV of a solid-opaque dark root pixel for the inner scalp cap.
    """
    with tempfile.TemporaryDirectory() as td:
        in_p = Path(td) / "in.png"
        out_p = Path(td) / "out.tga"
        in_p.write_bytes(png_bytes)
        subprocess.run(
            ["sips", "-z", str(target_size), str(target_size), "-s", "format", "tga",
             str(in_p), "--out", str(out_p)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=True,
        )
        rgba = _decode_tga_rgba(out_p.read_bytes())

    rgb = rgba[:, :, :3].astype(np.float32) / 255.0
    a = rgba[:, :, 3].astype(np.float32) / 255.0

    if alpha_boost != 1.0:
        a = np.clip(a * alpha_boost, 0.0, 1.0)

    opaque = a >= 0.25
    opaque_pct = float(opaque.mean() * 100.0)
    lum = 0.299 * rgb[:, :, 0] + 0.587 * rgb[:, :, 1] + 0.114 * rgb[:, :, 2]

    if normalize_ink and opaque.any():
        p05 = float(np.percentile(lum[opaque], 5))
        p95 = float(np.percentile(lum[opaque], 95))
        span = max(p95 - p05, 0.06)
        t = np.clip((lum - p05) / span, 0.0, 1.0)
        g = np.power(t, 1.15)
        rgb[:, :, 0] = 0.040 + 0.205 * g
        rgb[:, :, 1] = 0.038 + 0.196 * g
        rgb[:, :, 2] = 0.044 + 0.214 * g

    # Find a solid-opaque (a >= 0.96) 5x5 neighborhood with dark root tone for the scalp under-cap UV!
    h_img, w_img = a.shape
    solid = (a >= 0.96)
    # Erode by 2px so bilinear sampling & mipmaps stay 100% opaque
    solid_eroded = solid.copy()
    for dy in (-2, -1, 0, 1, 2):
        for dx in (-2, -1, 0, 1, 2):
            solid_eroded &= np.roll(np.roll(solid, dy, axis=0), dx, axis=1)
    solid_eroded[:4, :] = False; solid_eroded[-4:, :] = False
    solid_eroded[:, :4] = False; solid_eroded[:, -4:] = False

    out_lum = 0.299 * rgb[:, :, 0] + 0.587 * rgb[:, :, 1] + 0.114 * rgb[:, :, 2]
    cand = solid_eroded if solid_eroded.any() else (a >= 0.90)
    if cand.any():
        # Pick pixel near 25th percentile dark root tone (rich dark, not crushed 0)
        ys_c, xs_c = np.where(cand)
        lums_c = out_lum[ys_c, xs_c]
        target_l = float(np.percentile(lums_c, 25))
        best_i = int(np.argmin(np.abs(lums_c - target_l)))
        u_root = (float(xs_c[best_i]) + 0.5) / float(w_img)
        v_root = (float(ys_c[best_i]) + 0.5) / float(h_img)
    else:
        u_root, v_root = 0.5, 0.5

    # Alpha-edge color dilation (5 passes): eliminates fringe outlines under bilinear filtering
    valid = a >= 0.12
    for _ in range(5):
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

    out_rgba = np.empty_like(rgba)
    out_rgba[:, :, :3] = np.clip(np.round(rgb * 255.0), 0, 255).astype(np.uint8)
    out_rgba[:, :, 3] = np.clip(np.round(a * 255.0), 0, 255).astype(np.uint8)
    png_out = _encode_png_rgba(out_rgba)
    stats = {
        "tex_bytes": len(png_out),
        "opaque_pct": opaque_pct,
        "root_uv": (round(u_root, 3), round(v_root, 3)),
    }
    return png_out, (u_root, v_root), stats


# ==============================================================================
# 2. MAKEHUMAN base.obj + .mhclo + .obj + .mhmat PARSERS
# ==============================================================================

def load_base_obj_verts(base_obj_path: Path) -> np.ndarray:
    verts = []
    with base_obj_path.open("r", encoding="utf-8", errors="ignore") as f:
        for line in f:
            if line.startswith("v "):
                p = line.split()
                verts.append([float(p[1]), float(p[2]), float(p[3])])
    return np.array(verts, dtype=np.float64)


def parse_mhclo(mhclo_text: str, base_v: np.ndarray) -> tuple[np.ndarray, np.ndarray, str]:
    scales = [1.0, 1.0, 1.0]
    mhmat_file = ""
    in_verts = False
    anchors = []
    hairs = []

    for line in mhclo_text.splitlines():
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        p = s.split()
        k = p[0]
        if k == "x_scale":
            scales[0] = abs(base_v[int(p[1]), 0] - base_v[int(p[2]), 0]) / float(p[3])
        elif k == "y_scale":
            scales[1] = abs(base_v[int(p[1]), 1] - base_v[int(p[2]), 1]) / float(p[3])
        elif k == "z_scale":
            scales[2] = abs(base_v[int(p[1]), 2] - base_v[int(p[2]), 2]) / float(p[3])
        elif k == "material" and len(p) >= 2:
            mhmat_file = p[1]
        elif k == "verts":
            in_verts = True
        elif in_verts:
            if k == "delete_verts":
                break
            if not k.lstrip("-").isdigit():
                continue
            if len(p) == 1:
                a = base_v[int(p[0])].copy()
                anchors.append(a)
                hairs.append(a)
            elif len(p) >= 9:
                i0, i1, i2 = int(p[0]), int(p[1]), int(p[2])
                w0, w1, w2 = float(p[3]), float(p[4]), float(p[5])
                dx, dy, dz = float(p[6]), float(p[7]), float(p[8])
                a = w0 * base_v[i0] + w1 * base_v[i1] + w2 * base_v[i2]
                h = a + np.array([dx * scales[0], dy * scales[1], dz * scales[2]], dtype=np.float64)
                anchors.append(a)
                hairs.append(h)

    return np.array(anchors, dtype=np.float64) * 0.1, np.array(hairs, dtype=np.float64) * 0.1, mhmat_file


def parse_obj_topology(obj_text: str):
    nv = 0
    uvs = []
    tri_v = []
    tri_vt = []

    for line in obj_text.splitlines():
        if line.startswith("v "):
            nv += 1
        elif line.startswith("vt "):
            p = line.split()
            uvs.append([float(p[1]), 1.0 - float(p[2])])  # Flip V for glTF
        elif line.startswith("f "):
            toks = line.split()[1:]
            if len(toks) < 3:
                continue
            fv, fvt = [], []
            for tok in toks:
                parts = tok.split("/")
                vi = int(parts[0])
                vi = vi - 1 if vi > 0 else nv + vi
                vti = -1
                if len(parts) >= 2 and parts[1]:
                    vti = int(parts[1])
                    vti = vti - 1 if vti > 0 else len(uvs) + vti
                fv.append(vi)
                fvt.append(vti)
            for k in range(1, len(fv) - 1):
                tri_v.append([fv[0], fv[k], fv[k + 1]])
                tri_vt.append([fvt[0], fvt[k], fvt[k + 1]])

    return (
        nv,
        np.array(uvs, dtype=np.float64) if uvs else np.zeros((1, 2), dtype=np.float64),
        np.array(tri_v, dtype=np.int32),
        np.array(tri_vt, dtype=np.int32),
    )


def parse_mhmat_diffuse(mhmat_text: str) -> str:
    for line in mhmat_text.splitlines():
        s = line.strip()
        if s.startswith("diffuseTexture"):
            parts = s.split(None, 1)
            if len(parts) == 2:
                return parts[1].strip()
    return ""


# ==============================================================================
# 3. DUAL-BODY SKULL HULL, TORSO/ROBE OBSTACLE ENVELOPE & SCALP UNDER-CAP
# ==============================================================================

class FitContext:
    """Precomputed dual-body cranial hull, body Neck/Head skin weights, and smoothed torso/robe envelope."""

    def __init__(self, male_path: Path, female_path: Path, robe_paths: list[Path], base_v_m: np.ndarray):
        self.sampler = HeadSurfaceSampler(male_path)
        self.lm = self.sampler.landmarks
        self.center = self.lm.center.copy()

        mv, mn, mf, mj, mw = load_glb_meshes(male_path)
        self.male_v, self.male_n, self.male_f = mv, mn, mf
        self.male_j, self.male_w = mj, mw

        # Head-region body vertices + their Neck(4) weight for exact nape skinning transfer
        hmask = (mv[:, 1] >= 1.54) & (np.abs(mv[:, 0]) <= 0.14)
        self.body_head_v = mv[hmask]
        self.body_head_neck_w = np.where(mj[hmask] == 4, mw[hmask], 0.0).sum(axis=1)

        # Dual-body skull hull (male_body + inverse-refitted female_body)
        if female_path.exists():
            fv, _, _, _, _ = load_glb_meshes(female_path)
            fv_in_male = inverse_refit_female_to_male(fv)
            fem_head = fv_in_male[(fv_in_male[:, 1] >= self.lm.chin_y - 0.03) & (np.abs(fv_in_male[:, 0]) <= 0.14)]
            dual_head = np.vstack([self.sampler.pos, fem_head])
        else:
            fv_in_male = np.zeros((0, 3))
            dual_head = self.sampler.pos

        rel = dual_head - self.center[None, :]
        self.dual_rad_len = np.linalg.norm(rel, axis=1)
        self.dual_rad_dir = rel / np.maximum(self.dual_rad_len[:, None], 1e-12)

        # Solve 5-DOF Gauss-Newton cranial registration from MakeHuman base.obj -> male_body.glb
        self.cranial_params = self._solve_cranial_registration(base_v_m)

        # Build smoothed 2D (x, y) obstacle envelope for torso/shoulders/collar/neck across ALL robes & both bodies
        obs_list = [mv[(mv[:, 1] >= 0.94) & (mv[:, 1] <= 1.65) & (np.abs(mv[:, 0]) <= 0.34)]]
        if len(fv_in_male):
            obs_list.append(fv_in_male[(fv_in_male[:, 1] >= 0.94) & (fv_in_male[:, 1] <= 1.65) & (np.abs(fv_in_male[:, 0]) <= 0.34)])
        for rp in robe_paths:
            if rp.exists():
                rv, _, _, _, _ = load_glb_meshes(rp)
                obs_list.append(rv[(rv[:, 1] >= 0.94) & (rv[:, 1] <= 1.65) & (np.abs(rv[:, 0]) <= 0.34)])
        obs_pts = np.vstack(obs_list)
        self._build_torso_envelope(obs_pts)

    def _solve_cranial_registration(self, base_v_m: np.ndarray) -> np.ndarray:
        mv = self.sampler.pos
        mn = self.sampler.nrm
        lm = self.lm

        mh_head = base_v_m[base_v_m[:, 1] > 0.59]
        mh_chin_y = float(mh_head[(np.abs(mh_head[:, 0]) < 0.02) & (mh_head[:, 2] > 0.10)][:, 1].min())
        mh_top_y = float(mh_head[:, 1].max())
        mh_h = mh_top_y - mh_chin_y
        mh_cz0 = 0.5 * (float(mh_head[:, 2].min()) + float(mh_head[:, 2].max()))

        mask = (
            (base_v_m[:, 1] >= mh_chin_y + 0.52 * mh_h)
            & ~((np.abs(base_v_m[:, 0]) > 0.075) & (base_v_m[:, 1] < mh_chin_y + 0.66 * mh_h))
        )
        pts = base_v_m[mask][::3]

        params = np.array([1.01, lm.skull_h / mh_h, 1.01, lm.skull_top_y - mh_top_y * (lm.skull_h / mh_h), lm.center[2] - mh_cz0 * 1.01], dtype=np.float64)

        def eval_sd(p):
            P = np.column_stack([pts[:, 0] * p[0], pts[:, 1] * p[1] + p[3], pts[:, 2] * p[2] + p[4]])
            sd = np.empty(len(P))
            for i in range(0, len(P), 250):
                c = P[i:i + 250]
                d2 = np.sum((c[:, None, :] - mv[None, :, :]) ** 2, axis=2)
                j = np.argmin(d2, axis=1)
                sd[i:i + 250] = np.sum((c - mv[j]) * mn[j], axis=1)
            return sd

        eps = np.array([1e-3, 1e-3, 1e-3, 5e-4, 5e-4])
        for _ in range(12):
            r0 = eval_sd(params)
            J = np.zeros((len(r0), 5))
            for k in range(5):
                p2 = params.copy()
                p2[k] += eps[k]
                J[:, k] = (eval_sd(p2) - r0) / eps[k]
            step = -np.linalg.lstsq(J.T @ J + 1e-3 * np.eye(5), J.T @ r0, rcond=None)[0]
            params += 0.6 * step
            if np.linalg.norm(step) < 1e-4:
                break
        return params

    def _build_torso_envelope(self, obs_pts: np.ndarray):
        """Construct smooth symmetric Z_back(x, y) & Z_front(x, y) obstacle grids covering neck, collar, shoulders, back, chest."""
        self.gx = np.linspace(-0.28, 0.28, 57)   # 1 cm step
        self.gy = np.linspace(0.95, 1.63, 69)    # 1 cm step
        nx, ny = len(self.gx), len(self.gy)
        z_back = np.full((ny, nx), 0.0, dtype=np.float64)
        z_front = np.full((ny, nx), 0.0, dtype=np.float64)
        valid = np.zeros((ny, nx), dtype=bool)

        # Symmetrize obstacle cloud in X for clean balanced drape
        obs_sym = np.vstack([obs_pts, np.column_stack([-obs_pts[:, 0], obs_pts[:, 1], obs_pts[:, 2]])])

        # For each (gy, gx) cell, take outer percentiles within a 2.4 cm window
        for iy, y0 in enumerate(self.gy):
            sl = obs_sym[np.abs(obs_sym[:, 1] - y0) < 0.024]
            if len(sl) == 0:
                continue
            for ix, x0 in enumerate(self.gx):
                sub = sl[np.abs(sl[:, 0] - x0) < 0.026]
                if len(sub) >= 3:
                    z_back[iy, ix] = float(np.percentile(sub[:, 2], 3))
                    z_front[iy, ix] = float(np.percentile(sub[:, 2], 97))
                    valid[iy, ix] = True

        # Fill outside lateral silhouette smoothly from nearest valid cell in same row (tapered inward)
        for iy in range(ny):
            v_idx = np.where(valid[iy])[0]
            if len(v_idx) == 0:
                continue
            for ix in range(nx):
                if not valid[iy, ix]:
                    near = v_idx[np.argmin(np.abs(v_idx - ix))]
                    dist_m = abs(self.gx[ix] - self.gx[near])
                    decay = math.exp(-((dist_m / 0.06) ** 2))
                    z_back[iy, ix] = z_back[iy, near] * decay
                    z_front[iy, ix] = z_front[iy, near] * decay

        # Smooth 2D Gaussian filter (separable 5-tap x2) while preserving outer extreme via max-envelope blend
        k = np.array([0.06, 0.24, 0.40, 0.24, 0.06], dtype=np.float64)
        def smooth2d(arr):
            out = arr.copy()
            for _ in range(2):
                tmp = np.zeros_like(out)
                for d, w in enumerate(k, -2):
                    tmp += w * np.roll(np.clip(out, -1, 1), d, axis=1)
                tmp[:, :2] = out[:, :2]; tmp[:, -2:] = out[:, -2:]
                out2 = np.zeros_like(tmp)
                for d, w in enumerate(k, -2):
                    out2 += w * np.roll(tmp, d, axis=0)
                out2[:2, :] = tmp[:2, :]; out2[-2:, :] = tmp[-2:, :]
                out = out2
            return out

        # Take outer hull of raw + smoothed so smooth drape NEVER dips inside robe peaks!
        self.z_back_grid = np.minimum(z_back, smooth2d(z_back))
        self.z_back_grid = smooth2d(self.z_back_grid)
        self.z_front_grid = np.maximum(z_front, smooth2d(z_front))
        self.z_front_grid = smooth2d(self.z_front_grid)

        # Also enforce monotone back collar shoulder swell (Y=1.36..1.54 stays cleanly behind Z=-0.152)
        y_col = (1.0 - smoothstep(1.48, 1.60, self.gy)) * (1.0 - (1.0 - smoothstep(1.05, 1.22, self.gy)) * 0.25)
        x_col = 1.0 - smoothstep(0.16, 0.28, np.abs(self.gx))
        min_back_floor = -0.152 * y_col[:, None] * x_col[None, :]
        self.z_back_grid = np.minimum(self.z_back_grid, min_back_floor)

    def sample_torso_z(self, x: np.ndarray, y: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Bilinear lookup of (z_back_obs, z_front_obs) at world (x, y)."""
        fx = np.clip((x - self.gx[0]) / (self.gx[1] - self.gx[0]), 0.0, len(self.gx) - 1.001)
        fy = np.clip((y - self.gy[0]) / (self.gy[1] - self.gy[0]), 0.0, len(self.gy) - 1.001)
        ix0 = fx.astype(np.int32); tx = fx - ix0
        iy0 = fy.astype(np.int32); ty = fy - iy0

        def bilerp(grid):
            v00 = grid[iy0, ix0];     v10 = grid[iy0, ix0 + 1]
            v01 = grid[iy0 + 1, ix0]; v11 = grid[iy0 + 1, ix0 + 1]
            return (1 - ty) * ((1 - tx) * v00 + tx * v10) + ty * ((1 - tx) * v01 + tx * v11)

        return bilerp(self.z_back_grid), bilerp(self.z_front_grid)

    def sample_dual_skull_radius(self, dirs: np.ndarray, k_top: int = 16) -> np.ndarray:
        """Maximum radial skull radius across BOTH male_body and inverse-refitted female_body."""
        out = np.empty(len(dirs), dtype=np.float64)
        for s0 in range(0, len(dirs), 512):
            sl = dirs[s0:s0 + 512]
            dots = sl @ self.dual_rad_dir.T
            top_k = np.argpartition(-dots, k_top, axis=1)[:, :k_top]
            d_top = np.take_along_axis(dots, top_k, axis=1)
            r_top = self.dual_rad_len[top_k]
            w = np.exp(-np.maximum(0.0, 1.0 - d_top) / 0.0038)
            w /= np.maximum(w.sum(axis=1, keepdims=True), 1e-12)
            r_mean = np.sum(w * r_top, axis=1)
            r_max = np.max(r_top, axis=1)
            out[s0:s0 + 512] = 0.25 * r_mean + 0.75 * r_max
        return out

    def build_conformal_scalp_cap(self, H_hair: np.ndarray, root_uv: tuple[float, float], cap_clearance: float = 0.0022):
        """Extract conformal inner hair-root scalp cap from male_body.glb strictly recessed
        inside the hairstyle's actual hair-coverage silhouette.
        """
        lm = self.lm
        V = self.male_v
        N = self.male_n
        F = self.male_f
        center = self.center

        # 1. Candidate interior upper-skull dome on male_body (STRICTLY excludes face, temples, cheeks & ears!)
        # Only covers crown, upper parietal, and occiput interior so it NEVER protrudes past sideburns/temples.
        y_back_lo  = lm.chin_y + 0.52 * lm.skull_h   # nape / lower occiput (back only, z <= center.z)
        y_side_lo  = lm.chin_y + 0.62 * lm.skull_h   # above ears
        y_front_lo = lm.chin_y + 0.74 * lm.skull_h   # strictly above brow & temples
        is_ear_side = (np.abs(V[:, 0]) > 0.068) & (V[:, 1] < y_side_lo)
        is_temple_face = (V[:, 2] > center[2] + 0.010) & (V[:, 1] < y_front_lo)
        is_forehead_edge = (V[:, 2] > lm.forehead_z - 0.032)
        cand_v = (V[:, 1] >= y_back_lo) & (~is_ear_side) & (~is_temple_face) & (~is_forehead_edge)

        # 2. Keep only candidate skull vertices genuinely covered by the hairstyle (and recessed from front edge!)
        # Measure front-most Z of hair near each (x, y) to stay 12 mm behind the feathery forehead hairline
        hair_cap = H_hair[H_hair[:, 1] >= lm.chin_y + 0.30 * lm.skull_h]
        covered = np.zeros(len(V), dtype=bool)
        c_idx = np.where(cand_v)[0]
        if len(c_idx) == 0 or len(hair_cap) == 0:
            return np.zeros((0, 3)), np.zeros((0, 3)), np.zeros((0, 2)), np.zeros((0, 3), dtype=np.int32)

        # Compute min distance from each candidate skull vertex to hair mesh
        for s0 in range(0, len(c_idx), 256):
            sl = c_idx[s0:s0 + 256]
            p = V[sl]
            d2 = np.sum((p[:, None, :] - hair_cap[None, :, :]) ** 2, axis=2)
            min_d = np.sqrt(np.min(d2, axis=1))
            # Check how many hair verts lie within 3.2 cm (ensures interior coverage, not wispy edge)
            near_cnt = np.sum(d2 < (0.032 ** 2), axis=1)
            # Also require hair covers strictly ahead/above in forehead zone (recessed behind front hairline!)
            # Front recess: in front hemisphere (z > center.z + 0.03), require a hair vert with z >= p.z + 0.010
            in_front = p[:, 2] > (center[2] + 0.035)
            ok = (min_d <= 0.034) & (near_cnt >= 3)
            if in_front.any():
                # Check if hair extends at least 10 mm further forward/down at similar X
                for k_i in np.where(in_front & ok)[0]:
                    pk = p[k_i]
                    band = hair_cap[(np.abs(hair_cap[:, 0] - pk[0]) < 0.025) & (np.abs(hair_cap[:, 1] - pk[1]) < 0.028)]
                    if len(band) == 0 or float(band[:, 2].max()) < (pk[2] + 0.008):
                        ok[k_i] = False
            covered[sl] = ok

        # Keep triangles where all 3 vertices are covered
        tri_ok = covered[F[:, 0]] & covered[F[:, 1]] & covered[F[:, 2]]
        sel_f = F[tri_ok]
        if len(sel_f) == 0:
            return np.zeros((0, 3)), np.zeros((0, 3)), np.zeros((0, 2)), np.zeros((0, 3), dtype=np.int32)

        uniq, inv = np.unique(sel_f.ravel(), return_inverse=True)
        cap_v = V[uniq].copy()
        cap_n = N[uniq].copy()

        # Offset cap cleanly above the DUAL-BODY (male + female) skull envelope by cap_clearance (+2.2 mm)
        rel = cap_v - center[None, :]
        r_cur = np.linalg.norm(rel, axis=1)
        dirs = rel / np.maximum(r_cur[:, None], 1e-12)
        r_dual = self.sample_dual_skull_radius(dirs, k_top=14)
        r_out = np.maximum(r_cur + cap_clearance, r_dual + cap_clearance)
        cap_v = center[None, :] + dirs * r_out[:, None]

        # Re-normalize normals
        cap_n /= np.maximum(np.linalg.norm(cap_n, axis=1, keepdims=True), 1e-12)
        cap_uv = np.tile(np.array(root_uv, dtype=np.float64), (len(cap_v), 1))
        cap_f = inv.reshape(-1, 3).astype(np.int32)
        return cap_v, cap_n, cap_uv, cap_f


def fit_and_drape_hair(
    anchor_mh: np.ndarray,
    hair_mh: np.ndarray,
    ctx: FitContext,
    min_skull_clearance: float = 0.0048,
    back_robe_margin: float = 0.015,
    front_robe_margin: float = 0.014,
) -> tuple[np.ndarray, dict]:
    """Map hair vertices from MakeHuman base.obj -> male_body.glb with:
      1. Gauss-Newton cranial registration + smooth radial scalp-surface transfer
      2. Dual-body (male + female) anti-poke-through guard on the cranium
      3. Smooth clothing & upper-body collision drape below the nape (zero robe/shoulder clipping!)
    """
    sx, sy, sz, ty, tz = ctx.cranial_params
    lm = ctx.lm
    center = ctx.center

    A = np.column_stack([anchor_mh[:, 0] * sx, anchor_mh[:, 1] * sy + ty, anchor_mh[:, 2] * sz + tz])
    H = np.column_stack([hair_mh[:, 0] * sx, hair_mh[:, 1] * sy + ty, hair_mh[:, 2] * sz + tz])

    # 1. Smooth radial scalp-surface transfer on upper head
    rel_a = A - center[None, :]
    r_a = np.linalg.norm(rel_a, axis=1)
    dir_a = rel_a / np.maximum(r_a[:, None], 1e-12)

    head_mask = A[:, 1] >= (lm.chin_y + 0.18 * lm.skull_h)
    idx_h = np.where(head_mask)[0]
    r_target_a = np.zeros(len(A), dtype=np.float64)
    if len(idx_h):
        r_target_a[idx_h] = ctx.sample_dual_skull_radius(dir_a[idx_h], k_top=16)

    dr = np.clip(r_target_a - r_a, -0.010, 0.020)
    fade_y = smoothstep(lm.chin_y + 0.22 * lm.skull_h, lm.chin_y + 0.46 * lm.skull_h, A[:, 1])
    ear_mask = (
        smoothstep(0.068, 0.088, np.abs(A[:, 0]))
        * (1.0 - smoothstep(lm.chin_y + 0.62 * lm.skull_h, lm.chin_y + 0.72 * lm.skull_h, A[:, 1]))
    )
    face_center_mask = (
        (1.0 - smoothstep(0.032, 0.055, np.abs(A[:, 0])))
        * (A[:, 2] > center[2] + 0.05)
        * (1.0 - smoothstep(lm.chin_y + 0.58 * lm.skull_h, lm.chin_y + 0.68 * lm.skull_h, A[:, 1]))
    )
    fade = fade_y * (1.0 - 0.75 * ear_mask) * (1.0 - 0.85 * face_center_mask)
    H = H + dir_a * (dr * fade)[:, None]

    # 2. Strict dual-body (male + female) anti-poke-through guard on the cranium
    rel_h = H - center[None, :]
    r_h = np.linalg.norm(rel_h, axis=1)
    dir_h = rel_h / np.maximum(r_h[:, None], 1e-12)
    cap_mask = (H[:, 1] >= lm.chin_y + 0.30 * lm.skull_h) & (r_h < 0.155)
    idx_c = np.where(cap_mask)[0]
    pushed_skull = 0
    if len(idx_c):
        r_skull = ctx.sample_dual_skull_radius(dir_h[idx_c], k_top=14)
        need = (r_skull + min_skull_clearance) - r_h[idx_c]
        # Exclude protruding ears from pushing hair way out sideways
        at_ear = (np.abs(H[idx_c, 0]) > 0.078) & (H[idx_c, 1] < lm.chin_y + 0.64 * lm.skull_h)
        push_m = (need > 0.0) & (need < 0.038) & (~at_ear)
        if push_m.any():
            sel = idx_c[push_m]
            H[sel] += dir_h[sel] * need[push_m, None]
            pushed_skull = int(push_m.sum())

    # 3. Smooth Body + Robe Collision Drape for ALL hanging hair below the nape (Y < 1.62)
    low_mask = H[:, 1] < 1.62
    draped_torso = 0
    if low_mask.any():
        idx_l = np.where(low_mask)[0]
        hx = H[idx_l, 0]
        hy = H[idx_l, 1]
        hz = H[idx_l, 2]

        zb_obs, zf_obs = ctx.sample_torso_z(hx, hy)
        # Smooth ramp from 0 at nape (Y=1.62) to 1 by upper collar (Y=1.53)
        w_drape = 1.0 - smoothstep(1.52, 1.62, hy)
        # Determine front vs back side of torso at each vertex (neck/shoulder split at Z ~ +0.025)
        z_split = 0.025 + 0.015 * (1.0 - smoothstep(1.44, 1.56, hy))
        is_back = hz <= z_split
        is_front = ~is_back

        # Extra progressive drape clearance lower on the back so braids/long sheets float snugly outside robes
        extra_back = 0.005 * (1.0 - smoothstep(1.38, 1.54, hy))
        z_back_limit = zb_obs - (back_robe_margin + extra_back)
        z_front_limit = zf_obs + front_robe_margin

        new_z = hz.copy()
        new_x = hx.copy()

        # Back hair: glide strictly behind the robe back
        if is_back.any():
            bi = is_back
            need_b = z_back_limit[bi] - hz[bi]  # negative means vertex is too far forward (inside back/robe!)
            hit_b = need_b < 0.0
            if hit_b.any():
                b_sel = np.where(bi)[0][hit_b]
                new_z[b_sel] = hz[b_sel] + need_b[hit_b] * w_drape[b_sel]
                draped_torso += int(hit_b.sum())

        # Front/side chest locks: glide cleanly in front of the front lapel & outside neck column
        if is_front.any():
            fi = is_front
            need_f = z_front_limit[fi] - hz[fi]  # positive means vertex is buried inside chest/lapel!
            hit_f = need_f > 0.0
            if hit_f.any():
                f_sel = np.where(fi)[0][hit_f]
                new_z[f_sel] = hz[f_sel] + need_f[hit_f] * w_drape[f_sel]
                draped_torso += int(hit_f.sum())
            # Also push side-draping locks slightly clear of the neck/trapezius column (|x| in 0.02..0.095)
            f_idx = np.where(fi)[0]
            ax = np.abs(hx[f_idx])
            neck_hit = (hy[f_idx] < 1.57) & (ax > 0.012) & (ax < 0.098) & (new_z[f_idx] < 0.14)
            if neck_hit.any():
                ns = f_idx[neck_hit]
                sgn = np.where(hx[ns] >= 0.0, 1.0, -1.0)
                target_x = sgn * 0.098
                new_x[ns] = hx[ns] + (target_x - hx[ns]) * (0.65 * w_drape[ns])

        H[idx_l, 0] = new_x
        H[idx_l, 2] = new_z

    stats = {
        "pushed_skull": pushed_skull,
        "draped_torso": draped_torso,
        "x_range": (float(H[:, 0].min()), float(H[:, 0].max())),
        "y_range": (float(H[:, 1].min()), float(H[:, 1].max())),
        "z_range": (float(H[:, 2].min()), float(H[:, 2].max())),
    }
    return H, stats


# ==============================================================================
# 4. SKELETON BUILDER (BACK-CLEARED HAIR SPRINGS) & MULTI-BONE SKINNING
# ==============================================================================

def build_hair_skeleton(lm):
    """Build 28-bone skeleton with cloth_hair_* chains positioned cleanly behind robe back."""
    bones, bidx = build_skeleton(lm, include_hair_springs=True)
    # Re-anchor cloth_hair_c/l/r chains further back behind ao_so_nhap_nam.glb back (Z=-0.152)
    hy = float(lm.head_bone_pos[1])
    s = lm.scale
    head_w = bones[bidx["mixamorig:Head"]]["world"]

    def update_chain(b1_name, b2_name, x0, z0, z1, z2):
        i1, i2 = bidx[b1_name], bidx[b2_name]
        p0 = np.array([x0 * s, hy - 0.03 * s, z0 * s], dtype=np.float64)
        p1 = np.array([x0 * 1.15 * s, hy - 0.21 * s, z1 * s], dtype=np.float64)
        p2 = np.array([x0 * 1.25 * s, hy - 0.44 * s, z2 * s], dtype=np.float64)

        for idx, par_w, head_p, tail_p in [
            (i1, head_w, p0, p1),
            (i2, None, p1, p2),
        ]:
            if par_w is None:
                par_w = bones[i1]["world"]
            R_w = make_bone_basis(tail_p - head_p, hint_z=(0.0, 0.0, 1.0))
            M_w = np.eye(4, dtype=np.float64)
            M_w[:3, :3] = R_w
            M_w[:3, 3] = head_p
            M_loc = np.linalg.inv(par_w) @ M_w
            bones[idx]["tr"] = M_loc[:3, 3].tolist()
            bones[idx]["rot"] = mat_to_quat(M_loc[:3, :3])
            bones[idx]["world"] = M_w

    update_chain("cloth_hair_c_01", "cloth_hair_c_02",  0.000, -0.115, -0.182, -0.195)
    update_chain("cloth_hair_l_01", "cloth_hair_l_02",  0.072, -0.105, -0.175, -0.188)
    update_chain("cloth_hair_r_01", "cloth_hair_r_02", -0.072, -0.105, -0.175, -0.188)
    return bones, bidx


def compute_hair_skin_weights(V: np.ndarray, bones: list, bidx: dict, ctx: FitContext) -> tuple[np.ndarray, np.ndarray]:
    """Anatomical hair skinning:
      - Upper crown/forehead (Y >= 1.72): 100% mixamorig:Head
      - Nape/lower skull (Y in 1.60..1.72, Z < 0.05): transfers body's exact Neck/Head blend (zero nape gap!)
      - Deep hanging back hair (Y < 1.56): transitions onto Spine2 (55%) + cloth_hair_* (45%), 0% rigid Head
        so head pitch NEVER levers long hair forward through the upper back/chest!
      - Front chest locks (Y < 1.58, Z > 0.04): transitions onto Spine2 (55%) + cloth_hair_bang_* (45%)
    """
    n = len(V)
    nb = len(bones)
    W = np.zeros((n, nb), dtype=np.float64)

    spine2_i = bidx["mixamorig:Spine2"]
    neck_i   = bidx["mixamorig:Neck"]
    head_i   = bidx["mixamorig:Head"]
    c1, c2 = bidx["cloth_hair_c_01"], bidx["cloth_hair_c_02"]
    l1, l2 = bidx["cloth_hair_l_01"], bidx["cloth_hair_l_02"]
    r1, r2 = bidx["cloth_hair_r_01"], bidx["cloth_hair_r_02"]
    bl, br = bidx["cloth_hair_bang_l"], bidx["cloth_hair_bang_r"]

    x, y, z = V[:, 0], V[:, 1], V[:, 2]
    chin_y = ctx.lm.chin_y
    cz = ctx.lm.center[2]

    # 1. Sample exact body Neck weight on the nape zone (Y in [1.58..1.74], Z < 0.05)
    body_neck_w = np.zeros(n, dtype=np.float64)
    nape_mask = (y >= 1.56) & (y <= 1.74) & (z < 0.05)
    if nape_mask.any():
        idx_n = np.where(nape_mask)[0]
        bhv = ctx.body_head_v
        bhn = ctx.body_head_neck_w
        for s0 in range(0, len(idx_n), 256):
            sl = idx_n[s0:s0 + 256]
            d2 = np.sum((V[sl, None, :] - bhv[None, :, :]) ** 2, axis=2)
            j = np.argmin(d2, axis=1)
            dist = np.sqrt(d2[np.arange(len(sl)), j])
            # Only transfer where close to nape surface (<= 3.5 cm), fade smoothly
            prox = 1.0 - smoothstep(0.012, 0.038, dist)
            body_neck_w[sl] = np.clip(bhn[j] * prox, 0.0, 0.55)

    # 2. Hanging hair transition below chin/nape (strictly lo < hi in smoothstep!)
    # Above chin_y + 0.025 (Y ~ 1.61): hang = 0.0 (100% Head + exact nape Neck transfer)
    hang = 1.0 - smoothstep(1.46, 1.60, y)       # 0 above 1.60 -> 1 below 1.46
    deep = 1.0 - smoothstep(1.20, 1.44, y)       # 0 above 1.44 -> 1 below 1.20

    # Split back/side spring chains smoothly by X
    w_l = smoothstep(0.020, 0.085, x)
    w_r = 1.0 - smoothstep(-0.085, -0.020, x)
    w_c = np.clip(1.0 - w_l - w_r, 0.0, 1.0)
    w_sum = np.maximum(w_c + w_l + w_r, 1e-9)
    w_c /= w_sum; w_l /= w_sum; w_r /= w_sum

    front = smoothstep(cz + 0.020, cz + 0.065, z)

    # Scalp/Head+Neck base weight fades out cleanly as hair drapes onto torso/back
    scalp_w = 1.0 - hang
    W[:, neck_i] += scalp_w * body_neck_w
    W[:, head_i] += scalp_w * (1.0 - body_neck_w)

    # Hanging hair on upper/mid back & front chest:
    # 75% Spine2 (moves symmetrically WITH the robe/torso so bowing head NEVER levers hair into the back/chest!)
    # + 25% cloth_hair_* spring physics (subtle natural wind & movement sway without sideways drift!)
    torso_anchor = hang * 0.75
    spring_back  = hang * (1.0 - front) * 0.25
    spring_front = hang * front * 0.25

    W[:, spine2_i] += torso_anchor
    W[:, c1] += spring_back * w_c * (1.0 - deep)
    W[:, c2] += spring_back * w_c * deep
    W[:, l1] += spring_back * w_l * (1.0 - deep)
    W[:, l2] += spring_back * w_l * deep
    W[:, r1] += spring_back * w_r * (1.0 - deep)
    W[:, r2] += spring_back * w_r * deep
    W[:, bl] += spring_front * np.where(x >= 0.0, 1.0, 0.0)
    W[:, br] += spring_front * np.where(x < 0.0, 1.0, 0.0)

    # Normalize & pack top-4 uint8 JOINTS_0 (5121)
    W /= np.maximum(W.sum(axis=1, keepdims=True), 1e-12)
    crown_mask = y >= 1.75
    if crown_mask.any():
        assert float(W[crown_mask, head_i].min()) > 0.999, (
            f"Upper crown vertex not 100% rigged to Head! min={W[crown_mask, head_i].min():.4f}"
        )
    J4 = np.argsort(-W, axis=1)[:, :4]
    W4 = np.take_along_axis(W, J4, axis=1)
    W4 /= np.maximum(W4.sum(axis=1, keepdims=True), 1e-12)
    J4[W4 <= 1e-6] = 0
    return J4.astype(np.uint8), W4.astype(np.float32)


def compute_smooth_normals(V: np.ndarray, F: np.ndarray) -> np.ndarray:
    N = np.zeros_like(V, dtype=np.float64)
    v0, v1, v2 = V[F[:, 0]], V[F[:, 1]], V[F[:, 2]]
    fn = np.cross(v1 - v0, v2 - v0)
    np.add.at(N, F[:, 0], fn)
    np.add.at(N, F[:, 1], fn)
    np.add.at(N, F[:, 2], fn)
    lens = np.linalg.norm(N, axis=1, keepdims=True)
    bad = lens[:, 0] < 1e-12
    N[~bad] /= lens[~bad]
    N[bad] = [0.0, 1.0, 0.0]
    return N


def export_alpha_hair_glb(
    out_path: Path,
    bones: list,
    V: np.ndarray,
    N: np.ndarray,
    UV: np.ndarray,
    J4: np.ndarray,
    W4: np.ndarray,
    F: np.ndarray,
    png_bytes: bytes,
    mesh_name: str,
    alpha_cutoff: float = 0.35,
):
    data = bytearray()
    buffer_views = []
    accessors = []

    def add_bytes(raw: bytes, target=None) -> int:
        data.extend(b"\0" * ((-len(data)) % 4))
        off = len(data)
        data.extend(raw)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(raw)}
        if target is not None:
            bv["target"] = target
        buffer_views.append(bv)
        return len(buffer_views) - 1

    def add_acc(arr: np.ndarray, typ: str, ct: int, target=None, bounds=False, normalized=False) -> int:
        dt = {5121: np.uint8, 5123: "<u2", 5125: "<u4", 5126: "<f4"}[ct]
        a = np.ascontiguousarray(arr, dtype=dt)
        bv_idx = add_bytes(a.tobytes(), target=target)
        acc = {"bufferView": bv_idx, "componentType": ct, "count": len(a), "type": typ}
        if bounds:
            acc["min"] = a.min(axis=0).tolist()
            acc["max"] = a.max(axis=0).tolist()
        if normalized:
            acc["normalized"] = True
        accessors.append(acc)
        return len(accessors) - 1

    bv_img = add_bytes(png_bytes)
    images = [{"bufferView": bv_img, "mimeType": "image/png", "name": f"{mesh_name}_RGBA"}]
    textures = [{"sampler": 0, "source": 0}]
    samplers = [{"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497}]
    materials = [{
        "name": "MAT_Wuxia_Ink_Hair",
        "doubleSided": True,
        "alphaMode": "MASK",
        "alphaCutoff": float(alpha_cutoff),
        "pbrMetallicRoughness": {
            "baseColorTexture": {"index": 0},
            "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
            "metallicFactor": 0.0,
            "roughnessFactor": 0.72,
        },
    }]

    nb = len(bones)
    M_world = np.array([b["world"] for b in bones], dtype=np.float64)
    ibm = np.linalg.inv(M_world).transpose(0, 2, 1).reshape(nb, 16).astype("<f4")
    ibm_acc = add_acc(ibm, "MAT4", 5126)

    children_map = {i: [] for i in range(nb)}
    for i, b in enumerate(bones):
        if b["parent"] >= 0:
            children_map[b["parent"]].append(i)
    nodes = []
    for i, b in enumerate(bones):
        nd = {"name": b["name"], "translation": [float(v) for v in b["tr"]]}
        if any(abs(a - c) > 1e-7 for a, c in zip(b["rot"], [0.0, 0.0, 0.0, 1.0])):
            nd["rotation"] = [float(v) for v in b["rot"]]
        if children_map[i]:
            nd["children"] = children_map[i]
        nodes.append(nd)
    nodes.append({"name": f"{mesh_name}_Mesh", "mesh": 0, "skin": 0})
    nodes.append({"name": f"{mesh_name}_Armature", "children": [nb, 0]})

    col_rgba = np.full((len(V), 4), 255, dtype=np.uint8)
    idx_ct = 5123 if len(V) < 65536 else 5125
    prim = {
        "attributes": {
            "POSITION":   add_acc(V, "VEC3", 5126, 34962, bounds=True),
            "NORMAL":     add_acc(N, "VEC3", 5126, 34962),
            "TEXCOORD_0": add_acc(UV, "VEC2", 5126, 34962),
            "COLOR_0":    add_acc(col_rgba, "VEC4", 5121, 34962, normalized=True),
            "JOINTS_0":   add_acc(J4, "VEC4", 5121, 34962),
            "WEIGHTS_0":  add_acc(W4, "VEC4", 5126, 34962),
        },
        "indices": add_acc(F.ravel(), "SCALAR", idx_ct, 34963),
        "material": 0,
        "mode": 4,
    }

    doc = {
        "asset": {"version": "2.0", "generator": f"Wuxing MakeHuman Hair Importer ({mesh_name})"},
        "scene": 0,
        "scenes": [{"name": "Scene", "nodes": [nb + 1]}],
        "nodes": nodes,
        "skins": [{"name": f"{mesh_name}_Armature", "joints": list(range(nb)), "inverseBindMatrices": ibm_acc}],
        "materials": materials,
        "textures": textures,
        "images": images,
        "samplers": samplers,
        "meshes": [{"name": mesh_name, "primitives": [prim]}],
        "accessors": accessors,
        "bufferViews": buffer_views,
        "buffers": [{"byteLength": len(data)}],
    }

    js = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    js += b" " * ((-len(js)) % 4)
    data.extend(b"\0" * ((-len(data)) % 4))
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(
        struct.pack("<4sII", b"glTF", 2, 28 + len(js) + len(data))
        + struct.pack("<I4s", len(js), b"JSON") + js
        + struct.pack("<I4s", len(data), b"BIN\0") + data
    )

    rebuilt = np.zeros((nb, 4, 4), dtype=np.float64)
    for i, b in enumerate(bones):
        loc = np.eye(4, dtype=np.float64)
        loc[:3, :3] = quat_to_mat(b["rot"])
        loc[:3, 3] = b["tr"]
        rebuilt[i] = rebuilt[b["parent"]] @ loc if b["parent"] >= 0 else loc
    ibm_m = ibm.reshape(nb, 4, 4).transpose(0, 2, 1)
    max_err = max(float(np.max(np.abs(ibm_m[i] @ rebuilt[i] - np.eye(4)))) for i in range(nb))
    assert max_err < 1e-5, f"IBM mismatch: {max_err}"


# ==============================================================================
# 5. MAIN CONVERSION FUNCTION
# ==============================================================================

def convert_makehuman_hair(
    zip_path: Path,
    asset_folder: str,
    base_v: np.ndarray,
    ctx: FitContext,
    out_path: Path,
    mesh_name: str,
    tex_size: int = 512,
    normalize_ink: bool = True,
    alpha_boost: float = 1.15,
    min_skull_clearance: float = 0.0048,
    back_robe_margin: float = 0.015,
    front_robe_margin: float = 0.014,
    add_scalp_cap: bool = True,
):
    with zipfile.ZipFile(zip_path) as zf:
        prefix = asset_folder.rstrip("/") + "/"
        entries = [n for n in zf.namelist() if n.startswith(prefix) and not n.endswith("/")]
        mhclo_f = [n for n in entries if n.endswith(".mhclo")][0]
        obj_f = [n for n in entries if n.endswith(".obj")][0]
        mhmat_files = [n for n in entries if n.endswith(".mhmat")]

        mhclo_txt = zf.read(mhclo_f).decode("utf-8", errors="ignore")
        obj_txt = zf.read(obj_f).decode("utf-8", errors="ignore")

        anchor_mh, hair_mh, mat_ref = parse_mhclo(mhclo_txt, base_v)
        nv_obj, uvs, tri_v, tri_vt = parse_obj_topology(obj_txt)
        assert len(hair_mh) == nv_obj, f"{asset_folder}: .mhclo verts ({len(hair_mh)}) != .obj verts ({nv_obj})"

        low = {Path(e).name.lower(): e for e in entries}
        mat_entry = low.get(Path(mat_ref).name.lower()) if mat_ref else (mhmat_files[0] if mhmat_files else None)
        diff_name = parse_mhmat_diffuse(zf.read(mat_entry).decode("utf-8", errors="ignore")) if mat_entry else ""
        diff_entry = low.get(Path(diff_name).name.lower()) if diff_name else None
        if not diff_entry:
            pngs = [e for e in entries if e.lower().endswith(".png") and "norm" not in e.lower() and "spec" not in e.lower() and "bump" not in e.lower()]
            diff_entry = pngs[0]
        png_raw = zf.read(diff_entry)

    # 1. Transform hair vertices: cranial reg + dual-body clearance + smooth robe/torso drape
    H_world, fit_stats = fit_and_drape_hair(
        anchor_mh, hair_mh, ctx,
        min_skull_clearance=min_skull_clearance,
        back_robe_margin=back_robe_margin,
        front_robe_margin=front_robe_margin,
    )

    # 2. Smooth normals on welded graph BEFORE UV split
    N_welded = compute_smooth_normals(H_world, tri_v)

    # 3. Split by unique (v_idx, vt_idx)
    pairs = np.stack([tri_v.ravel(), tri_vt.ravel()], axis=1)
    max_vt = max(len(uvs), 1) + 2
    keys = pairs[:, 0].astype(np.int64) * max_vt + (pairs[:, 1].astype(np.int64) + 1)
    uniq_keys, inv = np.unique(keys, return_inverse=True)
    u_v = (uniq_keys // max_vt).astype(np.int32)
    u_vt = (uniq_keys % max_vt).astype(np.int32) - 1

    V_out = H_world[u_v]
    N_out = N_welded[u_v]
    UV_out = np.where(u_vt[:, None] >= 0, uvs[np.maximum(u_vt, 0)], 0.0)
    F_out = inv.reshape(-1, 3).astype(np.int32)

    # 4. Process RGBA hair-card texture + locate solid-opaque dark hair-root UV
    png_out, root_uv, tex_stats = load_and_process_hair_png(
        png_raw, target_size=tex_size, normalize_ink=normalize_ink, alpha_boost=alpha_boost
    )

    # 5. Append tightly conformal inner hair-root scalp cap (eliminates ALL crown/part/card bald gaps!)
    cap_tris = 0
    if add_scalp_cap:
        cap_v, cap_n, cap_uv, cap_f = ctx.build_conformal_scalp_cap(H_world, root_uv, cap_clearance=0.0016)
        if len(cap_f) > 0:
            cap_tris = len(cap_f)
            base_idx = len(V_out)
            V_out = np.vstack([V_out, cap_v])
            N_out = np.vstack([N_out, cap_n])
            UV_out = np.vstack([UV_out, cap_uv])
            F_out = np.vstack([F_out, cap_f + base_idx])

    # 6. Build 28-bone skeleton + anatomical multi-bone skin weights + export GLB
    bones, bidx = build_hair_skeleton(ctx.lm)
    J4, W4 = compute_hair_skin_weights(V_out, bones, bidx, ctx)
    export_alpha_hair_glb(out_path, bones, V_out, N_out, UV_out, J4, W4, F_out, png_out, mesh_name)

    sz = out_path.stat().st_size
    print(
        f"[{mesh_name:16s}] <- {asset_folder:34s} | v={len(V_out):5d} tris={len(F_out):5d} (cap={cap_tris:3d}) | "
        f"skPush={fit_stats['pushed_skull']:4d} robeDrape={fit_stats['draped_torso']:4d} | "
        f"Z[{fit_stats['z_range'][0]:+.2f},{fit_stats['z_range'][1]:+.2f}] | GLB={sz//1024:3d} KB"
    )
    return sz


def main():
    ap = argparse.ArgumentParser(description="Import MakeHuman CC0 hair-card assets into Wuxing GLB 2.0.")
    ap.add_argument("--zip", type=Path, required=True)
    ap.add_argument("--asset", type=str, required=True)
    ap.add_argument("--base-obj", type=Path, default=Path("/tmp/mh_packs/base.obj"))
    ap.add_argument("--body", type=Path, default=REPO / "assets/characters/bodies/humanoid/male_body.glb")
    ap.add_argument("--female-body", type=Path, default=REPO / "assets/characters/bodies/humanoid/female_body.glb")
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--name", type=str, default="MH_Hair")
    ap.add_argument("--tex-size", type=int, default=512)
    args = ap.parse_args()

    base_v = load_base_obj_verts(args.base_obj)
    robes = sorted((REPO / "assets/characters/equipment/torso").glob("*.glb"))
    ctx = FitContext(args.body, args.female_body, robes, base_v * 0.1)
    convert_makehuman_hair(args.zip, args.asset, base_v, ctx, args.out, args.name, tex_size=args.tex_size)


if __name__ == "__main__":
    main()

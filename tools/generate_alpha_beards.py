#!/usr/bin/env python3
"""
generate_alpha_beards.py — AAA Multi-Shell Conformal 3D Beard + Flowing Hair-Card
generator for Wuxing Skills (7 Wuxia beard styles conformed to male_body.glb).

Why Multi-Shell Conformal Texturing (RDR2 / Ghost of Tsushima / Where Winds Meet technique):
  - Discrete spaced-out hair-card tiles along the cheek/jawline create ugly "fish-scale"
    zig-zag patches at close-up angles.
  - Instead, all face-hugging beard volume (cheeks, jawline, chin, soul-patch, upper-lip
    mustache, sideburns) is built from 2 to 5 CONTINUOUS concentric conformal shells
    extracted directly from male_body.glb's lower face, extruded smoothly outward along
    skin normals + downward gravity droop, and sorted strictly inner-to-outer (Shell 0 -> 4).
  - 35,000+ coherent 3D hair strands pierce continuously across Shells 0 -> 4 with root AO
    at Shell 0, lush mid-shaft volume at Shells 1-2, and fine wispy highlighted tips at
    Shells 3-4 -> plush, velvety, 100% seamless 3D facial hair from every 360-deg angle!
  - Long hanging beards below the chin (Râu Tam Chòm, Râu Sơn Dương, Râu Trường Tu) attach
    smooth feathered MakeHuman-sourced hair-card drapes seamlessly out of the multi-shell
    conformal chin/lip base, with exact front-chest collision draping over ao_so_nhap_nam.glb.

Single-Material Lockstep Dyeing:
  - Every beard GLB packs ALL shells (+ optional long hanging cards) into 1 single primitive
    prim[0] (MAT_Wuxia_Ink_Hair, alphaMode=BLEND, doubleSided=True) sharing 1 RGBA PNG atlas
    normalized to Wuxia ink-charcoal [0.045..0.225] (< 0.65) so FaceDetail_GetNeutralHairTexture()
    tints every hair layer seamlessly across all 6 hair colors!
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
    smoothstep,
)
from import_makehuman_hair import _decode_tga_rgba, load_glb_meshes

MH_ZIP    = Path("/tmp/mh_groom/makehuman_system_assets_cc0.zip")
MALE_BODY = REPO / "assets/characters/bodies/humanoid/male_body.glb"
ROBE_GLB  = REPO / "assets/characters/equipment/torso/ao_so_nhap_nam.glb"
OUT_DIR   = REPO / "assets/characters/equipment/beard"

# Exact measured anatomical landmarks on male_body.glb (verified from diffuse texture + geometry)
Y_NOSE_BASE = 1.6635
Y_LIP_TOP   = 1.6505
Y_LIP_CTR   = 1.6415
Y_LIP_BOT   = 1.6322
Y_CHIN_TIP  = 1.6020
Y_STUB_LO   = 1.5740
Y_STUB_HI   = 1.7180
PHI_SPAN    = 1.38  # radians each side for lower-face UV unwrap


# ==============================================================================
# 1. ANATOMICAL GROWTH MASK (EXACT LIP & NOSE CUTOUTS, SMOOTH ORGANIC BORDERS)
# ==============================================================================

def compute_growth_mask(profile: str, phi: np.ndarray, y: np.ndarray) -> np.ndarray:
    """Compute smooth anatomical beard growth density in [0..1] for any (phi, y) coordinates.
    Used BOTH in 2D texture generation AND in 3D vertex shell-height modulation so beard height
    tapers smoothly to 0 mm at bare-skin borders (zero hard step/ledge on cheeks or neck!).
    """
    abs_phi = np.abs(phi)
    abs_x = np.abs(np.sin(phi) * 0.088)

    # 1. Exact pink-lip cutout (male_body.glb lips: Y=[1.6322..1.6505], |x|<=0.0205)
    lip_y_arch = 0.0012 * np.cos(np.clip(abs_x / 0.022, 0.0, 1.0) * math.pi)
    dx_lip = abs_x / 0.0238
    dy_lip = (y - (Y_LIP_CTR + lip_y_arch)) / 0.0110
    r_lip = np.sqrt(dx_lip * dx_lip + dy_lip * dy_lip)
    lip_clear = smoothstep(0.86, 1.18, r_lip)

    # 2. Nose base / nostril clearance above philtrum
    dx_nose = abs_x / 0.021
    dy_nose = np.maximum(0.0, (y - (Y_NOSE_BASE - 0.0022)) / 0.014)
    nose_clear = 1.0 - (1.0 - smoothstep(0.55, 1.20, dx_nose)) * smoothstep(0.0, 0.68, dy_nose)

    # 3. Soft under-neck & curved mandibular jaw-angle fade (rounds the back-bottom corner under the ear!)
    bot_fade  = smoothstep(Y_STUB_LO + 0.006, Y_STUB_LO + 0.022, y)
    back_phi_lim = 0.86 + 0.30 * smoothstep(1.585, 1.665, y)
    side_edge = 1.0 - smoothstep(back_phi_lim - 0.10, back_phi_lim + 0.06, abs_phi)

    # 4. Shared anatomical regions
    must_y = smoothstep(1.642, 1.651, y) * (1.0 - smoothstep(1.658, 1.666, y))
    soul_m = (1.0 - smoothstep(0.008, 0.017, abs_x)) * smoothstep(1.617, 1.624, y) * (1.0 - smoothstep(1.630, 1.635, y))

    # Naturally tapered sideburn right in front of the ear (wider at temple, soft narrow lower transition)
    sb_t_y = np.clip((y - 1.648) / 0.064, 0.0, 1.0)
    sb_hw = 0.038 + 0.068 * (sb_t_y ** 0.75)
    sb_phi = 1.0 - smoothstep(sb_hw * 0.50, sb_hw, np.abs(abs_phi - 1.06))

    if profile == "lang_tu":
        # 3-day natural wanderer stubble
        must_m = must_y * (1.0 - smoothstep(0.024, 0.036, abs_x)) * 0.90
        chin_m = (1.0 - smoothstep(0.024, 0.044, abs_x)) * smoothstep(1.584, 1.596, y) * (1.0 - smoothstep(1.622, 1.634, y)) * 0.94
        cheek_top = 1.620 + 0.038 * smoothstep(0.32, 1.02, abs_phi) + 0.036 * smoothstep(0.90, 1.12, abs_phi)
        jaw_m = smoothstep(1.585, 1.600, y) * (1.0 - smoothstep(cheek_top - 0.014, cheek_top + 0.014, y)) * 0.74
        sb_m  = sb_phi * smoothstep(1.646, 1.666, y) * (1.0 - smoothstep(1.702, 1.714, y)) * 0.68
        d = np.maximum.reduce([must_m, chin_m, soul_m * 0.85, jaw_m, sb_m])

    elif profile == "quai_non_ngan":
        # Close-cropped boxed full beard: full lush coverage over jaw, lower cheek, chin, soul-patch & mustache!
        must_m = must_y * (1.0 - smoothstep(0.030, 0.044, abs_x)) * 0.98
        # Mouth-corner connector uniting mustache cleanly into chin & cheek beard
        corner_m = (smoothstep(0.018, 0.024, abs_x) * (1.0 - smoothstep(0.036, 0.046, abs_x))
                    * smoothstep(1.615, 1.628, y) * (1.0 - smoothstep(1.649, 1.656, y)) * 0.92)
        # Clean masculine curved cheek line rising from mouth corner smoothly to upper sideburn
        cheek_top = 1.628 + 0.038 * smoothstep(0.26, 0.92, abs_phi) + 0.046 * smoothstep(0.84, 1.08, abs_phi)
        full_m = smoothstep(1.582, 1.595, y) * (1.0 - smoothstep(cheek_top - 0.012, cheek_top + 0.010, y)) * 1.00
        sb_m   = sb_phi * smoothstep(1.632, 1.650, y) * (1.0 - smoothstep(1.706, 1.716, y)) * 0.95
        d = np.maximum.reduce([must_m, corner_m, full_m, soul_m * 0.95, sb_m])

    elif profile == "quai_non":
        # Full rugged warrior beard: higher cheek coverage, dense jaw, fuller chin & mustache
        must_m = must_y * (1.0 - smoothstep(0.034, 0.048, abs_x)) * 1.00
        corner_m = (smoothstep(0.018, 0.024, abs_x) * (1.0 - smoothstep(0.040, 0.050, abs_x))
                    * smoothstep(1.614, 1.628, y) * (1.0 - smoothstep(1.650, 1.657, y)) * 0.96)
        cheek_top = 1.635 + 0.040 * smoothstep(0.24, 0.90, abs_phi) + 0.045 * smoothstep(0.82, 1.06, abs_phi)
        full_m = smoothstep(1.580, 1.594, y) * (1.0 - smoothstep(cheek_top - 0.013, cheek_top + 0.010, y)) * 1.00
        sb_m   = sb_phi * smoothstep(1.630, 1.648, y) * (1.0 - smoothstep(1.706, 1.716, y)) * 0.98
        d = np.maximum.reduce([must_m, corner_m, full_m, soul_m * 0.96, sb_m])

    elif profile == "kiem_khach":
        # Sleek trimmed swordsman mustache + mouth-corner connector + contoured chin goatee (clean bare cheeks!)
        must_m = must_y * (1.0 - smoothstep(0.025, 0.036, abs_x)) * 0.98
        corner_m = (smoothstep(0.018, 0.023, abs_x) * (1.0 - smoothstep(0.030, 0.036, abs_x))
                    * smoothstep(1.615, 1.628, y) * (1.0 - smoothstep(1.649, 1.656, y)) * 0.82)
        chin_m = (1.0 - smoothstep(0.025, 0.038, abs_x)) * smoothstep(1.582, 1.594, y) * (1.0 - smoothstep(1.624, 1.633, y)) * 1.00
        sb_m   = sb_phi * smoothstep(1.666, 1.686, y) * (1.0 - smoothstep(1.704, 1.714, y)) * 0.45
        d = np.maximum.reduce([must_m, corner_m, chin_m, soul_m * 0.95, sb_m])

    elif profile == "tam_chom":
        # Classic 3-tuft root: refined upper lip + centered chin root (clean cheeks!)
        must_m = must_y * (1.0 - smoothstep(0.026, 0.038, abs_x)) * 0.96
        chin_m = (1.0 - smoothstep(0.018, 0.030, abs_x)) * smoothstep(1.582, 1.595, y) * (1.0 - smoothstep(1.623, 1.632, y)) * 0.98
        sb_m   = sb_phi * smoothstep(1.674, 1.692, y) * (1.0 - smoothstep(1.704, 1.714, y)) * 0.38
        d = np.maximum.reduce([must_m, chin_m, soul_m * 0.92, sb_m])

    elif profile == "son_duong":
        # Aristocratic Van-Dyke root: sculpted upper lip + narrow pointed chin goatee (clean cheeks!)
        must_m = must_y * (1.0 - smoothstep(0.024, 0.036, abs_x)) * 0.96
        chin_m = (1.0 - smoothstep(0.015, 0.025, abs_x)) * smoothstep(1.582, 1.595, y) * (1.0 - smoothstep(1.623, 1.632, y)) * 0.98
        sb_m   = sb_phi * smoothstep(1.676, 1.692, y) * (1.0 - smoothstep(1.704, 1.714, y)) * 0.35
        d = np.maximum.reduce([must_m, chin_m, soul_m * 0.95, sb_m])

    else:  # tien_ong
        # Grand elder full lower-face root smoothly feeding the long flowing beard
        must_m = must_y * (1.0 - smoothstep(0.033, 0.047, abs_x)) * 1.00
        corner_m = (smoothstep(0.018, 0.024, abs_x) * (1.0 - smoothstep(0.039, 0.049, abs_x))
                    * smoothstep(1.614, 1.628, y) * (1.0 - smoothstep(1.650, 1.657, y)) * 0.92)
        cheek_top = 1.630 + 0.038 * smoothstep(0.28, 0.92, abs_phi) + 0.044 * smoothstep(0.84, 1.08, abs_phi)
        full_m = smoothstep(1.580, 1.594, y) * (1.0 - smoothstep(cheek_top - 0.014, cheek_top + 0.011, y)) * 0.98
        sb_m   = sb_phi * smoothstep(1.632, 1.650, y) * (1.0 - smoothstep(1.706, 1.716, y)) * 0.94
        d = np.maximum.reduce([must_m, corner_m, full_m, soul_m * 0.95, sb_m])

    return np.clip(d * lip_clear * nose_clear * bot_fade * side_edge, 0.0, 1.0)


# ==============================================================================
# 2. COHERENT MULTI-SHELL 3D HAIR STRAND TEXTURE SYNTHESIZER
# ==============================================================================

def paint_coherent_shell_layers(
    profile: str,
    n_shells: int,
    tile_h: int,
    tile_w: int,
    n_strands: int = 38000,
    base_max_alpha: float = 0.92,
    stroke_len: tuple[float, float] = (3.0, 6.5),
) -> tuple[list[np.ndarray], list[np.ndarray], np.ndarray]:
    """Generate `n_shells` coherent 3D hair-strand shell textures (shell 0 = deepest root ->
    shell n_shells-1 = outermost wispy hair tips).

    The SAME `n_strands` individual 3D hairs are projected through every shell slice up to each
    hair's individual length `L_i`, drifting smoothly along the natural facial hair growth vector
    so rotating the camera reveals genuine plush 3D beard depth with ZERO fish-scale tiles!
    """
    uu = np.linspace(0.0, 1.0, tile_w, dtype=np.float32)[None, :]
    vv = np.linspace(0.0, 1.0, tile_h, dtype=np.float32)[:, None]
    phi = (uu - 0.5) * (2.0 * PHI_SPAN)
    y   = Y_STUB_HI - vv * (Y_STUB_HI - Y_STUB_LO)

    density = compute_growth_mask(profile, phi, y).astype(np.float32)

    # Organic micro-patchiness so cheek border breaks up into natural hairs, never a sharp line
    rng = np.random.default_rng((abs(hash(profile)) + 1337) % (2**31))
    g_lo = rng.uniform(0.80, 1.14, (24, 48)).astype(np.float32)
    ys_i = np.linspace(0, 23, tile_h); xs_i = np.linspace(0, 47, tile_w)
    y0 = np.floor(ys_i).astype(int); y1 = np.minimum(y0 + 1, 23)
    x0 = np.floor(xs_i).astype(int); x1 = np.minimum(x0 + 1, 47)
    wy = (ys_i - y0)[:, None]; wx = (xs_i - x0)[None, :]
    noise_lo = ((g_lo[y0][:, x0]*(1-wx) + g_lo[y0][:, x1]*wx)*(1-wy) +
                (g_lo[y1][:, x0]*(1-wx) + g_lo[y1][:, x1]*wx)*wy)
    density = np.clip(density * noise_lo, 0.0, 1.0)

    # Exact lip & nose cutouts to enforce strictly on every shell
    abs_x = np.abs(np.sin(phi) * 0.088)
    lip_y_arch = 0.0012 * np.cos(np.clip(abs_x / 0.022, 0.0, 1.0) * math.pi)
    r_lip = np.sqrt((abs_x / 0.0235)**2 + ((y - (Y_LIP_CTR + lip_y_arch)) / 0.0108)**2)
    lip_clear = smoothstep(0.86, 1.15, r_lip).astype(np.float32)
    dx_nose = abs_x / 0.021
    dy_nose = np.maximum(0.0, (y - (Y_NOSE_BASE - 0.002)) / 0.014)
    nose_clear = (1.0 - (1.0 - smoothstep(0.55, 1.20, dx_nose)) * smoothstep(0.0, 0.68, dy_nose)).astype(np.float32)
    bot_fade = smoothstep(Y_STUB_LO + 0.004, Y_STUB_LO + 0.016, y).astype(np.float32)
    guard_mask = lip_clear * nose_clear * bot_fade

    # Sample `n_strands` coherent 3D hairs rooted on the face weighted by `density`
    flat_p = (density ** 0.90).ravel().astype(np.float64)
    p_sum = float(flat_p.sum())
    lums = []
    alps = []

    if p_sum > 1e-6:
        flat_p /= p_sum
        picks = rng.choice(tile_h * tile_w, size=n_strands, replace=True, p=flat_p)
        ry = (picks // tile_w).astype(np.float32) + rng.uniform(-0.45, 0.45, n_strands).astype(np.float32)
        rx = (picks % tile_w).astype(np.float32) + rng.uniform(-0.45, 0.45, n_strands).astype(np.float32)
        d_root = density[np.clip(ry.astype(int), 0, tile_h - 1), np.clip(rx.astype(int), 0, tile_w - 1)]

        # Natural facial hair flow vector (dx, dy in image space; +dy = downward along gravity!)
        u_s = rx / float(tile_w)
        sgn_s = np.where(u_s >= 0.5, 1.0, -1.0).astype(np.float32)
        dist_mid = np.abs(u_s - 0.5) * 2.0
        y_s = Y_STUB_HI - (ry / float(tile_h)) * (Y_STUB_HI - Y_STUB_LO)
        in_must = (y_s > Y_LIP_CTR + 0.003) & (dist_mid < 0.36)

        ang = np.where(
            in_must,
            sgn_s * (0.38 + 0.52 * dist_mid / 0.36),
            sgn_s * (0.08 + 0.18 * dist_mid),
        ) + rng.normal(0.0, 0.18, n_strands).astype(np.float32)
        dir_x = np.sin(ang)
        dir_y = np.cos(ang)

        # Each hair's normalized reach through the shells [0..1] (thicker/longer inside dense core,
        # shorter fine tapered hairs near cheek/lip edges!)
        hair_reach = np.clip(rng.beta(1.35, 1.15, n_strands).astype(np.float32) * (0.42 + 0.72 * d_root), 0.05, 1.0)
        hair_len   = rng.uniform(stroke_len[0], stroke_len[1], n_strands).astype(np.float32) * (0.55 + 0.55 * d_root)
        # Per-strand sheen variation so beard reads as rich individual hairs catching light!
        hair_tone  = rng.uniform(0.10, 0.92, n_strands).astype(np.float32)
        hair_opac  = rng.uniform(0.55, 1.00, n_strands).astype(np.float32)
    else:
        ry = rx = d_root = dir_x = dir_y = hair_reach = hair_len = hair_tone = hair_opac = np.zeros(0, dtype=np.float32)

    for si in range(n_shells):
        # Normalized height of this shell in [0..1]
        h_frac = si / max(n_shells - 1, 1) if n_shells > 1 else 0.0
        # Shell 0 has a soft dark root AO shadow underneath the hairs so skin never peeks brightly through;
        # Outer shells (si >= 1) have ZERO solid background — ONLY crisp individual 3D hair strokes!
        if si == 0:
            bg_a = (density ** 1.35) * (0.28 if profile == "lang_tu" else 0.52)
            alp = bg_a.copy()
            lum = np.full((tile_h, tile_w), 0.16, dtype=np.float32)  # dark root AO
        elif si == 1 and profile in ("quai_non_ngan", "quai_non", "kiem_khach", "tien_ong"):
            # Subtle warm inner under-coat only inside dense core (>0.55) for velvety fullness
            alp = np.clip((density - 0.35) / 0.65, 0.0, 1.0) ** 1.6 * 0.24
            lum = np.full((tile_h, tile_w), 0.28, dtype=np.float32)
        else:
            alp = np.zeros((tile_h, tile_w), dtype=np.float32)
            lum = np.full((tile_h, tile_w), 0.45 + 0.35 * h_frac, dtype=np.float32)

        # Keep strands whose length reaches this shell height!
        alive = hair_reach >= (h_frac * 0.86)
        if np.any(alive):
            # Shift strand along hair flow as it rises from Shell 0 -> Shell N
            shift = hair_len[alive] * (0.55 * h_frac)
            sx = rx[alive] + dir_x[alive] * shift
            sy = ry[alive] + dir_y[alive] * shift
            dx_a = dir_x[alive]
            dy_a = dir_y[alive]
            # Stroke segment length on this slice (crisp overlapping micro-strokes)
            seg_len = hair_len[alive] * (0.68 - 0.18 * h_frac)
            # Brightness rises smoothly from dark root (Shell 0) to silky lit tips (outer Shell)!
            ao_lift = 0.38 + 0.62 * (h_frac ** 0.80)
            s_lum = np.clip(hair_tone[alive] * ao_lift + 0.12 * h_frac, 0.04, 1.0)
            # Tip taper: strands nearing their end fade gently into fine wispy points
            tip_rem = np.clip((hair_reach[alive] - h_frac * 0.86) / 0.28, 0.25, 1.0)
            s_alp = hair_opac[alive] * tip_rem * (0.95 - 0.14 * h_frac) * (0.40 + 0.60 * d_root[alive])

            # Draw 5 sub-steps per strand slice (+ 1px subtle width on inner shells for lush body)
            sub_steps = np.linspace(0.0, 1.0, 5, dtype=np.float32)
            for st in sub_steps:
                px = np.round(sx + dx_a * seg_len * st).astype(int)
                py = np.round(sy + dy_a * seg_len * st).astype(int)
                ok = (px >= 2) & (px < tile_w - 2) & (py >= 2) & (py < tile_h - 2)
                px = px[ok]; py = py[ok]
                w_st = float(1.0 - 0.42 * (st ** 1.4))
                a_v = s_alp[ok] * w_st
                l_v = s_lum[ok] * (0.90 + 0.15 * st)
                np.maximum.at(alp, (py, px), a_v)
                lum[py, px] = np.where(a_v >= alp[py, px] * 0.7, l_v, 0.5 * lum[py, px] + 0.5 * l_v)
                # On inner shells (si <= 1), give dense strands a soft 1px horizontal shoulder
                if si <= 1:
                    px2 = np.minimum(px + 1, tile_w - 3)
                    np.maximum.at(alp, (py, px2), a_v * 0.58)
                    lum[py, px2] = 0.55 * lum[py, px2] + 0.45 * l_v

        # Clean lip, nose, bottom & 3px tile-margin guards
        layer_cap = base_max_alpha * (1.00 - 0.08 * h_frac)
        alp = np.clip(alp * layer_cap, 0.0, 0.96) * guard_mask
        alp[:3, :] = 0.0; alp[-3:, :] = 0.0; alp[:, :3] = 0.0; alp[:, -3:] = 0.0
        alp = np.where(alp < 0.02, 0.0, alp)
        lums.append(lum)
        alps.append(alp)

    return lums, alps, density


# ==============================================================================
# 3. MAKEHUMAN STRAND STRIPS (FOR LONG HANGING CHIN/WHISKER DRAPES ONLY!)
# ==============================================================================

def _load_zip_png_resized(zf: zipfile.ZipFile, member: str, w: int, h: int) -> np.ndarray:
    with tempfile.TemporaryDirectory() as td:
        ip = Path(td) / "in.png"
        op = Path(td) / "out.tga"
        ip.write_bytes(zf.read(member))
        subprocess.run(
            ["sips", "-z", str(h), str(w), "-s", "format", "tga", str(ip), "--out", str(op)],
            check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
        )
        return _decode_tga_rgba(op.read_bytes())


def build_flowing_strand_strip(out_h: int = 256, out_w: int = 512) -> tuple[np.ndarray, np.ndarray]:
    """Build 4 silky feathered hair-card columns (out_h x out_w) for long free-hanging
    Wuxia drapes (Râu Tam Chòm, Râu Sơn Dương, Râu Trường Tu). Uses MakeHuman CC0 hair
    texture if zip exists, or crisp procedural multi-frequency hair fibers offline.
    """
    cw = out_w // 4
    mh_base = None
    if MH_ZIP.exists():
        with zipfile.ZipFile(MH_ZIP) as zf:
            l_rgba = _load_zip_png_resized(zf, "hair/long01/long01_diffuse.png", 512, 512)
            p = l_rgba[70:430, 26:154, :3].astype(np.float32) / 255.0
            l = 0.299 * p[:, :, 0] + 0.587 * p[:, :, 1] + 0.114 * p[:, :, 2]
            p05, p95 = float(np.percentile(l, 5)), float(np.percentile(l, 95))
            l = np.clip((l - p05) / max(p95 - p05, 0.04), 0.0, 1.0)
            ys = np.linspace(0, l.shape[0] - 1, out_h)
            xs = np.linspace(0, l.shape[1] - 1, cw)
            mh_base = l[np.round(ys).astype(int)][:, np.round(xs).astype(int)].astype(np.float32)

    lum_out = np.zeros((out_h, out_w), dtype=np.float32)
    alp_out = np.zeros((out_h, out_w), dtype=np.float32)
    vv = np.linspace(0.0, 1.0, out_h, dtype=np.float32)[:, None]
    uu = np.linspace(0.0, 1.0, cw, dtype=np.float32)[None, :]
    shaft_sheen = 0.72 + 0.28 * np.sin(np.clip(vv, 0.0, 1.0) * math.pi * 0.85)

    for col_idx in range(4):
        r = np.random.default_rng(700 + col_idx * 37)
        u1 = uu[0]
        n_fib = [64, 48, 56, 30][col_idx]
        sharp = [1.0, 1.15, 1.25, 1.55][col_idx]
        tip_len = np.full(cw, 0.70, dtype=np.float32)
        f_den = np.zeros(cw, dtype=np.float32)
        f_shn = np.zeros(cw, dtype=np.float32)
        for _ in range(n_fib):
            cx = r.uniform(0.06, 0.94)
            sig = r.uniform(0.007, 0.020) / sharp
            amp = r.uniform(0.45, 1.00)
            g = np.exp(-0.5 * ((u1 - cx) / sig) ** 2)
            f_den = np.maximum(f_den, g * amp)
            tip_len = np.maximum(tip_len, (0.58 + 0.40 * r.random()) * (g > 0.25))
            f_shn += g * r.uniform(0.25, 1.0)
        f_shn = f_shn / max(float(f_shn.max()), 1e-5)

        wave_px = (1.5 * np.sin(vv * 5.0 + col_idx * 1.4) + 0.8 * np.cos(vv * 8.7)).astype(np.float32)
        u_grid = np.clip(np.arange(cw, dtype=np.float32)[None, :] + wave_px, 0, cw - 1).astype(int)
        f_den_2d = f_den[u_grid]
        tip_2d   = tip_len[u_grid]
        f_shn_2d = f_shn[u_grid]

        if mh_base is not None:
            col_lum = np.clip((0.55 * mh_base + 0.45 * f_shn_2d) * shaft_sheen, 0.0, 1.0)
        else:
            # Fine longitudinal micro-grain + silk sheen
            grain = np.sin(uu * 95.0 + col_idx) * 0.08 + np.sin(uu * 210.0 + vv * 4.0) * 0.06
            col_lum = np.clip((0.32 + 0.60 * f_shn_2d + grain) * shaft_sheen, 0.0, 1.0)

        root_fade = smoothstep(0.015, 0.30, vv)
        dist_c = np.abs(uu - 0.5) * 2.0
        if col_idx == 0:
            wv = 0.90 - 0.14 * (vv ** 1.6)
            sf = 1.0 - smoothstep(wv - 0.14, wv, dist_c)
            tf = 1.0 - smoothstep(tip_2d - 0.14, np.minimum(tip_2d + 0.03, 0.985), vv)
            a = np.clip((root_fade * sf * tf * np.clip(0.50 + 0.65 * f_den_2d, 0, 1)) ** 0.78 * 1.15, 0, 0.98)
        elif col_idx == 1:
            wv = 0.88 * (1.0 - 0.72 * (vv ** 1.25)) + 0.08
            sf = 1.0 - smoothstep(np.maximum(wv - 0.16, 0.02), wv, dist_c)
            tf = 1.0 - smoothstep(tip_2d - 0.15, np.minimum(tip_2d + 0.03, 0.985), vv)
            a = np.clip((root_fade * sf * tf * np.clip(0.35 + 0.80 * f_den_2d, 0, 1)) ** 0.80 * 1.12, 0, 0.96)
        elif col_idx == 2:
            wv = 0.90 - 0.28 * (vv ** 1.3)
            sf = 1.0 - smoothstep(wv - 0.16, wv, dist_c)
            tf = 1.0 - smoothstep(tip_2d - 0.16, np.minimum(tip_2d + 0.03, 0.980), vv)
            a = np.clip((root_fade * sf * tf * np.clip(0.38 + 0.76 * f_den_2d, 0, 1)) ** 0.80 * 1.12, 0, 0.96)
        else:
            wv = 0.86 * (1.0 - 0.55 * (vv ** 1.15)) + 0.10
            sf = 1.0 - smoothstep(np.maximum(wv - 0.18, 0.02), wv, dist_c)
            tf = 1.0 - smoothstep(tip_2d - 0.16, np.minimum(tip_2d + 0.03, 0.985), vv)
            a = np.clip(root_fade * sf * tf * (np.clip((f_den_2d - 0.25) / 0.55, 0, 1) ** 0.75) * 1.10, 0, 0.94)

        a[:, :3] = 0.0; a[:, -3:] = 0.0; a[:2, :] = 0.0; a[-2:, :] = 0.0
        a = np.where(a < 0.02, 0.0, a)
        x0 = col_idx * cw
        lum_out[:, x0:x0 + cw] = col_lum
        alp_out[:, x0:x0 + cw] = a

    return lum_out, alp_out


def encode_ink_atlas(lum: np.ndarray, alp: np.ndarray) -> tuple[bytes, np.ndarray]:
    """Map luminance [0..1] into Wuxia ink-charcoal [0.045..0.225] (< 0.65 for 6-color engine dye)
    and run 6-pass RGB edge dilation to prevent bilinear halos.
    """
    g = np.power(np.clip(lum, 0.0, 1.0), 1.10)
    rgb = np.zeros((lum.shape[0], lum.shape[1], 3), dtype=np.float32)
    rgb[:, :, 0] = 0.045 + 0.178 * g
    rgb[:, :, 1] = 0.042 + 0.170 * g
    rgb[:, :, 2] = 0.048 + 0.184 * g

    valid = alp >= 0.07
    for _ in range(6):
        if valid.all():
            break
        acc = np.zeros_like(rgb)
        cnt = np.zeros(alp.shape, dtype=np.float32)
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

    rgba = np.empty((lum.shape[0], lum.shape[1], 4), dtype=np.uint8)
    rgba[:, :, :3] = np.clip(np.round(rgb * 255.0), 0, 255).astype(np.uint8)
    rgba[:, :, 3]  = np.clip(np.round(alp * 255.0), 0, 255).astype(np.uint8)
    return _encode_png_rgba(rgba), rgba


# ==============================================================================
# 4. CHEST/ROBE FRONT OBSTACLE ENVELOPE (FOR LONG TAOIST ELDER BEARD)
# ==============================================================================

class FrontChestEnvelope:
    def __init__(self, body_glb: Path, robe_glb: Path):
        Vb, _, _, _, _ = load_glb_meshes(body_glb)
        Vr, _, _, _, _ = load_glb_meshes(robe_glb)
        V = np.vstack([Vb, Vr])
        m = (V[:, 1] >= 1.25) & (V[:, 1] <= 1.60) & (np.abs(V[:, 0]) <= 0.16) & (V[:, 2] > 0.02)
        self.pts = V[m]
        self.y_bins = np.linspace(1.28, 1.59, 32)
        self.x_bins = np.linspace(0.0, 0.12, 12)
        Z = np.full((32, 12), 0.08, dtype=np.float64)
        for iy, y0 in enumerate(self.y_bins):
            for ix, x0 in enumerate(self.x_bins):
                sub = self.pts[(np.abs(self.pts[:, 1] - y0) <= 0.022) &
                               (np.abs(np.abs(self.pts[:, 0]) - x0) <= 0.024)]
                if len(sub):
                    Z[iy, ix] = float(np.percentile(sub[:, 2], 98))
        for _ in range(2):
            Z[1:-1, :] = np.maximum(Z[1:-1, :], 0.25 * Z[:-2, :] + 0.50 * Z[1:-1, :] + 0.25 * Z[2:, :])
        self.Z = Z

    def min_z(self, x: float, y: float, clearance: float = 0.013) -> float:
        ax = min(abs(x), 0.119)
        yc = max(1.28, min(1.59, y))
        fy = (yc - 1.28) / (1.59 - 1.28) * 31.0
        fx = (ax / 0.12) * 11.0
        iy0 = min(30, int(fy)); ty = fy - iy0
        ix0 = min(10, int(fx)); tx = fx - ix0
        z0 = self.Z[iy0, ix0] * (1 - tx) + self.Z[iy0, ix0 + 1] * tx
        z1 = self.Z[iy0 + 1, ix0] * (1 - tx) + self.Z[iy0 + 1, ix0 + 1] * tx
        return float(z0 * (1 - ty) + z1 * ty) + clearance


# ==============================================================================
# 5. MULTI-SHELL + FLOWING DRAPE BEARD BUILDER
# ==============================================================================

class BeardBuilder:
    def __init__(self, bones: list, bidx: dict):
        self.bones = bones
        self.bidx = bidx
        self.pos, self.nrm, self.uv, self.jnt, self.wgt, self.tris = [], [], [], [], [], []
        self.vcount = 0

    def _make_skin(self, P: np.ndarray, allow_chest_blend: bool = False):
        nv = len(P)
        b_head = self.bidx["mixamorig:Head"]
        b_neck = self.bidx["mixamorig:Neck"]
        b_sp2  = self.bidx["mixamorig:Spine2"]
        J = np.zeros((nv, 4), dtype=np.uint8)
        W = np.zeros((nv, 4), dtype=np.float32)
        if not allow_chest_blend:
            J[:, 0] = b_head; W[:, 0] = 1.0
            return J, W
        y = P[:, 1]
        t_chest = (1.0 - smoothstep(1.460, 1.565, y)).astype(np.float32)
        w_sp2  = 0.76 * t_chest
        w_neck = 0.12 * np.sin(t_chest * math.pi)
        w_head = np.maximum(0.0, 1.0 - w_sp2 - w_neck)
        s = w_head + w_neck + w_sp2
        J[:, 0] = b_head; W[:, 0] = w_head / s
        J[:, 1] = b_sp2;  W[:, 1] = w_sp2 / s
        J[:, 2] = b_neck; W[:, 2] = w_neck / s
        return J, W

    def add_conformal_shells(
        self,
        head: HeadSurfaceSampler,
        profile: str,
        shell_uv_rects: list[tuple[float, float, float, float]],
        max_loft: float = 0.0055,
        chin_loft_boost: float = 1.25,
        droop_ratio: float = 0.55,
        base_offset: float = 0.00085,
    ):
        """Build N continuous concentric conformal beard shells strictly ordered inner->outer!
        Every shell hugs the exact lower-face geometry of male_body.glb, tapering smoothly to
        `base_offset` at bare-skin borders (mask=0) and lofting smoothly to `max_loft` + downward
        gravity droop inside the beard core -> ZERO rectangular fish-scale tiles from ANY angle!
        """
        V0, N0, F0 = head.extract_lower_face_mesh(offset=0.0)
        phi0 = np.arctan2(V0[:, 0], np.maximum(V0[:, 2] - head.landmarks.center[2], 0.005))
        u0 = np.clip(0.5 + phi0 / (2.0 * PHI_SPAN), 0.004, 0.996)
        v_loc0 = np.clip((Y_STUB_HI - V0[:, 1]) / (Y_STUB_HI - Y_STUB_LO), 0.0, 1.0)

        # Evaluate smooth analytical beard density at each vertex (drives pruning + smooth loft taper)
        d0 = compute_growth_mask(profile, phi0, V0[:, 1])

        # Prune completely bare triangles (nose/eyes/upper cheeks) keeping 1-ring border around beard
        v_has = d0 > 0.015
        f_keep = v_has[F0[:, 0]] | v_has[F0[:, 1]] | v_has[F0[:, 2]]
        # Keep 1 extra ring of neighbor vertices so outer shell height tapers cleanly to zero!
        if f_keep.any():
            F_sel = F0[f_keep]
            uniq, inv = np.unique(F_sel.ravel(), return_inverse=True)
            V_b = V0[uniq]; N_b = N0[uniq]; u_b = u0[uniq]; v_b = v_loc0[uniq]; d_b = d0[uniq]
            F_b = inv.reshape(-1, 3)
        else:
            V_b, N_b, u_b, v_b, d_b, F_b = V0, N0, u0, v_loc0, d0, F0

        # Smooth height weight: fuller on chin & under-jaw, leaner on upper cheeks & sideburns!
        chin_zone = (1.0 - smoothstep(0.025, 0.062, np.abs(V_b[:, 0]))) * (1.0 - smoothstep(1.612, 1.635, V_b[:, 1]))
        must_zone = (1.0 - smoothstep(0.022, 0.042, np.abs(V_b[:, 0]))) * smoothstep(1.645, 1.653, V_b[:, 1]) * (1.0 - smoothstep(1.660, 1.666, V_b[:, 1]))
        region_scale = 0.78 + (chin_loft_boost - 0.78) * chin_zone + 0.12 * must_zone
        # Smooth ramp from 0 at cheek/lip border -> 1 in beard interior (prevents any hard edge step!)
        loft_mask = np.clip(d_b, 0.0, 1.0) ** 0.75 * region_scale

        n_shells = len(shell_uv_rects)
        for si, (u_min, u_max, v_min, v_max) in enumerate(shell_uv_rects):
            h_frac = si / max(n_shells - 1, 1) if n_shells > 1 else 0.0
            # Extrude smoothly along face normal + downward gravity droop (less droop right above lip!)
            h_norm = base_offset + (max_loft * h_frac) * loft_mask
            droop_damp = 1.0 - 0.72 * must_zone  # keep mustache above pink lips!
            droop_y = -(max_loft * droop_ratio * (h_frac ** 1.15)) * loft_mask * droop_damp

            V_s = V_b + N_b * h_norm[:, None]
            V_s[:, 1] += droop_y
            # Subtle downward tilt in vertex normals on outer shells so light catches beard naturally
            N_s = N_b.copy()
            N_s[:, 1] -= 0.10 * h_frac * loft_mask
            N_s /= np.maximum(np.linalg.norm(N_s, axis=1, keepdims=True), 1e-12)

            u_s = u_min + u_b * (u_max - u_min)
            v_s = v_min + v_b * (v_max - v_min)

            base = self.vcount
            J, W = self._make_skin(V_s, allow_chest_blend=False)
            self.pos.append(V_s.astype(np.float32))
            self.nrm.append(N_s.astype(np.float32))
            self.uv.append(np.column_stack([u_s, v_s]).astype(np.float32))
            self.jnt.append(J)
            self.wgt.append(W)
            self.tris.append((F_b + base).astype(np.uint16))
            self.vcount += len(V_s)

    def add_hair_card(
        self,
        spine: np.ndarray,
        out_dirs: np.ndarray,
        half_widths: np.ndarray,
        col_idx: int,
        card_v_range: tuple[float, float],
        camber: float = 0.0018,
        flip_u: bool = False,
        allow_chest_blend: bool = False,
    ):
        """Smooth cambered feathered Alpha Hair-Card ribbon for long free-hanging drapes ONLY."""
        n_s = len(spine)
        tan = np.zeros_like(spine)
        tan[1:-1] = spine[2:] - spine[:-2]
        tan[0] = spine[1] - spine[0]
        tan[-1] = spine[-1] - spine[-2]
        tan /= np.maximum(np.linalg.norm(tan, axis=1, keepdims=True), 1e-12)

        out = out_dirs / np.maximum(np.linalg.norm(out_dirs, axis=1, keepdims=True), 1e-12)
        side = np.cross(out, tan)
        sn = np.linalg.norm(side, axis=1, keepdims=True)
        bad = sn[:, 0] < 1e-4
        if np.any(bad):
            side[bad] = np.array([1.0, 0.0, 0.0])
            sn = np.linalg.norm(side, axis=1, keepdims=True)
        side /= np.maximum(sn, 1e-12)
        nrm_c = np.cross(tan, side)
        nrm_c /= np.maximum(np.linalg.norm(nrm_c, axis=1, keepdims=True), 1e-12)
        flip_n = (nrm_c * out).sum(axis=1) < 0
        nrm_c[flip_n] = -nrm_c[flip_n]
        side[flip_n] = -side[flip_n]

        P = np.zeros((n_s, 3, 3), dtype=np.float64)
        N = np.zeros((n_s, 3, 3), dtype=np.float64)
        UV = np.zeros((n_s, 3, 2), dtype=np.float64)

        u_pad = 4.0 / 512.0
        u0 = col_idx * 0.25 + u_pad
        u1 = (col_idx + 1) * 0.25 - u_pad
        if flip_u:
            u0, u1 = u1, u0
        v0, v1 = card_v_range

        for i in range(n_s):
            t = i / max(n_s - 1, 1)
            hw = float(half_widths[i])
            cb = camber * math.sin(max(0.05, t) * math.pi * 0.85)
            for j, su in enumerate((-1.0, 0.0, 1.0)):
                off_n = cb if j == 1 else -0.35 * cb
                P[i, j] = spine[i] + side[i] * (su * hw) + nrm_c[i] * off_n
                nj = nrm_c[i] + side[i] * (0.28 * su)
                N[i, j] = nj / max(float(np.linalg.norm(nj)), 1e-12)
                UV[i, j] = [u0 + 0.5 * (su + 1.0) * (u1 - u0), v0 + t * (v1 - v0)]

        base = self.vcount
        P_flat = P.reshape(-1, 3)
        J, W = self._make_skin(P_flat, allow_chest_blend=allow_chest_blend)
        self.pos.append(P_flat.astype(np.float32))
        self.nrm.append(N.reshape(-1, 3).astype(np.float32))
        self.uv.append(UV.reshape(-1, 2).astype(np.float32))
        self.jnt.append(J)
        self.wgt.append(W)

        tris = []
        for i in range(n_s - 1):
            for j in range(2):
                i00 = base + i * 3 + j
                i01 = i00 + 1
                i10 = i00 + 3
                i11 = i10 + 1
                tris.append([i00, i10, i01])
                tris.append([i01, i10, i11])
        self.tris.append(np.array(tris, dtype=np.uint16))
        self.vcount += n_s * 3


# ==============================================================================
# 6. LONG HANGING DRAPE HELPERS (TAM CHÒM, SƠN DƯƠNG, QUAI NÓN CHIN, TRƯỜNG TU)
# ==============================================================================

def _add_flowing_mustache_wings(
    bb: BeardBuilder, head: HeadSurfaceSampler, card_v_range: tuple[float, float],
    x_end: float = 0.044, y_tip: float = 1.592, card_hw: float = 0.0088,
    loft: float = 0.0030, upturn: float = 0.0, n_layers: int = 3,
):
    for sgn in (1.0, -1.0):
        for li in range(n_layers):
            col_idx = [0, 1, 3][min(li, 2)]
            x_start = sgn * (0.0035 + li * 0.0042)
            y_start = Y_LIP_TOP + 0.0065 - li * 0.0014
            xe = x_end * (1.0 - 0.08 * li)
            yt = y_tip + li * 0.0045
            n_s = 10
            spine = np.zeros((n_s, 3), dtype=np.float64)
            outs  = np.zeros((n_s, 3), dtype=np.float64)
            hws   = np.zeros(n_s, dtype=np.float64)
            for m in range(n_s):
                t = m / (n_s - 1)
                x = x_start + sgn * (xe - abs(x_start)) * (t ** 0.88)
                up = upturn * max(0.0, (t - 0.55) / 0.45) ** 1.6
                y = y_start + (yt - y_start) * (t ** 1.65) + 0.0014 * math.sin(t * math.pi) + up
                if abs(x) < 0.019 and t < 0.45:
                    y = max(y, Y_LIP_TOP - 0.0005)
                z_off = 0.0012 + (loft + li * 0.0014) * (t ** 0.85)
                pt, nrm = head.sample_face_xy(x, y, z_offset=z_off, radius=0.007)
                if t > 0.55:
                    pt = pt + nrm * (0.0014 * (t - 0.55))
                spine[m] = pt; outs[m] = nrm
                hws[m] = card_hw * (1.0 - 0.14 * li) * (0.75 + 0.32 * math.sin(t * math.pi * 0.65)) * (1.0 - 0.55 * (t ** 1.5))
            bb.add_hair_card(spine, outs, hws, col_idx=col_idx, card_v_range=card_v_range, camber=0.0014, flip_u=(sgn < 0))


def _add_hanging_chin_drape(
    bb: BeardBuilder, head: HeadSurfaceSampler, chest: FrontChestEnvelope | None,
    card_v_range: tuple[float, float],
    spread_x: float = 0.026, length: float = 0.085, n_cards: int = 6, n_tiers: int = 3,
    card_hw: float = 0.014, loft_base: float = 0.0042, converge: float = 0.55,
    allow_chest_blend: bool = False,
):
    for tier in range(n_tiers):
        col_idx = 0 if tier == 0 else (1 if tier == 1 else 3)
        cnt = n_cards if tier == 0 else max(3, n_cards - (1 if tier == 2 else 0))
        sus = np.linspace(-1.0, 1.0, cnt) if cnt > 1 else np.array([0.0])
        for ci, su in enumerate(sus):
            x0 = su * spread_x * (1.0 - 0.12 * tier)
            # Rooted smoothly high inside the multi-shell chin so transition is 100% invisible!
            y0 = (Y_LIP_BOT - 0.0055) - 0.0070 * (su * su) - 0.0020 * tier
            len_i = length * (1.0 - 0.24 * (su * su)) * (0.94 + 0.08 * tier)
            n_s = 14 if length > 0.12 else 9
            spine = np.zeros((n_s, 3), dtype=np.float64)
            outs  = np.zeros((n_s, 3), dtype=np.float64)
            hws   = np.zeros(n_s, dtype=np.float64)
            p0, _ = head.sample_face_xy(x0, y0, z_offset=0.0015 + tier * 0.0012, radius=0.0065)
            chin_z = float(p0[2])
            for m in range(n_s):
                t = m / (n_s - 1)
                wave_x = 0.0020 * math.sin(t * 4.5 + ci * 1.1 + tier) * t if length > 0.08 else 0.0
                x = x0 * (1.0 - converge * (t ** 1.15)) + wave_x
                y = y0 - len_i * t
                if y >= Y_CHIN_TIP - 0.005:
                    z_off = 0.0015 + (loft_base + tier * 0.0022) * (t ** 0.75)
                    pt, nrm = head.sample_face_xy(x, y, z_offset=z_off, radius=0.007)
                    spine[m] = pt; outs[m] = nrm
                else:
                    dy_below = (Y_CHIN_TIP - 0.005) - y
                    z_nat = chin_z + (loft_base + tier * 0.0030) - 0.008 * (su * su) + 0.007 * math.sin(t * math.pi)
                    if chest is not None:
                        z_nat = max(z_nat, chest.min_z(x, y, clearance=0.013 + tier * 0.0042))
                    else:
                        z_nat = max(z_nat, chin_z - 0.003 - 0.08 * dy_below + tier * 0.0022)
                    spine[m] = [x, y, z_nat]
                    nv = np.array([0.45 * su, 0.05, 0.90], dtype=np.float64)
                    outs[m] = nv / np.linalg.norm(nv)
                w_prof = (0.78 + 0.30 * math.sin(t * math.pi * 0.65)) * (1.0 - (0.38 + 0.12 * tier) * (t ** 1.5))
                hws[m] = card_hw * (1.05 - 0.10 * tier) * w_prof

            for _ in range(2):
                spine[1:-1, 2] = 0.25 * spine[:-2, 2] + 0.50 * spine[1:-1, 2] + 0.25 * spine[2:, 2]
            if chest is not None:
                for m in range(n_s):
                    if spine[m, 1] < Y_CHIN_TIP - 0.005:
                        spine[m, 2] = max(spine[m, 2], chest.min_z(spine[m, 0], spine[m, 1], clearance=0.012 + tier * 0.0042))
            bb.add_hair_card(
                spine, outs, hws, col_idx=col_idx, card_v_range=card_v_range,
                camber=0.0020 + 0.0004 * tier, flip_u=(ci % 2 == 1),
                allow_chest_blend=allow_chest_blend,
            )


# ==============================================================================
# 7. ATLAS PACKING & STYLE DISPATCH (ALL 7 WUXIA BEARDS)
# ==============================================================================

def build_and_pack_style(
    style_id: str,
    head: HeadSurfaceSampler,
    chest: FrontChestEnvelope,
    bones: list,
    bidx: dict,
    strand_strip: tuple[np.ndarray, np.ndarray],
) -> tuple[BeardBuilder, bytes, np.ndarray]:
    """Pack a style's coherent multi-shell layers (+ optional flowing strand strip for long beards)
    into ONE single crisp RGBA atlas & build its geometry strictly inner->outer.
    """
    bb = BeardBuilder(bones, bidx)

    # Pure Multi-Shell Styles (ZERO hanging cards -> full 512x512 dedicated to 4 crisp 256x256/512x128 shells!):
    if style_id == "rau_lang_tu":
        # 2-shell ultra-clean 3-day stubble (512x256 per shell inside 512x512!)
        lums, alps, _ = paint_coherent_shell_layers("lang_tu", n_shells=2, tile_h=250, tile_w=512,
                                                    n_strands=32000, base_max_alpha=0.78, stroke_len=(2.2, 4.5))
        atlas_l = np.zeros((512, 512), dtype=np.float32)
        atlas_a = np.zeros((512, 512), dtype=np.float32)
        atlas_l[0:250, :] = lums[0]; atlas_a[0:250, :] = alps[0]
        atlas_l[262:512, :] = lums[1]; atlas_a[262:512, :] = alps[1]
        rects = [(0.004, 0.996, 2/512, 248/512), (0.004, 0.996, 264/512, 510/512)]
        bb.add_conformal_shells(head, "lang_tu", rects, max_loft=0.0012, chin_loft_boost=1.05, droop_ratio=0.25)

    elif style_id == "rau_quai_non_ngan":
        # 5-shell plush close-cropped short full beard (1024x512 atlas -> 4 crisp 512x256 quadrants:
        # Shells 0,1,2,3 + Shell 4 reusing Shell 3 tips offset slightly higher for silky outer fuzz!)
        # Wait: 4 unique high-res 512x256 shell textures + 5th tip shell = sub-millimeter individual hairs, ZERO scales!
        lums, alps, _ = paint_coherent_shell_layers("quai_non_ngan", n_shells=4, tile_h=248, tile_w=504,
                                                    n_strands=46000, base_max_alpha=0.95, stroke_len=(3.0, 6.2))
        atlas_l = np.zeros((512, 1024), dtype=np.float32)
        atlas_a = np.zeros((512, 1024), dtype=np.float32)
        slots = [(0, 0), (512, 0), (0, 256), (512, 256)]
        rects4 = []
        for idx, (ox, oy) in enumerate(slots):
            atlas_l[oy+4:oy+252, ox+4:ox+508] = lums[idx]
            atlas_a[oy+4:oy+252, ox+4:ox+508] = alps[idx]
            rects4.append(((ox+6)/1024, (ox+506)/1024, (oy+6)/512, (oy+250)/512))
        # 5 shells (inner->outer): 0, 1, 2, 3, 3 (extra subtle tip halo at +5.2 mm)
        rects5 = [rects4[0], rects4[1], rects4[2], rects4[3], rects4[3]]
        bb.add_conformal_shells(head, "quai_non_ngan", rects5, max_loft=0.0052, chin_loft_boost=1.22, droop_ratio=0.58)

    elif style_id == "rau_kiem_khach":
        # 4-shell sleek sculpted mustache & contoured chin beard (ZERO scaly lip patches, clean bare cheeks!)
        lums, alps, _ = paint_coherent_shell_layers("kiem_khach", n_shells=4, tile_h=248, tile_w=504,
                                                    n_strands=36000, base_max_alpha=0.95, stroke_len=(3.2, 6.8))
        atlas_l = np.zeros((512, 1024), dtype=np.float32)
        atlas_a = np.zeros((512, 1024), dtype=np.float32)
        slots = [(0, 0), (512, 0), (0, 256), (512, 256)]
        rects = []
        for idx, (ox, oy) in enumerate(slots):
            atlas_l[oy+4:oy+252, ox+4:ox+508] = lums[idx]
            atlas_a[oy+4:oy+252, ox+4:ox+508] = alps[idx]
            rects.append(((ox+6)/1024, (ox+506)/1024, (oy+6)/512, (oy+250)/512))
        bb.add_conformal_shells(head, "kiem_khach", rects, max_loft=0.0058, chin_loft_boost=1.35, droop_ratio=0.65)

    else:
        # Hybrid Styles (3-shell continuous conformal face/jaw/lip base on top half + long flowing drapes on bottom half!)
        # Atlas 1024x512? No — 512x512? Let's use 1024x512:
        #   Top row (y=[0..255]): Shell 0 (x=[0..511]) + Shell 1 (x=[512..1023])
        #   Bottom row (y=[256..511]): Shell 2 (x=[0..511]) + 4 Flowing Hair-Card Columns (x=[512..1023], shifted U=[0.5..1.0])
        # Wait: even cleaner -> 512x1024 (vertical stack of 4 crisp 512x256 bands):
        #   Band 0 (y=0..248):   Shell 0 (deep root AO)
        #   Band 1 (y=256..504): Shell 1 (mid volume)
        #   Band 2 (y=512..760): Shell 2 (outer wispy fuzz)
        #   Band 3 (y=768..1020): 4 Flowing MakeHuman Hair-Card Columns (U=[0..1], V=[770/1024..1020/1024])!
        prof_map = {
            "rau_quai_non":  "quai_non",
            "rau_tam_chom":  "tam_chom",
            "rau_son_duong": "son_duong",
            "rau_tien_ong":  "tien_ong",
        }
        prof = prof_map[style_id]
        n_str = 44000 if prof in ("quai_non", "tien_ong") else 32000
        lums, alps, _ = paint_coherent_shell_layers(prof, n_shells=3, tile_h=248, tile_w=512,
                                                    n_strands=n_str, base_max_alpha=0.95, stroke_len=(3.2, 7.0))
        atlas_l = np.zeros((1024, 512), dtype=np.float32)
        atlas_a = np.zeros((1024, 512), dtype=np.float32)
        rects = []
        for idx in range(3):
            oy = idx * 256
            atlas_l[oy+4:oy+252, :] = lums[idx]
            atlas_a[oy+4:oy+252, :] = alps[idx]
            rects.append((0.004, 0.996, (oy+6)/1024, (oy+250)/1024))
        # Band 3: 4 flowing strand cards
        s_l, s_a = strand_strip
        atlas_l[768:1024, :] = s_l
        atlas_a[768:1024, :] = s_a
        card_v = (770.0 / 1024.0, 1021.0 / 1024.0)

        if style_id == "rau_quai_non":
            # Thick 4-shell rugged full jaw/cheek/mustache beard (ZERO cheek fish-scales!) + lush lower chin drape
            rects4 = [rects[0], rects[1], rects[2], rects[2]]
            bb.add_conformal_shells(head, prof, rects4, max_loft=0.0082, chin_loft_boost=1.32, droop_ratio=0.68)
            _add_hanging_chin_drape(
                bb, head, chest, card_v, spread_x=0.034, length=0.048, n_cards=7, n_tiers=2,
                card_hw=0.0155, loft_base=0.0052, converge=0.32,
            )
        elif style_id == "rau_tam_chom":
            bb.add_conformal_shells(head, prof, rects, max_loft=0.0038, chin_loft_boost=1.25, droop_ratio=0.55)
            _add_flowing_mustache_wings(
                bb, head, card_v, x_end=0.043, y_tip=1.590, card_hw=0.0086, loft=0.0028, n_layers=3,
            )
            _add_hanging_chin_drape(
                bb, head, chest, card_v, spread_x=0.021, length=0.092, n_cards=6, n_tiers=3,
                card_hw=0.0145, loft_base=0.0042, converge=0.62,
            )
        elif style_id == "rau_son_duong":
            bb.add_conformal_shells(head, prof, rects, max_loft=0.0036, chin_loft_boost=1.25, droop_ratio=0.50)
            _add_flowing_mustache_wings(
                bb, head, card_v, x_end=0.042, y_tip=1.644, card_hw=0.0076, loft=0.0028, upturn=0.0090, n_layers=2,
            )
            _add_hanging_chin_drape(
                bb, head, None, card_v, spread_x=0.018, length=0.064, n_cards=6, n_tiers=2,
                card_hw=0.0125, loft_base=0.0038, converge=0.78,
            )
        elif style_id == "rau_tien_ong":
            # Thick 4-shell elder cheek/jaw/mustache base (ZERO cheek scales!) + grand cascading chest drape!
            rects4 = [rects[0], rects[1], rects[2], rects[2]]
            bb.add_conformal_shells(head, prof, rects4, max_loft=0.0068, chin_loft_boost=1.25, droop_ratio=0.62)
            _add_flowing_mustache_wings(
                bb, head, card_v, x_end=0.049, y_tip=1.552, card_hw=0.0110, loft=0.0036, n_layers=3,
            )
            _add_hanging_chin_drape(
                bb, head, chest, card_v, spread_x=0.036, length=0.255, n_cards=7, n_tiers=3,
                card_hw=0.0205, loft_base=0.0060, converge=0.44, allow_chest_blend=True,
            )

    png_bytes, rgba = encode_ink_atlas(atlas_l, atlas_a)
    return bb, png_bytes, rgba


# ==============================================================================
# 8. SINGLE-PRIMITIVE GLB 2.0 EXPORTER (JOINTS_0=uint8, COLOR_0=white uint8)
# ==============================================================================

def export_beard_glb(out_path: Path, bb: BeardBuilder, png_bytes: bytes):
    pos  = np.vstack(bb.pos).astype(np.float32)
    nrm  = np.vstack(bb.nrm).astype(np.float32)
    uv   = np.vstack(bb.uv).astype(np.float32)
    jnt  = np.vstack(bb.jnt).astype(np.uint8)
    wgt  = np.vstack(bb.wgt).astype(np.float32)
    tris = np.vstack(bb.tris).astype(np.uint16)
    col  = np.full((len(pos), 4), 255, dtype=np.uint8)

    ibms = np.zeros((len(bb.bones), 16), dtype=np.float32)
    for bi, b in enumerate(bb.bones):
        ibms[bi] = np.linalg.inv(b["world"]).T.reshape(-1).astype(np.float32)

    buf = bytearray()
    bvs, accs = [], []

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
        a = {"bufferView": bvi, "componentType": comp_type, "count": int(len(arr)), "type": acc_type}
        if norm:
            a["normalized"] = True
        if minmax:
            a["min"] = [float(x) for x in arr.min(axis=0)]
            a["max"] = [float(x) for x in arr.max(axis=0)]
        accs.append(a)
        return len(accs) - 1

    acc_pos = add_acc(pos,                 5126, "VEC3", target=34962, minmax=True)
    acc_nrm = add_acc(nrm,                 5126, "VEC3", target=34962)
    acc_uv  = add_acc(uv,                  5126, "VEC2", target=34962)
    acc_col = add_acc(col,                 5121, "VEC4", target=34962, norm=True)
    acc_jnt = add_acc(jnt,                 5121, "VEC4", target=34962)
    acc_wgt = add_acc(wgt,                 5126, "VEC4", target=34962)
    acc_idx = add_acc(tris.reshape(-1),    5123, "SCALAR", target=34963)
    acc_ibm = add_acc(ibms,                5126, "MAT4")
    bv_img  = add_bv(png_bytes)

    nodes = [{"name": "Armature", "children": [1, len(bb.bones) + 1]}]
    for bi, b in enumerate(bb.bones):
        nd = {"name": b["name"], "translation": b["tr"], "rotation": b["rot"]}
        ch = [cj + 1 for cj, cb in enumerate(bb.bones) if cb["parent"] == bi]
        if ch:
            nd["children"] = ch
        nodes.append(nd)
    nodes.append({"name": out_path.stem, "mesh": 0, "skin": 0})

    gltf = {
        "asset": {"version": "2.0", "generator": "generate_alpha_beards.py (Multi-Shell 3D)"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": nodes,
        "skins": [{"inverseBindMatrices": acc_ibm, "joints": list(range(1, len(bb.bones) + 1)), "skeleton": 1}],
        "images": [{"bufferView": bv_img, "mimeType": "image/png"}],
        "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071}],
        "textures": [{"sampler": 0, "source": 0}],
        "materials": [{
            "name": "MAT_Wuxia_Ink_Hair",
            "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0},
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "metallicFactor": 0.0,
                "roughnessFactor": 0.88,
            },
            "alphaMode": "BLEND",
            "doubleSided": True,
        }],
        "meshes": [{
            "name": out_path.stem,
            "primitives": [{
                "attributes": {
                    "POSITION": acc_pos, "NORMAL": acc_nrm, "TEXCOORD_0": acc_uv,
                    "COLOR_0": acc_col, "JOINTS_0": acc_jnt, "WEIGHTS_0": acc_wgt,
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
    header  = struct.pack("<III", 0x46546C67, 2, total_len)
    j_chunk = struct.pack("<II", len(j_bytes), 0x4E4F534A) + j_bytes
    b_chunk = struct.pack("<II", len(buf), 0x004E4942) + bytes(buf)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(header + j_chunk + b_chunk)
    return len(pos), len(tris), pos


def main():
    ap = argparse.ArgumentParser(description="Generate Multi-Shell 3D Wuxia beard GLBs.")
    ap.add_argument("--only", nargs="*", default=None, help="Optional subset of beard IDs.")
    args = ap.parse_args()

    assert MALE_BODY.exists(), f"Missing {MALE_BODY}"
    assert ROBE_GLB.exists(), f"Missing {ROBE_GLB}"

    head  = HeadSurfaceSampler(MALE_BODY)
    chest = FrontChestEnvelope(MALE_BODY, ROBE_GLB)
    bones, bidx = build_skeleton(head.landmarks, include_hair_springs=False)
    strand_strip = build_flowing_strand_strip(out_h=256, out_w=512)

    all_styles = [
        "rau_lang_tu",
        "rau_kiem_khach",
        "rau_tam_chom",
        "rau_quai_non_ngan",
        "rau_quai_non",
        "rau_son_duong",
        "rau_tien_ong",
    ]
    styles = [s for s in all_styles if not args.only or s in args.only]
    assert styles, f"No matching styles in {args.only}"

    for sid in styles:
        bb, png_bytes, rgba = build_and_pack_style(sid, head, chest, bones, bidx, strand_strip)
        out_path = OUT_DIR / f"{sid}.glb"
        nv, nt, pos = export_beard_glb(out_path, bb, png_bytes)
        kb = out_path.stat().st_size / 1024.0
        print(
            f"[OK] {sid:18s} | {nv:4d}v {nt:4d}t | tex {rgba.shape[1]}x{rgba.shape[0]} "
            f"PNG {len(png_bytes)/1024:5.1f}KB | GLB {kb:5.1f}KB | Y=[{pos[:,1].min():.3f}..{pos[:,1].max():.3f}]"
        )


if __name__ == "__main__":
    main()

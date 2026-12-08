#!/usr/bin/env python3
"""Generate seamless 256x1024 OPAQUE-layout surface sheets for Volume Trail.

All five sheets obey assets/TEXTURE_PACKING.md (OPAQUE layout, TILE both axes):
    R = G = B = neutral luminance (internal relief / shading / filament structure)
    A         = true coverage (organic wisps with true zero-alpha pockets)

Upgraded from low-frequency plane-wave sums to periodic domain-warped FBM +
curl-advected billow/filament synthesis so swept volume tubes carry crisp
multi-scale gas folds, flame licks, braided energy strands, and sumi-e ink
dry-brush streaks without seams on either axis.
"""

from __future__ import annotations

import math
import struct
import zlib
from pathlib import Path

import numpy as np

SIZE_U = 256
SIZE_V = 1024
ROOT = Path(__file__).resolve().parents[1]
OUT_DIR = ROOT / "assets" / "textures"


def write_png_rgba(path: Path, rgba_u8: np.ndarray) -> None:
    h, w, _ = rgba_u8.shape
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw.extend(rgba_u8[y].tobytes())

    def chunk(tag: bytes, data: bytes) -> bytes:
        return (
            struct.pack(">I", len(data))
            + tag
            + data
            + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
        )

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", ihdr)
        + chunk(b"IDAT", zlib.compress(bytes(raw), 9))
        + chunk(b"IEND", b"")
    )


def quintic(t: np.ndarray) -> np.ndarray:
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0)


def periodic_value_noise(
    u: np.ndarray, v: np.ndarray, pu: int, pv: int, rng: np.random.Generator
) -> np.ndarray:
    """Strictly periodic 2D quintic value noise with integer periods (pu, pv)."""
    lat = rng.random((pv, pu), dtype=np.float64)
    x = (u % 1.0) * pu
    y = (v % 1.0) * pv
    x0 = np.floor(x).astype(np.int32) % pu
    y0 = np.floor(y).astype(np.int32) % pv
    x1 = (x0 + 1) % pu
    y1 = (y0 + 1) % pv
    fx = quintic(x - np.floor(x))
    fy = quintic(y - np.floor(y))
    a = lat[y0, x0] + (lat[y0, x1] - lat[y0, x0]) * fx
    b = lat[y1, x0] + (lat[y1, x1] - lat[y1, x0]) * fx
    return a + (b - a) * fy


def periodic_fbm(
    u: np.ndarray,
    v: np.ndarray,
    base_u: int,
    base_v: int,
    octaves: int,
    gain: float,
    rng: np.random.Generator,
    ridged: bool = False,
) -> np.ndarray:
    total = np.zeros_like(u, dtype=np.float64)
    amp = 1.0
    norm = 0.0
    pu, pv = base_u, base_v
    for _ in range(octaves):
        n = periodic_value_noise(u, v, pu, pv, rng)
        if ridged:
            n = 1.0 - np.abs(2.0 * n - 1.0)
            n = n * n
        total += amp * n
        norm += amp
        amp *= gain
        pu *= 2
        pv *= 2
    return total / max(norm, 1e-9)


def curl_warp_uv(
    u: np.ndarray,
    v: np.ndarray,
    base_u: int,
    base_v: int,
    octaves: int,
    amp_u: float,
    amp_v: float,
    rng: np.random.Generator,
) -> tuple[np.ndarray, np.ndarray]:
    """Divergence-free periodic curl-like domain warp (finite diff of potential)."""
    psi = periodic_fbm(u, v, base_u, base_v, octaves, 0.52, rng)
    # Periodic central differences via np.roll (exact on wrapped grid)
    dpsi_du = (np.roll(psi, -1, axis=1) - np.roll(psi, 1, axis=1)) * (SIZE_U * 0.5)
    dpsi_dv = (np.roll(psi, -1, axis=0) - np.roll(psi, 1, axis=0)) * (SIZE_V * 0.5)
    # Normalize gradient scale so amp_u/amp_v are direct UV excursions
    scale_u = float(np.percentile(np.abs(dpsi_dv), 95)) + 1e-6
    scale_v = float(np.percentile(np.abs(dpsi_du), 95)) + 1e-6
    wu = (u + (dpsi_dv / scale_u) * amp_u) % 1.0
    wv = (v - (dpsi_du / scale_v) * amp_v) % 1.0
    return wu, wv


def smoothstep(e0: float, e1: float, x: np.ndarray) -> np.ndarray:
    k = np.clip((x - e0) / max(e1 - e0, 1e-9), 0.0, 1.0)
    return k * k * (3.0 - 2.0 * k)


def normalize01(arr: np.ndarray, lo_pct: float = 1.0, hi_pct: float = 99.0) -> np.ndarray:
    lo = float(np.percentile(arr, lo_pct))
    hi = float(np.percentile(arr, hi_pct))
    return np.clip((arr - lo) / max(hi - lo, 1e-6), 0.0, 1.0)


def make_grid() -> tuple[np.ndarray, np.ndarray]:
    u = np.linspace(0.0, 1.0, SIZE_U, endpoint=False)[None, :]
    v = np.linspace(0.0, 1.0, SIZE_V, endpoint=False)[:, None]
    return np.broadcast_to(u, (SIZE_V, SIZE_U)).copy(), np.broadcast_to(v, (SIZE_V, SIZE_U)).copy()


def build_smoke(u: np.ndarray, v: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Multi-scale curl-warped billowing smoke with rich internal shadow folds."""
    rng = np.random.default_rng(20261207)
    wu, wv = curl_warp_uv(u, v, 3, 4, 3, amp_u=0.14, amp_v=0.055, rng=rng)
    wu2, wv2 = curl_warp_uv(wu, wv, 6, 8, 2, amp_u=0.06, amp_v=0.025, rng=rng)

    macro = periodic_fbm(wu, wv, 3, 4, 4, 0.56, rng)
    billow = periodic_fbm(wu2, wv2, 4, 6, 4, 0.55, rng, ridged=True)
    fine = periodic_fbm(wu2, wv2, 8, 12, 3, 0.50, rng)

    # Rich internal luminance relief (reads as sculpted clouds under calcLitVolume)
    lum_raw = normalize01(0.50 * macro + 0.32 * billow + 0.18 * fine, 1.0, 99.0)
    lum = 0.22 + 0.78 * np.power(lum_raw, 0.90)

    # Coverage with genuine soft zero-alpha pockets (~58% mean for dual-sheet MUL)
    cov_raw = normalize01(0.62 * macro + 0.23 * billow + 0.15 * fine, 2.0, 98.5)
    alpha = smoothstep(0.18, 0.72, cov_raw)
    return lum, alpha


def build_fire(u: np.ndarray, v: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Elongated licking flame tongues with ragged curl-torn edges and hot pockets."""
    rng = np.random.default_rng(20261208)
    # Tight horizontal warp creates sharp ascending flame licks
    wu, wv = curl_warp_uv(u, v, 4, 3, 3, amp_u=0.11, amp_v=0.065, rng=rng)
    wu2, wv2 = curl_warp_uv(wu, wv, 8, 6, 2, amp_u=0.05, amp_v=0.03, rng=rng)

    tongues = periodic_fbm(wu, wv, 5, 3, 4, 0.58, rng)
    licks = periodic_fbm(wu2, wv2, 8, 5, 4, 0.54, rng, ridged=True)
    sparks = periodic_fbm(wu2, wv2, 16, 12, 2, 0.50, rng)

    # High-contrast flame core luminance (hot ridges inside tongues)
    lum_raw = normalize01(0.45 * tongues + 0.42 * licks + 0.13 * sparks, 2.0, 99.0)
    lum = 0.16 + 0.84 * np.power(lum_raw, 1.15)

    # Crisp torn flame silhouette with open gaps (~54% mean coverage)
    cov_raw = normalize01(0.58 * tongues + 0.30 * licks + 0.12 * sparks, 3.0, 98.0)
    alpha = smoothstep(0.24, 0.70, cov_raw)
    return lum, alpha


def build_steam(u: np.ndarray, v: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Long, feathery translucent vapor ribbons with gentle contrast."""
    rng = np.random.default_rng(20261209)
    wu, wv = curl_warp_uv(u, v, 2, 3, 3, amp_u=0.16, amp_v=0.05, rng=rng)

    veil = periodic_fbm(wu, wv, 3, 3, 4, 0.52, rng)
    wisps = periodic_fbm(wu, wv, 5, 4, 3, 0.48, rng, ridged=True)

    lum_raw = normalize01(0.70 * veil + 0.30 * wisps, 1.0, 99.0)
    lum = 0.36 + 0.64 * np.power(lum_raw, 0.85)

    cov_raw = normalize01(0.68 * veil + 0.32 * wisps, 2.0, 98.5)
    alpha = smoothstep(0.14, 0.78, cov_raw)
    return lum, alpha


def build_energy(u: np.ndarray, v: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Silky, broad braided qi/energy ribbons with smooth luminous continuity."""
    rng = np.random.default_rng(20261210)
    wu, wv = curl_warp_uv(u, v, 2, 2, 2, amp_u=0.032, amp_v=0.014, rng=rng)

    # Broad smooth ionized base glow (low-frequency, zero marbled creases)
    veil = periodic_fbm(wu, wv, 3, 2, 3, 0.48, rng)
    strands = np.zeros_like(u, dtype=np.float64)

    # 6 broad silky qi ribbons + 4 soft secondary accent streams
    for i in range(10):
        is_primary = i < 6
        u0 = (i / 6.0 + rng.uniform(-0.06, 0.06)) % 1.0 if is_primary else rng.random()
        cyc1 = int(rng.integers(1, 3))
        cyc2 = int(rng.integers(2, 4))
        amp1 = rng.uniform(0.06, 0.13)
        amp2 = rng.uniform(0.015, 0.035)
        ph1 = rng.uniform(0.0, math.tau)
        ph2 = rng.uniform(0.0, math.tau)
        width = rng.uniform(0.085, 0.145) if is_primary else rng.uniform(0.045, 0.075)
        weight = rng.uniform(0.75, 1.0) if is_primary else rng.uniform(0.45, 0.70)

        center = (
            u0
            + amp1 * np.sin(math.tau * cyc1 * wv + ph1)
            + amp2 * np.sin(math.tau * cyc2 * wv + ph2)
        ) % 1.0
        du = np.abs(wu - center)
        du = np.minimum(du, 1.0 - du)
        mod_cyc = int(rng.integers(1, 4))
        mod_ph = rng.uniform(0.0, math.tau)
        v_mod = 0.62 + 0.38 * np.sin(math.tau * mod_cyc * wv + mod_ph)
        strands += weight * v_mod * np.exp(-((du / width) ** 2))

    strand_norm = normalize01(strands, 2.0, 99.0)
    veil_norm = normalize01(veil, 2.0, 98.0)

    lum = np.clip(0.32 + 0.68 * np.power(np.clip(0.72 * strand_norm + 0.34 * veil_norm, 0.0, 1.0), 0.85), 0.0, 1.0)
    alpha = np.clip(smoothstep(0.10, 0.72, 0.70 * strand_norm + 0.42 * veil_norm), 0.0, 1.0)
    return lum, alpha


def build_ink(u: np.ndarray, v: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Soft, painterly sumi-e ink-wash plumes (broad flowing strokes, zero marbling)."""
    rng = np.random.default_rng(20261211)
    # Single very gentle low-freq drift — keeps ink clouds soft & organic like water diffusion
    wu, wv = curl_warp_uv(u, v, 2, 2, 2, amp_u=0.055, amp_v=0.022, rng=rng)

    cloud = periodic_fbm(wu, wv, 3, 2, 3, 0.50, rng)
    wisp = periodic_fbm(wu, wv, 4, 4, 3, 0.46, rng)

    # Broad calligraphic brush sweeps elongated along V
    brush = np.zeros_like(u, dtype=np.float64)
    for i in range(5):
        u0 = (i / 5.0 + rng.uniform(-0.07, 0.07)) % 1.0
        cyc = int(rng.integers(1, 3))
        ph = rng.uniform(0.0, math.tau)
        center = (u0 + rng.uniform(0.06, 0.14) * np.sin(math.tau * cyc * wv + ph)) % 1.0
        du = np.abs(wu - center)
        du = np.minimum(du, 1.0 - du)
        width = rng.uniform(0.09, 0.17)
        v_env = 0.55 + 0.45 * np.sin(math.tau * int(rng.integers(1, 4)) * wv + rng.uniform(0.0, math.tau))
        brush += v_env * np.exp(-((du / width) ** 2))
    brush_norm = normalize01(brush, 2.0, 99.0)

    lum_raw = normalize01(0.45 * cloud + 0.25 * wisp + 0.35 * brush_norm, 2.0, 98.5)
    lum = 0.24 + 0.76 * np.power(lum_raw, 0.92)

    cov_raw = normalize01(0.48 * cloud + 0.22 * wisp + 0.36 * brush_norm, 2.0, 98.0)
    alpha = smoothstep(0.08, 0.56, cov_raw)
    return lum, alpha


def measure_seam(rgba_u8: np.ndarray) -> tuple[float, float]:
    arr = rgba_u8.astype(np.float64)
    wrap_u = float(np.mean(np.abs(arr[:, -1, :] - arr[:, 0, :])))
    int_u = float(np.mean(np.abs(arr[:, 1:, :] - arr[:, :-1, :])))
    wrap_v = float(np.mean(np.abs(arr[-1, :, :] - arr[0, :, :])))
    int_v = float(np.mean(np.abs(arr[1:, :, :] - arr[:-1, :, :])))
    return wrap_u / max(int_u, 1e-6), wrap_v / max(int_v, 1e-6)


def main() -> None:
    import sys

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    u, v = make_grid()

    all_jobs = [
        ("smoke", "curl-warped billowing smoke", build_smoke),
        ("fire", "elongated curl-torn flame tongues", build_fire),
        ("steam", "feathery elongated vapor veil", build_steam),
        ("energy", "silky braided qi ribbons", build_energy),
        ("ink", "soft painterly sumi-e ink wash", build_ink),
    ]
    # Default to energy + ink so proven smoke/fire/steam sheets are preserved unless --all is given.
    if "--all" in sys.argv[1:]:
        jobs = all_jobs
    elif "--only" in sys.argv[1:]:
        idx = sys.argv.index("--only")
        wanted = set(sys.argv[idx + 1].split(",")) if idx + 1 < len(sys.argv) else {"energy", "ink"}
        jobs = [j for j in all_jobs if j[0] in wanted]
    else:
        jobs = [j for j in all_jobs if j[0] in ("energy", "ink")]

    print(f"volume surface sheets ({SIZE_U}x{SIZE_V}, OPAQUE layout, TILE both axes):")
    for name, note, fn in jobs:
        lum, alpha = fn(u, v)
        rgb_u8 = np.clip(np.rint(lum * 255.0), 0, 255).astype(np.uint8)
        a_u8 = np.clip(np.rint(alpha * 255.0), 0, 255).astype(np.uint8)
        rgba = np.stack([rgb_u8, rgb_u8, rgb_u8, a_u8], axis=-1)

        out = OUT_DIR / f"volume_surface_{name}.png"
        write_png_rgba(out, rgba)
        ru, rv = measure_seam(rgba)
        mean_a = float(np.mean(alpha)) * 100.0
        zero_a = float(np.mean(a_u8 < 30)) * 100.0
        verdict = "seamless" if (ru < 1.6 and rv < 1.6) else "SEAM!"
        print(
            f"  {out.name:28s} {note:38s} "
            f"A={mean_a:4.1f}% (<30:{zero_a:4.1f}%) "
            f"seam u={ru:.2f} v={rv:.2f} -> {verdict}"
        )


if __name__ == "__main__":
    main()

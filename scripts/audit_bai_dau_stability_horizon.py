#!/usr/bin/env python3
"""Quantitative anti-flickering & long-distance horizon continuity audit for Bãi Dâu (LAM_KINH).

Metrics:
  1. Temporal Shimmer / Flicker (micro-pan & stationary multi-frame sequences):
     - flicker_mean: mean |Y_t - 0.5*(Y_{t-1} + Y_{t+1})| across interior frames (0..255)
     - flicker_p95:  95th percentile flicker energy
     - firefly_pct:  % pixels with alternating flicker > 18/255
     - sharpness_dY: mean spatial adjacent |dY| (ensures anti-flicker does NOT blur textures)
  2. Horizon Continuity & Long-Range Depth Layering:
     - horizon_seam_rgb: max/mean RGB jump across detected sky-terrain boundary columns
     - sky_match_delta:  mean RGB difference between top mountain band & immediate sky above it
     - depth_layers_std: luminance/chroma separation across near / mid / far terrain bands
"""
import argparse
import json
import os
import subprocess
import sys
from pathlib import Path
from PIL import Image
import numpy as np


def load_rgb(path: Path) -> np.ndarray:
    return np.asarray(Image.open(path).convert("RGB"), dtype=np.float64)


def to_luma(rgb: np.ndarray) -> np.ndarray:
    return 0.2126 * rgb[:, :, 0] + 0.7152 * rgb[:, :, 1] + 0.0722 * rgb[:, :, 2]


def measure_shimmer_sequence(frame_paths: list[Path], roi=None) -> dict:
    frames = [to_luma(load_rgb(p)) for p in frame_paths]
    if len(frames) < 3:
        raise ValueError("Need at least 3 frames to compute temporal flicker energy")
    if roi is not None:
        x0, y0, x1, y1 = roi
        frames = [f[y0:y1, x0:x1] for f in frames]

    flickers = []
    diffs = []
    for t in range(1, len(frames) - 1):
        # 2nd-order temporal difference isolates frame-to-frame oscillation / shimmering
        # while cancelling smooth linear camera pan translation to first order.
        osc = np.abs(frames[t] - 0.5 * (frames[t - 1] + frames[t + 1]))
        flickers.append(osc)
        diffs.append(np.abs(frames[t] - frames[t - 1]))

    stack = np.stack(flickers, axis=0)
    dstack = np.stack(diffs, axis=0)
    mid = frames[len(frames) // 2]
    dx = np.abs(mid[:, 1:] - mid[:, :-1])
    dy = np.abs(mid[1:, :] - mid[:-1, :])
    sharpness = float((dx.sum() + dy.sum()) / (dx.size + dy.size))

    return {
        "frames": len(frames),
        "flicker_mean": round(float(stack.mean()), 3),
        "flicker_p95": round(float(np.percentile(stack, 95)), 3),
        "flicker_p99": round(float(np.percentile(stack, 99)), 3),
        "firefly_pct": round(100.0 * float((stack > 18.0).mean()), 4),
        "frame_diff_mean": round(float(dstack.mean()), 3),
        "sharpness_dY": round(sharpness, 3),
    }


def measure_horizon(path: Path) -> dict:
    rgb = load_rgb(path)
    h, w, _ = rgb.shape
    y = to_luma(rgb)
    # Scan vertical columns in upper 62% of frame to locate the sky->terrain horizon line.
    # For each column, sky sits at top (brighter / smoother); horizon is the first downward
    # vertical gradient drop or chromatic break separating sky from mountain/ground.
    top_limit = int(h * 0.08)
    bot_limit = int(h * 0.65)
    col_step = max(1, w // 160)
    seam_jumps = []
    sky_vs_far = []
    horizon_rows = []
    for x in range(0, w, col_step):
        col = rgb[top_limit:bot_limit, x, :]
        # Compare consecutive rows over a 3px vertical span
        grad = np.linalg.norm(col[3:, :] - col[:-3, :], axis=1)
        idx = int(np.argmax(grad))
        peak = float(grad[idx])
        row = top_limit + idx
        if peak > 4.0:
            horizon_rows.append(row)
            seam_jumps.append(peak)
            r_sky0 = max(0, row - 10)
            r_sky1 = max(r_sky0 + 1, row - 3)
            r_ter0 = min(h - 1, row + 4)
            r_ter1 = min(h, row + 12)
            sky_col = rgb[r_sky0:r_sky1, x, :].mean(axis=0)
            ter_col = rgb[r_ter0:r_ter1, x, :].mean(axis=0)
            sky_vs_far.append(float(np.linalg.norm(sky_col - ter_col)))

    # Horizon row variance indicates mountain silhouette richness vs flat 1km knife-cut
    horiz_std = float(np.std(horizon_rows)) if horizon_rows else 0.0
    # Flatness: fraction of adjacent sampled horizon columns with |dy| <= 1 px (flat far-clip wall!)
    flat_frac = 0.0
    if len(horizon_rows) > 4:
        hdiffs = np.abs(np.diff(horizon_rows))
        flat_frac = 100.0 * float((hdiffs <= 1).mean())

    return {
        "file": path.name,
        "horizon_seam_mean_rgb": round(float(np.mean(seam_jumps)) if seam_jumps else 0.0, 2),
        "horizon_seam_p90_rgb": round(float(np.percentile(seam_jumps, 90)) if seam_jumps else 0.0, 2),
        "sky_to_far_delta_rgb": round(float(np.mean(sky_vs_far)) if sky_vs_far else 0.0, 2),
        "horizon_silhouette_std_px": round(horiz_std, 2),
        "horizon_flat_wall_pct": round(flat_frac, 1),
        "frame_mean_Y": round(float(y.mean()), 2),
    }


def measure_landscape_cohesion(path: Path) -> dict:
    """Measure grass-to-terrain transition smoothness and midground tree shadow fill ratio."""
    rgb = load_rgb(path)
    h, w, _ = rgb.shape
    y = to_luma(rgb)
    # 1. Grass transition smoothness: scan 100x10 bands across lower-left/midground grass edge
    # and report max 20-row jump ratio (Before review saw 1.0 -> 9.3 -> 13.8 = 13.8x jump).
    x0, x1 = int(w * 0.12), int(w * 0.45)
    band_diffs = []
    for row in range(int(h * 0.40), int(h * 0.85), 10):
        patch = y[row:min(h, row + 10), x0:x1]
        if patch.shape[0] < 4:
            continue
        dx = np.abs(patch[:, 1:] - patch[:, :-1]).mean()
        band_diffs.append(float(dx))
    max_jump = 1.0
    for i in range(len(band_diffs) - 2):
        lo = max(band_diffs[i], 0.8)
        hi = band_diffs[i + 2]
        max_jump = max(max_jump, hi / lo)

    # 2. Midground tree shadow fill ratio: compare darkest 5% shadow cores vs sunlit hillside (p80)
    # in the midground tree band (y in [34%..68%], x in [20%..88%]).
    mid = y[int(h * 0.34):int(h * 0.68), int(w * 0.20):int(w * 0.88)]
    shadow_core_y = float(np.percentile(mid, 5))
    sunlit_ground_y = float(np.percentile(mid, 80))
    shadow_ratio_pct = 100.0 * shadow_core_y / max(sunlit_ground_y, 1.0)
    # Shadow interior texture (local contrast inside darkest 15% pixels: crushed black -> ~0)
    dark_mask = mid <= np.percentile(mid, 15)
    mid_dx = np.abs(mid[:, 1:] - mid[:, :-1])
    shadow_detail_dy = float(mid_dx[dark_mask[:, :-1]].mean()) if dark_mask[:, :-1].any() else 0.0

    return {
        "file": path.name,
        "grass_edge_jump_ratio": round(max_jump, 2),
        "grass_band_dY_min": round(min(band_diffs) if band_diffs else 0.0, 2),
        "grass_band_dY_max": round(max(band_diffs) if band_diffs else 0.0, 2),
        "shadow_core_Y": round(shadow_core_y, 2),
        "sunlit_ground_Y": round(sunlit_ground_y, 2),
        "tree_shadow_luma_ratio_pct": round(shadow_ratio_pct, 1),
        "shadow_interior_detail_dY": round(shadow_detail_dy, 2),
    }


def run_capture(binary: str, out_png: Path, phase: int, origin: str, eye: str, target: str,
                warmup: int, size: str, aa_mode: str, quality: int):
    env = os.environ.copy()
    env["WUXING_TUNING"] = "none"
    env["WUXING_MAP_SCALE"] = "open_world"
    env["WUXING_GFX_QUALITY"] = str(quality)
    env["WUXING_BAI_DAU_PHASE"] = str(phase)
    if aa_mode == "taa":
        env["WUXING_TAA"] = "1"
        env["WUXING_SMAA"] = "0"
    elif aa_mode == "smaa":
        env["WUXING_TAA"] = "0"
        env["WUXING_SMAA"] = "1"
    elif aa_mode == "fxaa":
        env["WUXING_TAA"] = "0"
        env["WUXING_SMAA"] = "0"
    cmd = [
        binary, "--map", "LAM_KINH", "--render-vfx", "999",
        "--warmup", str(warmup), "--size", size,
        "--origin", origin, "--eye", eye, "--target", target,
        "--out", str(out_png),
    ]
    res = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if res.returncode != 0:
        raise RuntimeError(f"Capture failed ({res.returncode}): {out_png}\n{res.stdout[-800:]}")
    if "ERROR:" in res.stdout or "WARNING: SHADER:" in res.stdout:
        for line in res.stdout.splitlines():
            if line.startswith("ERROR:") or line.startswith("WARNING: SHADER:"):
                print(f"[SHADER/ERR] {out_png.name}: {line}", file=sys.stderr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--binary", default="./build/wuxing")
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--aa", choices=["taa", "smaa", "fxaa"], default="taa")
    ap.add_argument("--quality", type=int, default=3)
    ap.add_argument("--size", default="1280,720")
    ap.add_argument("--warmup", type=int, default=24)
    ap.add_argument("--mode", choices=["vista", "shimmer", "all", "measure-only"], default="all")
    args = ap.parse_args()

    args.out_dir.mkdir(parents=True, exist_ok=True)
    report = {"aa": args.aa, "quality": args.quality, "vista": {}, "shimmer": {}}

    vistas = [
        ("vista_hill_to_lamkinh", 1, "7,2,-16",   "-43,19,-74",  "45,5,15"),
        ("vista_hill_dusk",       4, "7,2,-16",   "-43,19,-74",  "45,5,15"),
        ("vista_river_mountains", 1, "-56,1,-25", "-50,6,25",    "-85,12,-140"),
        ("vista_dinh_skyline",    1, "17,2,-18",  "31,7,-5",     "17,2,-18"),
        ("vista_cohesion_exact",  1, "58,0,115",  "42,15,92",    "68,-1,128"),
        ("vista_river_overlook",  1, "165,2,88",  "160,18,54",   "182,-2,185"),
    ]

    if args.mode in ("vista", "all"):
        for name, phase, origin, eye, target in vistas:
            p = args.out_dir / f"{name}.png"
            print(f"[VISTA] Capturing {name} (aa={args.aa}, phase={phase})...", flush=True)
            run_capture(args.binary, p, phase, origin, eye, target, args.warmup, args.size, args.aa, args.quality)

    if args.mode in ("shimmer", "all"):
        # Micro-pan sequence around Dinh roof/trees (5 steps of 0.04m X shift — exposes specular/normal/foliage shimmer)
        for i in range(5):
            ex = 31.0 + i * 0.04
            tx = 17.0 + i * 0.04
            p = args.out_dir / f"shimmer_dinh_{args.aa}_{i}.png"
            print(f"[SHIMMER] Capturing {p.name}...", flush=True)
            run_capture(args.binary, p, 1, "17,2,-18", f"{ex:.3f},7,-5", f"{tx:.3f},2,-18",
                        args.warmup, args.size, args.aa, args.quality)

    # Measure whatever exists in out_dir
    report["cohesion"] = {}
    for name, *_ in vistas:
        p = args.out_dir / f"{name}.png"
        if p.exists():
            report["vista"][name] = measure_horizon(p)
            if name in ("vista_cohesion_exact", "vista_river_overlook"):
                report["cohesion"][name] = measure_landscape_cohesion(p)

    seq = [args.out_dir / f"shimmer_dinh_{args.aa}_{i}.png" for i in range(5)]
    if all(p.exists() for p in seq):
        report["shimmer"][f"dinh_pan_{args.aa}"] = measure_shimmer_sequence(seq)

    out_json = args.out_dir / f"audit_{args.aa}.json"
    out_json.write_text(json.dumps(report, indent=2, ensure_ascii=False))
    print(json.dumps(report, indent=2, ensure_ascii=False))


if __name__ == "__main__":
    main()

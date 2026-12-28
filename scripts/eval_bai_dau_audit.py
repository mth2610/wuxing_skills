#!/usr/bin/env python3
"""Quantitative visual audit for Bãi Dâu village riverbank frames.

Computes the exact 6 ROI metrics defined in phan_tich_canh_lang.html:
  0: Cỏ xa   - median Y' (0..255)
  1: Cỏ gần  - median Y' (0..255)
  2: Cỏ trái - mean adjacent |dY'|
  3: Cỏ phải - mean adjacent |dY'|
  4: Lưng áo - mean adjacent |dY'| (or midground reference when hero absent)
  5: Gốc cỏ  - % pixels with Y' < 16

Also reports full-frame dark-crush % (Y' < 16), highlight clip % (Y' > 245),
and optional A/B comparison deltas.
"""
import argparse
import json
import sys
from pathlib import Path
from PIL import Image
import numpy as np

# Exact ROIs from phan_tich_canh_lang.html (reference 1277x720)
ROIS = [
    ("grass_far_medY",   (674, 270, 160, 30)),
    ("grass_near_medY",  (674, 330, 160, 30)),
    ("grass_left_dY",    (562, 338, 32,  64)),
    ("grass_right_dY",   (690, 338, 32,  64)),
    ("center_ref_dY",    (626, 338, 32,  64)),
    ("grass_root_lt16",  (1087, 592, 64, 32)),
]

def measure_image(path: Path) -> dict:
    im = Image.open(path).convert("RGB")
    arr = np.asarray(im, dtype=np.float64)
    h, w, _ = arr.shape
    y_full = (2126.0 * arr[:, :, 0] + 7152.0 * arr[:, :, 1] + 722.0 * arr[:, :, 2]) / 10000.0
    sx, sy = w / 1277.0, h / 720.0

    roi_stats = {}
    for name, (rx, ry, rw, rh) in ROIS:
        x0 = int(round(rx * sx))
        y0 = int(round(ry * sy))
        x1 = max(x0 + 2, int(round((rx + rw) * sx)))
        y1 = max(y0 + 2, int(round((ry + rh) * sy)))
        patch = y_full[y0:y1, x0:x1]
        flat = np.sort(patch.ravel())
        n = flat.size
        med = 0.5 * (flat[n >> 1] + flat[(n - 1) >> 1])
        dx = np.abs(patch[:, 1:] - patch[:, :-1])
        dy = np.abs(patch[1:, :] - patch[:-1, :])
        delta = (dx.sum() + dy.sum()) / (dx.size + dy.size)
        lt16 = 100.0 * float((patch < 16.0).sum()) / float(n)
        roi_stats[name] = {
            "median_Y": round(float(med), 2),
            "mean_dY": round(float(delta), 2),
            "pct_lt16": round(float(lt16), 2),
        }

    # Lower grass band (shoreline roots across bottom 55%..85% where grass meets mud)
    shore_band = y_full[int(h * 0.58):int(h * 0.85), int(w * 0.20):int(w * 0.95)]
    mid_band = y_full[int(h * 0.36):int(h * 0.44), int(w * 0.30):int(w * 0.70)]
    near_band = y_full[int(h * 0.48):int(h * 0.58), int(w * 0.30):int(w * 0.70)]
    grass_noise = 0.5 * (roi_stats["grass_left_dY"]["mean_dY"] + roi_stats["grass_right_dY"]["mean_dY"])

    return {
        "file": str(path),
        "size": [w, h],
        "rois": roi_stats,
        "summary": {
            "grass_far_medY": roi_stats["grass_far_medY"]["median_Y"],
            "grass_near_medY": roi_stats["grass_near_medY"]["median_Y"],
            "band_ratio_near_to_far": round(
                roi_stats["grass_near_medY"]["median_Y"] / max(roi_stats["grass_far_medY"]["median_Y"], 0.1), 2
            ),
            "grass_avg_dY": round(grass_noise, 2),
            "grass_root_pct_lt16": roi_stats["grass_root_lt16"]["pct_lt16"],
            "shore_band_pct_lt16": round(100.0 * float((shore_band < 16.0).mean()), 2),
            "mid_vs_near_medY": [round(float(np.median(mid_band)), 1), round(float(np.median(near_band)), 1)],
            "frame_pct_lt16": round(100.0 * float((y_full < 16.0).mean()), 2),
            "frame_pct_gt245": round(100.0 * float((y_full > 245.0).mean()), 2),
            "frame_mean_Y": round(float(y_full.mean()), 2),
        },
    }

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("images", nargs="+", type=Path)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()

    results = [measure_image(p) for p in args.images]
    if args.json:
        print(json.dumps(results, indent=2, ensure_ascii=False))
        return

    header = f"{'Image':<28} {'FarY':>6} {'NearY':>6} {'Ratio':>6} {'GrassΔ':>7} {'Root<16':>8} {'Shore<16':>9} {'Frm<16':>7}"
    print(header)
    print("-" * len(header))
    for r in results:
        s = r["summary"]
        name = Path(r["file"]).name[:28]
        print(
            f"{name:<28} {s['grass_far_medY']:6.1f} {s['grass_near_medY']:6.1f} "
            f"{s['band_ratio_near_to_far']:6.2f} {s['grass_avg_dY']:7.2f} "
            f"{s['grass_root_pct_lt16']:7.1f}% {s['shore_band_pct_lt16']:8.1f}% {s['frame_pct_lt16']:6.1f}%"
        )

if __name__ == "__main__":
    main()

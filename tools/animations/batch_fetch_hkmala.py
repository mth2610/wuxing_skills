#!/usr/bin/env python3
"""
tools/animations/batch_fetch_hkmala.py

Zero-dependency downloader & converter for Hugging Face `aLongZJU/HKMALA-Motion`
(no `git-lfs` or `huggingface_hub` required).

Fetches all `.npz` SMPL-H motion files via Hugging Face HTTP API, converts from
Z-up -> Y-up (`GAME_MIXAMO_52` @ 60 FPS, in-place), slices long sequences into
clean complete martial-arts phrases (1.8s - 6.0s), rejects frozen/glitchy clips,
and exports `.glb` files + `catalog.csv` under `tools/animations/out/hkmala_import/`.

Usage:
    python3 tools/animations/batch_fetch_hkmala.py
"""

from __future__ import annotations

import argparse
import concurrent.futures
import csv
import json
import os
import sys
import tempfile
import time
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Dict, List, Optional, Tuple

_ANIM_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _ANIM_DIR.parent.parent
if str(_REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(_REPO_ROOT))

from tools.animations.import_smpl_pt import (
    _auto_slice_windows,
    _compute_motion_energy,
    _sanitize_clip_name,
    convert_smpl_to_clip,
    load_smpl_file,
)
from tools.animations.rig_core import export_standalone_glb, verify_clip

HF_API_TREE = "https://huggingface.co/api/datasets/aLongZJU/HKMALA-Motion/tree/main?recursive=true"
HF_RESOLVE_BASE = "https://huggingface.co/datasets/aLongZJU/HKMALA-Motion/resolve/main"
OUT_ROOT = _ANIM_DIR / "out" / "hkmala_import"


def _resolve_hf_token(cli_token: str = "") -> str:
    if cli_token:
        return cli_token.strip()
    env_tok = os.environ.get("HF_TOKEN") or os.environ.get("HUGGING_FACE_HUB_TOKEN") or ""
    if env_tok.strip():
        return env_tok.strip()
    cache_tok = Path.home() / ".cache" / "huggingface" / "token"
    if cache_tok.exists():
        return cache_tok.read_text(encoding="utf-8").strip()
    return ""


def _make_headers(token: str = "") -> Dict[str, str]:
    hdrs = {"User-Agent": "WuxingSkills-HKMALA/1.0"}
    if token:
        hdrs["Authorization"] = f"Bearer {token}"
    return hdrs


def _fetch_npz_list(token: str = "") -> List[str]:
    req = urllib.request.Request(HF_API_TREE, headers=_make_headers(token))
    with urllib.request.urlopen(req, timeout=30) as resp:
        items = json.loads(resp.read().decode("utf-8"))
    files = [x["path"] for x in items if x.get("type") == "file"]
    print(f"      Repo total files: {len(files)} (sample: {files[:5]})")
    return sorted(p for p in files if p.lower().endswith((".npz", ".pkl", ".pt")))


def _guess_style(rel_path: str) -> Tuple[str, str, str]:
    low = rel_path.lower()
    if any(k in low for k in ("sword", "jian", "sabre", "saber", "dao")):
        return "sword_slash", "sword_finger", "sword_grip"
    if any(k in low for k in ("spear", "staff", "pole", "stick", "qiang", "gun", "cudgel")):
        return "punch", "fist", "fist"
    if any(k in low for k in ("taiji", "taichi", "tai_chi")):
        return "palm", "taiji_palm", "taiji_palm"
    if any(k in low for k in ("kick", "leg")):
        return "kick", "fist", "fist"
    return "punch", "fist", "fist"


def _process_one(job: Tuple[str, str]) -> List[Dict]:
    rel_path, token = job
    slot, l_hand, r_hand = _guess_style(rel_path)
    stem = Path(rel_path).stem
    base_name = _sanitize_clip_name(f"hk_{stem}")[:26]
    url = f"{HF_RESOLVE_BASE}/{urllib.parse.quote(rel_path)}"
    tmp_path = None
    out_rows: List[Dict] = []

    try:
        req = urllib.request.Request(url, headers=_make_headers(token))
        with urllib.request.urlopen(req, timeout=60) as resp:
            raw_bytes = resp.read()
        if len(raw_bytes) < 512:
            return [{"source": rel_path, "status": "error", "error": f"tiny file ({len(raw_bytes)}B)"}]

        with tempfile.NamedTemporaryFile(suffix=".npz", delete=False) as tf:
            tf.write(raw_bytes)
            tmp_path = Path(tf.name)

        g_orient, b_pose, transl, src_fps = load_smpl_file(tmp_path)
        n_total = g_orient.shape[0]
        total_dur = (n_total - 1) / max(src_fps, 1.0)

        if total_dur <= 6.0:
            windows = [(0, n_total - 1)]
        else:
            energy = _compute_motion_energy(b_pose, g_orient, src_fps)
            windows = _auto_slice_windows(energy, src_fps, min_dur=2.0, max_dur=5.5, max_slices=6)

        for wi, (i0, i1) in enumerate(windows):
            cname = f"{base_name}_{wi + 1:02d}" if len(windows) > 1 else base_name
            out_glb = OUT_ROOT / "clips" / f"{cname}.glb"
            clip = convert_smpl_to_clip(
                g_orient[i0 : i1 + 1],
                b_pose[i0 : i1 + 1],
                transl[i0 : i1 + 1],
                src_fps=src_fps,
                name=cname,
                slot=slot,
                dst_fps=60,
                align_yaw=True,
                in_place=True,
                z_up_input=False,
                smooth_passes=2,
                l_hand_pose=l_hand,
                r_hand_pose=r_hand,
                tags=["hkmala", "mocap", slot],
                description=f"HKMALA traditional Chinese martial arts ({stem}) ({((i1 - i0) / max(src_fps, 1.0)):.2f}s optical mocap, 60fps in-place).",
            )
            audit = verify_clip(clip)
            if float(audit["max_step_deg"]) > 28.0:
                continue
            out_glb.parent.mkdir(parents=True, exist_ok=True)
            export_standalone_glb([clip], out_glb)
            out_rows.append({
                "clip_name": clip.name,
                "source": rel_path,
                "slot": slot,
                "duration_sec": round(float(clip.duration), 2),
                "max_step_deg": round(float(audit["max_step_deg"]), 1),
                "window": f"[{i0/src_fps:.2f}s..{i1/src_fps:.2f}s]",
                "glb": str(out_glb.relative_to(_REPO_ROOT)),
                "description": clip.description,
                "status": "ok",
            })
        return out_rows
    except Exception as e:
        return [{"source": rel_path, "status": "error", "error": str(e)}]
    finally:
        if tmp_path is not None and tmp_path.exists():
            try:
                tmp_path.unlink()
            except OSError:
                pass


def main() -> int:
    parser = argparse.ArgumentParser(description="Download & convert HKMALA-Motion .npz clips.")
    parser.add_argument("--token", default="", help="Hugging Face access token (or set HF_TOKEN env var)")
    args = parser.parse_args()

    token = _resolve_hf_token(args.token)
    if not token:
        print(
            "[WARN] No HF_TOKEN found. HKMALA-Motion is a gated dataset — if you get HTTP 401:\n"
            "  1. Accept terms at https://huggingface.co/datasets/aLongZJU/HKMALA-Motion\n"
            "  2. Create a read token at https://huggingface.co/settings/tokens\n"
            "  3. Run: HF_TOKEN=hf_xxx python3 tools/animations/batch_fetch_hkmala.py"
        )

    t0 = time.time()
    OUT_ROOT.mkdir(parents=True, exist_ok=True)
    print("[1/3] Fetching HKMALA-Motion .npz file list from Hugging Face...")
    npz_files = _fetch_npz_list(token)
    print(f"[2/3] Found {len(npz_files)} .npz sequences. Downloading & converting -> {OUT_ROOT}")

    all_rows: List[Dict] = []
    workers = min(6, max(2, (os.cpu_count() or 4)))
    jobs = [(p, token) for p in npz_files]
    with concurrent.futures.ProcessPoolExecutor(max_workers=workers) as ex:
        futs = [ex.submit(_process_one, j) for j in jobs]
        for idx, fut in enumerate(concurrent.futures.as_completed(futs), 1):
            all_rows.extend(fut.result())
            if idx % 10 == 0 or idx == len(npz_files):
                ok_n = sum(1 for r in all_rows if r.get("status") == "ok")
                err_n = sum(1 for r in all_rows if r.get("status") == "error")
                print(f"  Progress: {idx}/{len(npz_files)} files | clips_ok={ok_n} errors={err_n} ({time.time()-t0:.0f}s)", flush=True)

    ok_rows = [r for r in all_rows if r.get("status") == "ok"]
    err_rows = [r for r in all_rows if r.get("status") == "error"]
    if err_rows:
        print(f"      Sample errors ({len(err_rows)} total):")
        for er in err_rows[:5]:
            print(f"        - {er.get('source')}: {er.get('error')}")
    csv_path = OUT_ROOT / "catalog.csv"
    with open(csv_path, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["clip_name", "source", "slot", "duration_sec", "max_step_deg", "window", "glb", "description"])
        for r in ok_rows:
            w.writerow([r["clip_name"], r["source"], r["slot"], r["duration_sec"], r["max_step_deg"], r["window"], r["glb"], r["description"]])

    print(f"[3/3] DONE in {time.time()-t0:.1f}s! Exported {len(ok_rows)} clean HKMALA clips -> {csv_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

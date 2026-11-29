#!/usr/bin/env python3
"""
tools/animations/batch_fetch_kungfubot.py

Downloads ALL SMPL `.pt` motion files (skipping heavy .mp4 videos) from
Hugging Face `LuluCao/KungfuAthleteBot` (`ground/` + `jump/`), converts each
into a 60 FPS GAME_MIXAMO_52 `.glb` using `import_smpl_pt.py`, and writes a
searchable `catalog.json` + `catalog.csv` with original Chinese titles.

Resumable: skips clips whose output `.glb` already exists.
Output:
    tools/animations/out/kungfu_bot/
        ground/<id>.glb
        jump/<id>.glb
        catalog.json
        catalog.csv
"""

from __future__ import annotations

import concurrent.futures
import csv
import json
import os
import sys
import tempfile
import time
import urllib.request
from pathlib import Path
from typing import Dict, List, Tuple

_ANIM_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _ANIM_DIR.parent.parent
if str(_REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(_REPO_ROOT))

from tools.animations.import_smpl_pt import convert_smpl_to_clip, load_smpl_file
from tools.animations.rig_core import export_standalone_glb

HF_API_BASE = "https://huggingface.co/api/datasets/LuluCao/KungfuAthleteBot/tree/main"
HF_RESOLVE_BASE = "https://huggingface.co/datasets/LuluCao/KungfuAthleteBot/resolve/main"
OUT_ROOT = _ANIM_DIR / "out" / "kungfu_bot"


def _fetch_json(url: str) -> list:
    req = urllib.request.Request(url, headers={"User-Agent": "WuxingSkills-AnimFetcher/1.0"})
    with urllib.request.urlopen(req, timeout=30) as resp:
        return json.loads(resp.read().decode("utf-8"))


def _fetch_titles() -> Dict[str, str]:
    url = f"{HF_RESOLVE_BASE}/Action%20File%20Title.csv"
    req = urllib.request.Request(url, headers={"User-Agent": "WuxingSkills-AnimFetcher/1.0"})
    titles: Dict[str, str] = {}
    with urllib.request.urlopen(req, timeout=30) as resp:
        text = resp.read().decode("utf-8-sig", errors="replace")
    reader = csv.reader(text.splitlines())
    next(reader, None)  # header
    for row in reader:
        if len(row) >= 2:
            cid = row[0].strip().removesuffix(".mp4")
            titles[cid] = row[1].strip().removesuffix(".mp4")
    return titles


def _guess_style(title: str, subset: str) -> Tuple[str, str, str]:
    """Return (slot, l_hand, r_hand) based on Chinese martial-arts title."""
    if any(k in title for k in ("剑", "刀", "枪", "棍")):
        r_hand = "sword_grip"
        l_hand = "sword_finger" if "剑" in title else "fist"
        slot = "sword_jump_slash" if subset == "jump" else "sword_slash"
        return slot, l_hand, r_hand
    if "太极" in title:
        return "palm", "taiji_palm", "taiji_palm"
    if subset == "jump":
        return "kick", "fist", "fist"
    return "punch", "fist", "fist"


def _process_one(job: Tuple[str, str, str, Path]) -> Dict:
    subset, cid, title, out_glb = job
    slot, l_hand, r_hand = _guess_style(title, subset)
    clip_name = f"kf_{subset[0]}_{cid}"[:31]

    if out_glb.exists() and out_glb.stat().st_size > 1024:
        return {
            "id": cid,
            "subset": subset,
            "clip_name": clip_name,
            "glb": str(out_glb.relative_to(_REPO_ROOT)),
            "slot": slot,
            "title": title,
            "status": "skipped",
        }

    pt_url = f"{HF_RESOLVE_BASE}/kungfu_gvhmr_video_demo/collection_gvhmr/{subset}/{cid}/{cid}.pt"
    tmp_path = None
    try:
        req = urllib.request.Request(pt_url, headers={"User-Agent": "WuxingSkills-AnimFetcher/1.0"})
        with urllib.request.urlopen(req, timeout=45) as resp:
            raw_bytes = resp.read()
        if len(raw_bytes) < 512:
            return {"id": cid, "subset": subset, "title": title, "status": "error", "error": f"tiny file ({len(raw_bytes)}B)"}

        with tempfile.NamedTemporaryFile(suffix=".pt", delete=False) as tf:
            tf.write(raw_bytes)
            tmp_path = Path(tf.name)

        g_orient, b_pose, transl, src_fps = load_smpl_file(tmp_path)
        clip = convert_smpl_to_clip(
            g_orient,
            b_pose,
            transl,
            src_fps=src_fps,
            name=clip_name,
            slot=slot,
            dst_fps=60,
            align_yaw=True,
            in_place=True,
            smooth_passes=2,
            l_hand_pose=l_hand,
            r_hand_pose=r_hand,
            tags=["kungfubot", subset, slot],
            description=title or f"KungFuAthleteBot {subset}/{cid}",
        )
        out_glb.parent.mkdir(parents=True, exist_ok=True)
        export_standalone_glb([clip], out_glb)
        return {
            "id": cid,
            "subset": subset,
            "clip_name": clip_name,
            "glb": str(out_glb.relative_to(_REPO_ROOT)),
            "slot": slot,
            "duration_sec": round(float(clip.duration), 2),
            "frames": int(len(clip.times)),
            "title": title,
            "status": "ok",
        }
    except Exception as e:
        return {"id": cid, "subset": subset, "title": title, "status": "error", "error": str(e)}
    finally:
        if tmp_path is not None and tmp_path.exists():
            try:
                tmp_path.unlink()
            except OSError:
                pass


def main() -> int:
    t0 = time.time()
    OUT_ROOT.mkdir(parents=True, exist_ok=True)

    print("[1/3] Fetching Action File Title.csv and folder lists from Hugging Face...")
    titles = _fetch_titles()
    jobs: List[Tuple[str, str, str, Path]] = []
    for subset in ("ground", "jump"):
        items = _fetch_json(f"{HF_API_BASE}/kungfu_gvhmr_video_demo/collection_gvhmr/{subset}")
        for x in items:
            if x.get("type") != "directory":
                continue
            cid = x["path"].rsplit("/", 1)[-1]
            out_glb = OUT_ROOT / subset / f"kf_{subset[0]}_{cid}.glb"
            jobs.append((subset, cid, titles.get(cid, ""), out_glb))

    print(f"[2/3] Found {len(jobs)} total clips ({sum(1 for j in jobs if j[0]=='ground')} ground, {sum(1 for j in jobs if j[0]=='jump')} jump).")
    workers = min(8, max(4, (os.cpu_count() or 4)))
    print(f"      Downloading & converting with {workers} parallel processes -> {OUT_ROOT}")

    results: List[Dict] = []
    ok_cnt = skip_cnt = err_cnt = 0

    with concurrent.futures.ProcessPoolExecutor(max_workers=workers) as ex:
        futs = [ex.submit(_process_one, j) for j in jobs]
        for idx, fut in enumerate(concurrent.futures.as_completed(futs), 1):
            res = fut.result()
            results.append(res)
            st = res.get("status")
            if st == "ok":
                ok_cnt += 1
            elif st == "skipped":
                skip_cnt += 1
            else:
                err_cnt += 1
            if idx % 50 == 0 or idx == len(jobs):
                elapsed = time.time() - t0
                rate = idx / max(elapsed, 0.1)
                eta = (len(jobs) - idx) / max(rate, 0.01)
                print(
                    f"  Progress: {idx:4d}/{len(jobs)} | ok={ok_cnt} skip={skip_cnt} err={err_cnt} "
                    f"| {elapsed:.0f}s elapsed, ETA ~{eta:.0f}s",
                    flush=True,
                )

    results.sort(key=lambda r: (r.get("subset", ""), int(r["id"]) if r["id"].isdigit() else 999999))

    cat_json = OUT_ROOT / "catalog.json"
    with open(cat_json, "w", encoding="utf-8") as f:
        json.dump(
            {
                "source": "https://huggingface.co/datasets/LuluCao/KungfuAthleteBot",
                "total": len(results),
                "ok": ok_cnt,
                "skipped": skip_cnt,
                "errors": err_cnt,
                "clips": results,
            },
            f,
            indent=2,
            ensure_ascii=False,
        )

    cat_csv = OUT_ROOT / "catalog.csv"
    with open(cat_csv, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f)
        w.writerow(["id", "subset", "clip_name", "slot", "duration_sec", "frames", "status", "glb", "title"])
        for r in results:
            w.writerow([
                r.get("id", ""),
                r.get("subset", ""),
                r.get("clip_name", ""),
                r.get("slot", ""),
                r.get("duration_sec", ""),
                r.get("frames", ""),
                r.get("status", ""),
                r.get("glb", ""),
                r.get("title", ""),
            ])

    print(f"[3/3] DONE in {time.time() - t0:.1f}s! ok={ok_cnt}, skipped={skip_cnt}, errors={err_cnt}")
    print(f"      Catalog written -> {cat_csv} & {cat_json}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

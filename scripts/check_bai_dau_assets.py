#!/usr/bin/env python3
"""Audit Bãi Dâu 3D model (.glb) and village texture (.png) presence against assets/models/README.md.

Usage:
    python3 scripts/check_bai_dau_assets.py [--missing-only]
"""

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
README = ROOT / "assets" / "models" / "README.md"


def parse_inventory(text: str):
    groups = []
    cur_dir = None
    cur_ext = ".glb"
    cur_items = []
    for raw in text.splitlines():
        line = raw.strip()
        if line.startswith("## "):
            if cur_dir is not None:
                groups.append((cur_dir, cur_ext, cur_items))
            header = line[3:].split("(", 1)[0].strip()
            if header.startswith("../"):
                cur_dir = (ROOT / "assets" / "models" / header).resolve()
                cur_ext = ".png"
            else:
                cur_dir = (ROOT / "assets" / "models" / header).resolve()
                cur_ext = ".glb"
            cur_items = []
            continue
        if cur_dir is None or not line or line.startswith("#"):
            continue
        for token in re.split(r",\s*", line):
            tok = token.strip().strip("`")
            if tok:
                cur_items.append(tok)
    if cur_dir is not None:
        groups.append((cur_dir, cur_ext, cur_items))
    return groups


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--missing-only", action="store_true")
    args = ap.parse_args()

    if not README.is_file():
        print(f"ERROR: missing {README}")
        return 1

    groups = parse_inventory(README.read_text(encoding="utf-8"))
    total_present = 0
    total_all = 0
    for folder, ext, items in groups:
        rel_dir = folder.relative_to(ROOT)
        present = [n for n in items if (folder / f"{n}{ext}").is_file()]
        missing = [n for n in items if not (folder / f"{n}{ext}").is_file()]
        total_present += len(present)
        total_all += len(items)
        print(f"[{rel_dir}] {len(present)}/{len(items)} present ({ext})")
        if not args.missing_only and present:
            print("  OK     :", ", ".join(present))
        if missing:
            print("  MISSING:", ", ".join(missing))
    print(f"\nTOTAL: {total_present}/{total_all} assets ready (missing assets use procedural fallback).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

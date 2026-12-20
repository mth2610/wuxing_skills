#!/usr/bin/env python3
"""Validate a Wuxing Skills world manifest, zone files, and optional post-release patch layers.

Usage:
  python3 scripts/validate_world_manifest.py assets/worlds/lam_kinh
  python3 scripts/validate_world_manifest.py assets/worlds/lam_kinh --patch-dir patches/lam_kinh
"""
from __future__ import annotations

import argparse
import json
import math
import struct
import sys
from pathlib import Path

VALID_PROP_KINDS = {
    "stone_lantern", "house", "pavilion", "market_stall", "stone_well",
    "water_jar", "paving", "footbridge", "village_gate", "haystack",
    "bamboo_fence", "ngo_mon", "chinh_dien", "thai_mieu", "vinh_lang",
    "citadel_wall", "arched_bridge", "corridor_hall", "ancient_well",
    "well_court", "lantern_row", "bamboo_gate",
    "indigo_dye_rack", "dye_vat_cluster", "smithy_forge",
    "instrument_rack", "timber_stack", "fishing_net_rack",
    "training_rack", "ward_archway", "cargo_hall",
}
VALID_STAMP_KINDS = {"rect", "circle"}
VALID_WATER_KINDS = {"pond", "patch"}
LKDEM1_HEADER = struct.Struct("<8sIIffff")


def read_dem_header(path: Path) -> dict:
    raw = path.read_bytes()
    if len(raw) < LKDEM1_HEADER.size:
        raise ValueError(f"{path}: truncated LKDEM1 header")
    magic, cols, rows, min_x, min_z, step_x, step_z = LKDEM1_HEADER.unpack_from(raw, 0)
    if magic != b"LKDEM1\x00\x00":
        raise ValueError(f"{path}: invalid magic {magic!r}")
    return {
        "cols": cols,
        "rows": rows,
        "minX": min_x,
        "minZ": min_z,
        "maxX": min_x + (cols - 1) * step_x,
        "maxZ": min_z + (rows - 1) * step_z,
        "stepX": step_x,
        "stepZ": step_z,
    }


def is_grid_aligned(value: float, origin: float, step: float) -> bool:
    if step <= 0.0:
        return False
    rem = abs((value - origin) / step - round((value - origin) / step))
    return rem <= 1e-3


def collect_layers(base_dir: Path, patch_dir: Path | None) -> list[Path]:
    layers = [base_dir]
    if patch_dir and patch_dir.is_dir():
        subdirs = sorted(p for p in patch_dir.iterdir() if p.is_dir() and not p.name.startswith("."))
        layers.extend(subdirs)
    return layers


def resolve_file(layers: list[Path], rel: str) -> Path | None:
    for layer in reversed(layers):
        cand = layer / rel
        if cand.is_file():
            return cand
    return None


def check_unique_ids(items: list[dict], section: str, src: Path, errors: list[str]) -> None:
    seen: set[str] = set()
    for idx, item in enumerate(items):
        item_id = item.get("id", "")
        if not isinstance(item_id, str) or not item_id.strip():
            errors.append(f"{src}: {section}[{idx}] missing non-empty 'id'")
            continue
        if item_id in seen:
            errors.append(f"{src}: duplicate id '{item_id}' in {section}")
        seen.add(item_id)


def merge_zone_doc(state: dict, doc: dict, src: Path, errors: list[str]) -> None:
    for scalar in ("id", "builder", "minX", "minZ", "maxX", "maxZ",
                   "loadRadius", "unloadRadius", "proxyRadius", "patchStep", "hasPatch"):
        if scalar in doc:
            state[scalar] = doc[scalar]

    for rem_id in doc.get("remove", []):
        for sec in ("anchors", "height_stamps", "props", "colliders", "water"):
            state[sec].pop(rem_id, None)

    for sec in ("anchors", "height_stamps", "props", "colliders", "water"):
        items = doc.get(sec, [])
        if not isinstance(items, list):
            errors.append(f"{src}: '{sec}' must be a list")
            continue
        check_unique_ids(items, sec, src, errors)
        for item in items:
            item_id = item.get("id")
            if item_id:
                state[sec][item_id] = item


def validate_world(base_dir: Path, patch_dir: Path | None, repo_root: Path) -> list[str]:
    errors: list[str] = []
    layers = collect_layers(base_dir, patch_dir)

    manifest_path = resolve_file(layers, "world_manifest.json")
    if not manifest_path:
        return [f"Missing world_manifest.json in {base_dir}"]

    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    zones_by_id: dict[str, dict] = {}
    for z in manifest.get("zones", []):
        zones_by_id[z["id"]] = dict(z)

    for layer in layers:
        add_path = layer / "world_manifest.add.json"
        if add_path.is_file():
            add_doc = json.loads(add_path.read_text(encoding="utf-8"))
            for rem in add_doc.get("remove_zones", []):
                zones_by_id.pop(rem, None)
            for z in add_doc.get("zones", []):
                zones_by_id[z["id"]] = dict(z)

    if manifest.get("schema_version") != 1:
        errors.append(f"{manifest_path}: unsupported schema_version {manifest.get('schema_version')!r}")

    dem_info = None
    patched_dem = resolve_file(layers, "elevation.bin")
    dem_path = patched_dem if patched_dem else (repo_root / manifest.get("elevation", ""))
    if dem_path.is_file():
        try:
            dem_info = read_dem_header(dem_path)
        except Exception as exc:
            errors.append(str(exc))
    else:
        errors.append(f"Elevation file not found: {dem_path}")

    patch_rects: list[tuple[str, float, float, float, float]] = []

    for zone_id, entry in zones_by_id.items():
        rel_file = entry.get("file") or f"zones/{zone_id}.zone.json"
        zone_path = resolve_file(layers, rel_file)
        if not zone_path:
            errors.append(f"Zone '{zone_id}': file '{rel_file}' not found in any VFS layer")
            continue

        state = {
            "id": zone_id, "builder": entry.get("builder", ""),
            "minX": 0.0, "minZ": 0.0, "maxX": 0.0, "maxZ": 0.0,
            "loadRadius": 380.0, "unloadRadius": 480.0, "proxyRadius": 4000.0,
            "patchStep": 2.5, "hasPatch": False,
            "anchors": {}, "height_stamps": {}, "props": {}, "colliders": {}, "water": {},
        }
        base_doc = json.loads(zone_path.read_text(encoding="utf-8"))
        merge_zone_doc(state, base_doc, zone_path, errors)

        for layer in layers:
            patch_path = layer / f"zones/{zone_id}.patch.json"
            if patch_path.is_file():
                patch_doc = json.loads(patch_path.read_text(encoding="utf-8"))
                merge_zone_doc(state, patch_doc, patch_path, errors)

        min_x, min_z, max_x, max_z = state["minX"], state["minZ"], state["maxX"], state["maxZ"]
        if max_x <= min_x or max_z <= min_z:
            errors.append(f"Zone '{zone_id}': invalid bounds [{min_x},{max_x}] x [{min_z},{max_z}]")
        if state["unloadRadius"] < state["loadRadius"] + 40.0:
            errors.append(f"Zone '{zone_id}': unloadRadius ({state['unloadRadius']}) must be >= loadRadius + 40m")

        if dem_info:
            if min_x < dem_info["minX"] or max_x > dem_info["maxX"] or min_z < dem_info["minZ"] or max_z > dem_info["maxZ"]:
                errors.append(f"Zone '{zone_id}': bounds exceed DEM extent")
            if state["hasPatch"]:
                step = float(state["patchStep"])
                if step <= 0.1:
                    errors.append(f"Zone '{zone_id}': invalid patchStep {step}")
                else:
                    cols = int(round((max_x - min_x) / step)) + 1
                    rows = int(round((max_z - min_z) / step)) + 1
                    if cols * rows > 65535:
                        errors.append(f"Zone '{zone_id}': patch vertex count {cols*rows} exceeds 16-bit limit (65535)")
                if not (is_grid_aligned(min_x, dem_info["minX"], dem_info["stepX"]) and
                        is_grid_aligned(max_x, dem_info["minX"], dem_info["stepX"]) and
                        is_grid_aligned(min_z, dem_info["minZ"], dem_info["stepZ"]) and
                        is_grid_aligned(max_z, dem_info["minZ"], dem_info["stepZ"])):
                    errors.append(f"Zone '{zone_id}': hasPatch bounds must align to DEM {dem_info['stepX']}m grid for 0-crack stitching")
                patch_rects.append((zone_id, min_x, min_z, max_x, max_z))

        for pid, prop in state["props"].items():
            kind = prop.get("kind", "stone_lantern")
            if kind not in VALID_PROP_KINDS:
                errors.append(f"Zone '{zone_id}': prop '{pid}' has unsupported kind '{kind}'")

        for sid, stamp in state["height_stamps"].items():
            kind = stamp.get("kind", "rect")
            if kind not in VALID_STAMP_KINDS:
                errors.append(f"Zone '{zone_id}': height_stamp '{sid}' has invalid kind '{kind}'")

        for wid, water in state["water"].items():
            kind = water.get("kind", "pond")
            if kind not in VALID_WATER_KINDS:
                errors.append(f"Zone '{zone_id}': water '{wid}' has invalid kind '{kind}'")

        pad = 35.0
        for cid, col in state["colliders"].items():
            cx, cz = col.get("x", 0.0), col.get("z", 0.0)
            if not (min_x - pad <= cx <= max_x + pad and min_z - pad <= cz <= max_z + pad):
                errors.append(f"Zone '{zone_id}': collider '{cid}' at ({cx}, {cz}) is outside zone bounds")

    # Verify no two high-res patches overlap (would conflict on DEM cutouts)
    for i in range(len(patch_rects)):
        id_a, ax0, az0, ax1, az1 = patch_rects[i]
        for j in range(i + 1, len(patch_rects)):
            id_b, bx0, bz0, bx1, bz1 = patch_rects[j]
            if ax0 < bx1 and ax1 > bx0 and az0 < bz1 and az1 > bz0:
                errors.append(f"Terrain patches '{id_a}' and '{id_b}' overlap in XZ")

    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("world_dir", type=Path, help="Base world data directory (e.g. assets/worlds/lam_kinh)")
    parser.add_argument("--patch-dir", type=Path, default=None, help="Optional post-release patch root directory")
    args = parser.parse_args()

    repo_root = Path(__file__).resolve().parents[1]
    errors = validate_world(args.world_dir, args.patch_dir, repo_root)
    if errors:
        for err in errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1
    print(f"world manifest validation: OK ({args.world_dir})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Bake Lam Kinh from the original Copernicus GLO-30 N19 E105 COG.

Run: python3 maps/pipeline/bake_lam_kinh.py SOURCE.tif
Requires NumPy and the LibTIFF tiffcp command. The source stays outside the repo.
"""

import argparse
import hashlib
import json
import math
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

import numpy as np


TILE = "Copernicus_DSM_COG_10_N19_00_E105_00_DEM"
SOURCE_URL = f"https://copernicus-dem-30m.s3.amazonaws.com/{TILE}/{TILE}.tif"
VILLAGE_LAT = 20.0 - 251.0 / 3600.0
VILLAGE_LON = 105.0 + 1362.0 / 3600.0
LAM_KINH_LAT = 19.928
LAM_KINH_LON = 105.407
MIN_X, MAX_X = -7500, 7500
MIN_Z, MAX_Z = -6000, 6000
STEP = 30
HEADER = struct.Struct("<8sIIffff")
WGS84_A = 6378137.0
WGS84_F = 1.0 / 298.257223563
UTM48_CENTRAL_MERIDIAN = 105.0


def read_ifd(path, requested):
    """Read selected numeric tags from the full-resolution classic TIFF IFD."""
    with path.open("rb") as stream:
        header = stream.read(8)
        if len(header) != 8 or header[:2] not in (b"II", b"MM"):
            raise ValueError(f"Invalid TIFF header in {path}")
        endian = "<" if header[:2] == b"II" else ">"
        magic, offset = struct.unpack(endian + "HI", header[2:])
        if magic != 42:
            raise ValueError("Expected classic TIFF")
        stream.seek(offset)
        count = struct.unpack(endian + "H", stream.read(2))[0]
        entries = stream.read(count * 12)
        tags = {}
        for tag, kind, n, raw in struct.iter_unpack(endian + "HHI4s", entries):
            if tag not in requested:
                continue
            fmt = {3: "H", 4: "I", 12: "d"}[kind]
            size = struct.calcsize(endian + fmt) * n
            if size > len(raw):
                stream.seek(struct.unpack(endian + "I", raw)[0])
                raw = stream.read(size)
            tags[tag] = struct.unpack(endian + str(n) + fmt, raw[:size])
    return endian, tags


def read_source(source):
    """Decode only COG directory zero and retain the original GeoTIFF geometry."""
    _, tags = read_ifd(source, {256, 257, 33550, 33922, 34735})
    cols, rows = tags[256][0], tags[257][0]
    spacing_lon, spacing_lat, _ = tags[33550]
    px, py, _, longitude, latitude, _ = tags[33922][:6]
    key_directory = tags[34735][4:]
    keys = {}
    for offset in range(0, len(key_directory), 4):
        tag, location, _, value = key_directory[offset:offset + 4]
        if location == 0:
            keys[tag] = value
    if (keys.get(2048) != 4326 or keys.get(1025) != 2 or
            (cols, rows) != (3600, 3600) or
            not math.isclose(spacing_lon, 1.0 / 3600.0, abs_tol=1e-12) or
            not math.isclose(spacing_lat, 1.0 / 3600.0, abs_tol=1e-12)):
        raise ValueError("Expected the original GLO-30 WGS84 PixelIsPoint COG")
    west = longitude - px * spacing_lon
    north = latitude + py * spacing_lat
    if not (math.isclose(west, 105.0) and math.isclose(north, 20.0)):
        raise ValueError("Expected Copernicus GLO-30 tile N19 E105")
    tiffcp = shutil.which("tiffcp")
    if tiffcp is None:
        raise RuntimeError("LibTIFF tiffcp is required to decode the source COG")
    with tempfile.TemporaryDirectory(prefix="lam-kinh-dem-") as tmp_dir:
        decoded = Path(tmp_dir) / "decoded.tif"
        subprocess.run([tiffcp, "-c", "none", "-s", f"{source},0", decoded], check=True)
        endian, plain = read_ifd(decoded, {256, 257, 258, 259, 273, 277, 278, 279, 339})
        if (plain[256] != (cols,) or plain[257] != (rows,) or
                plain[258] != (32,) or plain[259] != (1,) or
                plain[277] != (1,) or plain[339] != (3,)):
            raise ValueError("Expected an uncompressed single-band Float32 TIFF")
        pixels = np.empty((rows, cols), dtype=np.float32)
        strip_rows = plain[278][0]
        strip_count = (rows + strip_rows - 1) // strip_rows
        if len(plain[273]) != strip_count or len(plain[279]) != strip_count:
            raise ValueError("Unexpected decoded TIFF strip count")
        with decoded.open("rb") as stream:
            for i, (offset, size) in enumerate(zip(plain[273], plain[279])):
                first = i * strip_rows
                last = min(rows, first + strip_rows)
                if size != (last - first) * cols * 4:
                    raise ValueError("Unexpected decoded TIFF strip size")
                stream.seek(offset)
                pixels[first:last] = np.frombuffer(stream.read(size), dtype=endian + "f4").reshape(last - first, cols)
    return pixels, (west, north, spacing_lon, spacing_lat)


def utm48(lat, lon):
    """WGS84 to UTM Zone 48N near its 105° central meridian."""
    latitude = np.deg2rad(lat)
    longitude_offset = np.deg2rad(lon - UTM48_CENTRAL_MERIDIAN)
    e2 = WGS84_F * (2.0 - WGS84_F)
    ep2 = e2 / (1.0 - e2)
    sin_lat, cos_lat = np.sin(latitude), np.cos(latitude)
    radius = WGS84_A / np.sqrt(1.0 - e2 * sin_lat**2)
    tan2 = np.tan(latitude)**2
    c = ep2 * cos_lat**2
    a = longitude_offset * cos_lat
    m = WGS84_A * (
        (1 - e2/4 - 3*e2**2/64 - 5*e2**3/256) * latitude
        - (3*e2/8 + 3*e2**2/32 + 45*e2**3/1024) * np.sin(2*latitude)
        + (15*e2**2/256 + 45*e2**3/1024) * np.sin(4*latitude)
        - (35*e2**3/3072) * np.sin(6*latitude)
    )
    easting = 500000 + 0.9996 * radius * (
        a + (1 - tan2 + c) * a**3 / 6
        + (5 - 18*tan2 + tan2**2 + 72*c - 58*ep2) * a**5 / 120
    )
    northing = 0.9996 * (
        m + radius * np.tan(latitude) * (
            a**2 / 2 + (5 - tan2 + 9*c + 4*c**2) * a**4 / 24
            + (61 - 58*tan2 + tan2**2 + 600*c - 330*ep2) * a**6 / 720
        )
    )
    return easting, northing


def lonlat(easting, northing):
    """Invert UTM with a local iteration and verify the sub-millimetre closure."""
    lat = northing / 110700.0
    lon = UTM48_CENTRAL_MERIDIAN + (easting - 500000.0) / (111320.0 * np.cos(np.deg2rad(lat)))
    for _ in range(6):
        guess_e, guess_n = utm48(lat, lon)
        lat = lat + (northing - guess_n) / 110700.0
        lon = lon + (easting - guess_e) / (111320.0 * np.cos(np.deg2rad(lat)))
    guess_e, guess_n = utm48(lat, lon)
    if np.max(np.hypot(easting - guess_e, northing - guess_n)) > 0.001:
        raise ValueError("UTM reprojection did not converge")
    return lon, lat


def resample(pixels, geo, lon, lat):
    west, north, dx, dy = geo
    col, row = (lon - west) / dx, (north - lat) / dy
    x, y = np.floor(col).astype(np.int64), np.floor(row).astype(np.int64)
    rows, cols = pixels.shape
    if ((x < 0) | (y < 0) | (x + 1 >= cols) | (y + 1 >= rows)).any():
        raise ValueError("The requested regional crop needs samples outside the source tile")
    u, v = col - x, row - y
    values = [pixels[y, x], pixels[y, x + 1], pixels[y + 1, x], pixels[y + 1, x + 1]]
    if any(not np.isfinite(corner).all() or (corner < -1000).any() for corner in values):
        raise ValueError("NoData in the requested regional crop")
    return (1-v) * ((1-u)*values[0] + u*values[1]) + v * ((1-u)*values[2] + u*values[3])


def bake(source, out_dir):
    pixels, geo = read_source(source)
    origin_e, origin_n = utm48(VILLAGE_LAT, VILLAGE_LON)
    village_y = float(resample(pixels, geo, VILLAGE_LON, VILLAGE_LAT))
    xs = np.arange(MIN_X, MAX_X + 1, STEP, dtype=np.float64)
    zs = np.arange(MIN_Z, MAX_Z + 1, STEP, dtype=np.float64)
    lon, lat = lonlat(origin_e + xs[None, :], origin_n - zs[:, None])
    heights = (resample(pixels, geo, lon, lat) - village_y).astype("<f4")
    if abs(float(heights[len(zs)//2, len(xs)//2])) > 0.001:
        raise ValueError("Village origin is misaligned with its local height datum")
    header = HEADER.pack(b"LKDEM1\0\0", len(xs), len(zs), MIN_X, MIN_Z, STEP, STEP)
    data = header + heights.tobytes()
    landmark_e, landmark_n = utm48(LAM_KINH_LAT, LAM_KINH_LON)
    landmark_y = float(resample(pixels, geo, LAM_KINH_LON, LAM_KINH_LAT))
    manifest = {
        "schema": 1,
        "source": {
            "dataset": "Copernicus DEM GLO-30 digital surface model",
            "tile": TILE,
            "url": SOURCE_URL,
            "catalog": "https://doi.org/10.5270/ESA-c5d3d65",
            "sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
            "horizontal_crs": "EPSG:4326",
            "vertical_crs": "EPSG:3855 (EGM2008 height)",
            "pixel_registration": "point",
            "spacing_degrees_lon_lat": geo[2:],
        },
        "bake": {
            "asset": "elevation.bin",
            "sha256": hashlib.sha256(data).hexdigest(),
            "horizontal_crs": "EPSG:32648",
            "sampling": "bilinear from the full-resolution source COG",
            "axes": "+X east, +Y up, +Z south. All values in metres.",
            "width": len(xs),
            "height": len(zs),
            "spacing_xz_m": [STEP, STEP],
            "local_bounds_xz_m": [MIN_X, MIN_Z, MAX_X, MAX_Z],
            "utm_bounds_e_n_m": [origin_e + MIN_X, origin_n - MAX_Z, origin_e + MAX_X, origin_n - MIN_Z],
            "wgs84_bounds_lon_lat": [float(lon.min()), float(lat.min()), float(lon.max()), float(lat.max())],
            "local_height_range_m": [float(heights.min()), float(heights.max())],
        },
        "placement": {
            "bai_dau": {
                "status": "fictional village placed on a DEM-derived terrace",
                "lat_lon": [VILLAGE_LAT, VILLAGE_LON],
                "utm_e_n_m": [origin_e, origin_n],
                "local_xyz_m": [0, 0, 0],
                "vertical_origin_egm2008_m": village_y,
            },
            "lam_kinh": {
                "status": "approximate site reference used for world layout",
                "lat_lon": [LAM_KINH_LAT, LAM_KINH_LON],
                "local_xyz_m": [float(landmark_e-origin_e), landmark_y-village_y, float(origin_n-landmark_n)],
            },
        },
    }
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "elevation.bin").write_bytes(data)
    (out_dir / "elevation.json").write_text(json.dumps(manifest, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(f"{len(xs)} × {len(zs)} samples at {STEP} m. Local elevation {heights.min():.2f} to {heights.max():.2f} m.")
    print("Lam Kinh reference X/Y/Z (m) =", manifest["placement"]["lam_kinh"]["local_xyz_m"])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Original Copernicus GLO-30 tile N19 E105")
    parser.add_argument("--out-dir", type=Path, default=Path(__file__).resolve().parents[2] / "assets/maps/lam_kinh")
    args = parser.parse_args()
    bake(args.source, args.out_dir)


if __name__ == "__main__":
    main()

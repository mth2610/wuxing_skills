#!/usr/bin/env python3
"""General-purpose Copernicus GLO-30 COG crop baker -> LKDEM1 binary + JSON manifest.

Example (Thành Đồ Bàn / Bình Định, UTM Zone 49N):
  python3 maps/pipeline/bake_dem_crop.py /tmp/do_ban_src/N13E109.tif \
    --tile Copernicus_DSM_COG_10_N13_00_E109_00_DEM \
    --expect-west 109 --expect-north 14 \
    --utm-zone 49 \
    --origin-name thap_canh_tien --origin-lat 13.9287 --origin-lon 109.0754 \
    --half-x 7500 --half-z 7500 --step 30 \
    --landmark thap_phu_loc:13.950:109.080 \
    --landmark thap_banh_it:13.868:109.132 \
    --out-dir assets/maps/do_ban
Requires NumPy and LibTIFF `tiffcp`. Source COG stays outside the repo.
"""

import argparse
import hashlib
import json
import math
import shutil
import struct
import subprocess
import tempfile
import urllib.request
import zlib
from pathlib import Path

import numpy as np


HEADER = struct.Struct("<8sIIffff")
WGS84_A = 6378137.0
WGS84_F = 1.0 / 298.257223563


class _HttpRangeReader:
    """Minimal seekable HTTP Range reader for Cloud-Optimized GeoTIFFs (zero disk use)."""
    def __init__(self, url):
        self.url = url
        self.pos = 0
        self.bytes_read = 0
        self.etag = ""
        self.size = 0
        req = urllib.request.Request(url, method="HEAD")
        with urllib.request.urlopen(req, timeout=30) as resp:
            self.etag = resp.headers.get("ETag", "").strip('"')
            self.size = int(resp.headers.get("Content-Length", "0"))
    def seek(self, offset):
        self.pos = int(offset)
    def read(self, n):
        end = self.pos + n - 1
        req = urllib.request.Request(self.url, headers={"Range": f"bytes={self.pos}-{end}"})
        with urllib.request.urlopen(req, timeout=60) as resp:
            data = resp.read()
        self.pos += len(data)
        self.bytes_read += len(data)
        return data


def _read_ifd_from_stream(stream, requested):
    header = stream.read(8)
    if len(header) != 8 or header[:2] not in (b"II", b"MM"):
        raise ValueError("Invalid TIFF header")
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


def read_ifd(path, requested):
    with path.open("rb") as stream:
        return _read_ifd_from_stream(stream, requested)


def _decode_single_tile(stream, endian, tw, th, predictor, offset, size):
    stream.seek(offset)
    raw = zlib.decompress(stream.read(size))
    if predictor == 3:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(th, tw * 4).copy()
        np.cumsum(b, axis=1, dtype=np.uint8, out=b)
        planes = b.reshape(th, 4, tw)
        tile_bytes = np.ascontiguousarray(planes.transpose(0, 2, 1))
        return tile_bytes.view(">f4").reshape(th, tw).astype(np.float32)
    return np.frombuffer(raw, dtype=endian + "f4").reshape(th, tw)


def read_source_url_window(url, expect_west, expect_north, lon_bounds, lat_bounds):
    """Fetch only the intersecting COG tiles over HTTP Range (zero temp disk usage)."""
    reader = _HttpRangeReader(url)
    req_tags = {256, 257, 258, 259, 317, 322, 323, 324, 325, 339, 33550, 33922, 34735}
    endian, tags = _read_ifd_from_stream(reader, req_tags)
    cols, rows = tags[256][0], tags[257][0]
    spacing_lon, spacing_lat, _ = tags[33550]
    px, py, _, longitude, latitude, _ = tags[33922][:6]
    key_directory = tags[34735][4:]
    keys = {key_directory[i]: key_directory[i + 3] for i in range(0, len(key_directory), 4) if key_directory[i + 1] == 0}
    if (keys.get(2048) != 4326 or keys.get(1025) != 2 or
            (cols, rows) != (3600, 3600) or
            not math.isclose(spacing_lon, 1.0 / 3600.0, abs_tol=1e-12) or
            not math.isclose(spacing_lat, 1.0 / 3600.0, abs_tol=1e-12)):
        raise ValueError("Expected an original GLO-30 WGS84 PixelIsPoint COG")
    west = longitude - px * spacing_lon
    north = latitude + py * spacing_lat
    if not (math.isclose(west, expect_west) and math.isclose(north, expect_north)):
        raise ValueError(f"Expected tile west={expect_west} north={expect_north}, got {west}, {north}")
    if tags.get(258) != (32,) or tags.get(259) != (8,) or tags.get(339) != (3,):
        raise ValueError("Remote COG is not tiled Float32 Deflate")
    tw, th = tags[322][0], tags[323][0]
    predictor = tags.get(317, (1,))[0]
    offsets, sizes = tags[324], tags[325]
    tx_count = (cols + tw - 1) // tw
    c0 = max(0, int(math.floor((lon_bounds[0] - west) / spacing_lon)) - 2)
    c1 = min(cols - 1, int(math.ceil((lon_bounds[1] - west) / spacing_lon)) + 2)
    r0 = max(0, int(math.floor((north - lat_bounds[1]) / spacing_lat)) - 2)
    r1 = min(rows - 1, int(math.ceil((north - lat_bounds[0]) / spacing_lat)) + 2)
    tx0, tx1 = c0 // tw, c1 // tw
    ty0, ty1 = r0 // th, r1 // th
    pixels = np.full((rows, cols), np.nan, dtype=np.float32)
    for ty in range(ty0, ty1 + 1):
        for tx in range(tx0, tx1 + 1):
            idx = ty * tx_count + tx
            tile = _decode_single_tile(reader, endian, tw, th, predictor, offsets[idx], sizes[idx])
            y0, x0 = ty * th, tx * tw
            y1, x1 = min(rows, y0 + th), min(cols, x0 + tw)
            pixels[y0:y1, x0:x1] = tile[:y1 - y0, :x1 - x0]
    print(f"Fetched {(tx1 - tx0 + 1) * (ty1 - ty0 + 1)} COG tile(s), {reader.bytes_read / 1024:.1f} KiB transferred")
    return pixels, (west, north, spacing_lon, spacing_lat), {"etag": reader.etag, "content_length": reader.size}


def _decode_deflate_tiles(source, endian, cols, rows, tags):
    """Zero-disk-overhead decoder for tiled Deflate (tag 259=8) Float32 COGs."""
    if tags.get(258) != (32,) or tags.get(259) != (8,) or tags.get(339) != (3,):
        return None
    if 322 not in tags or 323 not in tags or 324 not in tags or 325 not in tags:
        return None
    tw, th = tags[322][0], tags[323][0]
    predictor = tags.get(317, (1,))[0]
    if predictor not in (1, 3):
        return None
    offsets, sizes = tags[324], tags[325]
    tx_count = (cols + tw - 1) // tw
    ty_count = (rows + th - 1) // th
    if len(offsets) != tx_count * ty_count:
        return None
    pixels = np.empty((rows, cols), dtype=np.float32)
    with source.open("rb") as stream:
        for ty in range(ty_count):
            for tx in range(tx_count):
                idx = ty * tx_count + tx
                stream.seek(offsets[idx])
                raw = zlib.decompress(stream.read(sizes[idx]))
                if predictor == 3:
                    b = np.frombuffer(raw, dtype=np.uint8).reshape(th, tw * 4).copy()
                    np.cumsum(b, axis=1, dtype=np.uint8, out=b)
                    planes = b.reshape(th, 4, tw)
                    tile_bytes = np.ascontiguousarray(planes.transpose(0, 2, 1))
                    tile = tile_bytes.view(">f4").reshape(th, tw).astype(np.float32)
                else:
                    tile = np.frombuffer(raw, dtype=endian + "f4").reshape(th, tw)
                y0, x0 = ty * th, tx * tw
                y1, x1 = min(rows, y0 + th), min(cols, x0 + tw)
                pixels[y0:y1, x0:x1] = tile[:y1 - y0, :x1 - x0]
    return pixels


def read_source(source, expect_west, expect_north):
    endian, tags = read_ifd(source, {256, 257, 258, 259, 317, 322, 323, 324, 325, 339, 33550, 33922, 34735})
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
        raise ValueError("Expected an original GLO-30 WGS84 PixelIsPoint COG")
    west = longitude - px * spacing_lon
    north = latitude + py * spacing_lat
    if not (math.isclose(west, expect_west) and math.isclose(north, expect_north)):
        raise ValueError(f"Expected tile west={expect_west} north={expect_north}, got {west}, {north}")
    pixels = _decode_deflate_tiles(source, endian, cols, rows, tags)
    if pixels is not None:
        return pixels, (west, north, spacing_lon, spacing_lat)
    tiffcp = shutil.which("tiffcp")
    if tiffcp is None:
        raise RuntimeError("LibTIFF tiffcp is required to decode the source COG")
    with tempfile.TemporaryDirectory(prefix="dem-crop-") as tmp_dir:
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


def utm_forward(lat, lon, central_meridian):
    latitude = np.deg2rad(lat)
    longitude_offset = np.deg2rad(lon - central_meridian)
    e2 = WGS84_F * (2.0 - WGS84_F)
    ep2 = e2 / (1.0 - e2)
    sin_lat, cos_lat = np.sin(latitude), np.cos(latitude)
    radius = WGS84_A / np.sqrt(1.0 - e2 * sin_lat ** 2)
    tan2 = np.tan(latitude) ** 2
    c = ep2 * cos_lat ** 2
    a = longitude_offset * cos_lat
    m = WGS84_A * (
        (1 - e2 / 4 - 3 * e2 ** 2 / 64 - 5 * e2 ** 3 / 256) * latitude
        - (3 * e2 / 8 + 3 * e2 ** 2 / 32 + 45 * e2 ** 3 / 1024) * np.sin(2 * latitude)
        + (15 * e2 ** 2 / 256 + 45 * e2 ** 3 / 1024) * np.sin(4 * latitude)
        - (35 * e2 ** 3 / 3072) * np.sin(6 * latitude)
    )
    easting = 500000 + 0.9996 * radius * (
        a + (1 - tan2 + c) * a ** 3 / 6
        + (5 - 18 * tan2 + tan2 ** 2 + 72 * c - 58 * ep2) * a ** 5 / 120
    )
    northing = 0.9996 * (
        m + radius * np.tan(latitude) * (
            a ** 2 / 2 + (5 - tan2 + 9 * c + 4 * c ** 2) * a ** 4 / 24
            + (61 - 58 * tan2 + tan2 ** 2 + 600 * c - 330 * ep2) * a ** 6 / 720
        )
    )
    return easting, northing


def utm_inverse(easting, northing, central_meridian):
    lat = northing / 110700.0
    lon = central_meridian + (easting - 500000.0) / (111320.0 * np.cos(np.deg2rad(lat)))
    for _ in range(8):
        ge, gn = utm_forward(lat, lon, central_meridian)
        lat = lat + (northing - gn) / 110700.0
        lon = lon + (easting - ge) / (111320.0 * np.cos(np.deg2rad(lat)))
    ge, gn = utm_forward(lat, lon, central_meridian)
    if np.max(np.hypot(easting - ge, northing - gn)) > 0.001:
        raise ValueError("UTM reprojection did not converge")
    return lon, lat


def resample(pixels, geo, lon, lat):
    west, north, dx, dy = geo
    col, row = (lon - west) / dx, (north - lat) / dy
    x, y = np.floor(col).astype(np.int64), np.floor(row).astype(np.int64)
    rows, cols = pixels.shape
    if ((x < 0) | (y < 0) | (x + 1 >= cols) | (y + 1 >= rows)).any():
        raise ValueError("Requested crop extends outside source tile")
    u, v = col - x, row - y
    values = [pixels[y, x], pixels[y, x + 1], pixels[y + 1, x], pixels[y + 1, x + 1]]
    if any(not np.isfinite(corner).all() or (corner < -1000).any() for corner in values):
        raise ValueError("NoData in requested regional crop")
    return (1 - v) * ((1 - u) * values[0] + u * values[1]) + v * ((1 - u) * values[2] + u * values[3])


def parse_landmark(spec):
    parts = spec.split(":")
    if len(parts) != 3:
        raise ValueError(f"Expected name:lat:lon, got {spec}")
    return parts[0], float(parts[1]), float(parts[2])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("source", type=Path, nargs="?", default=None)
    ap.add_argument("--url", default="", help="Stream intersecting COG tiles via HTTP Range (zero disk overhead)")
    ap.add_argument("--tile", required=True)
    ap.add_argument("--expect-west", type=float, required=True)
    ap.add_argument("--expect-north", type=float, required=True)
    ap.add_argument("--utm-zone", type=int, required=True)
    ap.add_argument("--origin-name", required=True)
    ap.add_argument("--origin-lat", type=float, required=True)
    ap.add_argument("--origin-lon", type=float, required=True)
    ap.add_argument("--half-x", type=int, default=7500)
    ap.add_argument("--half-z", type=int, default=7500)
    ap.add_argument("--step", type=int, default=30)
    ap.add_argument("--landmark", action="append", default=[])
    ap.add_argument("--datum-ring-m", type=str, default="",
                    help="Optional rMin:rMax (m) ring median for vertical datum (avoids DSM tower/tree spikes at origin)")
    ap.add_argument("--out-dir", type=Path, required=True)
    args = ap.parse_args()

    central_meridian = -183.0 + 6.0 * args.utm_zone
    epsg = 32600 + args.utm_zone
    origin_e, origin_n = utm_forward(args.origin_lat, args.origin_lon, central_meridian)
    min_x, max_x = -args.half_x, args.half_x
    min_z, max_z = -args.half_z, args.half_z
    xs = np.arange(min_x, max_x + 1, args.step, dtype=np.float64)
    zs = np.arange(min_z, max_z + 1, args.step, dtype=np.float64)
    lon, lat = utm_inverse(origin_e + xs[None, :], origin_n - zs[:, None], central_meridian)
    remote_meta = None
    if args.url:
        lon_list = [float(lon.min()), float(lon.max()), args.origin_lon]
        lat_list = [float(lat.min()), float(lat.max()), args.origin_lat]
        for spec in args.landmark:
            _, llat, llon = parse_landmark(spec)
            lon_list.append(llon)
            lat_list.append(llat)
        pixels, geo, remote_meta = read_source_url_window(
            args.url, args.expect_west, args.expect_north,
            (min(lon_list), max(lon_list)), (min(lat_list), max(lat_list)),
        )
    else:
        if args.source is None:
            raise ValueError("Provide either source path or --url")
        pixels, geo = read_source(args.source, args.expect_west, args.expect_north)
    origin_raw_y = float(resample(pixels, geo, args.origin_lon, args.origin_lat))
    abs_heights = resample(pixels, geo, lon, lat)

    datum_mode = "origin sample"
    if args.datum_ring_m:
        r0, r1 = (float(p) for p in args.datum_ring_m.split(":"))
        dist = np.hypot(xs[None, :], zs[:, None])
        ring_vals = abs_heights[(dist >= r0) & (dist <= r1)]
        if ring_vals.size == 0:
            raise ValueError("Empty datum ring")
        origin_y = float(np.median(ring_vals))
        datum_mode = f"median ring {r0:g}..{r1:g} m (origin raw={origin_raw_y:.2f} m)"
    else:
        origin_y = origin_raw_y

    heights = (abs_heights - origin_y).astype("<f4")
    if not args.datum_ring_m and abs(float(heights[len(zs) // 2, len(xs) // 2])) > 0.001:
        raise ValueError("Origin misaligned with local height datum")

    header = HEADER.pack(b"LKDEM1\0\0", len(xs), len(zs), min_x, min_z, args.step, args.step)
    data = header + heights.tobytes()

    placement = {
        args.origin_name: {
            "status": "real site origin used as local elevation datum",
            "lat_lon": [args.origin_lat, args.origin_lon],
            "utm_e_n_m": [float(origin_e), float(origin_n)],
            "local_xyz_m": [0.0, 0.0, 0.0],
            "vertical_origin_egm2008_m": origin_y,
            "vertical_datum_mode": datum_mode,
            "origin_raw_dsm_egm2008_m": origin_raw_y,
        }
    }
    for spec in args.landmark:
        name, llat, llon = parse_landmark(spec)
        le, ln = utm_forward(llat, llon, central_meridian)
        ly = float(resample(pixels, geo, llon, llat))
        placement[name] = {
            "status": "approximate real-world site reference",
            "lat_lon": [llat, llon],
            "utm_e_n_m": [float(le), float(ln)],
            "local_xyz_m": [float(le - origin_e), float(ly - origin_y), float(origin_n - ln)],
            "egm2008_m": ly,
        }

    url = args.url if args.url else f"https://copernicus-dem-30m.s3.amazonaws.com/{args.tile}/{args.tile}.tif"
    source_meta = {
        "dataset": "Copernicus DEM GLO-30 digital surface model",
        "tile": args.tile,
        "url": url,
        "catalog": "https://doi.org/10.5270/ESA-c5d3d65",
        "horizontal_crs": "EPSG:4326",
        "vertical_crs": "EPSG:3855 (EGM2008 height)",
        "pixel_registration": "point",
        "spacing_degrees_lon_lat": list(geo[2:]),
    }
    if remote_meta is not None:
        source_meta["fetch_mode"] = "http-range-cog-window"
        source_meta["etag"] = remote_meta["etag"]
        source_meta["content_length"] = remote_meta["content_length"]
    else:
        source_meta["sha256"] = hashlib.sha256(args.source.read_bytes()).hexdigest()
    manifest = {
        "schema": 1,
        "source": source_meta,
        "bake": {
            "asset": "elevation.bin",
            "sha256": hashlib.sha256(data).hexdigest(),
            "horizontal_crs": f"EPSG:{epsg}",
            "sampling": "bilinear from the full-resolution source COG",
            "axes": "+X east, +Y up, +Z south. All values in metres.",
            "width": len(xs),
            "height": len(zs),
            "spacing_xz_m": [args.step, args.step],
            "local_bounds_xz_m": [min_x, min_z, max_x, max_z],
            "utm_bounds_e_n_m": [float(origin_e + min_x), float(origin_n - max_z),
                                 float(origin_e + max_x), float(origin_n - min_z)],
            "wgs84_bounds_lon_lat": [float(lon.min()), float(lat.min()),
                                     float(lon.max()), float(lat.max())],
            "local_height_range_m": [float(heights.min()), float(heights.max())],
        },
        "placement": placement,
    }
    args.out_dir.mkdir(parents=True, exist_ok=True)
    (args.out_dir / "elevation.bin").write_bytes(data)
    (args.out_dir / "elevation.json").write_text(json.dumps(manifest, indent=2, allow_nan=False) + "\n", encoding="utf-8")
    print(f"{len(xs)} x {len(zs)} @ {args.step} m | origin EGM2008={origin_y:.2f} m | local range {heights.min():.2f}..{heights.max():.2f} m")
    for k, v in placement.items():
        if k != args.origin_name:
            print(f"  {k}: xyz={[round(c, 1) for c in v['local_xyz_m']]} (egm={v['egm2008_m']:.2f} m)")


if __name__ == "__main__":
    main()

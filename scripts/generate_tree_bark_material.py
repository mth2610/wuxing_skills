"""Bake a linear RGBA8 bark atlas. Run with Python 3 + NumPy from any directory."""
from pathlib import Path
import struct
import zlib

import numpy as np

OUTPUT = Path(__file__).resolve().parents[1] / "assets/textures/tree_bark_material.png"
SIZE, PAD = 224, 16
Y, X = np.mgrid[:SIZE, :SIZE] / SIZE


def noise(seed, nx, ny, x=X, y=Y):
    """Periodic bicubic-weighted value noise, centered on zero."""
    data = np.random.default_rng(seed).uniform(-1, 1, (ny, nx))
    u, v = x * nx, y * ny
    i, j = np.floor(u).astype(int), np.floor(v).astype(int)
    a, b = u - i, v - j
    a, b = a*a*(3-2*a), b*b*(3-2*b)
    row = lambda k: (1-a)*data[k % ny, i % nx] + a*data[k % ny, (i+1) % nx]
    return (1-b)*row(j) + b*row(j+1)


def tile(height, roughness, tone):
    # Wrapped central differences. Raised edges catch more light than crevices.
    dx, dy = [np.roll(height, 1, axis) - np.roll(height, -1, axis) for axis in (1, 0)]
    scale = 0.5 / np.sqrt(1 + dx*dx + dy*dy)
    data = np.stack([0.5 + dx*scale, 0.5 + dy*scale, roughness, 0.5 + tone], axis=-1)
    pixels = np.rint(np.clip(data, 0, 1)*255).astype(np.uint8)
    return np.pad(pixels, ((PAD, PAD), (PAD, PAD), (0, 0)), mode="wrap")


def cell_edge(nx, ny, x=X, y=Y, seed=21):
    """Periodic Voronoi edge distance (F2 - F1) for split bark plates & fissures."""
    rng = np.random.default_rng(seed)
    jx = rng.uniform(0.12, 0.88, (ny, nx))
    jy = rng.uniform(0.12, 0.88, (ny, nx))
    tx, ty = x * nx, y * ny
    bx, by = np.floor(tx).astype(int), np.floor(ty).astype(int)
    d1 = np.full(tx.shape, 9.0, dtype=np.float64)
    d2 = np.full(tx.shape, 9.0, dtype=np.float64)
    for ox in (-1, 0, 1):
        for oy in (-1, 0, 1):
            cx = (bx + ox) % nx
            cy = (by + oy) % ny
            dx = (bx + ox + jx[cy, cx]) - tx
            dy = (by + oy + jy[cy, cx]) - ty
            d2_cur = dx * dx + dy * dy
            m = d2_cur < d1
            d2 = np.where(m, d1, np.minimum(d2, d2_cur))
            d1 = np.where(m, d2_cur, d1)
    return np.sqrt(d2) - np.sqrt(d1)


def knot_warp(nx, ny, x=X, y=Y, seed=42, prob=0.58):
    """Contoured wood grain deflection + rings around periodic trunk knots."""
    rng = np.random.default_rng(seed)
    active = (rng.uniform(0, 1, (ny, nx)) > (1.0 - prob)).astype(np.float64)
    ox = rng.uniform(-0.22, 0.22, (ny, nx))
    oy = rng.uniform(-0.22, 0.22, (ny, nx))
    gx, gy = x * nx, y * ny
    ix, iy = np.floor(gx).astype(int) % nx, np.floor(gy).astype(int) % ny
    sx = (gx - np.floor(gx)) - 0.5 + ox[iy, ix]
    sy = (gy - np.floor(gy)) - 0.5 + oy[iy, ix]
    rad = np.hypot(sx * 1.38, sy)
    fall = 1.0 - np.clip((rad - 0.045) / 0.255, 0.0, 1.0)
    fall = fall * fall * (3.0 - 2.0 * fall)
    k = active[iy, ix] * fall
    ring = k * (0.14 * np.sin(rad * 64.0) - 0.52 * (1.0 - np.clip((rad - 0.025) / 0.06, 0.0, 1.0)))
    return sx * k * 0.055, ring


def bake():
    # Warp domain around organic trunk knots + low/mid-freq curl so fibres flow naturally.
    kx, knot_h = knot_warp(3, 2, X, Y, seed=42, prob=0.62)
    x = X + kx + .024*noise(1, 6, 4) + .009*noise(2, 17, 10) + .003*noise(3, 57, 48)
    y = Y + .028*noise(4, 7, 5) + .006*noise(5, 22, 21)
    pores = noise(6, 115, 105)
    fibre = noise(7, 86, 18, x, y) + .34*pores
    grain = noise(8, 33, 8, x, y)
    field = noise(9, 10, 8, x, y) + .20*grain + .08*pores
    # Multi-scale periodic Voronoi split bark plates (Dai_Ngan-style ridges & crisp fissures).
    vor_big = cell_edge(11, 4, x, y, seed=21)
    vor_sub = cell_edge(25, 8, x, y, seed=77)
    crack_big = np.exp(-vor_big * 13.0) * np.clip(0.84 + 0.65 * field, 0.2, 1.2)
    crack_sub = np.exp(-vor_sub * 16.0) * np.clip(0.72 + 0.45 * grain, 0.2, 1.1)
    # Furrows have staggered ends, deep split plates, knots, and narrow dark floors.
    channel = np.exp(-((noise(10, 19, 5, x, y) + .19*grain) / .20)**2)
    ridge = .58*grain + .30*fibre - .62*channel*(.88 + .35*field) - .46*crack_big - .22*crack_sub + .42*knot_h
    furrow = tile(.80*ridge, .79 - .18*ridge + .12*crack_big, .34*ridge - .12*crack_big)
    plate_cracks = np.maximum(np.exp(-(field/.11)**2), np.exp(-vor_big * 11.5))
    plate = .26*grain + .24*fibre + .42*np.abs(field) - .78*plate_cracks - .18*crack_sub + .36*knot_h
    plated = tile(.90*plate, .81 - .17*plate + .10*plate_cracks, .38*plate - .10*plate_cracks)
    skin = np.tanh(10*field)
    lip = np.exp(-((field-.14)/.09)**2)
    flakes = .40*skin + .31*lip + .12*fibre - .14*crack_sub
    peeling = tile(.76*flakes, .61 + .14*skin + .09*fibre, .27*lip - .21*skin + .10*fibre)
    marks = np.clip((noise(11, 8, 64, x, y) + .18*pores - .53)*2.8, 0, 1)
    banded = tile(.09*fibre - .40*marks + .14*knot_h, .59 + .18*marks + .08*pores, .08*field - .48*marks)
    moss = np.tanh(3*field)
    mat = .34*ridge + .36*moss + (.32 + .16*moss)*pores
    mossy = tile(.76*mat, .85 + .09*moss + .06*pores, .35*mat)
    silk = noise(12, 77, 3) + .33*noise(13, 35, 2)
    bamboo = tile(.070*silk + .020*pores, .40 + .085*silk, .10*silk + .035*pores)
    # Row-major MapTreeBarkStyle, excluding AUTO. Wrapped gutters protect mip 0..4.
    return np.vstack([np.hstack([furrow, plated, peeling]), np.hstack([banded, mossy, bamboo])])


def chunk(tag, body):
    return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body))


if __name__ == "__main__":
    atlas = bake()
    header = struct.pack(">IIBBBBB", atlas.shape[1], atlas.shape[0], 8, 6, 0, 0, 0)
    rows = b"".join(b"\0" + row.tobytes() for row in atlas)
    OUTPUT.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
                       + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))

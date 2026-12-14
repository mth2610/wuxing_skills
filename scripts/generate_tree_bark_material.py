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


def bake():
    x = X + .025*noise(1, 6, 4) + .009*noise(2, 17, 10) + .002*noise(3, 57, 48)
    y = Y + .025*noise(4, 7, 5) + .006*noise(5, 22, 21)
    pores = noise(6, 115, 105)
    fibre = noise(7, 86, 18, x, y) + .32*pores
    grain = noise(8, 33, 8, x, y)
    field = noise(9, 10, 8, x, y) + .20*grain + .08*pores
    # Furrows have staggered ends and narrow dark floors.
    channel = np.exp(-((noise(10, 19, 5, x, y) + .19*grain) / .20)**2)
    ridge = .65*grain + .28*fibre - channel*(.94 + .39*field)
    furrow = tile(.74*ridge, .78 - .17*ridge, .32*ridge)
    cracks = np.exp(-(field/.11)**2)
    plate = .28*grain + .26*fibre + .47*np.abs(field) - .84*cracks
    plated = tile(.86*plate, .80 - .16*plate, .37*plate)
    skin = np.tanh(10*field)
    lip = np.exp(-((field-.14)/.09)**2)
    flakes = .42*skin + .31*lip + .11*fibre
    peeling = tile(.72*flakes, .62 + .13*skin + .09*fibre, .26*lip - .21*skin + .10*fibre)
    marks = np.clip((noise(11, 8, 64, x, y) + .18*pores - .53)*2.8, 0, 1)
    banded = tile(.08*fibre - .38*marks, .60 + .17*marks + .08*pores, .08*field - .48*marks)
    moss = np.tanh(3*field)
    mat = .36*ridge + .36*moss + (.32 + .16*moss)*pores
    mossy = tile(.72*mat, .84 + .10*moss + .06*pores, .34*mat)
    silk = noise(12, 77, 3) + .33*noise(13, 35, 2)
    bamboo = tile(.065*silk + .018*pores, .43 + .085*silk, .095*silk + .033*pores)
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

"""Bake periodic clay, roof and masonry albedos for VillageKit. Requires NumPy."""
from pathlib import Path
import struct
import zlib

import numpy as np


OUT = Path(__file__).resolve().parents[2] / "assets/textures/village"
SIZE = 512


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def save(name, rgb):
    pixels = np.clip(rgb, 0, 255).astype(np.uint8)
    rows = b"".join(b"\0" + row.tobytes() for row in pixels)
    header = struct.pack(">IIBBBBB", SIZE, SIZE, 8, 2, 0, 0, 0)
    (OUT / (name + ".png")).write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
        + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


def noise(rng, u, v, count):
    field = rng.standard_normal((count, count))
    x, y = u * count, v * count
    i, j = x.astype(int), y.astype(int)
    s, t = x - i, y - j
    a = field[j, i] * (1 - s) + field[j, (i + 1) % count] * s
    b = field[(j + 1) % count, i] * (1 - s) + field[(j + 1) % count, (i + 1) % count] * s
    return a * (1 - t) + b * t


def bake(name, nx, ny, color, seed, roof=False, bond=False):
    rng = np.random.default_rng(seed)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    patina, grit, chips = (noise(rng, u, v, n) for n in (4, 32, 128))
    x = u * nx + 0.009 * grit
    y = v * ny + 0.008 * chips
    if bond:
        x += 0.5 * (np.floor(y) % 2)
    dx = abs(x % 1 - 0.5)
    if roof:
        # Pointed overlapping noses, V increasing downhill.
        y += 0.48 * (2 * dx) ** 1.5
    dy = abs(y % 1 - 0.5)
    edge = np.minimum((0.5 - dx) * SIZE / nx, (0.5 - dy) * SIZE / ny)
    edge += np.minimum(0, chips) * 0.65
    ids = np.floor(y).astype(int) % ny, np.floor(x).astype(int) % nx
    fired = rng.uniform(-1, 1, (ny, nx))[ids]
    shade = 1 + patina * 0.043 + grit * 0.049 + chips * 0.034 + fired * 0.095
    shade += rng.standard_normal(x.shape) * 0.029
    if roof:
        shade *= 0.53 + 0.65 * np.sqrt(y % 1)
    shade *= 1 + 0.11 * np.exp(-((edge - 2.5) ** 2))
    grout = 0.28 if roof else 0.47
    shade *= grout + (1 - grout) * np.clip((edge - 0.63) / 1.62, 0, 1)
    save(name, shade[..., None] * color + fired[..., None] * [5, -2, -4])


def lacquer():
    rng = np.random.default_rng(452)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    warp = noise(rng, u, v, 5)
    grain = noise(rng, (u + 0.004 * warp) % 1, v * 0.05, 160)
    wear = noise(rng, u, v, 14)
    value = 0.87 + 0.035 * warp + 0.056 * grain + 0.024 * wear
    save("lacquer_grain", value[..., None] * [251, 239, 228])


if __name__ == "__main__":
    lacquer()
    bake("fired_square", 8, 8, [179, 107, 80], 651)
    bake("brick_bond", 6, 16, [193, 156, 132], 237, bond=True)
    bake("tile_nose", 10, 12, [128, 87, 69], 346, roof=True)

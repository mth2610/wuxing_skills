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


def rammed_earth():
    rng = np.random.default_rng(719)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    # Periodic horizontal compaction lifts with organic warp and subtle weathering.
    strata = np.sin(2.0 * np.pi * (v * 10.0 + 0.04 * noise(rng, u, v, 8)))
    lift = np.sin(2.0 * np.pi * (v * 28.0 + 0.02 * noise(rng, u, v, 16)))
    broad = noise(rng, u, v, 6)
    grit = noise(rng, u, v, 32)
    fine = noise(rng, u, v, 128)
    # Weathered Red River Delta alluvial loess-clay (muted buff-taupe, not orange brick).
    base = np.array([164.0, 150.0, 126.0])
    silt = np.array([130.0, 120.0, 102.0])
    w = np.clip(0.5 + 0.30 * strata + 0.14 * lift + 0.22 * broad, 0.0, 1.0)[..., None]
    rgb = base * w + silt * (1.0 - w)
    rgb *= (1.0 + 0.07 * grit + 0.05 * fine)[..., None]
    # Subtle lichen/moss weathering patches & sparse weathered terracotta-sherd veins.
    moss_mask = np.clip((noise(rng, u, v, 10) - 0.55) * 0.45, 0.0, 0.28)[..., None]
    rgb = rgb * (1.0 - moss_mask) + np.array([104.0, 114.0, 82.0]) * moss_mask
    band = np.exp(-((np.sin(2.0 * np.pi * v * 4.0)) ** 2) / 0.009)
    sherd_mask = (band > 0.42) & (noise(rng, u, v, 64) > 1.05)
    rgb[sherd_mask] = [154.0, 116.0, 96.0]
    pebble_mask = noise(rng, u, v, 96) > 1.85
    rgb[pebble_mask] = [138.0, 134.0, 122.0]
    save("rammed_earth", rgb)


def bronze_patina():
    rng = np.random.default_rng(883)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    broad = noise(rng, u, v, 6)
    grain = noise(rng, u, v, 32)
    pits = noise(rng, u, v, 96)
    # Dark cast Đông Sơn bronze base with restrained muted verdigris pooling in low grain.
    bronze = np.array([116.0, 94.0, 56.0])
    highlight = np.array([156.0, 130.0, 78.0])
    patina = np.array([78.0, 118.0, 98.0])
    shine = np.clip(0.45 + 0.28 * broad + 0.14 * grain, 0.0, 1.0)[..., None]
    rgb = bronze * (1.0 - shine) + highlight * shine
    verdigris = np.clip((-broad * 0.6 - pits * 0.5) * 0.55, 0.0, 0.62)[..., None]
    rgb = rgb * (1.0 - verdigris) + patina * verdigris
    rgb *= (1.0 + 0.04 * pits)[..., None]
    save("bronze_patina", rgb)


def champa_brick():
    """Dry-laid resin-bonded Binh Dinh terracotta Champa brickwork (tight hairline joints)."""
    rng = np.random.default_rng(1147)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    patina, grit, pores = (noise(rng, u, v, n) for n in (5, 28, 112))
    nx, ny = 6.0, 20.0
    x = u * nx + 0.005 * grit
    y = v * ny + 0.005 * pores
    x += 0.5 * (np.floor(y) % 2)
    dx = np.abs(x % 1.0 - 0.5)
    dy = np.abs(y % 1.0 - 0.5)
    edge = np.minimum((0.5 - dx) * SIZE / nx, (0.5 - dy) * SIZE / ny)
    ids = np.floor(y).astype(int) % int(ny), np.floor(x).astype(int) % int(nx)
    fired = rng.uniform(-1.0, 1.0, (int(ny), int(nx)))[ids]
    # Iconic deep fired terracotta / burnt sienna Champa brick with subtle dark kiln soot
    base = np.array([168.0, 82.0, 56.0])
    shade = 1.0 + patina * 0.07 + grit * 0.055 + pores * 0.045 + fired * 0.11
    rgb = shade[..., None] * base + fired[..., None] * np.array([14.0, 6.0, -4.0])
    # Very tight rubbed brick joints (NO wide white mortar lines!)
    joint = 0.68 + 0.32 * np.clip((edge - 0.25) / 0.85, 0.0, 1.0)
    rgb *= joint[..., None]
    soot = np.clip((noise(rng, u, v, 8) - 0.65) * 0.38, 0.0, 0.28)[..., None]
    rgb = rgb * (1.0 - soot) + np.array([58.0, 38.0, 32.0]) * soot
    save("champa_brick", rgb)


def champa_sandstone():
    """Carved Binh Dinh purple-grey / rose-buff volcanic sandstone blocks."""
    rng = np.random.default_rng(1283)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    broad, grain, fine = (noise(rng, u, v, n) for n in (6, 24, 96))
    nx, ny = 4.0, 8.0
    x = u * nx + 0.008 * grain
    y = v * ny + 0.008 * fine
    x += 0.5 * (np.floor(y) % 2)
    dx = np.abs(x % 1.0 - 0.5)
    dy = np.abs(y % 1.0 - 0.5)
    edge = np.minimum((0.5 - dx) * SIZE / nx, (0.5 - dy) * SIZE / ny)
    ids = np.floor(y).astype(int) % int(ny), np.floor(x).astype(int) % int(nx)
    block_var = rng.uniform(-1.0, 1.0, (int(ny), int(nx)))[ids]
    base = np.array([148.0, 128.0, 122.0])  # distinctive rose-violet Binh Dinh sandstone
    warm = np.array([166.0, 138.0, 114.0])
    w = np.clip(0.5 + 0.35 * broad + 0.15 * block_var, 0.0, 1.0)[..., None]
    rgb = base * (1.0 - w) + warm * w
    rgb *= (1.0 + 0.06 * grain + 0.05 * fine)[..., None]
    seam = 0.60 + 0.40 * np.clip((edge - 0.45) / 1.25, 0.0, 1.0)
    rgb *= seam[..., None]
    save("champa_sandstone", rgb)


def laterite_stone():
    """Porous rust-brown volcanic laterite (da ong) masonry for Do Ban citadel walls."""
    rng = np.random.default_rng(1429)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    broad, grain, pits = (noise(rng, u, v, n) for n in (6, 32, 128))
    nx, ny = 5.0, 10.0
    x = u * nx + 0.012 * grain
    y = v * ny + 0.012 * grain
    x += 0.5 * (np.floor(y) % 2)
    dx = np.abs(x % 1.0 - 0.5)
    dy = np.abs(y % 1.0 - 0.5)
    edge = np.minimum((0.5 - dx) * SIZE / nx, (0.5 - dy) * SIZE / ny)
    base = np.array([118.0, 74.0, 52.0])
    rust = np.array([146.0, 86.0, 54.0])
    w = np.clip(0.5 + 0.32 * broad + 0.18 * grain, 0.0, 1.0)[..., None]
    rgb = base * (1.0 - w) + rust * w
    # Characteristic porous laterite cavities
    pitted = np.where(pits < -0.55, 0.58, 1.0 + 0.06 * pits)
    rgb *= pitted[..., None]
    seam = 0.52 + 0.48 * np.clip((edge - 0.45) / 1.4, 0.0, 1.0)
    rgb *= seam[..., None]
    save("laterite_stone", rgb)


if __name__ == "__main__":
    lacquer()
    bake("fired_square", 8, 8, [179, 107, 80], 651)
    bake("brick_bond", 6, 16, [193, 156, 132], 237, bond=True)
    bake("tile_nose", 10, 12, [128, 87, 69], 346, roof=True)
    rammed_earth()
    bronze_patina()
    champa_brick()
    champa_sandstone()
    laterite_stone()

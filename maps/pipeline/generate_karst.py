"""Bake a repeatable limestone albedo with eroded fractures and calcite wash."""
import numpy as np
from generate_village_materials import noise, save, SIZE


def fracture(rng, u, v, cells):
    # Difference of nearest two seed distances on a torus.
    seeds = rng.uniform(0.04, 0.96, (cells, cells, 2))
    x, y = u * cells, v * cells
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    first = second = np.full_like(u, np.inf)
    for dx in range(-1, 2):
        for dy in range(-1, 2):
            s = seeds[(j + dy) % cells, (i + dx) % cells]
            d = np.hypot(x - i - dx - s[..., 0], y - j - dy - s[..., 1])
            second = np.minimum(np.maximum(first, d), second)
            first = np.minimum(first, d)
    return second - first


def bake():
    rng = np.random.default_rng(73131)
    v, u = (np.indices((SIZE, SIZE)) + 0.5) / SIZE
    n = [noise(rng, u, v, k) for k in (4, 8, 16, 32, 64, 128, 256)]
    warp = sum(field * (0.048 / 2**i) for i, field in enumerate(n))
    x = (u + warp) % 1
    y = (v + 0.6 * warp + 0.038 * noise(rng, u, v, 5)) % 1
    joint = fracture(rng, x, y, 4)
    wash = noise(rng, (u + 0.13 * warp) % 1, np.sin(2 * np.pi * v) / 28 + 0.5, 64)
    coarse = sum(noise(rng, x, y, k) for k in (5, 14, 32, 66, 127))
    seam = (0.42 * np.exp(-joint * 51) + 0.18 * np.exp(-joint * 9)) * np.clip(0.54 + n[1] * 0.47, 0, 1)
    vein = np.exp(-np.abs(noise(rng, x, y, 7)) * 19) * np.clip(0.66 + n[0], 0, 1)
    value = 0.81 + 0.062 * coarse + 0.046 * wash + 0.044 * sum(n[2:]) - seam + 0.18 * vein
    value += 0.056 * rng.standard_normal(u.shape)
    oxide = np.clip(n[0] + n[2] * 0.45, -1, 1)
    save("karst", value[..., None] * [206, 213, 218] + oxide[..., None] * [16, 5, -11])


if __name__ == "__main__":
    bake()

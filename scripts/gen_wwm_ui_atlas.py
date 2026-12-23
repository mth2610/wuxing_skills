#!/usr/bin/env python3
"""Generate Where Winds Meet style Wuxia UI textures (deterministic, straight-alpha).

Outputs under assets/textures/ui/:
  - wwm_ui_atlas.png     (1024x1024 straight-alpha white-RGB mask atlas)
  - wwm_paper_grain.png  (256x256 seamless tileable Xuan rice-paper / raw silk grain)
  - wwm_ink_wash_blob.png(512x256 organic misty ink-wash directional scrim)

All tintable masks strictly store RGB=(255,255,255) so bilinear sampling never
produces dark fringes (see AGENT_CODE_STANDARD.md §3).
"""
from pathlib import Path
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

OUT_DIR = Path(__file__).resolve().parent.parent / "assets" / "textures" / "ui"


def fbm_periodic(h: int, w: int, octaves: int = 4, seed: int = 7) -> np.ndarray:
    """Seamless periodic 2D fBM noise in [0, 1]."""
    rng = np.random.default_rng(seed)
    acc = np.zeros((h, w), dtype=np.float32)
    amp = 0.5
    norm = 0.0
    for o in range(octaves):
        freq_y = max(2, 4 * (2 ** o))
        freq_x = max(2, 4 * (2 ** o))
        grid = rng.random((freq_y, freq_x), dtype=np.float32)
        # Upsample with periodic padding via PIL BICUBIC after 1-tile wrap
        padded = np.tile(grid, (3, 3))
        img = Image.fromarray((padded * 255.0).astype(np.uint8), mode="L")
        up = img.resize((w * 3, h * 3), Image.Resampling.BICUBIC)
        arr = np.asarray(up, dtype=np.float32)[h:h * 2, w:w * 2] / 255.0
        acc += arr * amp
        norm += amp
        amp *= 0.5
    return np.clip(acc / max(norm, 1e-6), 0.0, 1.0)


def fbm_rect(h: int, w: int, octaves: int = 4, seed: int = 13, base_freq: int = 4) -> np.ndarray:
    rng = np.random.default_rng(seed)
    acc = np.zeros((h, w), dtype=np.float32)
    amp = 0.5
    norm = 0.0
    for o in range(octaves):
        fy = max(2, base_freq * (2 ** o))
        fx = max(2, int(round(base_freq * (w / max(h, 1)))) * (2 ** o))
        grid = rng.random((fy, fx), dtype=np.float32)
        up = Image.fromarray((grid * 255.0).astype(np.uint8), mode="L").resize((w, h), Image.Resampling.BICUBIC)
        acc += (np.asarray(up, dtype=np.float32) / 255.0) * amp
        norm += amp
        amp *= 0.52
    return np.clip(acc / max(norm, 1e-6), 0.0, 1.0)


def to_white_rgba(alpha_u8: np.ndarray) -> Image.Image:
    h, w = alpha_u8.shape
    rgba = np.empty((h, w, 4), dtype=np.uint8)
    rgba[..., 0] = 255
    rgba[..., 1] = 255
    rgba[..., 2] = 255
    rgba[..., 3] = alpha_u8
    return Image.fromarray(rgba, mode="RGBA")


def paste_alpha(atlas: np.ndarray, mask: Image.Image, x: int, y: int) -> None:
    arr = np.asarray(mask.convert("L"), dtype=np.uint8)
    h, w = arr.shape
    atlas[y:y + h, x:x + w] = np.maximum(atlas[y:y + h, x:x + w], arr)


def tapered_stroke(draw: ImageDraw.ImageDraw, pts, w_start: float, w_mid: float, w_end: float, val: int = 255):
    """Draw a smooth calligraphic polyline whose width tapers along its path."""
    if len(pts) < 2:
        return
    segs = []
    total = 0.0
    for i in range(len(pts) - 1):
        dx = pts[i + 1][0] - pts[i][0]
        dy = pts[i + 1][1] - pts[i][1]
        d = math.hypot(dx, dy)
        segs.append(d)
        total += d
    if total < 1e-4:
        return
    steps = max(24, int(total * 1.4))
    acc = 0.0
    si = 0
    for s in range(steps + 1):
        dist = (s / steps) * total
        while si < len(segs) - 1 and acc + segs[si] < dist:
            acc += segs[si]
            si += 1
        lt = (dist - acc) / max(segs[si], 1e-6)
        x = pts[si][0] + (pts[si + 1][0] - pts[si][0]) * lt
        y = pts[si][1] + (pts[si + 1][1] - pts[si][1]) * lt
        u = s / steps
        if u < 0.5:
            t = u * 2.0
            w = w_start + (w_mid - w_start) * math.sin(t * math.pi * 0.5)
        else:
            t = (u - 0.5) * 2.0
            w = w_mid + (w_end - w_mid) * (1.0 - math.cos(t * math.pi * 0.5))
        r = max(0.8, w * 0.5)
        draw.ellipse((x - r, y - r, x + r, y + r), fill=val)


def bezier_pts(p0, p1, p2, p3=None, n: int = 36):
    pts = []
    for i in range(n + 1):
        t = i / n
        mt = 1.0 - t
        if p3 is None:
            x = mt * mt * p0[0] + 2 * mt * t * p1[0] + t * t * p2[0]
            y = mt * mt * p0[1] + 2 * mt * t * p1[1] + t * t * p2[1]
        else:
            x = (mt ** 3) * p0[0] + 3 * (mt ** 2) * t * p1[0] + 3 * mt * (t ** 2) * p2[0] + (t ** 3) * p3[0]
            y = (mt ** 3) * p0[1] + 3 * (mt ** 2) * t * p1[1] + 3 * mt * (t ** 2) * p2[1] + (t ** 3) * p3[1]
        pts.append((x, y))
    return pts


def new_ss(w: int, h: int, ss: int = 2):
    img = Image.new("L", (w * ss, h * ss), 0)
    return img, ImageDraw.Draw(img), ss


def finish_ss(img: Image.Image, w: int, h: int) -> Image.Image:
    return img.resize((w, h), Image.Resampling.LANCZOS)


def make_corner_filigree() -> Image.Image:
    """Classical Chinese huiwen / cloud-scroll corner bracket (top-left orientation)."""
    img, dr, ss = new_ss(128, 128, 3)
    def P(x, y): return (x * ss, y * ss)
    # Outer crisp brass frame arms with slight flared finial (padded >=6px from edge)
    tapered_stroke(dr, [P(14, 114), P(14, 14), P(114, 14)], 2 * ss, 5.2 * ss, 2 * ss)
    # Inner stepped huiwen corner fretwork
    dr.line([P(26, 90), P(26, 26), P(90, 26)], fill=230, width=int(2.4 * ss))
    dr.line([P(26, 50), P(50, 50), P(50, 26)], fill=215, width=int(2.2 * ss))
    dr.line([P(38, 38), P(38, 58), P(14, 58)], fill=190, width=int(1.8 * ss))
    dr.line([P(38, 38), P(58, 38), P(58, 14)], fill=190, width=int(1.8 * ss))
    # Corner diamond jewel + outer spear tips
    dr.polygon([P(14, 6), P(22, 14), P(14, 22), P(6, 14)], fill=255)
    dr.polygon([P(38, 33), P(43, 38), P(38, 43), P(33, 38)], fill=240)
    # Delicate cloud-scroll curls trailing down & right
    tapered_stroke(dr, bezier_pts(P(66, 26), P(80, 26), P(85, 36), P(76, 40)), 2.2 * ss, 2.0 * ss, 0.8 * ss, 210)
    tapered_stroke(dr, bezier_pts(P(26, 66), P(26, 80), P(36, 85), P(40, 76)), 2.2 * ss, 2.0 * ss, 0.8 * ss, 210)
    # Tapered outer terminal beads
    dr.ellipse((110 * ss, 11 * ss, 117 * ss, 17 * ss), fill=235)
    dr.ellipse((11 * ss, 110 * ss, 17 * ss, 117 * ss), fill=235)
    return finish_ss(img, 128, 128)


def make_seal_frame() -> Image.Image:
    """Weathered hand-carved cinnabar chop seal border."""
    w = h = 128
    img, dr, ss = new_ss(w, h, 2)
    m = 10 * ss
    # Rounded stone outer stamp frame
    dr.rounded_rectangle((m, m, (w - 10) * ss, (h - 10) * ss), radius=10 * ss, outline=255, width=7 * ss)
    dr.rounded_rectangle((m + 9 * ss, m + 9 * ss, (w - 19) * ss, (h - 19) * ss), radius=5 * ss, outline=220, width=2 * ss)
    # Faint translucent carved background tint inside seal
    dr.rounded_rectangle((m + 11 * ss, m + 11 * ss, (w - 21) * ss, (h - 21) * ss), radius=4 * ss, fill=58)
    out = np.asarray(finish_ss(img, w, h), dtype=np.float32)
    # Stone ink erosion speckles along the stamp impression
    noise = fbm_rect(h, w, octaves=4, seed=41, base_freq=10)
    fine = fbm_rect(h, w, octaves=2, seed=99, base_freq=28)
    edge_chip = np.clip((noise - 0.19) / 0.24, 0.28, 1.0)
    speck = np.where(fine < 0.16, 0.35, 1.0)
    out = np.clip(out * edge_chip * speck, 0, 255).astype(np.uint8)
    return Image.fromarray(out, mode="L")


def make_center_clasp() -> Image.Image:
    """Ornate diamond-lotus clasp for horizontal specular rules."""
    img, dr, ss = new_ss(128, 128, 3)
    cx = cy = 64 * ss
    # Horizontal tapered fins
    dr.polygon([(8 * ss, cy), (34 * ss, cy - 8 * ss), (64 * ss, cy), (34 * ss, cy + 8 * ss)], fill=175)
    dr.polygon([(120 * ss, cy), (94 * ss, cy - 8 * ss), (64 * ss, cy), (94 * ss, cy + 8 * ss)], fill=175)
    # Outer diamond outline
    dr.polygon([(cx, 26 * ss), (98 * ss, cy), (cx, 102 * ss), (30 * ss, cy)], outline=255, width=int(3.2 * ss))
    # Inner lotus star
    dr.polygon([(cx, 38 * ss), (86 * ss, cy), (cx, 90 * ss), (42 * ss, cy)], fill=235)
    dr.polygon([(cx, 49 * ss), (75 * ss, cy), (cx, 79 * ss), (53 * ss, cy)], fill=0)
    dr.polygon([(cx, 54 * ss), (70 * ss, cy), (cx, 74 * ss), (58 * ss, cy)], fill=255)
    return finish_ss(img, 128, 128)


def make_brush_highlight() -> Image.Image:
    """Dry-brush horizontal wash highlight with feathered bristle streaks."""
    w, h = 384, 64
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xx / (w - 1)
    v = (yy - (h - 1) * 0.5) / ((h - 1) * 0.5)  # -1..1
    noise = fbm_rect(h, w, octaves=4, seed=21, base_freq=5)
    # Bristle streaks running horizontally
    bristle = fbm_rect(h, w, octaves=3, seed=77, base_freq=18)
    row_noise = np.repeat(fbm_rect(h, 8, octaves=3, seed=55, base_freq=12), w // 8, axis=1)
    # Smooth left edge + long tapered calligraphic tail right
    env_x = np.clip((u + 0.02) / 0.08, 0, 1) * np.power(np.clip(1.0 - (u - 0.10) / 0.90, 0, 1), 1.35)
    # Slight wave in vertical profile
    wave = 0.08 * np.sin(u * 5.2 + 0.4)
    half_thick = 0.72 * (0.85 + 0.25 * noise)
    env_y = np.exp(-np.power(np.abs(v - wave) / np.maximum(half_thick, 0.2), 2.8))
    dry_edge = np.clip(0.58 + 0.55 * row_noise + 0.22 * (bristle - 0.5), 0.15, 1.0)
    # Strong ink pool along left edge for active-row clarity
    left_pool = np.exp(-np.power((u - 0.06) / 0.12, 2.0)) * 0.22 * np.exp(-v * v * 2.0)
    alpha = np.clip(env_x * env_y * dry_edge + left_pool, 0.0, 1.0)
    # Keep tiny feather on top/bottom edges
    alpha *= np.clip((1.0 - np.abs(v)) / 0.14, 0.0, 1.0)
    return Image.fromarray((alpha * 255).astype(np.uint8), mode="L")


def make_brush_underline() -> Image.Image:
    """Slender tapered dry-brush rule line."""
    w, h = 384, 64
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xx / (w - 1)
    v = (yy - (h - 1) * 0.5) / ((h - 1) * 0.5)
    noise = fbm_rect(h, w, octaves=3, seed=33, base_freq=8)
    env_x = np.power(np.clip(np.sin(u * math.pi), 0.0, 1.0), 0.85)
    center = 0.05 * np.sin(u * math.pi * 2.3)
    width_y = 0.11 + 0.07 * np.sin(u * math.pi * 1.4) + 0.05 * (noise - 0.5)
    stroke = np.exp(-np.power(np.abs(v - center) / np.maximum(width_y, 0.04), 2.2))
    alpha = np.clip(env_x * stroke * (0.85 + 0.3 * noise), 0.0, 1.0)
    return Image.fromarray((alpha * 255).astype(np.uint8), mode="L")


def make_glow_mote() -> Image.Image:
    """Soft luminous silk-gold ember bokeh."""
    s = 128
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32)
    cx = cy = (s - 1) * 0.5
    d = np.hypot(xx - cx, yy - cy) / (s * 0.48)
    halo = np.exp(-d * d * 4.5) * 0.55
    core = np.exp(-d * d * 24.0) * 0.95
    # Subtle star streak
    sx = np.exp(-np.abs(yy - cy) / 2.2) * np.exp(-np.abs(xx - cx) / 28.0) * 0.45
    sy = np.exp(-np.abs(xx - cx) / 2.2) * np.exp(-np.abs(yy - cy) / 28.0) * 0.45
    a = np.clip((halo + core + sx + sy) * np.clip(1.0 - d, 0, 1), 0, 1)
    return Image.fromarray((a * 255).astype(np.uint8), mode="L")


def make_ink_ribbon() -> Image.Image:
    """Painterly horizontal sumi-e ink wash ribbon tapering to wisps at both ends."""
    w, h = 512, 128
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xx / (w - 1)
    v = (yy - (h - 1) * 0.5) / ((h - 1) * 0.5)
    n1 = fbm_rect(h, w, octaves=4, seed=61, base_freq=4)
    n2 = fbm_rect(h, w, octaves=3, seed=88, base_freq=14)
    env_x = np.power(np.clip(np.sin(u * math.pi), 0.0, 1.0), 0.65)
    # Soft organic wobble along edges
    top_edge = -0.78 + 0.14 * (n1 - 0.5)
    bot_edge = 0.78 + 0.14 * (n1 - 0.5)
    inside = np.clip((v - top_edge) / 0.18, 0, 1) * np.clip((bot_edge - v) / 0.18, 0, 1)
    bristle = np.clip(0.76 + 0.30 * (n2 - 0.5) + 0.18 * (n1 - 0.5), 0.35, 1.0)
    # Stronger center spine fading softly near feathered tips
    alpha = np.clip(env_x * inside * bristle, 0.0, 1.0)
    # Feather side extremities completely to zero
    alpha *= np.clip(np.minimum(u, 1.0 - u) / 0.08, 0.0, 1.0)
    return Image.fromarray((alpha * 255).astype(np.uint8), mode="L")


def make_compass_bezel() -> Image.Image:
    """Engraved Feng-Shui luopan compass ring with subtle enso brush halo."""
    s = 256
    img, dr, ss = new_ss(s, s, 2)
    c = s * ss * 0.5
    # Enso soft outer ring
    dr.ellipse((c - 118 * ss, c - 118 * ss, c + 118 * ss, c + 118 * ss), outline=110, width=int(7.0 * ss))
    # Crisp antique double bezel
    dr.ellipse((c - 112 * ss, c - 112 * ss, c + 112 * ss, c + 112 * ss), outline=255, width=int(2.6 * ss))
    dr.ellipse((c - 101 * ss, c - 101 * ss, c + 101 * ss, c + 101 * ss), outline=185, width=int(1.6 * ss))
    dr.ellipse((c - 58 * ss, c - 58 * ss, c + 58 * ss, c + 58 * ss), outline=85, width=int(1.2 * ss))
    # 24 classical mountain/direction tick marks + 8 intercardinal + 4 bold cardinals
    for i in range(24):
        ang = (i / 24.0) * math.tau
        is_card = (i % 6 == 0)
        is_inter = (i % 3 == 0)
        r0 = 91 * ss if is_card else (95 * ss if is_inter else 101 * ss)
        r1 = 112 * ss
        x0, y0 = c + math.cos(ang) * r0, c + math.sin(ang) * r0
        x1, y1 = c + math.cos(ang) * r1, c + math.sin(ang) * r1
        dr.line((x0, y0, x1, y1), fill=255 if is_card else (200 if is_inter else 135),
                width=int((2.8 if is_card else 1.5) * ss))
        if is_card:
            rd = 118 * ss
            cx, cy = c + math.cos(ang) * rd, c + math.sin(ang) * rd
            dr.polygon([(cx, cy - 5 * ss), (cx + 5 * ss, cy), (cx, cy + 5 * ss), (cx - 5 * ss, cy)], fill=255)
    # Apply subtle hand-brushed alpha variation to enso ring
    arr = np.asarray(finish_ss(img, s, s), dtype=np.float32)
    n = fbm_rect(s, s, octaves=3, seed=107, base_freq=7)
    arr *= np.clip(0.84 + 0.24 * n, 0.72, 1.0)
    return Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8), mode="L")


def make_skill_ring() -> Image.Image:
    """Double-beveled circular node frame with 4 lotus cardinal clasps."""
    s = 256
    img, dr, ss = new_ss(s, s, 2)
    c = s * ss * 0.5
    dr.ellipse((c - 110 * ss, c - 110 * ss, c + 110 * ss, c + 110 * ss), outline=255, width=int(4.2 * ss))
    dr.ellipse((c - 98 * ss, c - 98 * ss, c + 98 * ss, c + 98 * ss), outline=150, width=int(1.6 * ss))
    dr.ellipse((c - 90 * ss, c - 90 * ss, c + 90 * ss, c + 90 * ss), outline=90, width=int(1.2 * ss))
    # Subtle beaded diagonal ticks
    for i in range(4):
        ang = (i * 0.5 + 0.25) * math.pi
        dr.ellipse((c + math.cos(ang) * 104 * ss - 3 * ss, c + math.sin(ang) * 104 * ss - 3 * ss,
                    c + math.cos(ang) * 104 * ss + 3 * ss, c + math.sin(ang) * 104 * ss + 3 * ss), fill=215)
    # Cardinal diamond clasps
    for i in range(4):
        ang = i * math.pi * 0.5
        px, py = c + math.cos(ang) * 110 * ss, c + math.sin(ang) * 110 * ss
        r = 8.5 * ss
        dr.polygon([(px, py - r), (px + r, py), (px, py + r), (px - r, py)], fill=255)
        dr.polygon([(px, py - r * 0.45), (px + r * 0.45, py), (px, py + r * 0.45), (px - r * 0.45, py)], fill=0)
    return finish_ss(img, s, s)


def make_skill_diamond() -> Image.Image:
    """Double-beveled antique diamond/lozenge frame with corner studs (Strike Skills 1-5)."""
    s = 256
    img, dr, ss = new_ss(s, s, 2)
    c = s * ss * 0.5
    def diam(r):
        return [(c, c - r * ss), (c + r * ss, c), (c, c + r * ss), (c - r * ss, c)]
    dr.polygon(diam(108), outline=255, width=int(4.0 * ss))
    dr.polygon(diam(94), outline=165, width=int(1.8 * ss))
    # Subtle inner chamfered shadow groove
    dr.polygon(diam(86), outline=80, width=int(1.2 * ss))
    # Corner lotus pearl clasps
    for px, py in diam(108):
        r = 8.5 * ss
        dr.polygon([(px, py - r), (px + r, py), (px, py + r), (px - r, py)], fill=255)
        dr.ellipse((px - 2.6 * ss, py - 2.6 * ss, px + 2.6 * ss, py + 2.6 * ss), fill=0)
    # Small ornate inner bracket bars on each corner tip
    for dx, dy in [(0, -1), (1, 0), (0, 1), (-1, 0)]:
        bx, by = c + dx * 76 * ss, c + dy * 76 * ss
        dr.ellipse((bx - 2.2 * ss, by - 2.2 * ss, bx + 2.2 * ss, by + 2.2 * ss), fill=220)
    return finish_ss(img, s, s)


def make_medallion_ring() -> Image.Image:
    """Sleek thin brushed-bronze medallion ring for top-right HUD & speaker monograms."""
    s = 256
    img, dr, ss = new_ss(s, s, 2)
    c = s * ss * 0.5
    dr.ellipse((c - 114 * ss, c - 114 * ss, c + 114 * ss, c + 114 * ss), outline=115, width=int(5 * ss))
    dr.ellipse((c - 108 * ss, c - 108 * ss, c + 108 * ss, c + 108 * ss), outline=255, width=int(3.2 * ss))
    dr.ellipse((c - 95 * ss, c - 95 * ss, c + 95 * ss, c + 95 * ss), outline=140, width=int(1.5 * ss))
    # Tiny top and bottom diamond accents
    for ang in (-math.pi * 0.5, math.pi * 0.5):
        px, py = c + math.cos(ang) * 108 * ss, c + math.sin(ang) * 108 * ss
        r = 6 * ss
        dr.polygon([(px, py - r), (px + r, py), (px, py + r), (px - r, py)], fill=255)
    return finish_ss(img, s, s)


def make_radial_spotlight() -> Image.Image:
    s = 256
    yy, xx = np.mgrid[0:s, 0:s].astype(np.float32)
    d = np.hypot(xx - (s - 1) * 0.5, yy - (s - 1) * 0.5) / (s * 0.49)
    a = np.power(np.clip(1.0 - d, 0.0, 1.0), 1.85)
    return Image.fromarray((a * 255).astype(np.uint8), mode="L")


def make_bar_ink_frame() -> Image.Image:
    w, h = 256, 128
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xx / (w - 1)
    v = (yy - (h - 1) * 0.5) / ((h - 1) * 0.5)
    env = np.clip(np.sin(u * math.pi), 0, 1) ** 0.4 * np.clip(1.0 - np.abs(v) * 0.95, 0, 1) ** 1.3
    n = fbm_rect(h, w, octaves=3, seed=71, base_freq=6)
    a = np.clip(env * (0.72 + 0.36 * n), 0, 1)
    return Image.fromarray((a * 255).astype(np.uint8), mode="L")


# --- 18 High-Resolution Hand-Crafted Calligraphic Wuxia Icons (128x128) ---
def draw_icon(kind: str) -> Image.Image:
    s = 128
    img, dr, ss = new_ss(s, s, 2)
    def P(x, y): return (x * ss, y * ss)
    sw = 5.6 * ss

    if kind == "SWORD":
        # Jian straight blade pointing upper-right + fuller line + cloud guard + tassel
        dr.polygon([P(102, 18), P(86, 24), P(46, 64), P(58, 76), P(98, 36)], fill=255)
        dr.line([P(96, 24), P(53, 67)], fill=0, width=int(2.2 * ss))
        # Cloud crossguard
        dr.polygon([P(36, 58), P(64, 86), P(56, 92), P(30, 66)], fill=255)
        dr.ellipse((32 * ss, 56 * ss, 44 * ss, 68 * ss), fill=255)
        dr.ellipse((54 * ss, 78 * ss, 66 * ss, 90 * ss), fill=255)
        # Hilt & ring pommel
        tapered_stroke(dr, [P(44, 78), P(26, 96)], 8 * ss, 7 * ss, 6 * ss)
        dr.ellipse((17 * ss, 92 * ss, 32 * ss, 107 * ss), outline=255, width=int(3.6 * ss))
        # Flowing silk tassel (stays comfortably inside cell)
        tapered_stroke(dr, bezier_pts(P(25, 102), P(42, 110), P(56, 96), P(72, 104)), 4.2 * ss, 2.8 * ss, 1.0 * ss, 215)

    elif kind == "FIST":
        # Stylized martial fist emblem + sweeping qi arc
        dr.rounded_rectangle((36 * ss, 34 * ss, 94 * ss, 78 * ss), radius=12 * ss, fill=255)
        # Knuckle grooves (negative space)
        for kx in (50, 65, 80):
            dr.line([P(kx, 34), P(kx, 60)], fill=0, width=int(3.2 * ss))
        # Curled thumb
        dr.rounded_rectangle((30 * ss, 54 * ss, 68 * ss, 70 * ss), radius=7 * ss, outline=0, fill=255, width=int(2.5 * ss))
        # Wrist wrap
        dr.polygon([P(42, 82), P(88, 82), P(82, 102), P(48, 102)], fill=255)
        dr.line([P(45, 92), P(85, 92)], fill=0, width=int(2.4 * ss))
        # Subtle qi crescent around knuckles
        tapered_stroke(dr, bezier_pts(P(22, 54), P(24, 18), P(96, 14), P(108, 42)), 1.5 * ss, 4.0 * ss, 1.0 * ss, 195)

    elif kind == "BAG":
        # Gathered silk Qiankun pouch with cinched neck & tassel
        dr.polygon([P(46, 26), P(82, 26), P(72, 46), P(56, 46)], fill=255)
        dr.ellipse((28 * ss, 44 * ss, 100 * ss, 108 * ss), fill=255)
        # Cinched cord band
        dr.line([P(50, 46), P(78, 46)], fill=0, width=int(3.8 * ss))
        dr.line([P(48, 46), P(80, 46)], fill=255, width=int(2.0 * ss))
        # Lotus diamond embroidery inside pouch
        dr.polygon([P(64, 60), P(79, 76), P(64, 92), P(49, 76)], outline=0, width=int(3.4 * ss))
        dr.polygon([P(64, 68), P(72, 76), P(64, 84), P(56, 76)], fill=0)
        # Hanging knot cord
        tapered_stroke(dr, bezier_pts(P(78, 46), P(98, 52), P(102, 72)), 3.2 * ss, 2.5 * ss, 1.2 * ss, 230)

    elif kind == "SCROLL":
        # Classic bamboo/silk scroll with turned rollers & ribbon tie
        dr.rounded_rectangle((28 * ss, 26 * ss, 100 * ss, 100 * ss), radius=4 * ss, outline=255, width=int(4.8 * ss))
        # Turned top & bottom rollers
        dr.rounded_rectangle((18 * ss, 20 * ss, 110 * ss, 34 * ss), radius=6 * ss, fill=255)
        dr.rounded_rectangle((18 * ss, 94 * ss, 110 * ss, 108 * ss), radius=6 * ss, fill=255)
        # Fine calligraphic vertical ink lines inside scroll
        for lx, y1 in [(44, 78), (58, 84), (72, 72), (86, 82)]:
            tapered_stroke(dr, [P(lx, 44), P(lx, y1)], 3.8 * ss, 3.2 * ss, 1.8 * ss, 225)
        # Hanging seal diamond
        dr.polygon([P(82, 106), P(90, 114), P(82, 122), P(74, 114)], fill=235)

    elif kind == "SHOP":
        # Curved-eave Wuxia pavilion with hanging lantern
        dr.polygon([P(64, 18), P(16, 48), P(30, 50), P(64, 32), P(98, 50), P(112, 48)], fill=255)
        # Sweeping upper ridge finial
        tapered_stroke(dr, bezier_pts(P(14, 48), P(36, 42), P(64, 16)), 2.5 * ss, 4.5 * ss, 4.0 * ss)
        tapered_stroke(dr, bezier_pts(P(114, 48), P(92, 42), P(64, 16)), 2.5 * ss, 4.5 * ss, 4.0 * ss)
        # Lower eave
        dr.polygon([P(64, 42), P(24, 62), P(104, 62)], fill=230)
        # Columns & plinth
        for cx in (36, 92):
            dr.rectangle(((cx - 3.5) * ss, 62 * ss, (cx + 3.5) * ss, 102 * ss), fill=255)
        dr.rectangle((22 * ss, 100 * ss, 106 * ss, 108 * ss), fill=255)
        # Central glowing lantern arch
        dr.rounded_rectangle((52 * ss, 72 * ss, 76 * ss, 100 * ss), radius=10 * ss, outline=255, width=int(3.6 * ss))
        dr.ellipse((58 * ss, 72 * ss, 70 * ss, 86 * ss), fill=225)

    elif kind == "COMPASS":
        # Ancient luopan star compass
        dr.ellipse((18 * ss, 18 * ss, 110 * ss, 110 * ss), outline=255, width=int(4.2 * ss))
        dr.ellipse((28 * ss, 28 * ss, 100 * ss, 100 * ss), outline=165, width=int(1.8 * ss))
        # 4 cardinal star needles
        dr.polygon([P(64, 24), P(55, 64), P(73, 64)], fill=255)
        dr.polygon([P(64, 104), P(55, 64), P(73, 64)], fill=150)
        dr.polygon([P(24, 64), P(64, 57), P(64, 71)], fill=190)
        dr.polygon([P(104, 64), P(64, 57), P(64, 71)], fill=190)
        dr.ellipse((57 * ss, 57 * ss, 71 * ss, 71 * ss), fill=0)
        dr.ellipse((60 * ss, 60 * ss, 68 * ss, 68 * ss), fill=255)

    elif kind == "CROSSED_SWORDS":
        # Crossed jian blades + central lotus hub
        for sign in (-1, 1):
            c = 64
            pts_blade = [(c + sign * 42, 22), (c + sign * 32, 24), (c - sign * 24, 80), (c - sign * 16, 88), (c + sign * 40, 32)]
            dr.polygon([P(x, y) for x, y in pts_blade], fill=255)
            # Crossguard
            dr.line([P(c - sign * 36, 72), P(c - sign * 10, 98)], fill=255, width=int(5.2 * ss))
            # Hilt & pommel
            dr.line([P(c - sign * 24, 86), P(c - sign * 39, 101)], fill=255, width=int(5.8 * ss))
            dr.ellipse(((c - sign * 43 - 5) * ss, 100 * ss, (c - sign * 43 + 5) * ss, 110 * ss), fill=255)
        dr.polygon([P(64, 50), P(78, 64), P(64, 78), P(50, 64)], fill=0)
        dr.polygon([P(64, 54), P(74, 64), P(64, 74), P(54, 64)], fill=255)

    elif kind == "LOTUS":
        # Layered 7-petal sacred lotus blossom
        # Center upright petal
        dr.polygon(bezier_pts(P(64, 90), P(44, 58), P(64, 22)) + bezier_pts(P(64, 22), P(84, 58), P(64, 90)), fill=255)
        # Side petals
        for sx in (-1, 1):
            p = bezier_pts(P(64, 92), P(64 + sx * 42, 68), P(64 + sx * 38, 36)) + \
                bezier_pts(P(64 + sx * 38, 36), P(64 + sx * 14, 56), P(64, 92))
            dr.polygon(p, outline=0, fill=235, width=int(2.2 * ss))
            p2 = bezier_pts(P(64, 94), P(64 + sx * 52, 86), P(64 + sx * 52, 60)) + \
                 bezier_pts(P(64 + sx * 52, 60), P(64 + sx * 28, 72), P(64, 94))
            dr.polygon(p2, outline=0, fill=215, width=int(2.0 * ss))
        # Calm water ripple base
        tapered_stroke(dr, [P(28, 102), P(64, 102), P(100, 102)], 1.2 * ss, 4.4 * ss, 1.2 * ss, 230)
        tapered_stroke(dr, [P(42, 111), P(64, 111), P(86, 111)], 0.8 * ss, 2.8 * ss, 0.8 * ss, 165)

    elif kind == "WIND_BOOT":
        # Sweeping qinggong cloud-gale swirls
        tapered_stroke(dr, bezier_pts(P(16, 46), P(54, 46), P(78, 22), P(96, 32)) +
                       bezier_pts(P(96, 32), P(104, 42), P(88, 52), P(78, 42)), 1.5 * ss, 6.2 * ss, 2.0 * ss, 255)
        tapered_stroke(dr, bezier_pts(P(22, 68), P(68, 68), P(110, 62)), 1.8 * ss, 6.6 * ss, 1.2 * ss, 240)
        tapered_stroke(dr, bezier_pts(P(34, 88), P(68, 86), P(84, 104), P(68, 110)), 1.4 * ss, 5.2 * ss, 1.5 * ss, 215)

    elif kind == "POTION":
        # Classic double-bulb Wuxia wine gourd (hồ lô)
        dr.ellipse((43 * ss, 24 * ss, 85 * ss, 62 * ss), fill=255)
        dr.ellipse((32 * ss, 54 * ss, 96 * ss, 112 * ss), fill=255)
        # Neck stopper
        dr.rounded_rectangle((56 * ss, 14 * ss, 72 * ss, 29 * ss), radius=4 * ss, fill=255)
        # Tied waist cord (negative space + knot ribbon)
        dr.line([P(40, 56), P(88, 56)], fill=0, width=int(4.2 * ss))
        tapered_stroke(dr, bezier_pts(P(80, 56), P(102, 60), P(106, 78)), 3.2 * ss, 2.5 * ss, 1.2 * ss, 230)
        # Subtle highlight crescent on belly
        tapered_stroke(dr, bezier_pts(P(46, 74), P(44, 88), P(56, 98)), 1.8 * ss, 3.8 * ss, 1.2 * ss, 0)

    elif kind == "SHIELD_PK":
        # Antique pointed bronze buckler
        pts = [P(64, 16), P(104, 30), P(98, 72), P(64, 112), P(30, 72), P(24, 30)]
        dr.polygon(pts, outline=255, width=int(5.2 * ss))
        in_pts = [P(64, 28), P(92, 39), P(87, 68), P(64, 98), P(41, 68), P(36, 39)]
        dr.polygon(in_pts, fill=145)
        # Raised center boss + vertical rib
        dr.line([P(64, 26), P(64, 100)], fill=255, width=int(3.6 * ss))
        dr.polygon([P(64, 48), P(79, 62), P(64, 76), P(49, 62)], fill=255)
        dr.polygon([P(64, 56), P(71, 62), P(64, 68), P(57, 62)], fill=0)

    elif kind == "SPARK_EVENT":
        # 4-point celestial star flare with curved concave rays
        pts = []
        for i in range(8):
            ang = i * (math.pi * 0.25) - math.pi * 0.5
            r = 46 if (i % 2 == 0) else 12
            pts.append(P(64 + math.cos(ang) * r, 64 + math.sin(ang) * r))
        dr.polygon(pts, fill=255)
        # Tiny companion star sparks
        for sx, sy, sr in [(96, 30, 9), (28, 94, 7)]:
            sp = []
            for i in range(8):
                a = i * math.pi * 0.25
                rr = sr if i % 2 == 0 else sr * 0.3
                sp.append(P(sx + math.cos(a) * rr, sy + math.sin(a) * rr))
            dr.polygon(sp, fill=220)

    elif kind == "CHAT":
        # Chamfered silk dialogue slip
        pts = [P(28, 28), P(100, 28), P(108, 36), P(108, 76), P(100, 84),
               P(56, 84), P(36, 104), P(40, 84), P(28, 84), P(20, 76), P(20, 36)]
        dr.polygon(pts, outline=255, width=int(4.8 * ss))
        tapered_stroke(dr, [P(36, 48), P(90, 48)], 2.8 * ss, 3.6 * ss, 2.0 * ss, 225)
        tapered_stroke(dr, [P(36, 65), P(74, 65)], 2.8 * ss, 3.4 * ss, 1.8 * ss, 200)

    elif kind == "MIC":
        # Classical jade chime / voice capsule
        dr.rounded_rectangle((46 * ss, 20 * ss, 82 * ss, 72 * ss), radius=18 * ss, outline=255, width=int(5.0 * ss))
        dr.arc((34 * ss, 42 * ss, 94 * ss, 86 * ss), start=0, end=180, fill=255, width=int(4.4 * ss))
        dr.line([P(64, 86), P(64, 104)], fill=255, width=int(4.6 * ss))
        dr.line([P(46, 104), P(82, 104)], fill=255, width=int(4.6 * ss))

    elif kind == "GEAR":
        # Octagonal bronze astrolabe / plum-blossom wheel
        dr.ellipse((42 * ss, 42 * ss, 86 * ss, 86 * ss), outline=255, width=int(5.2 * ss))
        dr.ellipse((55 * ss, 55 * ss, 73 * ss, 73 * ss), fill=255)
        for i in range(8):
            a = i * math.pi * 0.25
            x0, y0 = 64 + math.cos(a) * 26, 64 + math.sin(a) * 26
            x1, y1 = 64 + math.cos(a) * 44, 64 + math.sin(a) * 44
            dr.line([P(x0, y0), P(x1, y1)], fill=255, width=int(7.2 * ss))
            dr.ellipse(((x1 - 3) * ss, (y1 - 3) * ss, (x1 + 3) * ss, (y1 + 3) * ss), fill=255)
        dr.ellipse((58 * ss, 58 * ss, 70 * ss, 70 * ss), fill=0)

    elif kind == "CLOSE":
        # Tapered calligraphic brush X
        tapered_stroke(dr, [P(30, 30), P(64, 64), P(98, 98)], 3.2 * ss, 7.6 * ss, 3.2 * ss, 255)
        tapered_stroke(dr, [P(98, 30), P(64, 64), P(30, 98)], 3.2 * ss, 7.6 * ss, 3.2 * ss, 255)

    elif kind == "LOCK":
        # Ancient bronze padlock
        dr.arc((40 * ss, 18 * ss, 88 * ss, 68 * ss), start=180, end=360, fill=255, width=int(6.2 * ss))
        dr.rounded_rectangle((28 * ss, 50 * ss, 100 * ss, 106 * ss), radius=8 * ss, fill=255)
        dr.ellipse((56 * ss, 66 * ss, 72 * ss, 82 * ss), fill=0)
        dr.polygon([P(60, 76), P(68, 76), P(71, 93), P(57, 93)], fill=0)

    elif kind == "EYE":
        # Sweeping phoenix-eye ink stroke
        top = bezier_pts(P(14, 64), P(44, 30), P(84, 30), P(114, 64))
        bot = bezier_pts(P(114, 64), P(84, 98), P(44, 98), P(14, 64))
        tapered_stroke(dr, top, 2.0 * ss, 6.2 * ss, 2.0 * ss, 255)
        tapered_stroke(dr, bot, 2.0 * ss, 5.2 * ss, 2.0 * ss, 235)
        dr.ellipse((46 * ss, 46 * ss, 82 * ss, 82 * ss), outline=255, width=int(4.2 * ss))
        dr.ellipse((55 * ss, 55 * ss, 73 * ss, 73 * ss), fill=255)
        dr.ellipse((58 * ss, 55 * ss, 65 * ss, 62 * ss), fill=0)

    elif kind == "PETAL":
        # Graceful slender bamboo leaf / drifting petal
        p = bezier_pts(P(18, 92), P(38, 42), P(78, 34), P(110, 32)) + \
            bezier_pts(P(110, 32), P(82, 68), P(50, 82), P(18, 92))
        dr.polygon(p, fill=255)
        tapered_stroke(dr, bezier_pts(P(22, 88), P(58, 60), P(96, 40)), 1.0 * ss, 1.8 * ss, 0.8 * ss, 0)

    elif kind == "CLOUD_KNOT":
        # Tiny decorative cloud scroll accent
        tapered_stroke(dr, bezier_pts(P(12, 68), P(44, 68), P(58, 36), P(80, 44)) +
                       bezier_pts(P(80, 44), P(92, 52), P(86, 72), P(72, 68)) +
                       bezier_pts(P(72, 68), P(100, 74), P(116, 68)), 1.5 * ss, 5.2 * ss, 1.5 * ss, 255)

    return finish_ss(img, s, s)


def build_atlas() -> None:
    atlas = np.zeros((1024, 1024), dtype=np.uint8)

    # Row 0 (y=0..127)
    paste_alpha(atlas, make_corner_filigree(), 0, 0)
    paste_alpha(atlas, make_seal_frame(), 128, 0)
    paste_alpha(atlas, make_center_clasp(), 256, 0)
    paste_alpha(atlas, make_brush_highlight(), 384, 0)
    paste_alpha(atlas, make_brush_underline(), 384, 64)
    paste_alpha(atlas, make_glow_mote(), 768, 0)

    # Row 1 (y=128..383)
    paste_alpha(atlas, make_ink_ribbon(), 0, 128)
    paste_alpha(atlas, make_compass_bezel(), 512, 128)
    paste_alpha(atlas, make_skill_ring(), 768, 128)

    # Row 2 (y=256..511, left half)
    paste_alpha(atlas, make_skill_diamond(), 0, 256)
    paste_alpha(atlas, make_medallion_ring(), 256, 256)

    # Icons Row 3..5 (y=512..895)
    icons = [
        ("SWORD",          0, 512),
        ("FIST",         128, 512),
        ("BAG",          256, 512),
        ("SCROLL",       384, 512),
        ("SHOP",         512, 512),
        ("COMPASS",      640, 512),
        ("CROSSED_SWORDS",768, 512),
        ("LOTUS",        896, 512),
        ("WIND_BOOT",      0, 640),
        ("POTION",       128, 640),
        ("SHIELD_PK",    256, 640),
        ("SPARK_EVENT",  384, 640),
        ("CHAT",         512, 640),
        ("MIC",          640, 640),
        ("GEAR",         768, 640),
        ("CLOSE",        896, 640),
        ("LOCK",           0, 768),
        ("EYE",          128, 768),
        ("PETAL",        256, 768),
        ("CLOUD_KNOT",   384, 768),
    ]
    for kind, ix, iy in icons:
        paste_alpha(atlas, draw_icon(kind), ix, iy)

    paste_alpha(atlas, make_radial_spotlight(), 512, 768)
    paste_alpha(atlas, make_bar_ink_frame(), 768, 768)

    to_white_rgba(atlas).save(OUT_DIR / "wwm_ui_atlas.png")
    print("Wrote wwm_ui_atlas.png (1024x1024)")


def build_paper_grain() -> None:
    """Seamless 256x256 Xuan rice-paper & silk weave texture (neutral white RGB, subtle alpha)."""
    s = 256
    coarse = fbm_periodic(s, s, octaves=4, seed=11)
    fine = fbm_periodic(s, s, octaves=3, seed=29)
    rng = np.random.default_rng(17)
    # Subtle horizontal & vertical raw-silk weft/warp threads
    h_fibers = rng.normal(0.0, 1.0, (s, 1)).astype(np.float32)
    h_fibers = np.asarray(Image.fromarray(np.clip((h_fibers * 0.18 + 0.5) * 255, 0, 255).astype(np.uint8), "L")
                          .resize((s, s), Image.Resampling.BILINEAR), dtype=np.float32) / 255.0
    v_fibers = rng.normal(0.0, 1.0, (1, s)).astype(np.float32)
    v_fibers = np.asarray(Image.fromarray(np.clip((v_fibers * 0.18 + 0.5) * 255, 0, 255).astype(np.uint8), "L")
                          .resize((s, s), Image.Resampling.BILINEAR), dtype=np.float32) / 255.0
    tex = 0.42 * coarse + 0.28 * fine + 0.16 * h_fibers + 0.14 * v_fibers
    # Organic tiny flecks of mulberry fiber
    flecks = (rng.random((s, s)) > 0.996).astype(np.float32) * 0.55
    fleck_img = Image.fromarray((np.clip(flecks, 0, 1) * 255).astype(np.uint8), "L").filter(ImageFilter.GaussianBlur(0.8))
    tex = np.clip(tex + np.asarray(fleck_img, dtype=np.float32) / 255.0 * 0.35, 0.0, 1.0)
    # Remap to pleasant contrast range [15..255] inside alpha (tint alpha controls final opacity)
    alpha = np.clip((tex - 0.18) / 0.72, 0.0, 1.0)
    rgba = np.empty((s, s, 4), dtype=np.uint8)
    rgba[..., 0] = 248
    rgba[..., 1] = 238
    rgba[..., 2] = 216
    rgba[..., 3] = (alpha * 255).astype(np.uint8)
    Image.fromarray(rgba, mode="RGBA").save(OUT_DIR / "wwm_paper_grain.png")
    print("Wrote wwm_paper_grain.png (256x256)")


def build_ink_wash_blob() -> None:
    """512x256 directional organic sumi-e ink scrim fading smoothly right/top/bottom."""
    w, h = 512, 256
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    u = xx / (w - 1)
    v = yy / (h - 1)
    n = fbm_rect(h, w, octaves=4, seed=47, base_freq=4)
    # Strong left side fading organically with ink wisps to the right
    x_fade = np.power(np.clip(1.0 - (u + (n - 0.5) * 0.24), 0.0, 1.0), 1.45)
    y_fade = np.clip(np.sin(v * math.pi), 0.0, 1.0) ** 0.45
    alpha = np.clip(x_fade * y_fade * (0.85 + 0.22 * n), 0.0, 1.0)
    # Ensure edges fade to 0 on right/top/bottom
    alpha *= np.clip((1.0 - u) / 0.10, 0, 1) * np.clip(np.minimum(v, 1.0 - v) / 0.10, 0, 1)
    to_white_rgba((alpha * 255).astype(np.uint8)).save(OUT_DIR / "wwm_ink_wash_blob.png")
    print("Wrote wwm_ink_wash_blob.png (512x256)")


def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    build_atlas()
    build_paper_grain()
    build_ink_wash_blob()


if __name__ == "__main__":
    main()

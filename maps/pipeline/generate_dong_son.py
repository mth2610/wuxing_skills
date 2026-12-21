"""Bake original Cổ Loa I relief and a repeating boat panel for VillageKit.

Run with NumPy and Pillow. Catalogue and interpretive limits in maps/docs/API.md.
The face occupies the first 1024 rows. One repeat of the shoulder and waist
occupies the remaining 512 rows, with gutters between UV islands.
"""
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

DEST = Path(__file__).resolve().parents[2] / "assets/textures/village/dong_son.png"
# Ring boundaries in texels, inside out. Radial widths are artistic choices.
RADII = [122, 131, 147, 168, 184, 194, 296, 314, 387, 397, 412, 429, 446, 462, 473, 490]


def processions():
    # Unroll one half-turn, with outward heads at the top and travel to the left.
    strip = Image.new("L", (1536, 200))
    pen = ImageDraw.Draw(strip)
    def line(*points, w=6):
        pen.line(points, 255, w, joint="curve")

    def dancer(x, y, scale):
        def p(u, v):
            return x + scale*u, y + scale*v
        line(p(-26, 128), p(-10, 96), p(0, 88), p(23, 118), p(36, 118))
        line(p(-31, 31), p(-25, 61), p(-5, 46), p(26, 66), p(34, 42))
        pen.polygon([p(-18, 92), p(-7, 39), p(6, 39), p(22, 92)], 255)
        line(p(-7, 75), p(9, 75), w=3)
        pen.ellipse([p(-13, 19), p(8, 40)], 255)
        for i in range(3):
            line(p(-8+i*6, 24), p(10+i*10, -13-i*4), p(20+i*10, -18-i*4), w=4)

    for x in range(44, 496, 92):
        dancer(x, 46, 1)
    # Raised house, seated pair, bird on ridge.
    for x in (555, 685, 816):
        line((x, 75), (x, 185))
    line((530, 139), (842, 139), w=10)
    pen.polygon([(505, 21), (564, 50), (685, 57), (801, 50), (862, 21),
                 (813, 84), (558, 84)], 255)
    line((664, 40), (685, 34), (709, 40), (735, 28))
    line((686, 34), (676, 20), (646, 18), w=5)
    for x, sign in [(593, 1), (778, -1)]:
        pen.ellipse((x-9, 88, x+9, 106), 255)
        line((x, 102), (x, 129), (x+25*sign, 113), (x+42*sign, 132))
    # Drum players and stands.
    for x in (909, 981, 1053):
        dancer(x, 28, .60)
        line((x-19, 55), (x-10, 120), w=4)
        pen.polygon([(x-26, 113), (x+24, 113), (x+15, 148),
                     (x+24, 180), (x-26, 180), (x-16, 148)], 255)
    pen.pieslice((1100, 26, 1280, 206), 180, 360, 255)
    for x in (1115, 1265):
        line((x, 112), (x, 179))
    line((1100, 146), (1280, 146))
    for x, sign in [(1330, 1), (1488, -1)]:
        dancer(x, 56, .94)
        line((x+sign*28, 36), (x+sign*68, 150))
    line((1376, 142), (1387, 179), (1431, 179), (1442, 142), w=11)
    return np.asarray(strip)


def bird():
    im = Image.new("L", (256, 128))
    p = ImageDraw.Draw(im)
    p.polygon([(0, 52), (69, 42), (103, 64), (151, 61), (238, 36),
               (181, 76), (243, 100), (135, 87), (97, 82), (62, 54)], 255)
    for i in range(4):
        p.line([(115+9*i, 67), (142+13*i, 12+3*i)], 255, 6)
    p.ellipse((58, 46, 65, 52), 0)
    return np.asarray(im)


def face():
    y, x = np.mgrid[-512:512, -512:512] + .5
    r, a = np.hypot(x, y), np.arctan2(y, x)
    def wave(n):
        return (a * n / (2*np.pi)) % 1
    sector = np.abs(wave(14)-.5)*2
    relief = (r < 48 + 73 * sector**2).astype(float)
    eye = np.hypot((sector-.24)*26, (r-90)*.48)
    relief += ((r > 61) & (r < 114) & ((eye < 2) | (abs(eye-5) < 1) |
               (abs(sector-.078) < .025) | (abs(sector-.54) < .03)))
    for n, (lo, hi) in enumerate(zip(RADII, RADII[1:]), 1):
        u = (r-lo)/(hi-lo)
        if n in (6, 8):
            strip = processions() if n == 6 else bird()
            i = np.clip((1-u)*len(strip), 0, len(strip)-1).astype(int)
            j = (wave(2 if n == 6 else 16)*strip.shape[1]).astype(int)
            mask = strip[i, j] > 0
        elif n in (1, 5, 9, 14):
            mask = np.hypot(wave(round(lo*.76))-.5, u-.5) < .20
        elif n in (2, 4, 7, 11, 12):
            v = wave(round(lo*.32))-.5
            d = np.hypot(v*1.32, u-.5)
            mask = (abs(d-.32) < .065) | (d < .09) | (abs(u-.5-(v-.5*np.sign(v))) < .065)
        elif n == 3:
            mask = abs(wave(58)-.5-.26*np.sin(2*np.pi*u)) < .085
        else:
            mask = abs(u-.15-1.4*abs(wave(155)-.5)) < .10
        relief[(u > .1) & (u < .9) & mask] = 1
        relief[abs(r-lo) < 1.2] = .85
    relief[(abs(r-491) < 2) | (abs(r-496) < 1.5)] = 1
    return relief


def mantle():
    im = Image.new("L", (1024, 512))
    p = ImageDraw.Draw(im)
    for y in [16, 28, 51, 75, 89, 102, 371, 385, 490]:
        p.line((0, y, 1024, y), 255, 6)
    for x in range(0, 1024, 32):
        for y in (40, 63):
            p.ellipse((x+7, y-8, x+23, y+8), outline=255, width=4)
        p.ellipse((x+10, 312, x+18, 321), 255)
    # Swept bow and stern, planked hull, crew, oars and wading bird.
    p.polygon([(32, 128), (154, 248), (625, 248), (764, 162), (676, 271),
               (618, 305), (156, 305), (101, 281)], 255)
    for x in range(180, 620, 74):
        p.line((x, 266, x+28, 289, x+56, 266), 0, 6)
        p.line((x, 194, x-60, 353), 255, 9)
        p.line((x, 243, x+12, 175, x-30, 212), 255, 12)
        p.ellipse((x+1, 148, x+25, 174), 255)
        p.line((x+12, 151, x+39, 117), 255, 7)
    p.line((735, 153, 852, 138, 866, 211, 906, 244, 1006, 193), 255, 13)
    p.polygon([(859, 213), (968, 211), (924, 266), (884, 257)], 255)
    for x in (905, 925):
        p.line((x, 246, x-12, 318, x-42, 340), 255, 8)
    for x in (22, 52, 82, 942, 972, 1002):
        p.line((x, 388, x, 493), 255, 10)
    return np.asarray(im)/255.


def bake():
    h = np.vstack([face(), mantle()])
    rng = np.random.default_rng(1982)
    def grain(size):
        a = rng.standard_normal((size*3//2, size)).astype('f')
        return np.asarray(Image.fromarray(a).resize((1024, 1536), Image.Resampling.BICUBIC))
    wear = .5*grain(9) + .39*grain(48) + .18*grain(182) + .085*grain(1024)
    patina = np.clip(.32 + wear*.55 - h*.45, 0, 1)[..., None]
    color = (1-patina)*[119, 76, 39] + patina*[34, 76, 66]
    dy, dx = np.gradient(h)
    color += (h*105 + (dx+dy)*38 + grain(1024)*4 + wear*8)[..., None]
    return Image.fromarray(np.clip(color, 0, 255).astype('uint8'))


if __name__ == "__main__":
    bake().save(DEST)

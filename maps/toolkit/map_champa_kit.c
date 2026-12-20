// maps/toolkit/map_champa_kit.c
// Reusable, Map-Agnostic Champa Architecture & Craft Toolkit (Bình Định / Vijaya style).
// Strict C99, backend-agnostic VillageBake_* emitters, zero map-specific hardcoding.

#include "maps/toolkit/map_champa_kit.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>

static VillageKitContext s_chCtx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.5f, -0.7f, -0.4f},
    .directLight = 1.0f,
};

// Authentic Binh Dinh Champa material palette
static const Color kChBrick      = {224, 210, 200, 255}; // multiplies champa_brick.png terracotta
static const Color kChBrickDark  = {186, 166, 156, 255};
static const Color kChBrickHi    = {240, 224, 210, 255};
static const Color kChSand       = {206, 188, 178, 255}; // multiplies champa_sandstone.png violet-buff
static const Color kChSandDark   = {156, 140, 136, 255};
static const Color kChSandHi     = {216, 198, 186, 255};
// Pre-baked solid vertex colors for UNTEXTURED cylinders/spheres (no texture multiply -> never pale white!)
static const Color kChBrickSolid     = {152,  72,  48, 255};
static const Color kChBrickDarkSolid = {108,  50,  34, 255};
static const Color kChSandSolid      = {138, 118, 110, 255};
static const Color kChSandDarkSolid  = { 98,  84,  80, 255};
static const Color kChSandHiSolid    = {160, 138, 126, 255};
static const Color kChLaterite   = {216, 200, 190, 255}; // multiplies laterite_stone.png
static const Color kChVoidDark   = { 24,  18,  16, 255};
static const Color kChWoodDark   = { 72,  48,  34, 255};
static const Color kChWood       = {112,  76,  52, 255};
static const Color kChGoldCloth  = {206, 146,  62, 255};
static const Color kChRedCloth   = {164,  48,  38, 255};

void ChampaKit_SetContext(const VillageKitContext *ctx)
{
    if (ctx) s_chCtx = *ctx;
}

static inline Color ChTint(Color c)
{
    return ColorTint(c, s_chCtx.propTint);
}

static inline Vector3 ChLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 p)
{
    return (Vector3){
        origin.x + p.x * cosY + p.z * sinY,
        origin.y + p.y,
        origin.z - p.x * sinY + p.z * cosY
    };
}

static inline Vector3 ChRotDir(float cosY, float sinY, Vector3 n)
{
    return (Vector3){n.x * cosY + n.z * sinY, n.y, -n.x * sinY + n.z * cosY};
}

static void ChQuad(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                   Vector2 uva, Vector2 uvb, Vector2 uvc, Vector2 uvd,
                   Vector3 normal, Color baseColor)
{
    const Color col = VillageKit_FaceTint(ChTint(baseColor), normal);
    VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
}

static void ChBox(Vector3 origin, float cosY, float sinY,
                  float x, float y, float z, float w, float h, float d,
                  VillageKitTexId texId, Color color)
{
    if (w <= 0.005f || h <= 0.005f || d <= 0.005f) return;
    const Texture2D tex = s_chCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(texId);
    const float inv = tex.id ? (1.0f / fmaxf(VillageKit_GetArchTexMeters(texId), 0.25f)) : 1.0f;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const Vector3 p000 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z - hd});
    const Vector3 p100 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z - hd});
    const Vector3 p101 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z + hd});
    const Vector3 p001 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z + hd});
    const Vector3 p010 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z - hd});
    const Vector3 p110 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z - hd});
    const Vector3 p111 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z + hd});
    const Vector3 p011 = ChLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z + hd});

    const float uW = w * inv, uD = d * inv, uH = h * inv;
    ChQuad(tex, p001, p101, p111, p011, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           ChRotDir(cosY, sinY, (Vector3){0,0,1}), color);
    ChQuad(tex, p100, p000, p010, p110, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           ChRotDir(cosY, sinY, (Vector3){0,0,-1}), color);
    ChQuad(tex, p101, p100, p110, p111, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           ChRotDir(cosY, sinY, (Vector3){1,0,0}), color);
    ChQuad(tex, p000, p001, p011, p010, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           ChRotDir(cosY, sinY, (Vector3){-1,0,0}), color);
    ChQuad(tex, p011, p111, p110, p010, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uD}, (Vector2){0,uD},
           (Vector3){0,1,0}, color);
}

static void ChPost(Vector3 origin, float cosY, float sinY,
                   Vector3 a, Vector3 b, float rBot, float rTop, int sides, Color color)
{
    VillageBake_EmitCylinderEx(ChLocalToWorld(origin, cosY, sinY, a),
                               ChLocalToWorld(origin, cosY, sinY, b),
                               rBot, rTop, sides, ChTint(color));
}

// Soaring spearhead Champa Kala-Makara arch / leaf tympanum (vòm cửa lá đề)
// placed on a local +Z face centered at (0, baseY, faceZ).
static void ChEmitSpearArch(Vector3 origin, float cosY, float sinY,
                            float faceZ, float baseY, float width, float height,
                            float depth, bool isOpenPortal, bool glowInside)
{
    const float postW = fmaxf(width * 0.16f, 0.22f);
    const float openingW = width - postW * 2.0f;
    const float postH = height * 0.50f;

    // Stepped sandstone flanking jamb pilasters
    for (int s = -1; s <= 1; s += 2) {
        const float px = (float)s * (openingW * 0.5f + postW * 0.5f);
        ChBox(origin, cosY, sinY, px, baseY, faceZ + depth * 0.5f, postW, postH, depth,
              VK_TEX_CHAMPA_SANDSTONE, kChSand);
        ChBox(origin, cosY, sinY, px, baseY, faceZ + depth * 0.65f, postW * 0.72f, postH * 0.92f, depth * 0.5f,
              VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
        // Pilaster capital
        ChBox(origin, cosY, sinY, px, baseY + postH, faceZ + depth * 0.55f, postW * 1.25f, 0.22f, depth * 1.2f,
              VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    }

    // Sanctuary interior slab (deep dark open doorway, glowing core for fictional tower, or blind brick door)
    if (isOpenPortal) {
        ChBox(origin, cosY, sinY, 0.0f, baseY, faceZ + depth * 0.12f, openingW, postH, 0.22f,
              VK_TEX_CHAMPA_BRICK, glowInside ? (Color){245, 148, 52, 255} : kChVoidDark);
        // Sandstone lintel
        ChBox(origin, cosY, sinY, 0.0f, baseY + postH, faceZ + depth * 0.45f, width * 1.06f, 0.28f, depth * 1.08f,
              VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    } else {
        // Blind false door (cửa giả) — stepped recessed brick panel
        ChBox(origin, cosY, sinY, 0.0f, baseY, faceZ + depth * 0.22f, openingW, postH, depth * 0.42f,
              VK_TEX_CHAMPA_BRICK, kChBrickDark);
        ChBox(origin, cosY, sinY, 0.0f, baseY + 0.12f, faceZ + depth * 0.42f, openingW * 0.14f, postH - 0.24f, 0.14f,
              VK_TEX_CHAMPA_SANDSTONE, kChSand);
        ChBox(origin, cosY, sinY, 0.0f, baseY + postH, faceZ + depth * 0.45f, width * 1.04f, 0.26f, depth * 1.04f,
              VK_TEX_CHAMPA_SANDSTONE, kChSand);
    }

    // Multi-tiered corbeled ogive leaf-arch ("vòm lá đề mũi giáo") — 10 fine stepped courses
    const int steps = 10;
    const float archY0 = baseY + postH + 0.24f;
    const float archH = height * 0.48f;
    const float sh = archH / (float)steps;
    for (int i = 0; i < steps; ++i) {
        const float t = (float)i / (float)steps;
        const float w = width * (1.14f * powf(1.0f - t, 0.86f));
        const float y = archY0 + (float)i * sh;
        // Carved sandstone outer arch rim + recessed terracotta tympanum relief
        ChBox(origin, cosY, sinY, 0.0f, y, faceZ + depth * 0.42f, w + 0.26f, sh * 1.06f, depth * 0.88f,
              VK_TEX_CHAMPA_SANDSTONE, (i & 1) ? kChSandHi : kChSand);
        if (w > 0.36f) {
            ChBox(origin, cosY, sinY, 0.0f, y, faceZ + depth * 0.66f, w * 0.76f, sh * 0.94f, depth * 0.44f,
                  VK_TEX_CHAMPA_BRICK, (i & 1) ? kChBrick : kChBrickDark);
        }
        // Subtle makara curl scrolls flanking lower base courses
        if (i < 2) {
            for (int s = -1; s <= 1; s += 2) {
                ChBox(origin, cosY, sinY, (float)s * (w * 0.58f), y, faceZ + depth * 0.56f,
                      0.24f, sh * 1.02f, depth * 0.62f, VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
            }
        }
    }
    // Compact vertical sandstone flame/kala finial crowning the ogive tip
    ChBox(origin, cosY, sinY, 0.0f, archY0 + archH - 0.04f, faceZ + depth * 0.50f,
          0.32f, 0.20f, 0.30f, VK_TEX_CHAMPA_SANDSTONE, kChSand);
    ChPost(origin, cosY, sinY,
           (Vector3){0.0f, archY0 + archH + 0.14f, faceZ + depth * 0.50f},
           (Vector3){0.0f, archY0 + archH + height * 0.13f, faceZ + depth * 0.50f},
           0.14f, 0.04f, 8, kChSandSolid);
}

// Sculptural layered Champa corner templelet ("tháp góc / anga-shikhara") —
// stepped brick/sandstone miniature tower fanning gently at cornices (no spiky horns).
static void ChEmitWingedCorner(Vector3 origin, float cosY, float sinY,
                               float cx, float cy, float cz,
                               float sx, float sz, float tierW, float tierH, bool useSandstone)
{
    const VillageKitTexId tex = useSandstone ? VK_TEX_CHAMPA_SANDSTONE : VK_TEX_CHAMPA_BRICK;
    const Color col = useSandstone ? kChSand : kChBrick;
    const Color colHi = useSandstone ? kChSandHi : kChBrickHi;
    const float miniW = fmaxf(tierW * 0.23f, 0.48f);
    // Broad stepped base molding anchored into main tier corner
    ChBox(origin, cosY, sinY, cx, cy, cz, miniW * 1.16f, tierH * 0.18f, miniW * 1.16f,
          VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    // Miniature pilastered sanctuary body
    ChBox(origin, cosY, sinY, cx, cy + tierH * 0.18f, cz, miniW * 0.94f, tierH * 0.34f, miniW * 0.94f,
          tex, col);
    // Overhanging carved wing cornice flaring slightly outward along corner diagonal
    ChBox(origin, cosY, sinY, cx + sx * miniW * 0.08f, cy + tierH * 0.52f, cz + sz * miniW * 0.08f,
          miniW * 1.24f, tierH * 0.16f, miniW * 1.24f, VK_TEX_CHAMPA_SANDSTONE, colHi);
    // Diminishing upper mini-story
    ChBox(origin, cosY, sinY, cx, cy + tierH * 0.68f, cz, miniW * 0.72f, tierH * 0.24f, miniW * 0.72f,
          VK_TEX_CHAMPA_BRICK, kChBrickDark);
    ChBox(origin, cosY, sinY, cx + sx * miniW * 0.06f, cy + tierH * 0.92f, cz + sz * miniW * 0.06f,
          miniW * 0.88f, tierH * 0.14f, miniW * 0.88f, VK_TEX_CHAMPA_SANDSTONE, colHi);
    // Compact carved lotus-bud cap finial
    ChBox(origin, cosY, sinY, cx, cy + tierH * 1.06f, cz, miniW * 0.48f, tierH * 0.16f, miniW * 0.48f,
          VK_TEX_CHAMPA_SANDSTONE, col);
    ChPost(origin, cosY, sinY,
           (Vector3){cx, cy + tierH * 1.20f, cz},
           (Vector3){cx, cy + tierH * 1.48f, cz},
           miniW * 0.21f, 0.05f, 8, useSandstone ? kChSandHiSolid : kChBrickSolid);
}

// Tiered Champa lotus-stupa stone finial ("chóp tháp đá sa thạch / amalaka")
static void ChEmitLotusCrown(Vector3 origin, float cosY, float sinY, float cy, float baseW, float height)
{
    ChBox(origin, cosY, sinY, 0.0f, cy, 0.0f, baseW * 1.18f, height * 0.18f, baseW * 1.18f,
          VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    ChBox(origin, cosY, sinY, 0.0f, cy + height * 0.18f, 0.0f, baseW * 0.88f, height * 0.16f, baseW * 0.88f,
          VK_TEX_CHAMPA_BRICK, kChBrick);
    ChBox(origin, cosY, sinY, 0.0f, cy + height * 0.34f, 0.0f, baseW * 0.96f, height * 0.14f, baseW * 0.96f,
          VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
    // Bulbous ribbed amalaka lotus cushion (solid sandstone vertex colors)
    ChPost(origin, cosY, sinY, (Vector3){0.0f, cy + height * 0.46f, 0.0f},
           (Vector3){0.0f, cy + height * 0.64f, 0.0f}, baseW * 0.34f, baseW * 0.44f, 10, kChSandSolid);
    ChPost(origin, cosY, sinY, (Vector3){0.0f, cy + height * 0.64f, 0.0f},
           (Vector3){0.0f, cy + height * 0.78f, 0.0f}, baseW * 0.44f, baseW * 0.26f, 10, kChSandHiSolid);
    ChPost(origin, cosY, sinY, (Vector3){0.0f, cy + height * 0.78f, 0.0f},
           (Vector3){0.0f, cy + height * 1.08f, 0.0f}, baseW * 0.24f, 0.05f, 10, kChSandSolid);
}

void ChampaKit_DrawBrazierAltar(Vector3 origin, float yawDeg, float scale, bool lit)
{
    const float sc = fmaxf(scale, 0.5f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Stepped Binh Dinh sandstone & terracotta fire dais
    ChBox(origin, cosY, sinY, 0.0f, -0.08f, 0.0f, 1.50f * sc, 0.28f * sc, 1.50f * sc,
          VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    ChBox(origin, cosY, sinY, 0.0f, 0.20f * sc, 0.0f, 1.18f * sc, 0.42f * sc, 1.18f * sc,
          VK_TEX_CHAMPA_BRICK, kChBrick);
    ChBox(origin, cosY, sinY, 0.0f, 0.62f * sc, 0.0f, 1.34f * sc, 0.16f * sc, 1.34f * sc,
          VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
    // Flared fire basin & charcoal/flame crown (solid sandstone vertex color)
    const Vector3 bowl = ChLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.78f * sc, 0.0f});
    VillageBake_EmitCylinder(bowl, 0.52f * sc, 0.34f * sc, 0.26f * sc, 10, ChTint(kChSandDarkSolid));
    VillageBake_EmitCylinder(ChLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.00f * sc, 0.0f}),
                             0.42f * sc, 0.42f * sc, 0.06f * sc, 10, ChTint((Color){38, 30, 28, 255}));
    if (lit) {
        const Color fire = ColorLerp((Color){236, 104, 30, 255}, (Color){255, 196, 78, 255},
                                     Clamp(0.45f + s_chCtx.nightFactor * 0.55f, 0.0f, 1.0f));
        ChPost(origin, cosY, sinY, (Vector3){0.0f, 1.02f * sc, 0.0f},
               (Vector3){0.0f, 1.54f * sc, 0.0f}, 0.26f * sc, 0.03f * sc, 8, fire);
        VillageBake_EmitSphereEx(ChLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.18f * sc, 0.0f}),
                                 0.22f * sc, 5, 7, ChTint((Color){255, 178, 56, 255}));
    }
}

void ChampaKit_DrawKalan(Vector3 origin, float yawDeg, const ChampaKalanSpec *spec)
{
    const float baseW = (spec && spec->baseWidth > 4.0f) ? spec->baseWidth : 9.6f;
    const float totalH = (spec && spec->totalHeight > 8.0f) ? spec->totalHeight : 20.0f;
    const int tiers = (spec && spec->tiers >= 2 && spec->tiers <= 5) ? spec->tiers : 4;
    const bool stoneCorners = !spec || spec->sandstoneCorners;
    const bool hasVestibule = !spec || spec->hasVestibule;
    const bool litBraziers = spec && spec->litBraziers;
    const bool glowCore = spec && spec->glowCore;

    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // 1. Deep stepped battered plinth ("đế tháp") anchored below ground for hillside safety
    const float plinthH = totalH * 0.145f;
    ChBox(origin, cosY, sinY, 0.0f, -1.80f, 0.0f, baseW * 1.16f, 1.80f + plinthH * 0.36f, baseW * 1.16f,
          VK_TEX_LATERITE, kChLaterite);
    ChBox(origin, cosY, sinY, 0.0f, plinthH * 0.36f, 0.0f, baseW * 1.06f, plinthH * 0.24f, baseW * 1.06f,
          VK_TEX_CHAMPA_SANDSTONE, kChSand);
    ChBox(origin, cosY, sinY, 0.0f, plinthH * 0.60f, 0.0f, baseW * 0.96f, plinthH * 0.22f, baseW * 0.96f,
          VK_TEX_CHAMPA_BRICK, kChBrickDark);
    ChBox(origin, cosY, sinY, 0.0f, plinthH * 0.82f, 0.0f, baseW * 1.02f, plinthH * 0.18f, baseW * 1.02f,
          VK_TEX_CHAMPA_SANDSTONE, kChSandHi);

    // 2. Main sanctuary brick body ("thân tháp") with bold sandstone corner piers & pilasters
    const float bodyY = plinthH;
    const float bodyH = totalH * 0.345f;
    const float bodyW = baseW * 0.80f;
    ChBox(origin, cosY, sinY, 0.0f, bodyY, 0.0f, bodyW, bodyH, bodyW, VK_TEX_CHAMPA_BRICK, kChBrick);

    // Stepped corner piers — Tháp Cánh Tiên's signature heavy Binh Dinh sandstone corners!
    const float pierW = bodyW * 0.18f;
    const VillageKitTexId pierTex = stoneCorners ? VK_TEX_CHAMPA_SANDSTONE : VK_TEX_CHAMPA_BRICK;
    const Color pierCol = stoneCorners ? kChSand : kChBrickHi;
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            const float px = (float)sx * (bodyW * 0.50f - pierW * 0.22f);
            const float pz = (float)sz * (bodyW * 0.50f - pierW * 0.22f);
            ChBox(origin, cosY, sinY, px, bodyY, pz, pierW, bodyH, pierW, pierTex, pierCol);
            // Molded corner cornice collar
            ChBox(origin, cosY, sinY, px, bodyY + bodyH - 0.52f, pz, pierW * 1.18f, 0.42f, pierW * 1.18f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
        }
    }

    // Intermediate vertical pilasters + bold projecting top entablature cornice
    for (int face = 0; face < 4; ++face) {
        const float fRad = rad + (float)face * (PI * 0.5f);
        const float fc = cosf(fRad), fs = sinf(fRad);
        const bool isFront = (face == 0);
        for (int s = -1; s <= 1; s += 2) {
            const float ox = (float)s * (bodyW * 0.26f);
            ChBox(origin, fc, fs, ox, bodyY, bodyW * 0.51f, bodyW * 0.10f, bodyH, 0.36f,
                  VK_TEX_CHAMPA_BRICK, kChBrickHi);
        }
        // Real east-facing vaulted entry vestibule (mandapa) on face 0 (+Z); blind false-doors on faces 1..3
        if (isFront && hasVestibule) {
            const float vestW = bodyW * 0.56f;
            const float vestD = bodyW * 0.44f;
            const float vestH = bodyH * 0.86f;
            const float vestZ = bodyW * 0.50f + vestD * 0.5f;
            // Vestibule plinth + side steps
            ChBox(origin, fc, fs, 0.0f, -1.6f, vestZ, vestW * 1.18f, 1.6f + plinthH, vestD + 0.5f,
                  VK_TEX_LATERITE, kChLaterite);
            for (int st = 0; st < 4; ++st) {
                const float stH = plinthH * (1.0f - (float)st * 0.24f);
                ChBox(origin, fc, fs, 0.0f, 0.0f, bodyW * 0.50f + vestD + 0.35f + (float)st * 0.48f,
                      vestW * 0.78f, stH, 0.52f, VK_TEX_CHAMPA_SANDSTONE, (st & 1) ? kChSand : kChSandDark);
            }
            // Vestibule walls & vaulted spearhead arch
            ChBox(origin, fc, fs, 0.0f, bodyY, vestZ, vestW, vestH, vestD, VK_TEX_CHAMPA_BRICK, kChBrick);
            ChBox(origin, fc, fs, 0.0f, bodyY + vestH, vestZ - 0.12f, vestW * 1.06f, 0.42f, vestD * 1.04f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
            ChEmitSpearArch(origin, fc, fs, bodyW * 0.50f + vestD - 0.02f, bodyY,
                            vestW * 0.78f, vestH * 1.12f, 0.48f, true, glowCore);
        } else {
            ChEmitSpearArch(origin, fc, fs, bodyW * 0.50f, bodyY,
                            bodyW * 0.44f, bodyH * 0.96f, 0.42f, isFront, glowCore);
        }
    }

    // Main projecting body cornice band
    ChBox(origin, cosY, sinY, 0.0f, bodyY + bodyH, 0.0f, bodyW * 1.12f, 0.48f, bodyW * 1.12f,
          VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    ChBox(origin, cosY, sinY, 0.0f, bodyY + bodyH + 0.48f, 0.0f, bodyW * 1.04f, 0.34f, bodyW * 1.04f,
          VK_TEX_CHAMPA_BRICK, kChBrickDark);

    // 3. Diminishing upper roof stories repeating miniature pilasters & winged sandstone corner motifs
    float curY = bodyY + bodyH + 0.82f;
    const float roofSpan = totalH * 0.405f;
    const float baseTierH = roofSpan / (float)tiers;
    for (int t = 0; t < tiers; ++t) {
        const float shrink = powf(0.75f, (float)t + 1.0f);
        const float tw = bodyW * (0.94f * shrink);
        const float th = baseTierH * (1.06f - (float)t * 0.08f);
        ChBox(origin, cosY, sinY, 0.0f, curY, 0.0f, tw, th * 0.78f, tw, VK_TEX_CHAMPA_BRICK, (t & 1) ? kChBrickDark : kChBrick);
        ChBox(origin, cosY, sinY, 0.0f, curY + th * 0.78f, 0.0f, tw * 1.10f, th * 0.22f, tw * 1.10f,
              VK_TEX_CHAMPA_SANDSTONE, (t & 1) ? kChSand : kChSandHi);
        // Miniature false-arch crest centering each of the 4 faces
        for (int face = 0; face < 4; ++face) {
            const float fRad = rad + (float)face * (PI * 0.5f);
            const float fc = cosf(fRad), fs = sinf(fRad);
            ChBox(origin, fc, fs, 0.0f, curY + th * 0.06f, tw * 0.51f, tw * 0.30f, th * 0.68f, 0.24f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSand);
            ChBox(origin, fc, fs, 0.0f, curY + th * 0.68f, tw * 0.54f, tw * 0.18f, th * 0.40f, 0.22f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
        }
        // Iconic 4 corner winged templelet finials ("tháp góc hình cánh tiên")
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                ChEmitWingedCorner(origin, cosY, sinY,
                                   (float)sx * (tw * 0.46f), curY, (float)sz * (tw * 0.46f),
                                   (float)sx, (float)sz, tw, th, stoneCorners);
            }
        }
        curY += th;
    }

    // 4. Tiered sandstone lotus-stupa crown finial (amalaka-stupa spire)
    const float crownW = bodyW * powf(0.75f, (float)tiers + 1.0f) * 0.92f;
    const float remH = fmaxf(totalH - curY, totalH * 0.13f);
    ChEmitLotusCrown(origin, cosY, sinY, curY, crownW, remH);

    if (litBraziers) {
        const float bz = bodyW * 0.50f + (hasVestibule ? bodyW * 0.44f : 0.0f) + 2.6f;
        for (int s = -1; s <= 1; s += 2) {
            const Vector3 bp = ChLocalToWorld(origin, cosY, sinY, (Vector3){(float)s * (bodyW * 0.38f), 0.0f, bz});
            ChampaKit_DrawBrazierAltar(bp, yawDeg, 0.92f, true);
        }
    }
}

void ChampaKit_DrawKosaGrha(Vector3 origin, float yawDeg, float length, float width,
                            float height, unsigned int seed)
{
    (void)seed;
    const float L = fmaxf(length, 5.2f);
    const float W = fmaxf(width, 3.4f);
    const float H = fmaxf(height, 3.2f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Raised laterite & sandstone plinth
    ChBox(origin, cosY, sinY, 0.0f, -1.2f, 0.0f, L + 0.9f, 1.85f, W + 0.9f, VK_TEX_LATERITE, kChLaterite);
    ChBox(origin, cosY, sinY, 0.0f, 0.65f, 0.0f, L + 0.5f, 0.20f, W + 0.5f, VK_TEX_CHAMPA_SANDSTONE, kChSand);
    // Main rectangular red-brick hall with pilasters
    const float bodyY = 0.85f;
    ChBox(origin, cosY, sinY, 0.0f, bodyY, 0.0f, L, H, W, VK_TEX_CHAMPA_BRICK, kChBrick);
    for (int i = -1; i <= 1; ++i) {
        const float px = (float)i * (L * 0.36f);
        ChBox(origin, cosY, sinY, px, bodyY,  W * 0.51f, 0.42f, H, 0.24f, VK_TEX_CHAMPA_BRICK, kChBrickHi);
        ChBox(origin, cosY, sinY, px, bodyY, -W * 0.51f, 0.42f, H, 0.24f, VK_TEX_CHAMPA_BRICK, kChBrickHi);
    }
    // Sandstone entry arch on +Z long face
    ChEmitSpearArch(origin, cosY, sinY, W * 0.50f, bodyY, 2.1f, H * 0.92f, 0.34f, true, false);
    // Cornice band
    const float roofY = bodyY + H;
    ChBox(origin, cosY, sinY, 0.0f, roofY, 0.0f, L + 0.55f, 0.30f, W + 0.55f, VK_TEX_CHAMPA_SANDSTONE, kChSandDark);

    // Signature Champa sweeping curved saddle / boat-shaped roof ("mái thuyền cong yên ngựa")
    const int segs = 10;
    const float ridgeBase = roofY + 0.30f;
    for (int i = 0; i < segs; ++i) {
        const float u0 = -0.5f + (float)i / (float)segs;
        const float u1 = -0.5f + (float)(i + 1) / (float)segs;
        const float x0 = u0 * (L + 0.45f), x1 = u1 * (L + 0.45f);
        // Parabolic saddle curve swooping dramatically up at both gable ends
        const float lift0 = 0.95f * (4.0f * u0 * u0);
        const float lift1 = 0.95f * (4.0f * u1 * u1);
        const float ry0 = ridgeBase + 1.85f + lift0;
        const float ry1 = ridgeBase + 1.85f + lift1;
        const float eaveLift0 = 0.28f * (4.0f * u0 * u0);
        const float eaveLift1 = 0.28f * (4.0f * u1 * u1);
        const Texture2D tex = s_chCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_CHAMPA_BRICK);
        for (int s = -1; s <= 1; s += 2) {
            const float ez = (float)s * (W * 0.58f);
            const Vector3 a = ChLocalToWorld(origin, cosY, sinY, (Vector3){x0, ridgeBase + eaveLift0, ez});
            const Vector3 b = ChLocalToWorld(origin, cosY, sinY, (Vector3){x1, ridgeBase + eaveLift1, ez});
            const Vector3 c = ChLocalToWorld(origin, cosY, sinY, (Vector3){x1, ry1, 0.0f});
            const Vector3 d = ChLocalToWorld(origin, cosY, sinY, (Vector3){x0, ry0, 0.0f});
            const Vector3 n = ChRotDir(cosY, sinY, Vector3Normalize((Vector3){0.0f, 1.0f, (float)s * 1.15f}));
            if (s > 0) ChQuad(tex, a, b, c, d, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1.6f}, (Vector2){0,1.6f}, n, kChBrickDark);
            else       ChQuad(tex, b, a, d, c, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1.6f}, (Vector2){0,1.6f}, n, kChBrickDark);
        }
        ChPost(origin, cosY, sinY, (Vector3){x0, ry0, 0.0f}, (Vector3){x1, ry1, 0.0f}, 0.16f, 0.16f, 6, kChSandHiSolid);
    }
    // Upturned sandstone gable horns at both ends of the saddle roof
    for (int s = -1; s <= 1; s += 2) {
        const float ex = (float)s * ((L + 0.45f) * 0.5f);
        ChBox(origin, cosY, sinY, ex, ridgeBase, 0.0f, 0.34f, 2.35f, W * 0.96f, VK_TEX_CHAMPA_BRICK, kChBrickDark);
        ChPost(origin, cosY, sinY, (Vector3){ex, ridgeBase + 2.65f, 0.0f},
               (Vector3){ex + (float)s * 0.58f, ridgeBase + 3.65f, 0.0f}, 0.22f, 0.04f, 6, kChSandHiSolid);
    }
}

void ChampaKit_DrawGopura(Vector3 origin, float yawDeg, float clearWidth,
                          float height, unsigned int seed)
{
    (void)seed;
    const float cw = fmaxf(clearWidth, 3.6f);
    const float h = fmaxf(height, 4.2f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float pierW = 2.6f;
    const float d = 5.4f;
    const float totalW = cw + pierW * 2.0f;

    // Two flanking brick & sandstone gate piers framing an open vaulted passageway
    for (int s = -1; s <= 1; s += 2) {
        const float px = (float)s * (cw * 0.5f + pierW * 0.5f);
        ChBox(origin, cosY, sinY, px, -1.4f, 0.0f, pierW, 1.4f + h, d, VK_TEX_CHAMPA_BRICK, kChBrick);
        ChBox(origin, cosY, sinY, px, -1.4f, 0.0f, pierW + 0.35f, 2.2f, d + 0.35f, VK_TEX_LATERITE, kChLaterite);
        ChBox(origin, cosY, sinY, px, 0.8f,  d * 0.50f, 0.65f, h - 0.8f, 0.42f, VK_TEX_CHAMPA_SANDSTONE, kChSand);
        ChBox(origin, cosY, sinY, px, 0.8f, -d * 0.50f, 0.65f, h - 0.8f, 0.42f, VK_TEX_CHAMPA_SANDSTONE, kChSand);
    }
    // Overhead brick vault span + cornice
    ChBox(origin, cosY, sinY, 0.0f, h - 0.85f, 0.0f, totalW + 0.4f, 1.15f, d + 0.25f, VK_TEX_CHAMPA_BRICK, kChBrickDark);
    ChBox(origin, cosY, sinY, 0.0f, h + 0.30f, 0.0f, totalW + 0.9f, 0.42f, d + 0.7f, VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
    // 2 diminishing winged roof stories over the gatehouse
    float cy = h + 0.72f;
    for (int t = 0; t < 2; ++t) {
        const float tw = totalW * (0.86f - (float)t * 0.24f);
        const float td = d * (0.86f - (float)t * 0.22f);
        const float th = 2.0f - (float)t * 0.45f;
        ChBox(origin, cosY, sinY, 0.0f, cy, 0.0f, tw, th, td, VK_TEX_CHAMPA_BRICK, kChBrick);
        ChBox(origin, cosY, sinY, 0.0f, cy + th, 0.0f, tw + 0.5f, 0.30f, td + 0.5f, VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
        for (int sx = -1; sx <= 1; sx += 2) {
            for (int sz = -1; sz <= 1; sz += 2) {
                ChEmitWingedCorner(origin, cosY, sinY,
                                   (float)sx * tw * 0.46f, cy, (float)sz * td * 0.46f,
                                   (float)sx, (float)sz, fminf(tw, td), th, true);
            }
        }
        cy += th + 0.30f;
    }
    ChEmitLotusCrown(origin, cosY, sinY, cy, 1.55f, 1.95f);
    // Soaring front/back spearhead crest moldings above the open passage
    for (int s = -1; s <= 1; s += 2) {
        const float fRad = rad + (s > 0 ? 0.0f : PI);
        ChBox(origin, cosf(fRad), sinf(fRad), 0.0f, h - 0.15f, d * 0.54f, cw * 0.72f, 0.95f, 0.34f,
              VK_TEX_CHAMPA_SANDSTONE, kChSand);
        ChBox(origin, cosf(fRad), sinf(fRad), 0.0f, h + 0.80f, d * 0.54f, cw * 0.42f, 0.85f, 0.30f,
              VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
    }
}

void ChampaKit_DrawEnclosureWall(Vector3 a, Vector3 b, float height,
                                 ChampaGroundHeightFn groundFn, void *ctx)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.5f) return;
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int bays = (int)Clamp(ceilf(len / 8.0f), 1.0f, 40.0f);
    const float bayLen = len / (float)bays;

    for (int i = 0; i < bays; ++i) {
        const float tm = ((float)i + 0.5f) / (float)bays;
        const float mx = Lerp(a.x, b.x, tm), mz = Lerp(a.z, b.z, tm);
        const float gy = groundFn ? groundFn(mx, mz, ctx) : a.y;
        const Vector3 mid = {mx, gy, mz};
        // Deep porous laterite foundation + red Champa brick body + sandstone coping
        ChBox(mid, cosY, sinY, 0.0f, -1.6f, 0.0f, bayLen + 0.16f, 2.35f, 1.48f, VK_TEX_LATERITE, kChLaterite);
        ChBox(mid, cosY, sinY, 0.0f, 0.75f, 0.0f, bayLen + 0.10f, height - 0.95f, 1.08f, VK_TEX_CHAMPA_BRICK, kChBrick);
        ChBox(mid, cosY, sinY, 0.0f, height - 0.20f, 0.0f, bayLen + 0.14f, 0.28f, 1.32f,
              VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
        // Projecting buttress pier
        const float px = Lerp(a.x, b.x, (float)i / (float)bays);
        const float pz = Lerp(a.z, b.z, (float)i / (float)bays);
        const float py = groundFn ? groundFn(px, pz, ctx) : a.y;
        ChBox((Vector3){px, py, pz}, cosY, sinY, 0.0f, -1.4f, 0.0f, 0.92f, height + 1.56f, 1.44f,
              VK_TEX_LATERITE, kChLaterite);
    }
}

void ChampaKit_DrawElephantGuardian(Vector3 origin, float yawDeg, float scale, bool tusked)
{
    const float sc = fmaxf(scale, 0.5f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Low dressed sandstone plinth
    ChBox(origin, cosY, sinY, 0.0f, -0.4f, 0.0f, 1.75f * sc, 0.72f * sc, 2.95f * sc,
          VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    const float y = 0.32f * sc;
    // 4 heavy monolithic sandstone pillar legs (solid rose-grey sandstone vertex colors)
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            ChPost(origin, cosY, sinY,
                   (Vector3){(float)sx * 0.44f * sc, y, (float)sz * 0.78f * sc},
                   (Vector3){(float)sx * 0.42f * sc, y + 1.05f * sc, (float)sz * 0.74f * sc},
                   0.28f * sc, 0.30f * sc, 8, kChSandSolid);
        }
    }
    // Barrel torso + carved ceremonial saddle cloth band
    ChPost(origin, cosY, sinY, (Vector3){0.0f, y + 1.18f * sc, -0.92f * sc},
           (Vector3){0.0f, y + 1.24f * sc, 0.85f * sc}, 0.74f * sc, 0.78f * sc, 10, kChSandSolid);
    ChBox(origin, cosY, sinY, 0.0f, y + 0.92f * sc, -0.05f * sc, 1.56f * sc, 0.82f * sc, 1.10f * sc,
          VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
    // Broad domed head, flared ears, curved trunk & tusks
    VillageBake_EmitSphereEx(ChLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 1.52f * sc, 1.08f * sc}),
                             0.62f * sc, 7, 9, ChTint(kChSandHiSolid));
    for (int sx = -1; sx <= 1; sx += 2) {
        ChBox(origin, cosY, sinY, (float)sx * 0.62f * sc, y + 1.16f * sc, 0.96f * sc,
              0.22f * sc, 0.72f * sc, 0.48f * sc, VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
        if (tusked) {
            ChPost(origin, cosY, sinY,
                   (Vector3){(float)sx * 0.24f * sc, y + 1.14f * sc, 1.48f * sc},
                   (Vector3){(float)sx * 0.28f * sc, y + 1.06f * sc, 2.02f * sc},
                   0.10f * sc, 0.03f * sc, 6, (Color){196, 182, 162, 255});
        }
    }
    ChPost(origin, cosY, sinY, (Vector3){0.0f, y + 1.26f * sc, 1.56f * sc},
           (Vector3){0.0f, y + 0.52f * sc, 1.72f * sc}, 0.22f * sc, 0.14f * sc, 7, kChSandSolid);
    ChPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.52f * sc, 1.72f * sc},
           (Vector3){0.0f, y + 0.28f * sc, 1.48f * sc}, 0.14f * sc, 0.10f * sc, 7, kChSandDarkSolid);
}

void ChampaKit_DrawGoSanhKiln(Vector3 origin, float yawDeg, bool active, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Compacted red clay work pad
    ChBox(origin, cosY, sinY, 0.0f, -0.06f, 0.0f, 5.6f, 0.14f, 8.8f, VK_TEX_LATERITE, kChLaterite);
    // Elongated vaulted climbing red-brick pottery kiln ("lò gốm Gò Sành") — textured brick tunnel + ribs!
    for (int i = 0; i < 6; ++i) {
        const float t = (float)i / 5.0f;
        const float z = Lerp(-2.8f, 2.8f, t);
        const float segH = 1.55f + t * 0.65f;
        const float segW = 2.48f - fabsf(t - 0.5f) * 0.36f;
        // Stepped vaulted brick chamber (lower wall + curved arched crown)
        ChBox(origin, cosY, sinY, -0.65f, 0.06f, z, segW, segH * 0.58f, 1.24f, VK_TEX_CHAMPA_BRICK, kChBrick);
        ChBox(origin, cosY, sinY, -0.65f, 0.06f + segH * 0.58f, z, segW * 0.80f, segH * 0.28f, 1.22f,
              VK_TEX_CHAMPA_BRICK, kChBrickDark);
        ChBox(origin, cosY, sinY, -0.65f, 0.06f + segH * 0.86f, z, segW * 0.52f, segH * 0.18f, 1.20f,
              VK_TEX_CHAMPA_SANDSTONE, kChSand);
        if (i == 5) {
            // Twin stepped rear brick chimney flues (rich terracotta, modest height)
            ChBox(origin, cosY, sinY, -1.18f, 0.06f, z + 0.56f, 0.62f, segH + 1.35f, 0.62f,
                  VK_TEX_CHAMPA_BRICK, kChBrickDark);
            ChBox(origin, cosY, sinY, -1.18f, segH + 1.40f, z + 0.56f, 0.74f, 0.20f, 0.74f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
            ChBox(origin, cosY, sinY, -0.14f, 0.06f, z + 0.56f, 0.56f, segH + 0.98f, 0.56f,
                  VK_TEX_CHAMPA_BRICK, kChBrick);
            ChBox(origin, cosY, sinY, -0.14f, segH + 1.03f, z + 0.56f, 0.68f, 0.18f, 0.68f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
        }
    }
    // Brick firebox stoking mouth on -Z front with glowing embers
    ChBox(origin, cosY, sinY, -0.65f, 0.06f, -3.55f, 1.85f, 1.35f, 0.95f, VK_TEX_CHAMPA_BRICK, kChBrickDark);
    const Color mouth = active ? (Color){248, 128, 38, 255} : kChVoidDark;
    ChBox(origin, cosY, sinY, -0.65f, 0.08f, -4.02f, 0.88f, 0.72f, 0.14f, VK_TEX_CHAMPA_BRICK, mouth);
    // Low kiln firebox vent hood / soot cap
    ChPost(origin, cosY, sinY, (Vector3){-0.65f, 1.40f, -3.55f},
           (Vector3){-0.65f, 1.82f, -3.55f}, 0.24f, 0.18f, 8, kChBrickDarkSolid);
    // Drying rack loaded with glazed brown/celadon Gò Sành ceramic jars
    ChBox(origin, cosY, sinY, 1.75f, 0.08f, -0.4f, 1.25f, 0.10f, 4.4f, VK_TEX_PLANK, kChWood);
    ChBox(origin, cosY, sinY, 1.75f, 0.92f, -0.4f, 1.20f, 0.10f, 4.4f, VK_TEX_PLANK, kChWood);
    for (int sz = -1; sz <= 1; sz += 2) {
        ChPost(origin, cosY, sinY, (Vector3){1.25f, 0.08f, (float)sz * 2.0f - 0.4f},
               (Vector3){1.25f, 1.75f, (float)sz * 2.0f - 0.4f}, 0.07f, 0.06f, 6, kChWoodDark);
        ChPost(origin, cosY, sinY, (Vector3){2.25f, 0.08f, (float)sz * 2.0f - 0.4f},
               (Vector3){2.25f, 1.75f, (float)sz * 2.0f - 0.4f}, 0.07f, 0.06f, 6, kChWoodDark);
    }
    for (int j = 0; j < 5; ++j) {
        const float jz = -2.0f + (float)j * 0.85f;
        const Color glaze = (j & 1) ? (Color){118, 128, 92, 255} : (Color){136, 86, 52, 255};
        VillageBake_EmitSphereEx(ChLocalToWorld(origin, cosY, sinY, (Vector3){1.75f, 0.42f, jz}),
                                 0.26f, 6, 8, ChTint(glaze));
        VillageBake_EmitSphereEx(ChLocalToWorld(origin, cosY, sinY, (Vector3){1.75f, 1.24f, jz}),
                                 0.22f, 6, 8, ChTint((j % 3 == 0) ? (Color){142, 132, 92, 255} : glaze));
    }
}

void ChampaKit_DrawWeavingLoom(Vector3 origin, float yawDeg, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Wooden weaving loom frame with red-gold-ochre Champa brocade textile strip
    for (int sx = -1; sx <= 1; sx += 2) {
        const float px = (float)sx * 0.85f;
        ChPost(origin, cosY, sinY, (Vector3){px, 0.0f, -0.75f}, (Vector3){px, 1.65f, -0.75f}, 0.06f, 0.055f, 6, kChWoodDark);
        ChPost(origin, cosY, sinY, (Vector3){px, 0.0f,  0.75f}, (Vector3){px, 1.15f,  0.75f}, 0.06f, 0.055f, 6, kChWoodDark);
        ChPost(origin, cosY, sinY, (Vector3){px, 1.48f, -0.75f}, (Vector3){px, 1.05f,  0.75f}, 0.045f, 0.045f, 6, kChWood);
    }
    ChPost(origin, cosY, sinY, (Vector3){-0.95f, 1.55f, -0.75f}, (Vector3){0.95f, 1.55f, -0.75f}, 0.05f, 0.05f, 6, kChWoodDark);
    ChBox(origin, cosY, sinY, 0.0f, 0.72f, 0.05f, 1.38f, 0.05f, 1.38f, VK_TEX_MAT, kChRedCloth);
    ChBox(origin, cosY, sinY, 0.0f, 0.76f, -0.18f, 1.38f, 0.04f, 0.28f, VK_TEX_MAT, kChGoldCloth);
    ChBox(origin, cosY, sinY, 0.0f, 0.76f,  0.34f, 1.38f, 0.04f, 0.22f, VK_TEX_MAT, kChGoldCloth);
    // Low weaver bench
    ChBox(origin, cosY, sinY, 0.0f, 0.42f, 1.15f, 1.25f, 0.08f, 0.36f, VK_TEX_PLANK, kChWood);
}

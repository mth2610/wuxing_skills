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

// A low, pointed ridge swept along a local XY curve. Each adjacent pair
// shares an edge so the relief keeps its silhouette under raking light.
static void ChRelief(Vector3 o, float c, float s, float z, const Vector2 *points,
                     int count, float halfWidth, float depth, Color tone)
{
    const Texture2D stone = VillageKit_GetTexture(VK_TEX_CHAMPA_SANDSTONE);
    Vector3 prev[3];
    for (int i = 0; i < count; ++i) {
        Vector2 a = points[i ? i-1 : 0], b = points[i+1 < count ? i+1 : i];
        float scale = halfWidth / fmaxf(.001f, hypotf(b.x-a.x,b.y-a.y));
        Vector3 row[3];
        for (int k = 0; k < 3; ++k) {
            float f = (k-1)*scale;
            row[k] = ChLocalToWorld(o,c,s,(Vector3){points[i].x+f*(b.y-a.y),
                points[i].y-f*(b.x-a.x),z+(k == 1 ? depth : 0)});
        }
        if (i > 0) {
            for (int k = 0; k < 2; ++k) {
                Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(prev[k+1],prev[k]),
                                                                Vector3Subtract(row[k],prev[k])));
                float v = i*.12f;
                ChQuad(stone,prev[k],prev[k+1],row[k+1],row[k],
                       (Vector2){0,v-.12f},(Vector2){.08f,v-.12f},(Vector2){.08f,v},(Vector2){0,v},n,tone);
            }
        }
        for (int k = 0; k < 3; ++k) prev[k] = row[k];
    }
}

// Interpreted sandstone vine carved down the outer faces of a corner pier.
static void ChVine(Vector3 o, float c, float s, float x, float y, float z, float w, float h)
{
    if (s_chCtx.shadowPass) return;
    ChBox(o,c,s,x,y,z,w*.78f,h,.064f,VK_TEX_CHAMPA_SANDSTONE,kChSandDark);
    for (int sign = -1; sign <= 1; sign += 2)
        ChBox(o,c,s,x+sign*w*.40f,y,z+.04f,w*.066f,h,.12f,VK_TEX_CHAMPA_SANDSTONE,kChSandHi);
    int repeats = (int)Clamp(roundf(h/w),3,8);
    for (int i = 0; i < repeats; ++i) {
        float dir = (i&1) ? -1.0f : 1.0f;
        Vector2 wave[13], curl[13];
        for (int j = 0; j <= 12; ++j) {
            float t = j/12.0f;
            wave[j] = (Vector2){x+dir*w*.225f*sinf(PI*t), y+h*(i+t)/repeats};
            float r = .21f*(1-.82f*t), a = PI*(1.87f*t-.52f);
            curl[j] = (Vector2){x+dir*w*(-.085f+r*cosf(a)), y+h*(i+.47f+r*sinf(a))/repeats};
        }
        ChRelief(o,c,s,z+.031f,wave,13,w*.072f,.062f,kChSandHi);
        ChRelief(o,c,s,z+.031f,curl,13,w*.041f,.042f,kChSand);
    }
}

// Carved projecting stone leaves on the diagonal of each roof corner.
// The folded section has thickness on both sides, including in the depth bake.
static void ChTailLeaf(Vector3 origin, float c, float s, float w, float h)
{
    const Texture2D stone = VillageKit_GetTexture(VK_TEX_CHAMPA_SANDSTONE);
    Vector3 prev[4];
    for (int i = 0; i <= 9; ++i) {
        float t = i/9.0f;
        float x = w*(.1f + .96f*sinf(t*1.68f) - .10f*t*t);
        float y = h*(.12f*t+.88f*t*t);
        float r = (.035f + .22f*(1-t) + .15f*sinf(PI*t))*w;
        Vector3 row[4];
        const Vector3 section[] = {{x-r,y,0},{x,y,.68f*r},{x+r,y,0},{x,y,-.68f*r}};
        for (int k = 0; k < 4; ++k) row[k] = ChLocalToWorld(origin,c,s,section[k]);
        if (i) {
            for (int k = 0; k < 4; ++k) {
                int j = (k+1)%4;
                Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(prev[j],prev[k]),
                                                                Vector3Subtract(row[k],prev[k])));
                ChQuad(stone,prev[k],prev[j],row[j],row[k],(Vector2){0,t-.11f},(Vector2){.22f,t-.11f},
                       (Vector2){.22f,t},(Vector2){0,t},n,k%2 ? kChSand : kChSandHi);
            }
        }
        if (i == 9)
            ChQuad(stone,row[0],row[1],row[2],row[3],(Vector2){0,0},(Vector2){.1f,0},
                   (Vector2){.1f,.1f},(Vector2){0,.1f},(Vector3){0,1,0},kChSandHi);
        for (int k = 0; k < 4; ++k) prev[k] = row[k];
    }
}

// Soaring spearhead Champa Kala-Makara arch / leaf tympanum (vòm cửa lá đề)
// placed on a local +Z face centered at (0, baseY, faceZ).
static void ChEmitSpearArch(Vector3 origin, float cosY, float sinY,
                            float faceZ, float baseY, float width, float height,
                            float depth, bool isOpenPortal, bool glowInside, float recess)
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
        ChBox(origin, cosY, sinY, 0.0f, baseY, faceZ + depth * 0.12f - recess, openingW, postH, 0.22f,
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

    // Paired ogee mouldings follow the pointed arch continuously across brick courses.
    const float archY0 = baseY + postH + 0.24f;
    const float archH = height * 0.48f;
    for (int i = 0; i < 16; ++i) {
        float t = i/16.0f;
        float w = width*(1.14f*powf(1-t,.86f));
        ChBox(origin,cosY,sinY,0,archY0+t*archH,faceZ+.36f*depth,w,archH/16+.002f,
              .72f*depth,VK_TEX_CHAMPA_BRICK,kChBrick);
    }
    for (int side = -1; side <= 1; side += 2) {
        for (int layer = 0; layer < 2; ++layer) {
            Vector2 path[17];
            for (int i = 0; i <= 16; ++i) {
                float t = i/16.0f;
                path[i] = (Vector2){side*width*(.57f-.132f*layer)*powf(1-t,.86f),
                                    archY0+t*archH*(1-.15f*layer)};
            }
            ChRelief(origin,cosY,sinY,faceZ+depth*.715f,path,17,width*(.061f-.025f*layer),
                     depth*(.48f-.12f*layer),layer ? kChSand : kChSandHi);
        }
        ChTailLeaf(ChLocalToWorld(origin,cosY,sinY,(Vector3){side*width*.51f,archY0,faceZ+depth*.72f}),
                   side*cosY,side*sinY,width*.18f,archH*.31f);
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
    if (useSandstone) {
        const float dc = (cosY*sx+sinY*sz)*.70710678f;
        const float ds = (sinY*sx-cosY*sz)*.70710678f;
        for (int i = 0; i < 2; ++i) {
            Vector3 root = ChLocalToWorld(origin,cosY,sinY,
                (Vector3){cx+sx*miniW*.39f,cy+tierH*(.59f+.38f*i),cz+sz*miniW*.39f});
            ChTailLeaf(root,dc,ds,miniW*(.92f-.26f*i),tierH*(.59f-.16f*i));
        }
    }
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
            if (stoneCorners)
                ChVine(origin,fc,fs,s*(bodyW*.5f-pierW*.22f),bodyY+.21f,bodyW*.5f+pierW*.28f,
                       pierW*.90f,bodyH-.80f);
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
            int steps = (int)ceilf(plinthH/.21f);
            for (int st = 0; st < steps; ++st) {
                const float stH = plinthH * (1.0f - (float)st / steps);
                ChBox(origin, fc, fs, 0.0f, 0.0f, bodyW * 0.50f + vestD + .39f + (float)st * .28f,
                      vestW * 0.78f, stH, .285f, VK_TEX_CHAMPA_SANDSTONE, (st & 1) ? kChSand : kChSandDark);
            }
            // Vestibule walls & vaulted spearhead arch
            float opening = vestW*.78f*.68f, jamb = (vestW-opening)*.5f;
            for (int side = -1; side <= 1; side += 2)
                ChBox(origin,fc,fs,side*(opening+jamb)*.5f,bodyY,vestZ,jamb,vestH,vestD,
                      VK_TEX_CHAMPA_BRICK,kChBrick);
            ChBox(origin,fc,fs,0,bodyY+vestH*.56f,vestZ,opening,vestH*.44f,vestD,
                  VK_TEX_CHAMPA_BRICK,kChBrick);
            ChBox(origin,fc,fs,0,bodyY,vestZ,opening,.10f,vestD+.34f,VK_TEX_CHAMPA_SANDSTONE,kChSand);
            ChBox(origin, fc, fs, 0.0f, bodyY + vestH, vestZ - 0.12f, vestW * 1.06f, 0.42f, vestD * 1.04f,
                  VK_TEX_CHAMPA_SANDSTONE, kChSandHi);
            ChEmitSpearArch(origin, fc, fs, bodyW * 0.50f + vestD - 0.02f, bodyY,
                            vestW * 0.78f, vestH * 1.12f, 0.48f, true, glowCore, vestD*.85f);
        } else {
            ChEmitSpearArch(origin, fc, fs, bodyW * 0.50f, bodyY,
                            bodyW * 0.44f, bodyH * 0.96f, 0.42f, isFront, glowCore, 0);
        }
    }

    // Main projecting body cornice band
    ChBox(origin, cosY, sinY, 0.0f, bodyY + bodyH, 0.0f, bodyW * 1.12f, 0.48f, bodyW * 1.12f,
          VK_TEX_CHAMPA_SANDSTONE, kChSandDark);
    ChBox(origin, cosY, sinY, 0.0f, bodyY + bodyH + 0.48f, 0.0f, bodyW * 1.04f, 0.34f, bodyW * 1.04f,
          VK_TEX_CHAMPA_BRICK, kChBrickDark);

    // 3. Diminishing upper roof stories repeating miniature pilasters & winged sandstone corner motifs
    float curY = bodyY + bodyH + 0.82f;
    const float roofSpan = (totalH*.885f-curY)/(1.06f-.04f*(tiers-1));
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
    const float remH = (totalH-curY)/1.08f; // Crown includes its projecting tip.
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
    ChEmitSpearArch(origin, cosY, sinY, W * 0.50f, bodyY, 2.1f, H * 0.92f, 0.34f, true, false, 0);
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
        for (int j = -1; j <= 1; j += 2)
            ChVine(origin,cosf(fRad),sinf(fRad),j*(cw+pierW)*.5f,.91f,d*.5f+.21f,.73f,h-1.08f);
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

void ChampaKit_DrawLateriteWall(Vector3 o, float yawDeg, float length, float height)
{
    float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    ChBox(o,c,s,0,-.25f,0,length,.55f,1.6f,VK_TEX_LATERITE,kChSandDark);
    ChBox(o,c,s,0,.3f,0,length,height-.52f,1.45f,VK_TEX_LATERITE,kChLaterite);
    int blocks = (int)ceilf(length/1.32f);
    for (int i = 0; i < blocks; ++i) {
        float w = length/blocks;
        ChBox(o,c,s,(i+.5f)*w-length*.5f,height-.22f,0,w-.008f,.22f,1.5f,
              VK_TEX_LATERITE,i%3 ? kChSand : kChSandHi);
    }
    for (int side = -1; side <= 1; side += 2)
        ChBox(o,c,s,side*(length-.46f)*.5f,0,0,.92f,height+.09f,1.68f,VK_TEX_LATERITE,kChSandDark);
}

void ChampaKit_DrawElephantGuardian(Vector3 origin, float yawDeg, float scale, bool tusked)
{
    const float sc = fmaxf(scale, 0.5f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Low dressed sandstone plinth
    ChBox(origin, cosY, sinY, 0.0f, -0.4f * sc, 0.0f, 1.75f * sc, 0.72f * sc, 2.95f * sc,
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
    ChPost(origin,cosY,sinY,(Vector3){0,y+1.19f*sc,-.65f*sc},(Vector3){0,y+1.22f*sc,.43f*sc},
           .796f*sc,.812f*sc,16,kChSandHiSolid);
    for (int side = -1; side <= 1; side += 2) {
        float z = (-.11f+side*.51f)*sc;
        ChPost(origin,cosY,sinY,(Vector3){0,y+1.2f*sc,z},(Vector3){0,y+1.2f*sc,z+.07f*sc},
               .83f*sc,.83f*sc,16,kChSandDarkSolid);
    }
    VillageBake_EmitSphereEx(ChLocalToWorld(origin,cosY,sinY,(Vector3){0,y+1.52f*sc,1.08f*sc}),
                             .62f*sc,10,14,ChTint(kChSandHiSolid));
    for (int side = -1; side <= 1; side += 2) {
        float x = side*sc;
        ChPost(origin,cosY,sinY,(Vector3){.52f*x,y+1.53f*sc,.92f*sc},
               (Vector3){.62f*x,y+1.45f*sc,1.14f*sc},.42f*sc,.34f*sc,10,kChSandSolid);
        VillageBake_EmitSphereEx(ChLocalToWorld(origin,cosY,sinY,(Vector3){.396f*x,y+1.59f*sc,1.55f*sc}),
                                 .055f*sc,5,7,ChTint(kChSandDarkSolid));
        if (tusked) {
            Vector3 bend = {.33f*x,y+1.04f*sc,1.8f*sc};
            Color tusk = {196,182,162,255};
            ChPost(origin,cosY,sinY,(Vector3){.24f*x,y+1.15f*sc,1.42f*sc},bend,
                   .10f*sc,.063f*sc,8,tusk);
            ChPost(origin,cosY,sinY,bend,(Vector3){.31f*x,y+1.13f*sc,2.02f*sc},
                   .064f*sc,.012f*sc,8,tusk);
        }
    }
    static const Vector3 trunk[] = { // height, forward, radius
        {1.59f,1.51f,.255f},{1.31f,1.65f,.224f},{1.00f,1.70f,.186f},
        {.64f,1.72f,.15f},{.38f,1.63f,.128f},{.27f,1.47f,.105f},{.33f,1.32f,.09f}};
    for (size_t i = 1; i < sizeof(trunk)/sizeof(*trunk); ++i) {
        Vector3 a = trunk[i-1], b = trunk[i];
        ChPost(origin,cosY,sinY,(Vector3){0,y+a.x*sc,a.y*sc},(Vector3){0,y+b.x*sc,b.y*sc},
               a.z*sc,b.z*sc,10,kChSandHiSolid);
    }
}

// Facets in world space. Use metre-based UV spans on the curved brickwork.
static void ChFacet(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color color)
{
    Vector3 ab = Vector3Subtract(b,a), ad = Vector3Subtract(d,a);
    float u = Vector3Length(ab)*.5f, v = Vector3Length(ad)*.5f;
    ChQuad(tex,a,b,c,d,(Vector2){0,0},(Vector2){u,0},(Vector2){u,v},(Vector2){0,v},
           Vector3Normalize(Vector3CrossProduct(ab,ad)),color);
}

// Cây Quảng plan. The spring line and roof curve are interpretive.
static Vector3 ChKilnPoint(Vector3 o, float c, float s, float t, float angle)
{
    return ChLocalToWorld(o,c,s,(Vector3){Lerp(1.4f,5,t)*cosf(angle),
        1.12f+Lerp(1.05f,1.85f,t)*sinf(angle), Lerp(-7,7,t)});
}

void ChampaKit_DrawGoSanhKiln(Vector3 o, float yawDeg, bool active, unsigned int seed)
{
    float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    Texture2D brick = s_chCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_CHAMPA_BRICK);
    enum { ARCH = 16 };
    for (int i = 0; i < ARCH; ++i) {
        float a = PI*i/ARCH, b = PI*(i+1)/ARCH;
        Vector3 p = ChKilnPoint(o,c,s,0,a), q = ChKilnPoint(o,c,s,0,b);
        Vector3 r = ChKilnPoint(o,c,s,1,b), t = ChKilnPoint(o,c,s,1,a);
        ChFacet(brick,p,q,r,t,(i+seed)%4 == 0 ? kChBrickDark : kChBrick);
        Vector3 pb=p, qb=q, rb=r, tb=t;
        pb.y = qb.y = rb.y = tb.y = o.y+1;
        ChFacet(brick,q,p,pb,qb,kChBrickDark);
        ChFacet(brick,t,r,rb,tb,kChBrick);
    }
    for (int side = -1; side <= 1; side += 2) {
        // Leave the side loading port clear between 5 and 7 m from the firebox.
        for (int i = 0; i < 3; ++i) {
            static const float runs[] = {0,5,7,14};
            if (side > 0 && i == 1) continue;
            float a = runs[i]/14, b = runs[i+1]/14;
            Vector3 p = ChKilnPoint(o,c,s,side>0 ? a : b,side>0 ? 0 : PI);
            Vector3 q = ChKilnPoint(o,c,s,side>0 ? b : a,side>0 ? 0 : PI);
            Vector3 pb=p, qb=q;
            pb.y = qb.y = o.y-.08f;
            ChFacet(brick,p,q,qb,pb,kChBrickDark);
        }
        ChBox(o,c,s,side*.96f,-.04f,-6.72f,.88f,1.06f,.56f,VK_TEX_CHAMPA_BRICK,kChBrickDark);
    }
    ChBox(o,c,s,0,0,-6.42f,1.12f,1.04f,.14f,VK_TEX_CHAMPA_BRICK,kChVoidDark);
    if (active) {
        for (int j = -2; j <= 2; ++j)
            ChPost(o,c,s,(Vector3){.19f*j,.12f,-7.14f},(Vector3){.17f*j,.16f,-6.5f},
                   .094f,.078f,7,(Color){203,79,26,255});
    }
    // The wall splays out by 3.6 m over 14 m. Align the jambs to its tangent.
    Vector3 port = ChLocalToWorld(o,c,s,(Vector3){1.4f+3.6f*6/14,0,-1});
    float angle = yawDeg*DEG2RAD + PI*.5f + atan2f(3.6f,14);
    float pc = cosf(angle), ps = sinf(angle);
    for (int j = -1; j <= 1; j += 2)
        ChBox(port,pc,ps,j*.98f,0,0,.32f,1.18f,.52f,VK_TEX_CHAMPA_BRICK,kChBrick);
    ChBox(port,pc,ps,0,1.12f,0,2.4f,.21f,.6f,VK_TEX_CHAMPA_BRICK,kChBrickHi);
    ChBox(port,pc,ps,0,0,-.29f,2.14f,1.2f,.16f,VK_TEX_CHAMPA_BRICK,kChVoidDark);

    // Six outlets through the rear wall, horizontal ceramic saggar ends below.
    ChBox(o,c,s,0,-.04f,6.8f,9.84f,.52f,.4f,VK_TEX_CHAMPA_BRICK,kChBrickDark);
    ChBox(o,c,s,0,.43f,6.61f,9.64f,.63f,.16f,VK_TEX_CHAMPA_BRICK,kChVoidDark);
    for (int j = -3; j <= 3; ++j)
        ChBox(o,c,s,j*1.48f,.48f,6.8f,.99f,.54f,.4f,VK_TEX_CHAMPA_BRICK,kChBrick);
    for (int j = -11; j <= 11; ++j) {
        float x = j*.42f;
        ChPost(o,c,s,(Vector3){x,.23f,6.98f},(Vector3){x,.23f,7.08f},.20f,.19f,10,kChBrickSolid);
        ChPost(o,c,s,(Vector3){x,.23f,7.08f},(Vector3){x,.23f,7.10f},.145f,.14f,10,kChBrickDarkSolid);
    }
}

// Turn a radius/height section from foot to lip and down the inside.
static void ChWare(Vector3 o, bool jar, float scale)
{
    static const Vector2 brown[] = {{.14f,0},{.14f,.04f},{.21f,.19f},{.24f,.39f},
        {.22f,.49f},{.14f,.56f},{.12f,.58f},{.12f,.63f},{.14f,.64f},{.14f,.67f},
        {.105f,.67f},{.10f,.57f},{.16f,.48f}};
    static const Vector2 green[] = {{.086f,0},{.086f,.036f},{.13f,.055f},{.2f,.124f},
        {.235f,.19f},{.235f,.205f},{.219f,.205f},{.18f,.135f},{.113f,.078f},{.05f,.062f}};
    const Vector2 *profile = jar ? brown : green;
    int count = jar ? sizeof(brown)/sizeof(*brown) : sizeof(green)/sizeof(*green);
    Color glaze = jar ? (Color){139,78,39,255} : (Color){132,182,154,255};
    Color rim = jar ? (Color){188,121,64,255} : (Color){198,217,174,255};
    enum { SIDES = 16 };
    Vector3 last[SIDES];
    for (int j = 0; j < count; ++j) {
        Vector3 ring[SIDES];
        for (int i = 0; i < SIDES; ++i) {
            float a = 2*PI*i/SIDES;
            ring[i] = ChLocalToWorld(o,cosf(a),sinf(a),
                                     (Vector3){scale*profile[j].x,scale*profile[j].y,0});
        }
        if (j > 0) {
            Color col = (j == 1 || j == count-4 || j == count-3) ? rim : glaze;
            for (int i = 0; i < SIDES; ++i) {
                int next = (i+1)%SIDES;
                ChFacet((Texture2D){0},last[i],last[next],ring[next],ring[i],col);
            }
        }
        for (int i = 0; i < SIDES; ++i) last[i] = ring[i];
    }
    // Small paired lugs on the shoulders of the larger storage jars.
    if (jar && scale > 1) {
        for (int side = -1; side <= 1; side += 2) {
            float x = side*scale;
            Vector3 top = {.245f*x,.588f*scale,0};
            ChPost(o,1,0,(Vector3){.14f*x,.545f*scale,0},top,.022f*scale,.019f*scale,7,glaze);
            ChPost(o,1,0,top,(Vector3){.215f*x,.48f*scale,0},.02f*scale,.024f*scale,7,glaze);
        }
    }
    ChPost(o,1,0,(Vector3){0,0,0},(Vector3){0,profile[count-1].y*scale,0},
           profile[0].x*scale,profile[count-1].x*scale,SIDES,jar ? kChWoodDark : glaze);
}

void ChampaKit_DrawGoSanhWares(Vector3 o, float yawDeg, unsigned int seed)
{
    float c = cosf(yawDeg*DEG2RAD), s = sinf(yawDeg*DEG2RAD);
    for (int x = -1; x <= 1; x += 2)
        for (int z = -1; z <= 1; z += 2)
            ChBox(o,c,s,1.61f*x,-.06f,.34f*z,.12f,.9f,.12f,VK_TEX_PLANK,kChWoodDark);
    ChBox(o,c,s,0,.83f,0,3.64f,.10f,.98f,VK_TEX_PLANK,kChWood);
    ChBox(o,c,s,0,.15f,0,3.46f,.08f,.86f,VK_TEX_PLANK,kChWoodDark);
    for (int i = -2; i <= 2; ++i) {
        bool jar = (i+2+(int)(seed%5))%5 < 2;
        ChWare(ChLocalToWorld(o,c,s,(Vector3){i*.68f,.93f,jar ? -.12f : .14f}),jar,jar ? 1.2f : 1.1f);
        ChWare(ChLocalToWorld(o,c,s,(Vector3){i*.58f,.23f,0}),true,.85f);
    }
}

void ChampaKit_DrawWeavingLoom(Vector3 origin, float yawDeg, unsigned int seed)
{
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
    ChPost(origin,cosY,sinY,(Vector3){-.94f,1.03f,.75f},(Vector3){.94f,1.03f,.75f},.07f,.07f,8,kChWood);
    // Woven strip under tension between the two beams.
    const Color indigo = {43,53,89,255};
    Color ground = (seed&2) ? kChRedCloth : indigo;
    Texture2D mat = s_chCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_MAT);
    Vector3 a = ChLocalToWorld(origin,cosY,sinY,(Vector3){-.69f,1.08f,.75f});
    Vector3 b = ChLocalToWorld(origin,cosY,sinY,(Vector3){ .69f,1.08f,.75f});
    Vector3 c = ChLocalToWorld(origin,cosY,sinY,(Vector3){ .69f,1.59f,-.75f});
    Vector3 d = ChLocalToWorld(origin,cosY,sinY,(Vector3){-.69f,1.59f,-.75f});
    ChFacet(mat,a,b,c,d,ground);
    ChFacet(mat,d,c,b,a,ground);
    ChBox(origin,cosY,sinY,0,.53f,.807f,1.38f,.55f,.023f,VK_TEX_MAT,ground);
    if (!s_chCtx.shadowPass) {
        for (int edge = -1; edge <= 1; edge += 2) {
            for (int k = 0; k < 2; ++k) {
                float x = edge*(.56f+k*.066f);
                ChPost(origin,cosY,sinY,(Vector3){x,1.08f,.75f},(Vector3){x,1.59f,-.75f},
                       .014f,.014f,5,kChGoldCloth);
                ChBox(origin,cosY,sinY,0,.80f+edge*(.172f+k*.055f),.822f,1.38f,.024f,.012f,VK_TEX_MAT,kChGoldCloth);
            }
        }
        // Diamond repeats derived from living Cham textile practice.
        for (int i = -2; i <= 2; ++i) {
            for (int k = 0; k < 2; ++k) {
                float x = i*.267f, r = k ? .065f : .122f, z = .83f+k*.006f;
                ChFacet((Texture2D){0},
                        ChLocalToWorld(origin,cosY,sinY,(Vector3){x-r,.81f,z}),
                        ChLocalToWorld(origin,cosY,sinY,(Vector3){x,.81f-r,z}),
                        ChLocalToWorld(origin,cosY,sinY,(Vector3){x+r,.81f,z}),
                        ChLocalToWorld(origin,cosY,sinY,(Vector3){x,.81f+r,z}),
                        k ? ground : kChGoldCloth);
            }
        }
    }
    for (int side = -1; side <= 1; side += 2)
        ChBox(origin,cosY,sinY,side*.49f,0,1.15f,.11f,.42f,.29f,VK_TEX_PLANK,kChWoodDark);
    // Low weaver bench
    ChBox(origin, cosY, sinY, 0.0f, 0.42f, 1.15f, 1.25f, 0.08f, 0.36f, VK_TEX_PLANK, kChWood);
}

// Paired baths are part of the later Hoàng Đế landscape. Origin is the
// centre of the straight bank at grade, curved wall towards local -Z.
enum { CH_BATH_STEPS = 8 };
static const float kBathTread = .34f;

float ChampaKit_BathHeight(const ChampaBath *pool, float x, float z)
{
    float dx = fabsf(x-pool->bank.x), inward = pool->bank.z-z;
    float r = pool->radius;
    if (inward <= 0 || dx*dx+inward*inward >= r*r) return pool->bank.y;
    int step = (int)(inward/kBathTread);
    if (step < CH_BATH_STEPS && fabsf(dx-r*.68f) <= 1.02f)
        return pool->bank.y - pool->depth*(step+1)/CH_BATH_STEPS;
    return pool->bank.y-pool->depth;
}

void ChampaKit_DrawHalfMoonBath(const ChampaBath *pool)
{
    const Vector3 o = pool->bank;
    const float r = pool->radius, depth = pool->depth, stairX = r*.68f;
    const int n = (int)ceilf(PI*r/.84f);
    for (int i = 0; i < n; ++i) {
        float a = PI*(i+.5f)/n;
        float c = cosf(a), s = sinf(a);
        Vector3 mid = {o.x+(r+.36f)*c, o.y, o.z-(r+.36f)*s};
        float span = 2*(r+.75f)*tanf(PI*.5f/n);
        for (int j = 0; j < 4; ++j) {
            float course = depth*.25f;
            ChBox(mid,s,-c,0,-depth+j*course,0,span,course,.72f,VK_TEX_LATERITE,
                  (i+2*j)%5 ? kChLaterite : kChSandDark);
        }
        ChBox(mid,s,-c,0,0,0,span-.012f,.13f,.86f,VK_TEX_LATERITE,kChSandHi);
        if (i%3 == 1)
            ChBox(mid,s,-c,0,-.26f,.37f,.15f,.12f,.082f,VK_TEX_CHAMPA_SANDSTONE,(Color){248,241,213,255});
    }
    ChBox(o,1,0,0,-depth,.36f,2*r+1.5f,depth,.72f,VK_TEX_LATERITE,kChLaterite);
    ChBox(o,1,0,0,0,.36f,2*(stairX-1.02f),.13f,.84f,VK_TEX_LATERITE,kChSandHi);
    for (int side = -1; side <= 1; side += 2) {
        float end = r+.75f, start = stairX+1.02f;
        ChBox(o,1,0,side*(start+end)*.5f,0,.36f,end-start,.13f,.84f,VK_TEX_LATERITE,kChSandHi);
        for (int k = 0; k < CH_BATH_STEPS; ++k) {
            float inward = (k+.5f)*kBathTread, x = side*stairX;
            float h = ChampaKit_BathHeight(pool,o.x+x,o.z-inward)-o.y;
            ChBox(o,1,0,x,-depth-.05f,-inward,2.04f,depth+.05f+h,kBathTread,
                  VK_TEX_LATERITE,(k&1) ? kChSandHi : kChLaterite);
        }
    }
}

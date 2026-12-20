// maps/toolkit/map_megalith_kit.c
// Reusable, Map-Agnostic Dry-Stone Megalithic Citadel, Pomelo-Arch Gate,
// Quarry Workshop, Carved Stone Stair & Open-Air Altar Toolkit.
// Strict C99, backend-agnostic VillageBake_* emitters, zero map-specific hardcoding.
// Untextured cylinders/spheres use pre-baked saturated solid vertex colors so nothing
// washes white without a texture multiply; textured quads use near-white multipliers.

#include "maps/toolkit/map_megalith_kit.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>

static VillageKitContext s_mkCtx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.5f, -0.7f, -0.4f},
    .directLight = 1.0f,
};

// Textured multipliers (blue-green Thanh Hóa limestone palette + earthen backing)
static const Color kMkStoneLight  = {196, 206, 202, 255};
static const Color kMkStoneMid    = {164, 178, 172, 255};
static const Color kMkStoneDark   = {122, 134, 130, 255};
static const Color kMkStoneMoss   = {138, 152, 130, 255};
static const Color kMkStoneWarm   = {186, 178, 158, 255};
static const Color kMkEarthRamp   = {158, 132,  96, 255};
static const Color kMkTileDark    = {118, 114, 108, 255};
static const Color kMkWallPlaster = {212, 202, 180, 255};
static const Color kMkWoodTexDark = {112,  82,  58, 255};

// Pre-baked solid vertex colors for untextured cylinders/spheres/dragon ribs
static const Color kMkStoneSolid  = {126, 140, 136, 255};
static const Color kMkStoneDkSol  = { 92, 104, 100, 255};
static const Color kMkDragonSol   = {136, 148, 140, 255};
static const Color kMkWoodSolid   = { 96,  68,  44, 255};
static const Color kMkWoodDkSolid = { 62,  44,  30, 255};
static const Color kMkRopeSolid   = {148, 122,  82, 255};
static const Color kMkBronzeDark  = { 76,  64,  50, 255};
static const Color kMkBronzeRim   = {126, 100,  66, 255};
static const Color kMkVermilion   = {156,  48,  38, 255};
static const Color kMkLanternGlow = {255, 194,  92, 255};

void MegalithKit_SetContext(const VillageKitContext *ctx)
{
    if (ctx) s_mkCtx = *ctx;
}

static inline Color MkTint(Color c) { return ColorTint(c, s_mkCtx.propTint); }

static inline float MkHash01(unsigned int s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static inline Vector3 MkLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 p)
{
    return (Vector3){
        origin.x + p.x * cosY + p.z * sinY,
        origin.y + p.y,
        origin.z - p.x * sinY + p.z * cosY
    };
}

static inline Vector3 MkRotDir(float cosY, float sinY, Vector3 n)
{
    return (Vector3){n.x * cosY + n.z * sinY, n.y, -n.x * sinY + n.z * cosY};
}

static void MkQuad(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                   Vector2 uva, Vector2 uvb, Vector2 uvc, Vector2 uvd,
                   Vector3 normal, Color baseColor)
{
    const Color col = VillageKit_FaceTint(MkTint(baseColor), normal);
    VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
}

static void MkBox(Vector3 origin, float cosY, float sinY,
                  float x, float y, float z, float w, float h, float d,
                  VillageKitTexId texId, Color color)
{
    if (w <= 0.005f || h <= 0.005f || d <= 0.005f) return;
    const Texture2D tex = s_mkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(texId);
    const float inv = tex.id ? (1.0f / fmaxf(VillageKit_GetArchTexMeters(texId), 0.25f)) : 1.0f;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const Vector3 p000 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z - hd});
    const Vector3 p100 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z - hd});
    const Vector3 p101 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z + hd});
    const Vector3 p001 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z + hd});
    const Vector3 p010 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z - hd});
    const Vector3 p110 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z - hd});
    const Vector3 p111 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z + hd});
    const Vector3 p011 = MkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z + hd});

    const float uW = w * inv, uD = d * inv, uH = h * inv;
    MkQuad(tex, p001, p101, p111, p011, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           MkRotDir(cosY, sinY, (Vector3){0,0,1}), color);
    MkQuad(tex, p100, p000, p010, p110, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           MkRotDir(cosY, sinY, (Vector3){0,0,-1}), color);
    MkQuad(tex, p101, p100, p110, p111, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           MkRotDir(cosY, sinY, (Vector3){1,0,0}), color);
    MkQuad(tex, p000, p001, p011, p010, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           MkRotDir(cosY, sinY, (Vector3){-1,0,0}), color);
    MkQuad(tex, p011, p111, p110, p010, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uD}, (Vector2){0,uD},
           (Vector3){0,1,0}, color);
}

static void MkPost(Vector3 origin, float cosY, float sinY,
                   Vector3 a, Vector3 b, float rBot, float rTop, int sides, Color color)
{
    VillageBake_EmitCylinderEx(MkLocalToWorld(origin, cosY, sinY, a),
                               MkLocalToWorld(origin, cosY, sinY, b),
                               rBot, rTop, sides, MkTint(color));
}

static void MkHippedRoof(Vector3 origin, float cosY, float sinY,
                         float cx, float baseY, float cz, float w, float d, float rise, Color roofCol)
{
    const Texture2D tex = s_mkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_TILE_NOSE);
    const float hw = w * 0.5f, hd = d * 0.5f;
    const float ridgeHalf = fmaxf(0.2f, (w - d * 0.7f) * 0.5f);
    const Vector3 c0 = {cx - hw, baseY, cz + hd};
    const Vector3 c1 = {cx + hw, baseY, cz + hd};
    const Vector3 c2 = {cx + hw, baseY, cz - hd};
    const Vector3 c3 = {cx - hw, baseY, cz - hd};
    const Vector3 rL = {cx - ridgeHalf, baseY + rise, cz};
    const Vector3 rR = {cx + ridgeHalf, baseY + rise, cz};
    const float uL = w * 0.45f, uS = d * 0.45f;
    MkQuad(tex, MkLocalToWorld(origin, cosY, sinY, c0), MkLocalToWorld(origin, cosY, sinY, c1),
           MkLocalToWorld(origin, cosY, sinY, rR), MkLocalToWorld(origin, cosY, sinY, rL),
           (Vector2){0,0}, (Vector2){uL,0}, (Vector2){uL*0.8f,1.4f}, (Vector2){uL*0.2f,1.4f},
           MkRotDir(cosY, sinY, Vector3Normalize((Vector3){0, 0.8f, 1.0f})), roofCol);
    MkQuad(tex, MkLocalToWorld(origin, cosY, sinY, c2), MkLocalToWorld(origin, cosY, sinY, c3),
           MkLocalToWorld(origin, cosY, sinY, rL), MkLocalToWorld(origin, cosY, sinY, rR),
           (Vector2){0,0}, (Vector2){uL,0}, (Vector2){uL*0.8f,1.4f}, (Vector2){uL*0.2f,1.4f},
           MkRotDir(cosY, sinY, Vector3Normalize((Vector3){0, 0.8f, -1.0f})), roofCol);
    MkQuad(tex, MkLocalToWorld(origin, cosY, sinY, c1), MkLocalToWorld(origin, cosY, sinY, c2),
           MkLocalToWorld(origin, cosY, sinY, rR), MkLocalToWorld(origin, cosY, sinY, rR),
           (Vector2){0,0}, (Vector2){uS,0}, (Vector2){uS*0.5f,1.4f}, (Vector2){uS*0.5f,1.4f},
           MkRotDir(cosY, sinY, Vector3Normalize((Vector3){1.0f, 0.8f, 0})), roofCol);
    MkQuad(tex, MkLocalToWorld(origin, cosY, sinY, c3), MkLocalToWorld(origin, cosY, sinY, c0),
           MkLocalToWorld(origin, cosY, sinY, rL), MkLocalToWorld(origin, cosY, sinY, rL),
           (Vector2){0,0}, (Vector2){uS,0}, (Vector2){uS*0.5f,1.4f}, (Vector2){uS*0.5f,1.4f},
           MkRotDir(cosY, sinY, Vector3Normalize((Vector3){-1.0f, 0.8f, 0})), roofCol);
    MkPost(origin, cosY, sinY, rL, rR, 0.14f, 0.14f, 6, kMkStoneDkSol);
}

// Helper: emit one solid megalithic ashlar segment [s0..s1] in local +X, outer face at +Z.
static void MkWallSegment(Vector3 origin, float cosY, float sinY,
                          float s0, float s1, float h, float thick, unsigned int seed)
{
    const float len = s1 - s0;
    if (len < 0.25f) return;
    const float cx = 0.5f * (s0 + s1);
    const Texture2D stoneTex = s_mkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const Texture2D earthTex = s_mkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_RAMMED_EARTH);

    // Core continuous backing masonry recessed well behind all battered outer ashlar courses
    MkBox(origin, cosY, sinY, cx, -1.6f, -0.45f, len, 1.6f + h - 0.1f, thick * 0.80f,
          VK_TEX_STONE, kMkStoneDark);

    // Massive unbonded coursed limestone blocks on the outer (+Z) battered face:
    // bottom courses are taller/heavier/darker, tapering to lighter smaller blocks above.
    const int courses = 5;
    float yBot = -0.3f;
    const float courseFrac[5] = {0.26f, 0.23f, 0.20f, 0.17f, 0.14f};
    const float zOut = thick * 0.50f;
    for (int r = 0; r < courses; ++r) {
        const float ch = (h + 0.3f) * courseFrac[r];
        const float batter = (float)r * 0.055f;
        const float bwBase = Lerp(4.4f, 2.3f, (float)r / 4.0f);
        float xCur = s0;
        int bIdx = 0;
        while (xCur < s1 - 0.05f) {
            const float j = MkHash01(seed + (unsigned int)(r * 371 + bIdx * 53));
            const float bw = fminf(s1 - xCur, bwBase * (0.82f + 0.36f * j));
            const float dz = 0.10f + 0.12f * MkHash01(seed + (unsigned int)(r * 919 + bIdx * 131));
            const Color bc = (j < 0.22f) ? kMkStoneMoss :
                             (j < 0.50f) ? kMkStoneDark :
                             (r >= 3)    ? kMkStoneLight : kMkStoneMid;
            const Vector3 a = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + 0.04f, yBot + 0.04f, zOut - batter + dz});
            const Vector3 b = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + bw - 0.04f, yBot + 0.04f, zOut - batter + dz});
            const Vector3 c = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + bw - 0.04f, yBot + ch - 0.04f, zOut - batter - 0.03f + dz});
            const Vector3 d = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + 0.04f, yBot + ch - 0.04f, zOut - batter - 0.03f + dz});
            const float uW = bw * 0.48f, uH = ch * 0.48f;
            MkQuad(stoneTex, a, b, c, d, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
                   MkRotDir(cosY, sinY, (Vector3){0, 0.04f, 1.0f}), bc);
            // Return beveled top ledge so each coursed stone block catches sunlight clearly
            const Vector3 t0 = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + 0.04f, yBot + ch - 0.04f, zOut - batter - 0.03f + dz});
            const Vector3 t1 = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + bw - 0.04f, yBot + ch - 0.04f, zOut - batter - 0.03f + dz});
            const Vector3 t2 = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + bw - 0.04f, yBot + ch - 0.04f, zOut - 0.45f});
            const Vector3 t3 = MkLocalToWorld(origin, cosY, sinY, (Vector3){xCur + 0.04f, yBot + ch - 0.04f, zOut - 0.45f});
            MkQuad(stoneTex, t0, t1, t2, t3, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,0.25f}, (Vector2){0,0.25f},
                   (Vector3){0,1,0}, kMkStoneLight);
            xCur += bw;
            bIdx++;
        }
        yBot += ch;
    }
    // Flat dressed stone walkway crest & projecting coping slab
    MkBox(origin, cosY, sinY, cx, h - 0.14f, -0.32f, len + 0.12f, 0.36f, thick + 0.10f,
          VK_TEX_STONE, kMkStoneLight);
    // Low stone outer parapet with merlon blocks
    MkBox(origin, cosY, sinY, cx, h + 0.22f, zOut - 0.92f, len, 0.72f, 0.56f,
          VK_TEX_STONE, kMkStoneMid);
    const float merlonStep = 4.2f;
    for (float mx = s0 + 1.6f; mx < s1 - 1.2f; mx += merlonStep) {
        MkBox(origin, cosY, sinY, mx, h + 0.94f, zOut - 0.92f, 1.65f, 0.52f, 0.58f,
              VK_TEX_STONE, kMkStoneLight);
    }
    // Sloped earthen inner backing embankment (đắp đất mặt trong thành nhà Hồ)
    const Vector3 e0 = MkLocalToWorld(origin, cosY, sinY, (Vector3){s0, -0.4f, -thick * 0.48f - 4.4f});
    const Vector3 e1 = MkLocalToWorld(origin, cosY, sinY, (Vector3){s1, -0.4f, -thick * 0.48f - 4.4f});
    const Vector3 e2 = MkLocalToWorld(origin, cosY, sinY, (Vector3){s1, h - 0.16f, -thick * 0.46f});
    const Vector3 e3 = MkLocalToWorld(origin, cosY, sinY, (Vector3){s0, h - 0.16f, -thick * 0.46f});
    MkQuad(earthTex, e1, e0, e3, e2, (Vector2){0,0}, (Vector2){len * 0.18f, 0},
           (Vector2){len * 0.18f, 1.8f}, (Vector2){0, 1.8f},
           MkRotDir(cosY, sinY, Vector3Normalize((Vector3){0, 0.65f, -0.76f})), kMkEarthRamp);
}

void MegalithKit_DrawStoneWallSpan(Vector3 a, Vector3 b, float height, float thickness,
                                   float gapStart, float gapWidth, unsigned int seed)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.5f) return;
    // Local +X runs a -> b; local +Z points to the right of (a -> b) (outward for CW rings)
    const float cosY = dx / len;
    const float sinY = -dz / len;
    const float h = fmaxf(height, 3.0f);
    const float t = fmaxf(thickness, 2.4f);

    if (gapWidth <= 0.1f || gapStart >= len || gapStart + gapWidth <= 0.0f) {
        MkWallSegment(a, cosY, sinY, 0.0f, len, h, t, seed);
    } else {
        const float g0 = Clamp(gapStart, 0.0f, len);
        const float g1 = Clamp(gapStart + gapWidth, 0.0f, len);
        if (g0 > 0.25f) MkWallSegment(a, cosY, sinY, 0.0f, g0, h, t, seed);
        if (len - g1 > 0.25f) MkWallSegment(a, cosY, sinY, g1, len, h, t, seed + 1301u);
    }
}

// Helper: emit one interlocking wedge-shaped pomelo-segment (múi bưởi) stone arch opening
// centered at (cx, 0, 0), vault depth d along Z.
static void MkPomeloArchVault(Vector3 origin, float cosY, float sinY,
                              float cx, float span, float springY, float archRise,
                              float topY, float d, unsigned int seed)
{
    const Texture2D stoneTex = s_mkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const float rx = span * 0.5f;
    const float hd = d * 0.5f;
    const int voussoirs = 11; // odd count puts a proud locking keystone at crown

    for (int i = 0; i < voussoirs; ++i) {
        const float a0 = PI * ((float)i / (float)voussoirs);
        const float a1 = PI * ((float)(i + 1) / (float)voussoirs);
        const float rOuter = (i == voussoirs / 2) ? 1.08f : 0.96f;
        const float xIn0 = cx - cosf(a0) * rx, yIn0 = springY + sinf(a0) * archRise;
        const float xIn1 = cx - cosf(a1) * rx, yIn1 = springY + sinf(a1) * archRise;
        const float xOut0 = cx - cosf(a0) * (rx + rOuter), yOut0 = springY + sinf(a0) * (archRise + rOuter * 1.1f);
        const float xOut1 = cx - cosf(a1) * (rx + rOuter), yOut1 = springY + sinf(a1) * (archRise + rOuter * 1.1f);
        const Color vc = (i == voussoirs / 2) ? kMkStoneWarm :
                         (i & 1) ? kMkStoneLight : kMkStoneMid;
        // Front (+Z) and back (-Z) pomelo-segment wedge faces
        MkQuad(stoneTex,
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn0, yIn0, hd + 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn1, yIn1, hd + 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut1, yOut1, hd + 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut0, yOut0, hd + 0.08f}),
               (Vector2){0,0}, (Vector2){0.6f,0}, (Vector2){0.7f,0.7f}, (Vector2){0,0.7f},
               MkRotDir(cosY, sinY, (Vector3){0, 0, 1}), vc);
        MkQuad(stoneTex,
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn1, yIn1, -hd - 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn0, yIn0, -hd - 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut0, yOut0, -hd - 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut1, yOut1, -hd - 0.08f}),
               (Vector2){0,0}, (Vector2){0.6f,0}, (Vector2){0.7f,0.7f}, (Vector2){0,0.7f},
               MkRotDir(cosY, sinY, (Vector3){0, 0, -1}), vc);
        // Deep barrel-vault stone soffit connecting front to back
        const float am = 0.5f * (a0 + a1);
        const Vector3 nIn = {cosf(am), -sinf(am), 0.0f};
        MkQuad(stoneTex,
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn1, yIn1, hd + 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn0, yIn0, hd + 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn0, yIn0, -hd - 0.08f}),
               MkLocalToWorld(origin, cosY, sinY, (Vector3){xIn1, yIn1, -hd - 0.08f}),
               (Vector2){0,0}, (Vector2){0.5f,0}, (Vector2){0.5f,d * 0.45f}, (Vector2){0,d * 0.45f},
               MkRotDir(cosY, sinY, nIn), kMkStoneDark);
        // Spandrel infill rising from outer arch edge up to flat gate deck
        const Color spCol = ((i + (int)seed) % 3 == 0) ? kMkStoneMoss : kMkStoneMid;
        if (topY > yOut0 + 0.02f || topY > yOut1 + 0.02f) {
            MkQuad(stoneTex,
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut0, yOut0, hd}),
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut1, yOut1, hd}),
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut1, topY, hd}),
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut0, topY, hd}),
                   (Vector2){0,0}, (Vector2){0.6f,0}, (Vector2){0.6f,0.9f}, (Vector2){0,0.9f},
                   MkRotDir(cosY, sinY, (Vector3){0,0,1}), spCol);
            MkQuad(stoneTex,
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut1, yOut1, -hd}),
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut0, yOut0, -hd}),
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut0, topY, -hd}),
                   MkLocalToWorld(origin, cosY, sinY, (Vector3){xOut1, topY, -hd}),
                   (Vector2){0,0}, (Vector2){0.6f,0}, (Vector2){0.6f,0.9f}, (Vector2){0,0.9f},
                   MkRotDir(cosY, sinY, (Vector3){0,0,-1}), spCol);
        }
    }
    // Flat vertical cheek walls flanking the arch opening below springY
    for (int s = -1; s <= 1; s += 2) {
        const float wx = cx + (float)s * (rx + 0.04f);
        MkBox(origin, cosY, sinY, wx, -0.4f, 0.0f, 0.24f, springY + 0.45f, d + 0.14f,
              VK_TEX_STONE, kMkStoneDark);
    }
    // Roadway sill paving slab running cleanly through vault
    MkBox(origin, cosY, sinY, cx, -0.18f, 0.0f, span + 0.4f, 0.24f, d + 0.6f,
          VK_TEX_STONE, kMkStoneWarm);
}

void MegalithKit_DrawPomeloArchGate(Vector3 origin, float yawDeg, int arches,
                                    float totalWidth, float wallHeight, unsigned int seed)
{
    const int nArches = (arches >= 3) ? 3 : 1;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float h = fmaxf(wallHeight, (nArches == 3) ? 9.2f : 7.4f);
    const float d = (nArches == 3) ? 10.6f : 8.4f;
    const float w = fmaxf(totalWidth, (nArches == 3) ? 20.0f : 12.6f);

    if (nArches == 3) {
        // Real Cửa Nam proportions: central arch ~5.8 m wide, flanking arches ~3.8 m wide
        const float cSpan = 5.6f, sSpan = 3.8f;
        const float cSpring = 3.0f, cRise = 2.8f;
        const float sSpring = 2.4f, sRise = 2.0f;
        const float pierW = 2.2f;
        const float sCx = cSpan * 0.5f + pierW + sSpan * 0.5f;
        const float outerPierX = sCx + sSpan * 0.5f;
        const float outerPierW = fmaxf(2.4f, (w * 0.5f) - outerPierX);

        // Two central piers + two wide outer buttress piers
        for (int s = -1; s <= 1; s += 2) {
            MkBox(origin, cosY, sinY, (float)s * (cSpan * 0.5f + pierW * 0.5f), -1.2f, 0.0f,
                  pierW, h + 1.2f, d, VK_TEX_STONE, kMkStoneMid);
            MkBox(origin, cosY, sinY, (float)s * (outerPierX + outerPierW * 0.5f), -1.2f, 0.0f,
                  outerPierW, h + 1.2f, d + 0.6f, VK_TEX_STONE, kMkStoneDark);
            // Massive base plinth quoins
            MkBox(origin, cosY, sinY, (float)s * (outerPierX + outerPierW * 0.5f), -1.2f, 0.0f,
                  outerPierW + 0.55f, 3.2f, d + 1.1f, VK_TEX_STONE, kMkStoneMoss);
        }
        // Solid stone header beams spanning above arch voussoirs up to gate terrace
        MkBox(origin, cosY, sinY, 0.0f, cSpring + cRise + 1.0f, 0.0f, w, h - (cSpring + cRise + 1.0f), d,
              VK_TEX_STONE, kMkStoneMid);
        for (int s = -1; s <= 1; s += 2) {
            MkBox(origin, cosY, sinY, (float)s * sCx, sSpring + sRise + 0.9f, 0.0f,
                  sSpan + 2.0f, (cSpring + cRise + 1.0f) - (sSpring + sRise + 0.9f), d,
                  VK_TEX_STONE, kMkStoneDark);
        }
        MkPomeloArchVault(origin, cosY, sinY, 0.0f, cSpan, cSpring, cRise, h, d, seed);
        MkPomeloArchVault(origin, cosY, sinY, -sCx, sSpan, sSpring, sRise, h, d, seed + 17u);
        MkPomeloArchVault(origin, cosY, sinY,  sCx, sSpan, sSpring, sRise, h, d, seed + 31u);
    } else {
        // Real Cửa Đông / Tây / Bắc single monumental arch (~5.6 m wide)
        const float span = 5.4f, springY = 2.8f, rise = 2.6f;
        const float pierW = (w - span) * 0.5f;
        for (int s = -1; s <= 1; s += 2) {
            const float px = (float)s * (span * 0.5f + pierW * 0.5f);
            MkBox(origin, cosY, sinY, px, -1.2f, 0.0f, pierW, h + 1.2f, d, VK_TEX_STONE, kMkStoneMid);
            MkBox(origin, cosY, sinY, px, -1.2f, 0.0f, pierW + 0.45f, 2.8f, d + 0.65f, VK_TEX_STONE, kMkStoneMoss);
        }
        MkBox(origin, cosY, sinY, 0.0f, springY + rise + 1.0f, 0.0f, w, h - (springY + rise + 1.0f), d,
              VK_TEX_STONE, kMkStoneMid);
        MkPomeloArchVault(origin, cosY, sinY, 0.0f, span, springY, rise, h, d, seed);
    }

    // Upper stone terrace coping + crenellated limestone parapet blocks
    MkBox(origin, cosY, sinY, 0.0f, h, 0.0f, w + 0.8f, 0.42f, d + 0.9f, VK_TEX_STONE, kMkStoneLight);
    const int merlons = (nArches == 3) ? 7 : 4;
    for (int i = 0; i < merlons; ++i) {
        const float t = (merlons > 1) ? ((float)i / (float)(merlons - 1)) : 0.5f;
        const float mx = Lerp(-w * 0.42f, w * 0.42f, t);
        for (int fz = -1; fz <= 1; fz += 2) {
            MkBox(origin, cosY, sinY, mx, h + 0.42f, (float)fz * (d * 0.44f),
                  1.55f, 0.92f, 0.62f, VK_TEX_STONE, kMkStoneLight);
        }
    }
    // Inscribed recessed dark limestone tablet above main central arch
    MkBox(origin, cosY, sinY, 0.0f, h - 1.15f, d * 0.52f, (nArches == 3) ? 3.2f : 2.2f, 0.72f, 0.16f,
          VK_TEX_STONE, kMkStoneDark);
}

void MegalithKit_DrawHeadlessDragonStair(Vector3 origin, float yawDeg, float width,
                                         float rise, float run, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float w = fmaxf(width, 4.6f);
    const float h = fmaxf(rise, 1.4f);
    const float r = fmaxf(run, 5.2f);
    const int steps = 9;

    // Stepped blue-grey limestone stair flights descending toward +Z
    for (int i = 0; i < steps; ++i) {
        const float t = (float)i / (float)steps;
        const float sy = Lerp(h, 0.12f, t);
        const float sz = Lerp(-r * 0.45f, r * 0.45f, t);
        const float sd = (r / (float)steps) + 0.08f;
        MkBox(origin, cosY, sinY, 0.0f, -0.15f, sz, w, sy + 0.15f, sd,
              VK_TEX_STONE, (i & 1) ? kMkStoneMid : kMkStoneLight);
    }

    // Paired sinuous 7-curve headless stone dragon balustrades (đôi rồng đá mất đầu)
    for (int s = -1; s <= 1; s += 2) {
        const float dx = (float)s * (w * 0.50f + 0.46f);
        // Solid stone stringer wall underneath the dragon body
        for (int seg = 0; seg < 6; ++seg) {
            const float u = (float)seg / 5.0f;
            const float sz = Lerp(-r * 0.42f, r * 0.44f, u);
            const float sh = Lerp(h, 0.45f, u);
            MkBox(origin, cosY, sinY, dx, -0.15f, sz, 0.72f, sh + 0.25f, r / 5.4f,
                  VK_TEX_STONE, kMkStoneDark);
        }
        // Sinuous 7-curve carved stone body (tapering smoothly toward tail; flat broken neck)
        Vector3 prev = {dx, h + 0.42f, -r * 0.44f};
        const int segs = 14;
        for (int k = 1; k <= segs; ++k) {
            const float u = (float)k / (float)segs;
            const float sz = Lerp(-r * 0.44f, r * 0.46f, u);
            const float baseY = Lerp(h + 0.36f, 0.85f, u);
            const float waveY = 0.14f * sinf(u * 7.0f * PI);
            const float waveX = (float)s * 0.07f * cosf(u * 5.0f * PI);
            const float radB = Lerp(0.22f, 0.34f, u); // thicker chest near +Z front, slender tail at -Z
            const Vector3 cur = {dx + waveX, baseY + waveY, sz};
            MkPost(origin, cosY, sinY, prev, cur, radB * 0.96f, radB, 8, kMkDragonSol);
            VillageBake_EmitSphereEx(MkLocalToWorld(origin, cosY, sinY, cur), radB * 0.97f, 5, 6, MkTint(kMkDragonSol));
            // Dorsal stone flame/fin crest along back curve
            if (k % 2 == 0) {
                MkBox(origin, cosY, sinY, cur.x, cur.y + radB * 0.65f, cur.z,
                      0.14f, 0.24f, 0.28f, VK_TEX_STONE, kMkStoneMoss);
            }
            prev = cur;
        }
        // Flat weathered chest fracture plane where head is historically missing (respectful form)
        MkBox(origin, cosY, sinY, dx, 0.88f, r * 0.48f, 0.56f, 0.62f, 0.24f,
              VK_TEX_STONE, kMkStoneDark);
    }
}

void MegalithKit_DrawQuarryBlock(Vector3 origin, float yawDeg, float length,
                                 float width, float height, bool onRollers, unsigned int seed)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float L = fmaxf(length, 1.8f);
    const float W = fmaxf(width, 0.9f);
    const float H = fmaxf(height, 0.7f);
    const float lift = onRollers ? 0.34f : 0.0f;

    if (onRollers) {
        for (int i = -1; i <= 1; ++i) {
            const float rz = (float)i * (L * 0.32f);
            MkPost(origin, cosY, sinY, (Vector3){-W * 0.76f, 0.18f, rz},
                   (Vector3){W * 0.76f, 0.18f, rz}, 0.18f, 0.18f, 8, kMkWoodDkSolid);
        }
    }
    const Color c = (MkHash01(seed + 5u) < 0.35f) ? kMkStoneMoss : kMkStoneMid;
    MkBox(origin, cosY, sinY, 0.0f, lift, 0.0f, W, H, L, VK_TEX_STONE, c);
    // Split quarry chisel wedge notches along upper flank edge
    for (int k = 0; k < 3; ++k) {
        const float kz = Lerp(-L * 0.34f, L * 0.34f, (float)k / 2.0f);
        MkBox(origin, cosY, sinY, W * 0.46f, lift + H - 0.12f, kz, 0.18f, 0.16f, 0.22f,
              VK_TEX_STONE, kMkStoneDark);
    }
}

void MegalithKit_DrawStoneGantry(Vector3 origin, float yawDeg, float height, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float h = fmaxf(height, 5.2f);
    const float spread = 2.8f;

    // Two braced A-frame timber legs supporting heavy crossbeam
    for (int s = -1; s <= 1; s += 2) {
        const float lx = (float)s * spread;
        MkPost(origin, cosY, sinY, (Vector3){lx, -0.2f, -1.8f}, (Vector3){lx, h, 0.0f}, 0.18f, 0.14f, 8, kMkWoodSolid);
        MkPost(origin, cosY, sinY, (Vector3){lx, -0.2f,  1.8f}, (Vector3){lx, h, 0.0f}, 0.18f, 0.14f, 8, kMkWoodSolid);
        MkBox(origin, cosY, sinY, lx, h * 0.36f, 0.0f, 0.24f, 0.22f, 2.5f, VK_TEX_PLANK, kMkWoodTexDark);
    }
    // Top hoisting beam + rope tackle + timber sling cradle + hanging stone block
    MkPost(origin, cosY, sinY, (Vector3){-spread - 0.6f, h, 0.0f},
           (Vector3){spread + 0.6f, h, 0.0f}, 0.20f, 0.20f, 8, kMkWoodDkSolid);
    MkPost(origin, cosY, sinY, (Vector3){-0.68f, h, 0.0f}, (Vector3){-0.68f, h * 0.24f, 0.0f},
           0.05f, 0.05f, 5, kMkRopeSolid);
    MkPost(origin, cosY, sinY, (Vector3){ 0.68f, h, 0.0f}, (Vector3){ 0.68f, h * 0.24f, 0.0f},
           0.05f, 0.05f, 5, kMkRopeSolid);
    MkBox(origin, cosY, sinY, 0.0f, h * 0.24f, 0.0f, 1.85f, 0.96f, 1.25f, VK_TEX_STONE, kMkStoneLight);
    MkBox(origin, cosY, sinY, -0.68f, h * 0.21f, 0.0f, 0.20f, 0.14f, 1.48f, VK_TEX_PLANK, kMkWoodTexDark);
    MkBox(origin, cosY, sinY,  0.68f, h * 0.21f, 0.0f, 0.20f, 0.14f, 1.48f, VK_TEX_PLANK, kMkWoodTexDark);
}

void MegalithKit_DrawTieredAltar(Vector3 origin, float yawDeg, float baseSize,
                                 int tiers, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int n = (tiers < 2) ? 2 : (tiers > 5 ? 5 : tiers);
    const float bs = fmaxf(baseSize, 12.0f);
    float y = -0.2f;

    // Concentric square limestone-retained earth terraces ascending upward
    for (int i = 0; i < n; ++i) {
        const float t = (float)i / (float)n;
        const float sz = bs * (1.0f - t * 0.62f);
        const float th = (i == 0) ? 0.85f : 0.72f;
        MkBox(origin, cosY, sinY, 0.0f, y, 0.0f, sz, th, sz,
              VK_TEX_STONE, (i & 1) ? kMkStoneMid : kMkStoneWarm);
        MkBox(origin, cosY, sinY, 0.0f, y + th - 0.10f, 0.0f, sz - 0.55f, 0.14f, sz - 0.55f,
              VK_TEX_RAMMED_EARTH, kMkEarthRamp);
        y += th;
    }
    // Central circular Viên Đàn heaven-worship drum dais + bronze censer
    VillageBake_EmitCylinder(MkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y, 0.0f}),
                             bs * 0.14f, bs * 0.13f, 0.55f, 14, MkTint(kMkStoneSolid));
    VillageBake_EmitCylinder(MkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.55f, 0.0f}),
                             0.42f, 0.56f, 0.52f, 10, MkTint(kMkBronzeDark));
    VillageBake_EmitCylinder(MkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 1.07f, 0.0f}),
                             0.60f, 0.58f, 0.12f, 10, MkTint(kMkBronzeRim));
    // Four cardinal stone step ramps aligned flush against each concentric terrace face
    for (int dir = 0; dir < 4; ++dir) {
        const float da = rad + (float)dir * (PI * 0.5f);
        const float dc = cosf(da), ds = sinf(da);
        float ty = -0.2f;
        for (int k = 0; k < n; ++k) {
            const float t = (float)k / (float)n;
            const float sz = bs * (1.0f - t * 0.62f);
            const float th = (k == 0) ? 0.85f : 0.72f;
            const float rz = sz * 0.50f + 0.55f;
            MkBox(origin, dc, ds, 0.0f, ty, rz, 3.0f, th * 0.55f, 1.25f,
                  VK_TEX_STONE, kMkStoneLight);
            MkBox(origin, dc, ds, 0.0f, ty + th * 0.45f, rz - 0.55f, 3.0f, th * 0.55f, 1.05f,
                  VK_TEX_STONE, kMkStoneMid);
            ty += th;
        }
    }
}

void MegalithKit_DrawMemorialSlabShrine(Vector3 origin, float yawDeg, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Modest quiet stone court plinth & paired stone gateposts
    MkBox(origin, cosY, sinY, 0.0f, -0.2f, 0.0f, 8.8f, 0.65f, 9.4f, VK_TEX_STONE, kMkStoneMid);
    for (int s = -1; s <= 1; s += 2) {
        const float px = (float)s * 2.1f;
        MkBox(origin, cosY, sinY, px, 0.45f, 3.8f, 0.72f, 2.45f, 0.72f, VK_TEX_STONE, kMkStoneLight);
        MkBox(origin, cosY, sinY, px, 2.90f, 3.8f, 0.88f, 0.24f, 0.88f, VK_TEX_STONE, kMkStoneDark);
    }
    // Tiered bronze censer before shrine hall
    MkBox(origin, cosY, sinY, 0.0f, 0.45f, 1.9f, 1.12f, 0.22f, 1.12f, VK_TEX_STONE, kMkStoneDark);
    VillageBake_EmitCylinder(MkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.67f, 1.9f}),
                             0.30f, 0.42f, 0.46f, 10, MkTint(kMkBronzeDark));
    VillageBake_EmitSphereEx(MkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.22f, 1.9f}),
                             0.11f, 5, 6, MkTint(kMkLanternGlow));

    // Open-front modest sanctuary hall cradling the weathered memorial limestone slab
    MkBox(origin, cosY, sinY, 0.0f, 0.45f, -1.9f, 6.2f, 2.95f, 3.8f, VK_TEX_WALL, kMkWallPlaster);
    MkBox(origin, cosY, sinY, 0.0f, 0.45f, 0.04f, 1.85f, 1.45f, 0.44f, VK_TEX_STONE, kMkStoneMoss);
    MkBox(origin, cosY, sinY, 0.0f, 0.45f, 0.28f, 2.25f, 0.28f, 0.68f, VK_TEX_STONE, kMkStoneDark);
    for (int s = -1; s <= 1; s += 2) {
        MkPost(origin, cosY, sinY, (Vector3){(float)s * 2.65f, 0.45f, 0.72f},
               (Vector3){(float)s * 2.65f, 3.40f, 0.72f}, 0.14f, 0.13f, 8, kMkVermilion);
    }
    MkHippedRoof(origin, cosY, sinY, 0.0f, 3.40f, -1.25f, 8.2f, 6.2f, 2.15f, kMkTileDark);
}

void MegalithKit_DrawSteppedWell(Vector3 origin, float yawDeg, float size, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float s = fmaxf(size, 6.0f);
    const float wall = 0.72f;

    // Square raised limestone coping curb (4 walls framing open shaft)
    for (int side = -1; side <= 1; side += 2) {
        MkBox(origin, cosY, sinY, 0.0f, -0.35f, (float)side * (s * 0.5f - wall * 0.5f),
              s, 0.85f, wall, VK_TEX_STONE, kMkStoneLight);
        MkBox(origin, cosY, sinY, (float)side * (s * 0.5f - wall * 0.5f), -0.35f, 0.0f,
              wall, 0.85f, s - wall * 2.0f, VK_TEX_STONE, kMkStoneMid);
    }
    // Descending concentric stone step collars inside shaft (Giếng Vua motif)
    for (int ring = 1; ring <= 3; ++ring) {
        const float rs = s - (float)ring * 1.45f;
        const float ry = -0.35f - (float)ring * 0.48f;
        if (rs < 1.6f) break;
        const float rw = 0.62f;
        for (int side = -1; side <= 1; side += 2) {
            MkBox(origin, cosY, sinY, 0.0f, ry, (float)side * (rs * 0.5f - rw * 0.5f),
                  rs, 0.48f, rw, VK_TEX_STONE, (ring & 1) ? kMkStoneDark : kMkStoneMoss);
            MkBox(origin, cosY, sinY, (float)side * (rs * 0.5f - rw * 0.5f), ry, 0.0f,
                  rw, 0.48f, rs - rw * 2.0f, VK_TEX_STONE, (ring & 1) ? kMkStoneDark : kMkStoneMoss);
        }
    }
    // Dark cool reflective stone-well water floor
    MkBox(origin, cosY, sinY, 0.0f, -1.95f, 0.0f, s - 1.5f, 0.14f, s - 1.5f,
          VK_TEX_STONE, (Color){44, 72, 82, 255});
}

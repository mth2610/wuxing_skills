// maps/toolkit/map_port_kit.c
// Reusable, Map-Agnostic Southern River-Port, Vauban Citadel & Cultural Craft Toolkit.
// Strict C99, backend-agnostic VillageBake_* emitters, zero map-specific hardcoding.
// Textured quads use near-white multipliers; untextured cylinders/spheres use pre-baked
// saturated solid vertex colors so nothing washes white without a texture multiply.

#include "maps/toolkit/map_port_kit.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>

static VillageKitContext s_pkCtx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.5f, -0.7f, -0.4f},
    .directLight = 1.0f,
};

// Textured multipliers
static const Color kPkLaterite    = {208, 186, 174, 255};
static const Color kPkGranite     = {204, 210, 212, 255};
static const Color kPkGraniteDark = {144, 150, 156, 255};
static const Color kPkTileDark    = {124, 130, 136, 255};
static const Color kPkPlaster     = {218, 206, 184, 255};
static const Color kPkWoodTex     = {188, 154, 124, 255};
static const Color kPkWoodTexDark = {132, 102,  82, 255};
static const Color kPkSailTex     = {236, 216, 174, 255};
static const Color kPkBronzeDark  = { 76,  62,  48, 255};
static const Color kPkBronzeRim   = {128,  98,  64, 255};
static const Color kPkEyeWhite    = {232, 226, 212, 255};
static const Color kPkEyeDark     = { 30,  28,  30, 255};

// Pre-baked solid vertex colors for untextured cylinders/spheres/fronds
static const Color kPkWoodSolid     = { 94,  64,  42, 255};
static const Color kPkWoodDarkSolid = { 60,  42,  30, 255};
static const Color kPkHullSolid     = { 78,  48,  34, 255};
static const Color kPkVermilion     = {164,  48,  38, 255};
static const Color kPkGold          = {198, 154,  66, 255};
static const Color kPkIndigo        = { 42,  64,  92, 255};
static const Color kPkGraniteSolid  = {146, 152, 156, 255};
static const Color kPkLanternGlow   = {255, 194,  92, 255};
static const Color kPkFrondDark     = { 44,  96,  52, 255};
static const Color kPkFrondBright   = { 78, 138,  66, 255};

void PortKit_SetContext(const VillageKitContext *ctx)
{
    if (ctx) s_pkCtx = *ctx;
}

static inline Color PkTint(Color c) { return ColorTint(c, s_pkCtx.propTint); }

static inline float PkHash01(unsigned int s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

static inline Vector3 PkLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 p)
{
    return (Vector3){
        origin.x + p.x * cosY + p.z * sinY,
        origin.y + p.y,
        origin.z - p.x * sinY + p.z * cosY
    };
}

static inline Vector3 PkRotDir(float cosY, float sinY, Vector3 n)
{
    return (Vector3){n.x * cosY + n.z * sinY, n.y, -n.x * sinY + n.z * cosY};
}

static void PkQuad(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                   Vector2 uva, Vector2 uvb, Vector2 uvc, Vector2 uvd,
                   Vector3 normal, Color baseColor)
{
    const Color col = VillageKit_FaceTint(PkTint(baseColor), normal);
    VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
}

static void PkBox(Vector3 origin, float cosY, float sinY,
                  float x, float y, float z, float w, float h, float d,
                  VillageKitTexId texId, Color color)
{
    if (w <= 0.005f || h <= 0.005f || d <= 0.005f) return;
    const Texture2D tex = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(texId);
    const float inv = tex.id ? (1.0f / fmaxf(VillageKit_GetArchTexMeters(texId), 0.25f)) : 1.0f;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const Vector3 p000 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z - hd});
    const Vector3 p100 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z - hd});
    const Vector3 p101 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z + hd});
    const Vector3 p001 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z + hd});
    const Vector3 p010 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z - hd});
    const Vector3 p110 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z - hd});
    const Vector3 p111 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z + hd});
    const Vector3 p011 = PkLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z + hd});

    const float uW = w * inv, uD = d * inv, uH = h * inv;
    PkQuad(tex, p001, p101, p111, p011, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){0,0,1}), color);
    PkQuad(tex, p100, p000, p010, p110, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){0,0,-1}), color);
    PkQuad(tex, p101, p100, p110, p111, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){1,0,0}), color);
    PkQuad(tex, p000, p001, p011, p010, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
           PkRotDir(cosY, sinY, (Vector3){-1,0,0}), color);
    PkQuad(tex, p011, p111, p110, p010, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uD}, (Vector2){0,uD},
           (Vector3){0,1,0}, color);
}

static void PkPost(Vector3 origin, float cosY, float sinY,
                   Vector3 a, Vector3 b, float rBot, float rTop, int sides, Color color)
{
    VillageBake_EmitCylinderEx(PkLocalToWorld(origin, cosY, sinY, a),
                               PkLocalToWorld(origin, cosY, sinY, b),
                               rBot, rTop, sides, PkTint(color));
}

// Simple hipped dark-tile roof over local center (x, y, z)
static void PkHippedRoof(Vector3 origin, float cosY, float sinY,
                         float cx, float baseY, float cz, float w, float d, float rise, Color roofCol)
{
    const Texture2D tex = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_TILE_NOSE);
    const float hw = w * 0.5f, hd = d * 0.5f;
    const float ridgeHalf = fmaxf(0.2f, (w - d * 0.7f) * 0.5f);
    const Vector3 c0 = {cx - hw, baseY, cz + hd};
    const Vector3 c1 = {cx + hw, baseY, cz + hd};
    const Vector3 c2 = {cx + hw, baseY, cz - hd};
    const Vector3 c3 = {cx - hw, baseY, cz - hd};
    const Vector3 rL = {cx - ridgeHalf, baseY + rise, cz};
    const Vector3 rR = {cx + ridgeHalf, baseY + rise, cz};
    const float uL = w * 0.45f, uS = d * 0.45f;
    PkQuad(tex, PkLocalToWorld(origin, cosY, sinY, c0), PkLocalToWorld(origin, cosY, sinY, c1),
           PkLocalToWorld(origin, cosY, sinY, rR), PkLocalToWorld(origin, cosY, sinY, rL),
           (Vector2){0,0}, (Vector2){uL,0}, (Vector2){uL*0.8f,1.4f}, (Vector2){uL*0.2f,1.4f},
           PkRotDir(cosY, sinY, Vector3Normalize((Vector3){0, 0.8f, 1.0f})), roofCol);
    PkQuad(tex, PkLocalToWorld(origin, cosY, sinY, c2), PkLocalToWorld(origin, cosY, sinY, c3),
           PkLocalToWorld(origin, cosY, sinY, rL), PkLocalToWorld(origin, cosY, sinY, rR),
           (Vector2){0,0}, (Vector2){uL,0}, (Vector2){uL*0.8f,1.4f}, (Vector2){uL*0.2f,1.4f},
           PkRotDir(cosY, sinY, Vector3Normalize((Vector3){0, 0.8f, -1.0f})), roofCol);
    PkQuad(tex, PkLocalToWorld(origin, cosY, sinY, c1), PkLocalToWorld(origin, cosY, sinY, c2),
           PkLocalToWorld(origin, cosY, sinY, rR), PkLocalToWorld(origin, cosY, sinY, rR),
           (Vector2){0,0}, (Vector2){uS,0}, (Vector2){uS*0.5f,1.4f}, (Vector2){uS*0.5f,1.4f},
           PkRotDir(cosY, sinY, Vector3Normalize((Vector3){1.0f, 0.8f, 0})), roofCol);
    PkQuad(tex, PkLocalToWorld(origin, cosY, sinY, c3), PkLocalToWorld(origin, cosY, sinY, c0),
           PkLocalToWorld(origin, cosY, sinY, rL), PkLocalToWorld(origin, cosY, sinY, rL),
           (Vector2){0,0}, (Vector2){uS,0}, (Vector2){uS*0.5f,1.4f}, (Vector2){uS*0.5f,1.4f},
           PkRotDir(cosY, sinY, Vector3Normalize((Vector3){-1.0f, 0.8f, 0})), roofCol);
    PkPost(origin, cosY, sinY, rL, rR, 0.14f, 0.14f, 6, kPkGraniteSolid);
}

void PortKit_DrawVaubanGate(Vector3 origin, float yawDeg, float clearWidth,
                            float height, unsigned int seed)
{
    (void)seed;
    const float cw = fmaxf(clearWidth, 4.4f);
    const float h = fmaxf(height, 4.8f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float pierW = 3.2f;
    const float d = 7.4f;
    const float totalW = cw + pierW * 2.0f;

    // Biên Hòa laterite piers with crisp white-grey dressed granite quoins
    for (int s = -1; s <= 1; s += 2) {
        const float px = (float)s * (cw * 0.5f + pierW * 0.5f);
        PkBox(origin, cosY, sinY, px, -1.5f, 0.0f, pierW, 1.5f + h, d, VK_TEX_LATERITE, kPkLaterite);
        PkBox(origin, cosY, sinY, px, -1.5f, 0.0f, pierW + 0.35f, 2.2f, d + 0.35f, VK_TEX_STONE, kPkGraniteDark);
        // Granite corner quoins facing outer/inner facades
        for (int fz = -1; fz <= 1; fz += 2) {
            PkBox(origin, cosY, sinY, px + (float)s * (pierW * 0.42f), 0.7f, (float)fz * (d * 0.50f),
                  0.68f, h - 0.7f, 0.36f, VK_TEX_STONE, kPkGranite);
            PkBox(origin, cosY, sinY, px - (float)s * (pierW * 0.42f), 0.7f, (float)fz * (d * 0.50f),
                  0.58f, h - 0.7f, 0.34f, VK_TEX_STONE, kPkGranite);
        }
    }
    // Masonry vault spandrel & stepped granite parapet
    PkBox(origin, cosY, sinY, 0.0f, h - 0.9f, 0.0f, totalW + 0.4f, 1.35f, d + 0.2f, VK_TEX_LATERITE, kPkLaterite);
    PkBox(origin, cosY, sinY, 0.0f, h + 0.45f, 0.0f, totalW + 0.8f, 0.36f, d + 0.65f, VK_TEX_STONE, kPkGranite);
    // Arch crown stone & plaque on both front and back
    for (int fz = -1; fz <= 1; fz += 2) {
        PkBox(origin, cosY, sinY, 0.0f, h - 0.72f, (float)fz * (d * 0.52f), cw * 0.55f, 0.62f, 0.32f,
              VK_TEX_STONE, kPkGranite);
        PkBox(origin, cosY, sinY, 0.0f, h - 0.05f, (float)fz * (d * 0.55f), 2.4f, 0.52f, 0.14f,
              VK_TEX_LACQUER, kPkIndigo);
    }
    // Upper Southern watch pavilion (vọng lâu cổng thành) with doorway, shutters & eave frieze
    const float py = h + 0.81f;
    const float pw = cw + 2.8f, pd = d * 0.62f, ph = 2.65f;
    const float wallW = pw * 0.84f, wallD = pd * 0.78f;
    PkBox(origin, cosY, sinY, 0.0f, py, 0.0f, wallW, ph, wallD, VK_TEX_WALL, kPkPlaster);
    PkBox(origin, cosY, sinY, 0.0f, py, 0.0f, wallW + 0.24f, 0.30f, wallD + 0.24f, VK_TEX_STONE, kPkGraniteDark);
    PkBox(origin, cosY, sinY, 0.0f, py + ph - 0.28f, 0.0f, wallW + 0.28f, 0.28f, wallD + 0.28f, VK_TEX_PLANK, kPkWoodTexDark);
    for (int fz = -1; fz <= 1; fz += 2) {
        const float wz = (float)fz * (wallD * 0.50f + 0.05f);
        PkBox(origin, cosY, sinY, 0.0f, py + 0.30f, wz, 1.35f, 1.78f, 0.12f, VK_TEX_LACQUER, kPkVermilion);
        PkBox(origin, cosY, sinY, 0.0f, py + 0.30f, wz + (float)fz * 0.04f, 0.92f, 1.56f, 0.08f, VK_TEX_PLANK, kPkWoodTexDark);
        for (int sx = -1; sx <= 1; sx += 2) {
            PkBox(origin, cosY, sinY, (float)sx * (wallW * 0.31f), py + 0.86f, wz, 1.15f, 1.05f, 0.12f,
                  VK_TEX_PLANK, kPkWoodTexDark);
            PkBox(origin, cosY, sinY, (float)sx * (wallW * 0.31f), py + 0.80f, wz + (float)fz * 0.04f, 1.30f, 0.12f, 0.16f,
                  VK_TEX_STONE, kPkGranite);
        }
    }
    // Parapet granite merlons flanking the watch pavilion
    for (int s = -1; s <= 1; s += 2) {
        for (int k = 0; k < 2; ++k) {
            const float mx = (float)s * (totalW * 0.34f + (float)k * 1.4f);
            PkBox(origin, cosY, sinY, mx, py, d * 0.48f, 0.92f, 0.62f, 0.44f, VK_TEX_STONE, kPkGranite);
        }
    }
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            PkPost(origin, cosY, sinY,
                   (Vector3){(float)sx * pw * 0.46f, py, (float)sz * pd * 0.44f},
                   (Vector3){(float)sx * pw * 0.46f, py + ph, (float)sz * pd * 0.44f},
                   0.14f, 0.13f, 8, kPkVermilion);
        }
    }
    PkHippedRoof(origin, cosY, sinY, 0.0f, py + ph, 0.0f, pw + 1.8f, pd + 1.8f, 2.05f, kPkTileDark);
    // Flanking hanging lanterns
    for (int s = -1; s <= 1; s += 2) {
        VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){(float)s * (cw * 0.46f), h - 1.1f, d * 0.54f}),
                                 0.22f, 6, 8, PkTint(kPkLanternGlow));
    }
}

void PortKit_DrawRiverJunk(Vector3 origin, float yawDeg, float length, float width,
                           float waterY, bool hasSail, unsigned int seed)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float L = fmaxf(length, 8.0f);
    const float W = fmaxf(width, 2.6f);
    const Vector3 hull = {origin.x, waterY + 0.12f, origin.z};

    // Wide planked southern cargo hull with raised gunwales & red-gold prow trim
    PkBox(hull, cosY, sinY, 0.0f, -0.35f, 0.0f, W * 0.80f, 0.55f, L * 0.72f, VK_TEX_PLANK, kPkWoodTexDark);
    for (int s = -1; s <= 1; s += 2) {
        PkBox(hull, cosY, sinY, (float)s * (W * 0.42f), 0.16f, 0.0f, 0.18f, 0.62f, L * 0.76f,
              VK_TEX_PLANK, kPkWoodTex);
    }
    // Sweeping upturned bow (+Z) and stern (-Z) painted prows
    for (int end = -1; end <= 1; end += 2) {
        const float pz = (float)end * (L * 0.35f);
        const float tipZ = (float)end * (L * 0.56f);
        const float tipY = (end > 0) ? 1.45f : 1.75f;
        PkPost(hull, cosY, sinY, (Vector3){0.0f, 0.15f, pz}, (Vector3){0.0f, tipY, tipZ},
               W * 0.38f, 0.16f, 8, (end > 0) ? kPkHullSolid : kPkWoodDarkSolid);
        if (end > 0) {
            PkBox(hull, cosY, sinY, 0.0f, 0.92f, pz + 0.85f, W * 0.56f, 0.24f, 0.48f,
                  VK_TEX_LACQUER, kPkVermilion);
            // Iconic Southern Vietnamese painted bow eyes (mắt thuyền) on both cheeks
            for (int side = -1; side <= 1; side += 2) {
                const Vector3 eyeC = PkLocalToWorld(hull, cosY, sinY,
                    (Vector3){(float)side * (W * 0.28f), 0.72f, pz + 0.82f});
                VillageBake_EmitSphereEx(eyeC, 0.18f, 6, 8, PkTint(kPkEyeWhite));
                VillageBake_EmitSphereEx(PkLocalToWorld(hull, cosY, sinY,
                    (Vector3){(float)side * (W * 0.35f), 0.72f, pz + 0.90f}),
                    0.09f, 5, 6, PkTint(kPkEyeDark));
            }
        }
    }
    // Curved woven-bamboo cargo cabin midships
    PkBox(hull, cosY, sinY, 0.0f, 0.28f, -L * 0.14f, W * 0.72f, 1.35f, L * 0.34f,
          VK_TEX_MAT, kPkSailTex);
    PkHippedRoof(hull, cosY, sinY, 0.0f, 1.62f, -L * 0.14f, W * 0.82f, L * 0.40f, 0.62f, kPkWoodTexDark);

    // Tall central mast & optional hoisted bamboo-battened junk sail
    const float mastH = L * 0.78f;
    PkPost(hull, cosY, sinY, (Vector3){0.0f, 0.1f, L * 0.10f}, (Vector3){0.0f, mastH, L * 0.10f},
           0.16f, 0.09f, 8, kPkWoodDarkSolid);
    if (hasSail) {
        const Texture2D matTex = s_pkCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_MAT);
        const float sailWBase = W * 1.72f;
        const float sBot = 1.95f, sTop = mastH - 0.55f;
        // Ribbed horizontal battens & tapered curved junk-sail silhouette (buồm lá dơi)
        for (int b = 0; b <= 5; ++b) {
            const float t = (float)b / 5.0f;
            const float by = Lerp(sBot, sTop, t);
            const float halfW = sailWBase * 0.50f * (0.78f + 0.26f * sinf(t * PI) - 0.18f * t);
            const float billow = 0.62f * sinf(t * PI);
            PkPost(hull, cosY, sinY, (Vector3){-halfW, by, L * 0.10f + billow},
                   (Vector3){halfW, by, L * 0.10f + billow}, 0.045f, 0.045f, 6, kPkWoodSolid);
            if (b < 5) {
                const float t1 = (float)(b + 1) / 5.0f;
                const float by1 = Lerp(sBot, sTop, t1);
                const float halfW1 = sailWBase * 0.50f * (0.78f + 0.26f * sinf(t1 * PI) - 0.18f * t1);
                const float b1 = 0.62f * sinf(t1 * PI);
                const Vector3 q0 = PkLocalToWorld(hull, cosY, sinY, (Vector3){-halfW, by,  L * 0.10f + billow});
                const Vector3 q1 = PkLocalToWorld(hull, cosY, sinY, (Vector3){ halfW, by,  L * 0.10f + billow});
                const Vector3 q2 = PkLocalToWorld(hull, cosY, sinY, (Vector3){ halfW1, by1, L * 0.10f + b1});
                const Vector3 q3 = PkLocalToWorld(hull, cosY, sinY, (Vector3){-halfW1, by1, L * 0.10f + b1});
                PkQuad(matTex, q0, q1, q2, q3, (Vector2){0,0}, (Vector2){1.4f,0}, (Vector2){1.3f,0.55f}, (Vector2){0.1f,0.55f},
                       PkRotDir(cosY, sinY, (Vector3){0,0,1}), kPkSailTex);
                PkQuad(matTex, q1, q0, q3, q2, (Vector2){0,0}, (Vector2){1.4f,0}, (Vector2){1.3f,0.55f}, (Vector2){0.1f,0.55f},
                       PkRotDir(cosY, sinY, (Vector3){0,0,-1}), kPkSailTex);
            }
        }
    }
    // Mooring pole pinned into riverbed
    const float side = (PkHash01(seed + 7u) > 0.5f) ? 1.0f : -1.0f;
    PkPost(hull, cosY, sinY, (Vector3){side * (W * 0.58f), -2.5f, L * 0.28f},
           (Vector3){side * (W * 0.58f), 1.85f, L * 0.28f}, 0.08f, 0.06f, 6, kPkWoodDarkSolid);
}

void PortKit_DrawShipyardSlipway(Vector3 origin, float yawDeg, float waterY, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float drop = waterY - origin.y; // negative when bank is above water

    // Heavy timber launch skids sloping from bank down into the river (+Z)
    for (int s = -1; s <= 1; s += 2) {
        const float sx = (float)s * 1.45f;
        PkPost(origin, cosY, sinY, (Vector3){sx, 0.14f, -4.5f},
               (Vector3){sx, drop - 0.35f, 6.2f}, 0.16f, 0.14f, 6, kPkWoodDarkSolid);
    }
    for (int k = 0; k < 6; ++k) {
        const float t = (float)k / 5.0f;
        const float rz = Lerp(-4.2f, 5.2f, t);
        const float ry = Lerp(0.16f, drop - 0.15f, t);
        PkBox(origin, cosY, sinY, 0.0f, ry - 0.10f, rz, 3.8f, 0.20f, 0.32f, VK_TEX_PLANK, kPkWoodTexDark);
    }
    // Half-built wooden vessel skeleton on keel blocks (keel + 9 curved ribs + lower hull strakes)
    PkBox(origin, cosY, sinY, 0.0f, 0.25f, -0.8f, 0.34f, 0.42f, 8.6f, VK_TEX_PLANK, kPkWoodTexDark);
    for (int i = 0; i < 9; ++i) {
        const float u = -1.0f + 2.0f * ((float)i / 8.0f);
        const float z = -0.8f + u * 3.8f;
        const float w = 1.65f * (1.0f - 0.55f * u * u);
        for (int s = -1; s <= 1; s += 2) {
            PkPost(origin, cosY, sinY, (Vector3){0.0f, 0.45f, z},
                   (Vector3){(float)s * w, 1.35f, z}, 0.09f, 0.08f, 6, kPkWoodSolid);
            PkPost(origin, cosY, sinY, (Vector3){(float)s * w, 1.35f, z},
                   (Vector3){(float)s * (w + 0.18f), 2.35f, z}, 0.08f, 0.07f, 6, kPkWoodSolid);
        }
    }
    // Partial lower planking strakes along hull flanks
    for (int s = -1; s <= 1; s += 2) {
        PkBox(origin, cosY, sinY, (float)s * 1.38f, 0.85f, -0.8f, 0.10f, 0.65f, 5.2f, VK_TEX_PLANK, kPkWoodTex);
    }
    // Stacked hull timbers & caulking barrel beside slipway
    for (int row = 0; row < 3; ++row) {
        PkBox(origin, cosY, sinY, 3.3f, 0.04f + (float)row * 0.22f, -1.6f, 0.72f, 0.20f, 4.8f,
              VK_TEX_PLANK, (row & 1) ? kPkWoodTex : kPkWoodTexDark);
    }
    VillageBake_EmitCylinder(PkLocalToWorld(origin, cosY, sinY, (Vector3){-2.8f, 0.02f, -2.5f}),
                             0.38f, 0.34f, 0.86f, 10, PkTint(kPkWoodDarkSolid));
}

void PortKit_DrawShophouseRow(Vector3 origin, float yawDeg, int bays, unsigned int seed)
{
    const int n = (bays < 2) ? 2 : (bays > 5 ? 5 : bays);
    const float bayW = 4.2f;
    const float totalW = (float)n * bayW;
    const float d = 6.2f;
    const float h1 = 3.1f, h2 = 2.6f;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Granite curb base + covered wooden arcade veranda (+Z front)
    PkBox(origin, cosY, sinY, 0.0f, -0.10f, 0.0f, totalW + 0.4f, 0.36f, d + 1.8f, VK_TEX_STONE, kPkGranite);
    PkBox(origin, cosY, sinY, 0.0f, 0.26f, -0.65f, totalW, h1, d - 1.3f, VK_TEX_WALL, kPkPlaster);
    PkBox(origin, cosY, sinY, 0.0f, 0.26f + h1, -0.25f, totalW, h2, d - 0.5f, VK_TEX_WALL, kPkPlaster);

    for (int i = 0; i <= n; ++i) {
        const float px = -totalW * 0.5f + (float)i * bayW;
        // Arcade pillars + stone bases + stepped gable party walls
        PkBox(origin, cosY, sinY, px, 0.26f, d * 0.5f - 0.1f, 0.40f, 0.42f, 0.40f, VK_TEX_STONE, kPkGraniteDark);
        PkPost(origin, cosY, sinY, (Vector3){px, 0.66f, d * 0.5f - 0.1f},
               (Vector3){px, 0.26f + h1, d * 0.5f - 0.1f}, 0.12f, 0.11f, 8, kPkWoodDarkSolid);
        PkBox(origin, cosY, sinY, px, 0.26f, -0.25f, 0.32f, h1 + h2 + 0.65f, d + 0.15f,
              VK_TEX_LATERITE, kPkLaterite);
        if (i < n) {
            const float mx = px + bayW * 0.5f;
            // Ground floor shop door + upper shuttered windows + colorful trade signboard
            PkBox(origin, cosY, sinY, mx, 0.26f, d * 0.5f - 1.32f, 1.55f, 2.15f, 0.14f,
                  VK_TEX_PLANK, kPkWoodTexDark);
            PkBox(origin, cosY, sinY, mx, h1 + 1.05f, d * 0.5f - 0.50f, 1.35f, 1.25f, 0.16f,
                  VK_TEX_PLANK, kPkWoodTexDark);
            const Color signCol = ((i + (int)seed) % 2 == 0) ? kPkVermilion : kPkIndigo;
            PkBox(origin, cosY, sinY, mx, h1 - 0.22f, d * 0.5f + 0.06f, 1.85f, 0.52f, 0.08f,
                  VK_TEX_LACQUER, signCol);
            VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){mx, h1 - 0.68f, d * 0.5f + 0.22f}),
                                     0.20f, 6, 8, PkTint(kPkLanternGlow));
        }
    }
    // Lower arcade awning & upper dark clay-tile roof
    PkBox(origin, cosY, sinY, 0.0f, 0.26f + h1, d * 0.5f + 0.32f, totalW + 0.5f, 0.16f, 1.85f,
          VK_TEX_TILE_NOSE, kPkTileDark);
    PkHippedRoof(origin, cosY, sinY, 0.0f, 0.26f + h1 + h2, -0.25f, totalW + 1.0f, d + 1.1f, 2.15f, kPkTileDark);
}

void PortKit_DrawHatBoiStage(Vector3 origin, float yawDeg, float width, float depth,
                             unsigned int seed)
{
    (void)seed;
    const float w = fmaxf(width, 8.0f);
    const float d = fmaxf(depth, 5.8f);
    const float deckY = 1.05f, postH = 3.85f;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Granite stage plinth & raised timber deck with front steps (+Z)
    PkBox(origin, cosY, sinY, 0.0f, -0.15f, 0.0f, w + 0.8f, deckY + 0.15f, d + 0.8f,
          VK_TEX_STONE, kPkGranite);
    PkBox(origin, cosY, sinY, 0.0f, deckY - 0.10f, 0.0f, w, 0.14f, d, VK_TEX_PLANK, kPkWoodTex);
    for (int s = -1; s <= 1; s += 2) {
        PkBox(origin, cosY, sinY, (float)s * (w * 0.32f), 0.0f, d * 0.5f + 0.62f,
              1.65f, 0.52f, 0.65f, VK_TEX_STONE, kPkGraniteDark);
    }
    // Red-gold backdrop screen, pleated side wing curtains (cánh gà), banner & side rails
    PkBox(origin, cosY, sinY, 0.0f, deckY + 0.04f, -d * 0.34f, w * 0.82f, postH * 0.84f, 0.22f,
          VK_TEX_LACQUER, kPkVermilion);
    PkBox(origin, cosY, sinY, 0.0f, deckY + 1.45f, -d * 0.31f, w * 0.42f, 1.35f, 0.08f,
          VK_TEX_LACQUER, kPkGold);
    PkBox(origin, cosY, sinY, 0.0f, deckY + postH - 0.56f, d * 0.44f, w * 0.56f, 0.52f, 0.14f,
          VK_TEX_LACQUER, kPkIndigo);
    PkBox(origin, cosY, sinY, 0.0f, deckY + postH - 0.38f, d * 0.47f, w * 0.48f, 0.18f, 0.08f,
          VK_TEX_LACQUER, kPkGold);
    for (int s = -1; s <= 1; s += 2) {
        PkBox(origin, cosY, sinY, (float)s * (w * 0.40f), deckY + 0.04f, -d * 0.08f,
              0.14f, postH * 0.82f, d * 0.44f, VK_TEX_LACQUER, kPkVermilion);
        PkBox(origin, cosY, sinY, (float)s * (w * 0.46f), deckY + 0.72f, d * 0.12f,
              0.16f, 0.14f, d * 0.62f, VK_TEX_PLANK, kPkWoodTexDark);
        PkBox(origin, cosY, sinY, (float)s * (w * 0.46f), deckY + 0.38f, d * 0.12f,
              0.14f, 0.12f, d * 0.62f, VK_TEX_PLANK, kPkWoodTexDark);
    }
    // Lacquered corner pillars + hanging lanterns
    for (int sx = -1; sx <= 1; sx += 2) {
        for (int sz = -1; sz <= 1; sz += 2) {
            const float px = (float)sx * (w * 0.46f), pz = (float)sz * (d * 0.44f);
            PkPost(origin, cosY, sinY, (Vector3){px, deckY, pz}, (Vector3){px, deckY + postH, pz},
                   0.18f, 0.16f, 8, kPkVermilion);
        }
        VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){(float)sx * (w * 0.36f), deckY + postH - 0.55f, d * 0.48f}),
                                 0.24f, 6, 8, PkTint(kPkLanternGlow));
    }
    PkHippedRoof(origin, cosY, sinY, 0.0f, deckY + postH, 0.0f, w + 2.4f, d + 2.2f, 2.55f, kPkTileDark);
}

void PortKit_DrawNipaPalmClump(Vector3 origin, float yawDeg, float scale, unsigned int seed)
{
    const float sc = fmaxf(scale, 0.6f);
    const float rad = yawDeg * DEG2RAD;
    const int fronds = 13;
    for (int i = 0; i < fronds; ++i) {
        const float ang = rad + (2.0f * PI * (float)i) / (float)fronds + (PkHash01(seed + (unsigned int)i * 19u) - 0.5f) * 0.26f;
        const float len = (2.4f + 1.25f * PkHash01(seed + 41u + (unsigned int)i * 13u)) * sc;
        const float peakH = (2.8f + 1.1f * PkHash01(seed + 71u + (unsigned int)i * 17u)) * sc;
        const float c = cosf(ang), s = sinf(ang);
        const Color col = (i & 1) ? kPkFrondBright : kPkFrondDark;
        // 3-segment slender arching water-coconut frond rising above bank then drooping gently
        const Vector3 p0 = {c * 0.14f * sc, -0.05f, s * 0.14f * sc};
        const Vector3 p1 = {c * len * 0.34f, peakH * 0.72f, s * len * 0.34f};
        const Vector3 p2 = {c * len * 0.72f, peakH * 1.00f, s * len * 0.72f};
        const Vector3 p3 = {c * len,         peakH * 0.64f, s * len};
        VillageBake_EmitCylinderEx(Vector3Add(origin, p0), Vector3Add(origin, p1),
                                   0.055f * sc, 0.036f * sc, 5, PkTint(kPkFrondDark));
        VillageBake_EmitCylinderEx(Vector3Add(origin, p1), Vector3Add(origin, p2),
                                   0.036f * sc, 0.022f * sc, 5, PkTint(col));
        VillageBake_EmitCylinderEx(Vector3Add(origin, p2), Vector3Add(origin, p3),
                                   0.022f * sc, 0.010f * sc, 5, PkTint(col));
        const Vector3 side1 = {-s * 0.24f * sc, 0.04f * sc, c * 0.24f * sc};
        const Vector3 side2 = {-s * 0.32f * sc, 0.02f * sc, c * 0.32f * sc};
        const Vector3 side3 = {-s * 0.10f * sc, 0.0f,       c * 0.10f * sc};
        const Vector3 v0 = Vector3Add(origin, p0);
        const Vector3 v1 = Vector3Add(origin, p1);
        const Vector3 v2 = Vector3Add(origin, p2);
        const Vector3 v3 = Vector3Add(origin, p3);
        const Vector3 up = {0.0f, 1.0f, 0.0f};
        const Vector3 dn = {0.0f, -1.0f, 0.0f};
        const Vector3 v0a = Vector3Subtract(v0, Vector3Scale(side1, 0.25f));
        const Vector3 v0b = Vector3Add(v0, Vector3Scale(side1, 0.25f));
        const Vector3 v1a = Vector3Subtract(v1, side1);
        const Vector3 v1b = Vector3Add(v1, side1);
        const Vector3 v2a = Vector3Subtract(v2, side2);
        const Vector3 v2b = Vector3Add(v2, side2);
        const Vector3 v3a = Vector3Subtract(v3, side3);
        const Vector3 v3b = Vector3Add(v3, side3);
        PkQuad((Texture2D){0}, v0a, v0b, v1b, v1a, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1}, up, col);
        PkQuad((Texture2D){0}, v0b, v0a, v1a, v1b, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1}, dn, col);
        PkQuad((Texture2D){0}, v1a, v1b, v2b, v2a, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1}, up, col);
        PkQuad((Texture2D){0}, v1b, v1a, v2a, v2b, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1}, dn, col);
        PkQuad((Texture2D){0}, v2a, v2b, v3b, v3a, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1}, up, col);
        PkQuad((Texture2D){0}, v2b, v2a, v3a, v3b, (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1}, dn, col);
    }
}

void PortKit_DrawWaterShrine(Vector3 origin, float yawDeg, unsigned int seed)
{
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Granite riverside plinth & front entry gateposts
    PkBox(origin, cosY, sinY, 0.0f, -0.25f, 0.0f, 8.6f, 0.72f, 9.2f, VK_TEX_STONE, kPkGranite);
    for (int s = -1; s <= 1; s += 2) {
        const float px = (float)s * 2.15f;
        PkBox(origin, cosY, sinY, px, 0.45f, 3.8f, 0.78f, 2.85f, 0.78f, VK_TEX_LATERITE, kPkLaterite);
        PkBox(origin, cosY, sinY, px, 3.30f, 3.8f, 0.96f, 0.26f, 0.96f, VK_TEX_STONE, kPkGranite);
        VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){px, 3.75f, 3.8f}),
                                 0.20f, 6, 8, PkTint(kPkLanternGlow));
    }
    // Tiered bronze tripod incense censer (lư hương) on carved granite plinth
    PkBox(origin, cosY, sinY, 0.0f, 0.47f, 1.85f, 1.24f, 0.24f, 1.24f, VK_TEX_STONE, kPkGraniteDark);
    for (int leg = 0; leg < 3; ++leg) {
        const float la = (float)leg * (2.0f * PI / 3.0f) + 0.52f;
        const float lx = cosf(la) * 0.34f, lz = sinf(la) * 0.34f;
        PkPost(origin, cosY, sinY, (Vector3){lx, 0.71f, 1.85f + lz},
               (Vector3){lx * 0.78f, 1.12f, 1.85f + lz * 0.78f}, 0.08f, 0.07f, 6, kPkBronzeDark);
    }
    VillageBake_EmitCylinder(PkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.06f, 1.85f}),
                             0.34f, 0.48f, 0.42f, 10, PkTint(kPkBronzeDark));
    VillageBake_EmitCylinder(PkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.46f, 1.85f}),
                             0.52f, 0.50f, 0.12f, 10, PkTint(kPkBronzeRim));
    VillageBake_EmitSphereEx(PkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.56f, 1.85f}),
                             0.12f, 5, 6, PkTint(kPkLanternGlow));
    // Compact open-front shrine hall (red-lacquer posts + dark-tile hipped roof)
    PkBox(origin, cosY, sinY, 0.0f, 0.47f, -1.8f, 6.2f, 3.05f, 3.8f, VK_TEX_WALL, kPkPlaster);
    PkBox(origin, cosY, sinY, 0.0f, 0.47f, 0.12f, 2.2f, 2.25f, 0.14f, VK_TEX_LACQUER, kPkVermilion);
    for (int s = -1; s <= 1; s += 2) {
        PkPost(origin, cosY, sinY, (Vector3){(float)s * 2.75f, 0.47f, 0.62f},
               (Vector3){(float)s * 2.75f, 3.52f, 0.62f}, 0.15f, 0.14f, 8, kPkVermilion);
    }
    PkHippedRoof(origin, cosY, sinY, 0.0f, 3.52f, -1.25f, 8.2f, 6.4f, 2.25f, kPkTileDark);
}

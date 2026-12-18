// maps/toolkit/map_imperial_kit.c
// Reusable Vietnamese Imperial Architecture Toolkit (Hậu Lê / Lam Kinh style).

#include "maps/toolkit/map_imperial_kit.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>

static VillageKitContext s_impCtx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.5f, -0.7f, -0.4f},
    .directLight = 1.0f,
};

// Authentic Hậu Lê / Lam Kinh palette
static const Color kImpBlueStone     = {134, 138, 130, 255};
static const Color kImpBlueStoneHi   = {164, 166, 156, 255};
static const Color kImpBlueStoneDark = {98, 104, 96, 255};
static const Color kImpLimWood       = {82, 54, 38, 255};
static const Color kImpLimWoodLight  = {122, 86, 58, 255};
static const Color kImpVermilion     = {152, 44, 34, 255};
static const Color kImpGold          = {208, 166, 68, 255};
static const Color kImpBrick         = {148, 86, 62, 255};
static const Color kImpBrickDark     = {114, 66, 48, 255};
static const Color kImpTile          = {206, 186, 168, 255};
static const Color kImpRidge         = {92, 82, 74, 255};
static const Color kImpTurf          = {96, 120, 74, 255};

void ImperialKit_SetContext(const VillageKitContext *ctx)
{
    if (ctx) s_impCtx = *ctx;
}

static inline Color ImpTint(Color c)
{
    return ColorTint(c, s_impCtx.propTint);
}

static inline Vector3 ImpLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 p)
{
    return (Vector3){
        origin.x + p.x * cosY + p.z * sinY,
        origin.y + p.y,
        origin.z - p.x * sinY + p.z * cosY
    };
}

static inline Vector3 ImpRotDir(float cosY, float sinY, Vector3 n)
{
    return (Vector3){n.x * cosY + n.z * sinY, n.y, -n.x * sinY + n.z * cosY};
}

static void ImpQuad(Texture2D tex, Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                    Vector2 uva, Vector2 uvb, Vector2 uvc, Vector2 uvd,
                    Vector3 normal, Color baseColor)
{
    const Color col = VillageKit_FaceTint(ImpTint(baseColor), normal);
    VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
}

// Oriented textured box in local space (center x, bottom y, center z; width w, height h, depth d).
static void ImpBox(Vector3 origin, float cosY, float sinY,
                   float x, float y, float z, float w, float h, float d,
                   VillageKitTexId texId, Color color)
{
    const Texture2D tex = s_impCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(texId);
    const float inv = tex.id ? (1.0f / fmaxf(VillageKit_GetArchTexMeters(texId), 0.25f)) : 1.0f;
    const float hw = w * 0.5f, hd = d * 0.5f;
    const Vector3 p000 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z - hd});
    const Vector3 p100 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z - hd});
    const Vector3 p101 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y,     z + hd});
    const Vector3 p001 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y,     z + hd});
    const Vector3 p010 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z - hd});
    const Vector3 p110 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z - hd});
    const Vector3 p111 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x + hw, y + h, z + hd});
    const Vector3 p011 = ImpLocalToWorld(origin, cosY, sinY, (Vector3){x - hw, y + h, z + hd});

    const float uW = w * inv, uD = d * inv, uH = h * inv;
    // +Z front
    ImpQuad(tex, p001, p101, p111, p011, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){0,0,1}), color);
    // -Z back
    ImpQuad(tex, p100, p000, p010, p110, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){0,0,-1}), color);
    // +X right
    ImpQuad(tex, p101, p100, p110, p111, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){1,0,0}), color);
    // -X left
    ImpQuad(tex, p000, p001, p011, p010, (Vector2){0,0}, (Vector2){uD,0}, (Vector2){uD,uH}, (Vector2){0,uH},
            ImpRotDir(cosY, sinY, (Vector3){-1,0,0}), color);
    // +Y top
    ImpQuad(tex, p011, p111, p110, p010, (Vector2){0,0}, (Vector2){uW,0}, (Vector2){uW,uD}, (Vector2){0,uD},
            (Vector3){0,1,0}, color);
}

static void ImpPost(Vector3 origin, float cosY, float sinY,
                    Vector3 a, Vector3 b, float rBot, float rTop, Color color)
{
    const Vector3 wa = ImpLocalToWorld(origin, cosY, sinY, a);
    const Vector3 wb = ImpLocalToWorld(origin, cosY, sinY, b);
    VillageBake_EmitCylinderEx(wa, wb, rBot, rTop, 10, ImpTint(color));
}

// ============================================================================
// 1. Low-Level Imperial Architectural Elements
// ============================================================================

void ImperialKit_DrawLotusColumn(Vector3 basePos, float height, float radius, bool vermilion)
{
    const float r = fmaxf(radius, 0.14f);
    // Square Thanh Hóa bluestone plinth (đế vuông đá xanh)
    ImpBox(basePos, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, r * 3.1f, 0.18f, r * 3.1f, VK_TEX_STONE, kImpBlueStone);
    // Carved lotus-petal pedestal (chân tảng chạm cánh sen)
    VillageBake_EmitCylinder((Vector3){basePos.x, basePos.y + 0.18f, basePos.z},
                             r * 1.16f, r * 1.48f, 0.22f, 12, ImpTint(kImpBlueStoneHi));
    VillageBake_EmitCylinder((Vector3){basePos.x, basePos.y + 0.40f, basePos.z},
                             r * 1.04f, r * 1.14f, 0.08f, 12, ImpTint(kImpBlueStoneDark));
    // Tapered ironwood column (cột lim)
    const Color shaftCol = vermilion ? kImpVermilion : kImpLimWood;
    VillageBake_EmitCylinderEx((Vector3){basePos.x, basePos.y + 0.46f, basePos.z},
                               (Vector3){basePos.x, basePos.y + height - 0.18f, basePos.z},
                               r, r * 0.88f, 14, ImpTint(shaftCol));
    // Decorative brass/gold collar band near top & carved wooden capital (đấu)
    VillageBake_EmitCylinder((Vector3){basePos.x, basePos.y + height - 0.34f, basePos.z},
                             r * 0.94f, r * 0.94f, 0.08f, 12, ImpTint(kImpGold));
    ImpBox(basePos, 1.0f, 0.0f, 0.0f, height - 0.20f, 0.0f, r * 2.4f, 0.20f, r * 2.4f, VK_TEX_PLANK, kImpLimWood);
}

void ImperialKit_DrawLatticeDoorBay(Vector3 center, float yawDeg, float width, float height, bool openLeaves)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float sillH = 0.22f;
    // Wooden threshold (ngưỡng cửa) & top transom lintel (xà ngưỡng)
    ImpBox(center, cosY, sinY, 0.0f, 0.0f, 0.0f, width, sillH, 0.24f, VK_TEX_PLANK, kImpLimWood);
    ImpBox(center, cosY, sinY, 0.0f, height - 0.22f, 0.0f, width, 0.22f, 0.24f, VK_TEX_PLANK, kImpVermilion);

    // 4-leaf folding palace door (cửa bức bàn)
    const int leaves = 4;
    const float leafW = (width - 0.20f) / (float)leaves;
    const float doorH = height - sillH - 0.22f;
    for (int i = 0; i < leaves; ++i) {
        const float lx = -width * 0.5f + 0.10f + ((float)i + 0.5f) * leafW;
        if (openLeaves && (i == 1 || i == 2)) {
            // Central leaves swung inward
            const float side = (i == 1) ? -1.0f : 1.0f;
            const float hx = lx + side * leafW * 0.45f;
            ImpBox(center, cosY, sinY, hx, sillH, -leafW * 0.50f, 0.09f, doorH * 0.52f, leafW * 0.92f,
                   VK_TEX_PLANK, kImpVermilion);
            ImpBox(center, cosY, sinY, hx, sillH + doorH * 0.52f, -leafW * 0.50f, 0.06f, doorH * 0.46f, leafW * 0.92f,
                   VK_TEX_PLANK, kImpGold);
        } else {
            // Closed panel: lower solid carved board + upper lattice mullions (song con tiện)
            ImpBox(center, cosY, sinY, lx, sillH, 0.0f, leafW * 0.92f, doorH * 0.50f, 0.08f, VK_TEX_PLANK, kImpVermilion);
            ImpBox(center, cosY, sinY, lx, sillH + 0.08f, 0.045f, leafW * 0.70f, doorH * 0.34f, 0.03f, VK_TEX_PLANK, kImpLimWood);
            // Upper horizontal rails + vertical lattice bars
            ImpBox(center, cosY, sinY, lx, sillH + doorH * 0.50f, 0.0f, leafW * 0.92f, 0.07f, 0.08f, VK_TEX_PLANK, kImpLimWood);
            ImpBox(center, cosY, sinY, lx, sillH + doorH * 0.94f, 0.0f, leafW * 0.92f, 0.07f, 0.08f, VK_TEX_PLANK, kImpLimWood);
            for (int b = -1; b <= 1; ++b) {
                const float bx = lx + (float)b * leafW * 0.24f;
                ImpBox(center, cosY, sinY, bx, sillH + doorH * 0.55f, 0.0f, 0.045f, doorH * 0.40f, 0.05f, VK_TEX_PLANK, kImpGold);
            }
        }
    }
}

// Curved imperial roof tier helper (4 curved hipped slopes with upturned corner eaves / đầu đao)
static void ImpRoofTier(Vector3 origin, float cosY, float sinY,
                        float baseY, float w, float d, float rise, bool goldRidge)
{
    const Texture2D tileTex = s_impCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_TILE);
    const Texture2D woodTex = s_impCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_PLANK);
    const float hw = w * 0.5f, hd = d * 0.5f;
    const float ridgeHalf = fmaxf(0.25f, (w >= d ? (w - d * 0.72f) : (d - w * 0.72f)) * 0.5f);
    const bool alongX = (w >= d);
    const float cornerLift = fminf(0.75f, 0.22f + 0.035f * fminf(w, d));
    const int segs = 6;

    // 4 corners in local space (CCW from +Z)
    const Vector3 c[4] = {
        {-hw, baseY,  hd}, { hw, baseY,  hd},
        { hw, baseY, -hd}, {-hw, baseY, -hd}
    };
    const Vector3 rA = alongX ? (Vector3){-ridgeHalf, baseY + rise, 0.0f} : (Vector3){0.0f, baseY + rise,  ridgeHalf};
    const Vector3 rB = alongX ? (Vector3){ ridgeHalf, baseY + rise, 0.0f} : (Vector3){0.0f, baseY + rise, -ridgeHalf};
    const Vector3 rStart[4] = {rA, alongX ? rB : rA, rB, alongX ? rA : rB};
    const Vector3 rEnd[4]   = {alongX ? rB : rA, rB, alongX ? rA : rB, rA};

    for (int side = 0; side < 4; ++side) {
        const Vector3 e0 = c[side];
        const Vector3 e1 = c[(side + 1) % 4];
        const Vector3 t0 = rStart[side];
        const Vector3 t1 = rEnd[side];

        for (int row = 0; row < segs; ++row) {
            const float v0 = (float)row / (float)segs;
            const float v1 = (float)(row + 1) / (float)segs;
            // Concave Hậu Lê imperial roof sag curve
            const float sag0 = -rise * 0.16f * sinf(v0 * PI);
            const float sag1 = -rise * 0.16f * sinf(v1 * PI);
            for (int col = 0; col < segs; ++col) {
                const float u0 = (float)col / (float)segs;
                const float u1 = (float)(col + 1) / (float)segs;

                // Upturned corner eaves (đầu đao) concentrated near corners (u near 0 or 1, v near 0)
                const float c00 = powf(fabsf(2.0f * u0 - 1.0f), 2.4f) * (1.0f - v0) * (1.0f - v0) * cornerLift;
                const float c10 = powf(fabsf(2.0f * u1 - 1.0f), 2.4f) * (1.0f - v0) * (1.0f - v0) * cornerLift;
                const float c11 = powf(fabsf(2.0f * u1 - 1.0f), 2.4f) * (1.0f - v1) * (1.0f - v1) * cornerLift;
                const float c01 = powf(fabsf(2.0f * u0 - 1.0f), 2.4f) * (1.0f - v1) * (1.0f - v1) * cornerLift;

                Vector3 p00 = Vector3Lerp(Vector3Lerp(e0, e1, u0), Vector3Lerp(t0, t1, u0), v0); p00.y += sag0 + c00;
                Vector3 p10 = Vector3Lerp(Vector3Lerp(e0, e1, u1), Vector3Lerp(t0, t1, u1), v0); p10.y += sag0 + c10;
                Vector3 p11 = Vector3Lerp(Vector3Lerp(e0, e1, u1), Vector3Lerp(t0, t1, u1), v1); p11.y += sag1 + c11;
                Vector3 p01 = Vector3Lerp(Vector3Lerp(e0, e1, u0), Vector3Lerp(t0, t1, u0), v1); p01.y += sag1 + c01;

                const Vector3 wa = ImpLocalToWorld(origin, cosY, sinY, p00);
                const Vector3 wb = ImpLocalToWorld(origin, cosY, sinY, p10);
                const Vector3 wc = ImpLocalToWorld(origin, cosY, sinY, p11);
                const Vector3 wd = ImpLocalToWorld(origin, cosY, sinY, p01);
                const Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(wb, wa), Vector3Subtract(wd, wa)));
                const float tileU = (side % 2 == 0 ? w : d) * 0.45f;
                const float tileV = fmaxf(w, d) * 0.30f;
                ImpQuad(tileTex, wa, wb, wc, wd,
                        (Vector2){u0 * tileU, v0 * tileV}, (Vector2){u1 * tileU, v0 * tileV},
                        (Vector2){u1 * tileU, v1 * tileV}, (Vector2){u0 * tileU, v1 * tileV},
                        n, kImpTile);

                // Open halls expose the full soffit when viewed from below.
                if (!s_impCtx.shadowPass) {
                    const Vector3 ua = {wa.x, wa.y - 0.14f, wa.z};
                    const Vector3 ub = {wb.x, wb.y - 0.14f, wb.z};
                    const Vector3 uc = {wc.x, wc.y - 0.14f, wc.z};
                    const Vector3 ud = {wd.x, wd.y - 0.14f, wd.z};
                    ImpQuad(woodTex, ud, uc, ub, ua,
                            (Vector2){0,0}, (Vector2){1,0}, (Vector2){1,1}, (Vector2){0,1},
                            Vector3Negate(n), kImpLimWoodLight);
                    if (row == 0) {
                        const Vector3 edgeN = Vector3Normalize(Vector3CrossProduct(
                            Vector3Subtract(ub, ua), Vector3Subtract(wa, ua)));
                        ImpQuad(woodTex, ua, ub, wb, wa, (Vector2){0,0}, (Vector2){1,0},
                                (Vector2){1,0.12f}, (Vector2){0,0.12f}, edgeN, kImpVermilion);
                    }
                }
            }
        }

        // Curved hip ridge (bờ chảy) & upturned dragon-tail corner finial (đầu đao)
        Vector3 prev = e0;
        prev.y += cornerLift;
        for (int s = 1; s <= segs; ++s) {
            const float v = (float)s / (float)segs;
            Vector3 cur = Vector3Lerp(e0, t0, v);
            cur.y += -rise * 0.16f * sinf(v * PI) + (1.0f - v) * (1.0f - v) * cornerLift;
            ImpPost(origin, cosY, sinY, prev, cur, 0.10f, 0.09f, kImpRidge);
            prev = cur;
        }
        // Đầu đao upturned curl at corner
        const Vector3 tipBase = {e0.x, e0.y + cornerLift, e0.z};
        const Vector3 outDir = Vector3Normalize((Vector3){e0.x, 0.0f, e0.z});
        const Vector3 tipMid = {tipBase.x + outDir.x * 0.42f, tipBase.y + 0.28f, tipBase.z + outDir.z * 0.42f};
        const Vector3 tipEnd = {tipMid.x + outDir.x * 0.18f, tipMid.y + 0.40f, tipMid.z + outDir.z * 0.18f};
        ImpPost(origin, cosY, sinY, tipBase, tipMid, 0.11f, 0.075f, goldRidge ? kImpGold : kImpRidge);
        ImpPost(origin, cosY, sinY, tipMid, tipEnd, 0.075f, 0.035f, goldRidge ? kImpGold : kImpRidge);

        // Exposed rafter tails (đầu rui) under the eave
        const int rafters = (int)Clamp(ceilf(Vector3Distance(e0, e1) / 1.15f), 2.0f, 28.0f);
        for (int r = 1; r < rafters; ++r) {
            const float u = (float)r / (float)rafters;
            Vector3 pt = Vector3Lerp(e0, e1, u);
            pt.y += powf(fabsf(2.0f * u - 1.0f), 2.4f) * cornerLift - 0.16f;
            Vector3 inPt = Vector3Lerp(pt, Vector3Lerp(t0, t1, u), 0.16f);
            inPt.y = pt.y + 0.06f;
            ImpPost(origin, cosY, sinY, pt, inPt, 0.055f, 0.055f, kImpLimWoodLight);
        }
    }

    // Ornate main ridge (bờ nóc) + end finials (kìm nóc) + central flaming pearl (mặt nhật)
    ImpPost(origin, cosY, sinY, rA, rB, 0.15f, 0.15f, kImpRidge);
    ImpPost(origin, cosY, sinY, (Vector3){rA.x, rA.y + 0.14f, rA.z}, (Vector3){rB.x, rB.y + 0.14f, rB.z},
            0.09f, 0.09f, goldRidge ? kImpGold : kImpRidge);
    const Vector3 rMid = Vector3Lerp(rA, rB, 0.5f);
    if (goldRidge) {
        VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){rMid.x, rMid.y + 0.42f, rMid.z}),
                                 0.26f, 6, 8, ImpTint(kImpGold));
        // Flanking dragon crests along the ridge (lưỡng long chầu nguyệt)
        const Vector3 rDir = Vector3Normalize(Vector3Subtract(rB, rA));
        for (int s = -1; s <= 1; s += 2) {
            const Vector3 d0 = Vector3Add(rMid, Vector3Scale(rDir, (float)s * 0.45f));
            const Vector3 d1 = Vector3Add(rMid, Vector3Scale(rDir, (float)s * 1.45f));
            ImpPost(origin, cosY, sinY, (Vector3){d0.x, d0.y + 0.34f, d0.z},
                    (Vector3){d1.x, d1.y + 0.18f, d1.z}, 0.11f, 0.07f, kImpGold);
        }
    }
    // Kìm nóc (upturned ridge-end finials)
    ImpPost(origin, cosY, sinY, rA, (Vector3){rA.x, rA.y + 0.55f, rA.z}, 0.14f, 0.07f, goldRidge ? kImpGold : kImpRidge);
    ImpPost(origin, cosY, sinY, rB, (Vector3){rB.x, rB.y + 0.55f, rB.z}, 0.14f, 0.07f, goldRidge ? kImpGold : kImpRidge);
}

void ImperialKit_DrawImperialRoof(Vector3 center, float yawDeg, float width, float depth,
                                  float rise, bool doubleTier, bool goldRidge)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    if (!doubleTier) {
        ImpRoofTier(center, cosY, sinY, 0.0f, width, depth, rise, goldRidge);
        return;
    }
    // Lower sweeping tier
    ImpRoofTier(center, cosY, sinY, 0.0f, width, depth, rise * 0.58f, false);
    // Clerestory neck (cổ diêm) with vermilion frieze & gold lattice panels
    const float cw = width * 0.68f, cd = depth * 0.64f;
    const float cy = rise * 0.44f, ch = rise * 0.34f;
    ImpBox(center, cosY, sinY, 0.0f, cy, 0.0f, cw, ch, cd, VK_TEX_PLANK, kImpVermilion);
    ImpBox(center, cosY, sinY, 0.0f, cy + ch * 0.25f, 0.0f, cw + 0.08f, ch * 0.42f, cd + 0.08f, VK_TEX_PLANK, kImpGold);
    // Upper tier (chồng diêm)
    ImpRoofTier(center, cosY, sinY, cy + ch * 0.85f, width * 0.78f, depth * 0.74f, rise * 0.58f, goldRidge);
}

void ImperialKit_DrawDragonStairs(Vector3 bottomCenter, float yawDeg, float width,
                                  float rise, float run, int steps)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int n = steps > 2 ? steps : 5;
    const float stepH = rise / (float)n;
    const float stepD = run / (float)n;

    // Stepped Thanh Hóa bluestone treads (ascending along -Z in local space)
    for (int i = 0; i < n; ++i) {
        const float y = (float)i * stepH;
        const float z = -((float)i + 0.5f) * stepD;
        ImpBox(bottomCenter, cosY, sinY, 0.0f, y, z, width, stepH + 0.06f, stepD + 0.08f,
               VK_TEX_STONE, (i % 2 == 0) ? kImpBlueStone : kImpBlueStoneHi);
    }

    // Two sculpted undulating stone dragon balustrades (thành bậc rồng đá uốn lượn)
    for (int side = -1; side <= 1; side += 2) {
        const float bx = (float)side * (width * 0.5f + 0.34f);
        // Sloped stone cheek-wall beneath the dragon body
        for (int i = 0; i < n; ++i) {
            const float y = (float)i * stepH;
            const float z = -((float)i + 0.5f) * stepD;
            ImpBox(bottomCenter, cosY, sinY, bx, 0.0f, z, 0.54f, y + 0.58f, stepD + 0.06f,
                   VK_TEX_STONE, kImpBlueStone);
        }
        // Undulating dragon spine (7 curved segments rising from head at bottom to tail at top)
        const int segs = 7;
        Vector3 prev = {bx, 0.68f, 0.15f};
        for (int s = 1; s <= segs; ++s) {
            const float t = (float)s / (float)segs;
            const float wave = 0.14f * sinf(t * PI * 3.0f);
            Vector3 cur = {bx, 0.68f + t * rise + wave, 0.15f - t * (run + 0.25f)};
            ImpPost(bottomCenter, cosY, sinY, prev, cur, 0.22f - 0.06f * t, 0.20f - 0.06f * t, kImpBlueStoneHi);
            prev = cur;
        }
        // Raised sculpted dragon head (đầu rồng chầu) + snout + mane crest at bottom
        const Vector3 headPos = ImpLocalToWorld(bottomCenter, cosY, sinY, (Vector3){bx, 0.86f, 0.34f});
        const Vector3 snoutPos = ImpLocalToWorld(bottomCenter, cosY, sinY, (Vector3){bx, 0.74f, 0.66f});
        const Vector3 crestPos = ImpLocalToWorld(bottomCenter, cosY, sinY, (Vector3){bx, 1.18f, 0.16f});
        VillageBake_EmitSphereEx(headPos, 0.30f, 7, 8, ImpTint(kImpBlueStoneHi));
        VillageBake_EmitCylinderEx(headPos, snoutPos, 0.22f, 0.15f, 8, ImpTint(kImpBlueStoneHi));
        VillageBake_EmitCylinderEx(headPos, crestPos, 0.18f, 0.07f, 8, ImpTint(kImpBlueStone));
    }
}

void ImperialKit_DrawStoneGuardian(Vector3 origin, float yawDeg, ImperialStatueKind kind)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Carved stepped stone pedestal (bệ đá)
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, 0.0f, 1.18f, 0.26f, 1.48f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, cosY, sinY, 0.0f, 0.26f, 0.0f, 0.96f, 0.22f, 1.24f, VK_TEX_STONE, kImpBlueStone);
    const float y = 0.48f;

    switch (kind) {
        case IMP_STATUE_NGHE: {
            // Seated mythical Nghê đá: haunches, upright chest, mane, raised head
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.28f, -0.18f}), 0.32f, 7, 8, ImpTint(kImpBlueStone));
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.22f, -0.12f}, (Vector3){0.0f, y + 0.72f, 0.14f}, 0.28f, 0.24f, kImpBlueStoneHi);
            ImpPost(origin, cosY, sinY, (Vector3){-0.18f, y, 0.24f}, (Vector3){-0.16f, y + 0.56f, 0.18f}, 0.09f, 0.08f, kImpBlueStone);
            ImpPost(origin, cosY, sinY, (Vector3){ 0.18f, y, 0.24f}, (Vector3){ 0.16f, y + 0.56f, 0.18f}, 0.09f, 0.08f, kImpBlueStone);
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.88f, 0.20f}), 0.24f, 7, 8, ImpTint(kImpBlueStoneHi));
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.84f, 0.24f}, (Vector3){0.0f, y + 0.80f, 0.44f}, 0.14f, 0.10f, kImpBlueStoneHi);
            break;
        }
        case IMP_STATUE_MANDARIN: {
            // Standing court mandarin (Quan hầu đá): robe, clasped sleeves, head, court hat (mũ cánh chuồn)
            VillageBake_EmitCylinder(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y, 0.0f}),
                                     0.26f, 0.34f, 1.12f, 10, ImpTint(kImpBlueStone));
            ImpBox(origin, cosY, sinY, 0.0f, y + 0.72f, 0.12f, 0.54f, 0.34f, 0.26f, VK_TEX_STONE, kImpBlueStoneHi);
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 1.28f, 0.02f}), 0.18f, 7, 8, ImpTint(kImpBlueStoneHi));
            ImpBox(origin, cosY, sinY, 0.0f, y + 1.42f, 0.0f, 0.42f, 0.14f, 0.24f, VK_TEX_STONE, kImpBlueStoneDark);
            break;
        }
        case IMP_STATUE_ELEPHANT: {
            // Imperial stone elephant (Voi đá): broad barrel body, 4 pillar legs, head & curved trunk
            ImpBox(origin, cosY, sinY, 0.0f, y + 0.32f, -0.05f, 0.68f, 0.56f, 0.96f, VK_TEX_STONE, kImpBlueStone);
            for (int ix = -1; ix <= 1; ix += 2)
                for (int iz = -1; iz <= 1; iz += 2)
                    ImpPost(origin, cosY, sinY, (Vector3){ix * 0.22f, y, iz * 0.32f},
                            (Vector3){ix * 0.22f, y + 0.40f, iz * 0.32f}, 0.13f, 0.12f, kImpBlueStoneDark);
            VillageBake_EmitSphereEx(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.68f, 0.46f}), 0.28f, 7, 8, ImpTint(kImpBlueStoneHi));
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.58f, 0.64f}, (Vector3){0.0f, y + 0.12f, 0.68f}, 0.11f, 0.06f, kImpBlueStoneHi);
            break;
        }
        case IMP_STATUE_HORSE:
        case IMP_STATUE_TIGER:
        default: {
            // Saddled warhorse / guardian tiger on pedestal
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.56f, -0.34f}, (Vector3){0.0f, y + 0.56f, 0.32f}, 0.24f, 0.24f, kImpBlueStone);
            for (int ix = -1; ix <= 1; ix += 2)
                for (int iz = -1; iz <= 1; iz += 2)
                    ImpPost(origin, cosY, sinY, (Vector3){ix * 0.16f, y, iz * 0.28f},
                            (Vector3){ix * 0.16f, y + 0.52f, iz * 0.28f}, 0.075f, 0.07f, kImpBlueStoneDark);
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.62f, 0.26f}, (Vector3){0.0f, y + 0.96f, 0.44f}, 0.15f, 0.12f, kImpBlueStoneHi);
            ImpPost(origin, cosY, sinY, (Vector3){0.0f, y + 0.96f, 0.44f}, (Vector3){0.0f, y + 0.84f, 0.64f}, 0.11f, 0.08f, kImpBlueStoneHi);
            break;
        }
    }
}

void ImperialKit_DrawStoneEmbankment(Vector3 a, Vector3 b, float topY, float bottomY)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.25f) return;
    const Vector3 mid = {0.5f * (a.x + b.x), bottomY, 0.5f * (a.z + b.z)};
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float h = fmaxf(0.4f, topY - bottomY);
    ImpBox(mid, cosY, sinY, 0.0f, 0.0f, 0.0f, len, h, 1.15f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(mid, cosY, sinY, 0.0f, h - 0.20f, 0.0f, len + 0.12f, 0.24f, 1.38f, VK_TEX_STONE, kImpBlueStoneHi);
}

void ImperialKit_DrawBronzeTripod(Vector3 origin)
{
    // Ceremonial imperial incense cauldron (Đỉnh đồng / Lư hương lớn) on carved bluestone dais
    const Color bronze = {74, 82, 68, 255};
    const Color bronzeHi = {112, 118, 94, 255};
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.85f, 0.28f, 1.85f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.28f, 0.0f, 1.48f, 0.24f, 1.48f, VK_TEX_STONE, kImpBlueStoneHi);
    const float y = 0.52f;
    // 3 tripod legs
    for (int i = 0; i < 3; ++i) {
        const float ang = (float)i * (2.0f * PI / 3.0f);
        const Vector3 bot = {origin.x + cosf(ang) * 0.42f, origin.y + y, origin.z + sinf(ang) * 0.42f};
        const Vector3 top = {origin.x + cosf(ang) * 0.30f, origin.y + y + 0.58f, origin.z + sinf(ang) * 0.30f};
        VillageBake_EmitCylinderEx(bot, top, 0.08f, 0.09f, 8, ImpTint(bronze));
    }
    // Rounded cauldron belly, rim, flanking ear-handles (tai đỉnh), and lid
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + y + 0.78f, origin.z}, 0.52f, 8, 12, ImpTint(bronze));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + y + 1.12f, origin.z}, 0.50f, 0.46f, 0.14f, 14, ImpTint(bronzeHi));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + y + 1.26f, origin.z}, 0.18f, 0.44f, 0.26f, 12, ImpTint(bronze));
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + y + 1.56f, origin.z}, 0.12f, 6, 8, ImpTint(kImpGold));
    for (int s = -1; s <= 1; s += 2) {
        VillageBake_EmitCylinderEx((Vector3){origin.x + (float)s * 0.50f, origin.y + y + 0.92f, origin.z},
                                   (Vector3){origin.x + (float)s * 0.58f, origin.y + y + 1.38f, origin.z},
                                   0.055f, 0.055f, 8, ImpTint(bronzeHi));
    }
}

void ImperialKit_DrawSpiritPillar(Vector3 origin, float height)
{
    // Traditional Vietnamese Trụ Biểu (imperial ceremonial pillar with lotus cap & finial)
    const float h = fmaxf(height, 3.2f);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.25f, 0.45f, 1.25f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.45f, 0.0f, 0.98f, 0.28f, 0.98f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, 0.73f, 0.0f, 0.64f, h - 1.35f, 0.64f, VK_TEX_STONE, kImpBlueStoneHi);
    // Flared capital & gilded lotus/nghê finial
    const float capY = h - 0.62f;
    ImpBox(origin, 1.0f, 0.0f, 0.0f, capY, 0.0f, 0.94f, 0.24f, 0.94f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, 1.0f, 0.0f, 0.0f, capY + 0.24f, 0.0f, 0.78f, 0.18f, 0.78f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + capY + 0.62f, origin.z}, 0.26f, 7, 8, ImpTint(kImpBlueStoneHi));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + capY + 0.78f, origin.z}, 0.04f, 0.14f, 0.28f, 8, ImpTint(kImpGold));
}

static float ImpHash01(unsigned int s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

void ImperialKit_DrawSacredTree(Vector3 origin, float scale, unsigned int seed)
{
    // Ancient Lam Kinh ironwood/banyan grove tree (baked into VillageScene for shadow & distant silhouette)
    const float sc = fmaxf(scale, 0.6f);
    const Color bark = {76, 58, 44, 255};
    const Color leafDark = {46, 84, 44, 255};
    const Color leafMid  = {64, 108, 52, 255};
    const Color leafHi   = {86, 128, 62, 255};
    const float trunkH = (4.6f + 1.4f * ImpHash01(seed + 1u)) * sc;
    const float baseR = 0.42f * sc;
    // Root buttress flares & tapered trunk
    for (int r = 0; r < 4; ++r) {
        const float ang = (float)r * (PI * 0.5f) + ImpHash01(seed + 10u + (unsigned int)r) * 0.6f;
        VillageBake_EmitCylinderEx(
            (Vector3){origin.x + cosf(ang) * baseR * 1.45f, origin.y - 0.25f, origin.z + sinf(ang) * baseR * 1.45f},
            (Vector3){origin.x, origin.y + trunkH * 0.35f, origin.z},
            baseR * 0.42f, baseR * 0.24f, 6, ImpTint(bark));
    }
    VillageBake_EmitCylinderEx((Vector3){origin.x, origin.y - 0.25f, origin.z},
                               (Vector3){origin.x, origin.y + trunkH, origin.z},
                               baseR, baseR * 0.52f, 8, ImpTint(bark));
    // Spreading main boughs + layered rich foliage clusters
    const int boughs = 5;
    for (int i = 0; i < boughs; ++i) {
        const float ang = (float)i * (2.0f * PI / (float)boughs) + ImpHash01(seed + 30u + (unsigned int)i) * 0.55f;
        const float reach = (2.1f + 1.1f * ImpHash01(seed + 50u + (unsigned int)i)) * sc;
        const float lift  = (1.6f + 0.9f * ImpHash01(seed + 70u + (unsigned int)i)) * sc;
        const Vector3 bStart = {origin.x, origin.y + trunkH * 0.80f, origin.z};
        const Vector3 bEnd   = {origin.x + cosf(ang) * reach, origin.y + trunkH + lift, origin.z + sinf(ang) * reach};
        VillageBake_EmitCylinderEx(bStart, bEnd, baseR * 0.36f, baseR * 0.14f, 6, ImpTint(bark));
        const Color col = (i % 3 == 0) ? leafDark : (i % 3 == 1) ? leafMid : leafHi;
        VillageBake_EmitSphereEx(bEnd, (1.65f + 0.45f * ImpHash01(seed + 90u + (unsigned int)i)) * sc, 6, 8, ImpTint(col));
    }
    // Central high crown
    VillageBake_EmitSphereEx((Vector3){origin.x, origin.y + trunkH + 2.35f * sc, origin.z}, 2.25f * sc, 7, 9, ImpTint(leafHi));
}

// ============================================================================
// 2. Complete Historical / Archaeological Lam Kinh Structures
// ============================================================================

void ImperialKit_DrawCitadelWall(Vector3 a, Vector3 b, float baseY, float height, bool withBastions)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.5f) return;
    const Vector3 mid = {0.5f * (a.x + b.x), baseY, 0.5f * (a.z + b.z)};
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // 1. Stepped Thanh Hóa bluestone plinth (móng đá tảng)
    ImpBox(mid, cosY, sinY, 0.0f, -0.40f, 0.0f, len, 0.92f, 1.56f, VK_TEX_STONE, kImpBlueStoneDark);
    // 2. Main Hậu Lê terracotta-brick wall body (tường gạch vồ)
    ImpBox(mid, cosY, sinY, 0.0f, 0.52f, 0.0f, len, height - 0.85f, 1.16f, VK_TEX_STONE, kImpBrick);
    // 3. Projecting stone cornice & tiled coping ridge (mái tường)
    const float topY = height - 0.33f;
    ImpBox(mid, cosY, sinY, 0.0f, topY, 0.0f, len + 0.12f, 0.20f, 1.38f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(mid, cosY, sinY, 0.0f, topY + 0.20f, 0.0f, len + 0.06f, 0.16f, 1.24f, VK_TEX_TILE, kImpTile);

    // 4. Buttress piers & crenellation merlons (trụ tường & lỗ châu mai) every ~9m
    const int piers = (int)Clamp(floorf(len / 9.0f), 1.0f, 24.0f);
    for (int i = 0; i <= piers; ++i) {
        const float px = -len * 0.5f + ((float)i / (float)piers) * len;
        ImpBox(mid, cosY, sinY, px, -0.35f, 0.0f, 1.45f, height + 0.18f, 1.55f, VK_TEX_STONE, kImpBrickDark);
        ImpBox(mid, cosY, sinY, px, height - 0.17f, 0.0f, 1.62f, 0.22f, 1.72f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    if (withBastions) {
        for (int end = -1; end <= 1; end += 2) {
            const float bx = (float)end * (len * 0.5f);
            ImpBox(mid, cosY, sinY, bx, -0.40f, 0.0f, 3.2f, height + 0.55f, 3.2f, VK_TEX_STONE, kImpBlueStone);
            ImpBox(mid, cosY, sinY, bx, height + 0.15f, 0.0f, 3.5f, 0.24f, 3.5f, VK_TEX_STONE, kImpBlueStoneHi);
        }
    }
}

void ImperialKit_DrawCitadelWallGrounded(Vector3 a, Vector3 b, float height, bool withBastions,
                                         ImperialGroundHeightFn groundFn, void *groundCtx)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.5f) return;
    const float yawDeg = atan2f(-dz, dx) * RAD2DEG;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int bays = (int)Clamp(ceilf(len / 9.5f), 1.0f, 32.0f);
    const float bayLen = len / (float)bays;

    for (int i = 0; i < bays; ++i) {
        const float t0 = (float)i / (float)bays;
        const float t1 = (float)(i + 1) / (float)bays;
        const float tm = 0.5f * (t0 + t1);
        const float mx = Lerp(a.x, b.x, tm);
        const float mz = Lerp(a.z, b.z, tm);
        const float gy = groundFn ? groundFn(mx, mz, groundCtx) : a.y;
        const Vector3 mid = {mx, gy, mz};

        // Deep bluestone plinth extending 1.8m underground so slopes never expose floating edges
        ImpBox(mid, cosY, sinY, 0.0f, -1.80f, 0.0f, bayLen + 0.18f, 2.42f, 1.62f, VK_TEX_STONE, kImpBlueStoneDark);
        // Main brick wall body (gạch vồ)
        ImpBox(mid, cosY, sinY, 0.0f, 0.62f, 0.0f, bayLen + 0.12f, height - 0.90f, 1.18f, VK_TEX_STONE, kImpBrick);
        // Stone cornice & tiled coping ridge
        const float topY = height - 0.28f;
        ImpBox(mid, cosY, sinY, 0.0f, topY, 0.0f, bayLen + 0.16f, 0.20f, 1.42f, VK_TEX_STONE, kImpBlueStone);
        ImpBox(mid, cosY, sinY, 0.0f, topY + 0.20f, 0.0f, bayLen + 0.12f, 0.16f, 1.26f, VK_TEX_TILE, kImpTile);

        // Buttress pier at bay joint
        const float px = Lerp(a.x, b.x, t0);
        const float pz = Lerp(a.z, b.z, t0);
        const float pgy = groundFn ? groundFn(px, pz, groundCtx) : a.y;
        const Vector3 pMid = {px, pgy, pz};
        ImpBox(pMid, cosY, sinY, 0.0f, -1.80f, 0.0f, 1.48f, height + 2.00f, 1.66f, VK_TEX_STONE, kImpBrickDark);
        ImpBox(pMid, cosY, sinY, 0.0f, height + 0.20f, 0.0f, 1.66f, 0.22f, 1.82f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    if (withBastions) {
        for (int end = 0; end < 2; ++end) {
            const Vector3 ep = (end == 0) ? a : b;
            const float egy = groundFn ? groundFn(ep.x, ep.z, groundCtx) : ep.y;
            const Vector3 bm = {ep.x, egy, ep.z};
            ImpBox(bm, cosY, sinY, 0.0f, -1.80f, 0.0f, 3.4f, height + 2.40f, 3.4f, VK_TEX_STONE, kImpBlueStone);
            ImpBox(bm, cosY, sinY, 0.0f, height + 0.60f, 0.0f, 3.7f, 0.26f, 3.7f, VK_TEX_STONE, kImpBlueStoneHi);
        }
    }
}

void ImperialKit_DrawArchedBridge(Vector3 center, float yawDeg, float length, float width,
                                  float archHeight, float waterY)
{
    // Cầu Bạch (Tiên Loan Kiều): true curved arch ("mặt cầu uốn cong hình cánh cung")
    // + "thượng gia hạ kiều" covered roof following the arch + stone river piers!
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float halfL = length * 0.5f;
    const float halfW = width * 0.5f;
    const MapBridge deck = MapBridge_Arched(center, yawDeg, length, width, archHeight, waterY);
    const float baseY = deck.start.y - center.y;
    VillageKit_DrawBridgeDeck(&deck, kImpLimWoodLight);

    // Stone abutments at both riverbanks
    ImpBox(center, cosY, sinY, 0.0f, waterY - 1.65f - center.y, -halfL - 1.4f, width + 1.6f, 2.75f, 3.2f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(center, cosY, sinY, 0.0f, waterY - 1.65f - center.y,  halfL + 1.4f, width + 1.6f, 2.75f, 3.2f, VK_TEX_STONE, kImpBlueStone);

    // 3 pairs of stone river piers standing in Sông Ngọc
    for (int p = -1; p <= 1; ++p) {
        const float pz = (float)p * (length * 0.27f);
        const float t = (pz + halfL) / length;
        const float archY = baseY + archHeight * 4.0f * t * (1.0f - t);
        const float pierH = (center.y + archY) - (waterY - 1.6f);
        ImpBox(center, cosY, sinY, -halfW + 0.35f, waterY - 1.6f - center.y, pz, 0.85f, pierH, 1.35f, VK_TEX_STONE, kImpBlueStoneDark);
        ImpBox(center, cosY, sinY,  halfW - 0.35f, waterY - 1.6f - center.y, pz, 0.85f, pierH, 1.35f, VK_TEX_STONE, kImpBlueStoneDark);
    }

    // Segmented parabolic arched deck, red railings (lan can con tiện), columns & curved tiled roof
    const int segs = MAP_BRIDGE_SPANS;
    const float roofClear = 2.75f;
    for (int i = 0; i < segs; ++i) {
        const float t0 = (float)i / (float)segs;
        const float t1 = (float)(i + 1) / (float)segs;
        const float z0 = -halfL + t0 * length;
        const float z1 = -halfL + t1 * length;
        const float y0 = MapBridge_Height(&deck, i) - center.y;
        const float y1 = MapBridge_Height(&deck, i + 1) - center.y;

        // Arched side stringers
        ImpPost(center, cosY, sinY, (Vector3){-halfW, y0 - 0.25f, z0}, (Vector3){-halfW, y1 - 0.25f, z1}, 0.14f, 0.14f, kImpLimWood);
        ImpPost(center, cosY, sinY, (Vector3){ halfW, y0 - 0.25f, z0}, (Vector3){ halfW, y1 - 0.25f, z1}, 0.14f, 0.14f, kImpLimWood);

        // Carved vermilion railings (lan can con tiện)
        for (int side = -1; side <= 1; side += 2) {
            const float rx = (float)side * (halfW - 0.18f);
            ImpPost(center, cosY, sinY, (Vector3){rx, y0 + 0.82f, z0}, (Vector3){rx, y1 + 0.82f, z1}, 0.065f, 0.065f, kImpVermilion);
            ImpPost(center, cosY, sinY, (Vector3){rx, y0 + 0.26f, z0}, (Vector3){rx, y1 + 0.26f, z1}, 0.05f, 0.05f, kImpVermilion);
            // Balusters (con tiện)
            for (int b = 0; b < 3; ++b) {
                const float bt = ((float)b + 0.5f) / 3.0f;
                const float bz = Lerp(z0, z1, bt);
                const float by = Lerp(y0, y1, bt);
                ImpPost(center, cosY, sinY, (Vector3){rx, by + 0.05f, bz}, (Vector3){rx, by + 0.82f, bz}, 0.032f, 0.032f, kImpGold);
            }
            // Bridge roof column at segment joints
            ImpPost(center, cosY, sinY, (Vector3){rx, y0, z0}, (Vector3){rx, y0 + roofClear, z0}, 0.11f, 0.10f, kImpVermilion);
        }
        // Overhead tie-beam & segmented curved roof slope following the arch
        ImpPost(center, cosY, sinY, (Vector3){-halfW + 0.18f, y0 + roofClear - 0.12f, z0},
                (Vector3){ halfW - 0.18f, y0 + roofClear - 0.12f, z0}, 0.09f, 0.09f, kImpLimWood);

        // Dual pitched roof panels for this arch segment
        const Texture2D tileTex = s_impCtx.shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_TILE);
        const float eaveX = halfW + 0.92f;
        const float ridgeH = 1.38f;
        const Vector3 r0 = ImpLocalToWorld(center, cosY, sinY, (Vector3){0.0f, y0 + roofClear + ridgeH, z0});
        const Vector3 r1 = ImpLocalToWorld(center, cosY, sinY, (Vector3){0.0f, y1 + roofClear + ridgeH, z1});
        for (int side = -1; side <= 1; side += 2) {
            const Vector3 e0 = ImpLocalToWorld(center, cosY, sinY, (Vector3){(float)side * eaveX, y0 + roofClear - 0.10f, z0});
            const Vector3 e1 = ImpLocalToWorld(center, cosY, sinY, (Vector3){(float)side * eaveX, y1 + roofClear - 0.10f, z1});
            const Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(r0, e0), Vector3Subtract(e1, e0)));
            const Vector3 nf = (side > 0) ? n : Vector3Negate(n);
            if (side > 0)
                ImpQuad(tileTex, e0, r0, r1, e1, (Vector2){0,0}, (Vector2){0,1.8f}, (Vector2){1.5f,1.8f}, (Vector2){1.5f,0}, nf, kImpTile);
            else
                ImpQuad(tileTex, r0, e0, e1, r1, (Vector2){0,1.8f}, (Vector2){0,0}, (Vector2){1.5f,0}, (Vector2){1.5f,1.8f}, nf, kImpTile);
            if (!s_impCtx.shadowPass) {
                const Texture2D timber = VillageKit_GetTexture(VK_TEX_PLANK);
                const Vector3 a = side > 0 ? r0 : e0, b = side > 0 ? e0 : r0;
                const Vector3 c = side > 0 ? e1 : r1, d = side > 0 ? r1 : e1;
                ImpQuad(timber, a, b, c, d, (Vector2){0,0}, (Vector2){1,0},
                        (Vector2){1,1}, (Vector2){0,1}, Vector3Negate(nf), kImpLimWood);
            }
        }
        ImpPost(center, cosY, sinY, (Vector3){0.0f, y0 + roofClear + ridgeH, z0},
                (Vector3){0.0f, y1 + roofClear + ridgeH, z1}, 0.11f, 0.11f, kImpRidge);
    }
    // End columns, decorative wooden gable tympanums (đầu hồi), ridge finials & entry lanterns
    for (int end = -1; end <= 1; end += 2) {
        const float ez = (float)end * halfL;
        for (int side = -1; side <= 1; side += 2) {
            ImpPost(center, cosY, sinY, (Vector3){(float)side * (halfW - 0.18f), baseY, ez},
                    (Vector3){(float)side * (halfW - 0.18f), baseY + roofClear, ez}, 0.12f, 0.11f, kImpVermilion);
        }
        // Overhead carved portal beam & gable tympanum closing the roof ends
        ImpBox(center, cosY, sinY, 0.0f, baseY + roofClear - 0.24f, ez, width + 0.6f, 0.34f, 0.22f, VK_TEX_PLANK, kImpVermilion);
        ImpBox(center, cosY, sinY, 0.0f, baseY + roofClear + 0.10f, ez, width * 0.72f, 0.56f, 0.18f, VK_TEX_PLANK, kImpLimWood);
        ImpBox(center, cosY, sinY, 0.0f, baseY + roofClear + 0.66f, ez, width * 0.36f, 0.52f, 0.16f, VK_TEX_PLANK, kImpGold);
        // Upturned ridge finial (kìm nóc)
        ImpPost(center, cosY, sinY, (Vector3){0.0f, baseY + roofClear + 1.38f, ez},
                (Vector3){0.0f, baseY + roofClear + 1.92f, ez + (float)end * 0.26f}, 0.12f, 0.05f, kImpGold);
        // Entry lanterns
        VillageKit_DrawStoneLantern(ImpLocalToWorld(center, cosY, sinY, (Vector3){-halfW - 0.9f, baseY - 0.1f, ez + (float)end * 1.8f}));
        VillageKit_DrawStoneLantern(ImpLocalToWorld(center, cosY, sinY, (Vector3){ halfW + 0.9f, baseY - 0.1f, ez + (float)end * 1.8f}));
    }
}

void ImperialKit_DrawNgoMonGate(Vector3 origin, float yawDeg)
{
    // Archaeological Nghi Môn / Ngọ Môn: 14m wide x 11m deep, 3 bays (4.6m central, 3.5m sides)
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    VillageKit_DrawAncientPaving(origin, yawDeg, 20.0f, 15.0f, VK_PAVING_DINH_FLAGSTONE, 613u);
    // Flanking stepped bluestone plinths leaving the 4.6m central imperial passage clear
    for (int side = -1; side <= 1; side += 2) {
        ImpBox(origin, cosY, sinY, (float)side * 4.85f, 0.0f, 0.0f, 5.1f, 0.65f, 11.0f, VK_TEX_STONE, kImpBlueStone);
        ImpBox(origin, cosY, sinY, (float)side * 4.85f, 0.65f, 0.0f, 4.9f, 0.14f, 10.8f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    // 4 rows x 4 columns of vermilion lim columns on lotus stone bases
    static const float colX[4] = {-6.4f, -2.4f, 2.4f, 6.4f};
    static const float colZ[3] = {-4.2f, 0.0f, 4.2f};
    const float colH = 4.35f;
    for (int ix = 0; ix < 4; ++ix) {
        for (int iz = 0; iz < 3; ++iz) {
            const float baseY = (ix == 0 || ix == 3) ? 0.78f : 0.78f;
            ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){colX[ix], baseY, colZ[iz]}),
                                        colH, (ix == 1 || ix == 2) ? 0.26f : 0.22f, true);
        }
        // Tie beams along Z
        ImpBox(origin, cosY, sinY, colX[ix], 0.78f + colH - 0.35f, 0.0f, 0.28f, 0.32f, 8.8f, VK_TEX_PLANK, kImpLimWood);
    }
    // Main front & rear lintels + Imperial Hoành Phi plaque ("NGỌ MÔN")
    ImpBox(origin, cosY, sinY, 0.0f, 0.78f + colH - 0.35f,  4.2f, 13.4f, 0.32f, 0.30f, VK_TEX_PLANK, kImpVermilion);
    ImpBox(origin, cosY, sinY, 0.0f, 0.78f + colH - 0.35f, -4.2f, 13.4f, 0.32f, 0.30f, VK_TEX_PLANK, kImpVermilion);
    ImpBox(origin, cosY, sinY, 0.0f, 0.78f + colH - 0.85f,  4.35f, 3.2f, 0.92f, 0.14f, VK_TEX_PLANK, kImpVermilion);
    ImpBox(origin, cosY, sinY, 0.0f, 0.78f + colH - 0.77f,  4.40f, 2.8f, 0.72f, 0.08f, VK_TEX_PLANK, kImpGold);

    // Side bay lattice doors (cửa bức bàn) + open central passage doors
    ImperialKit_DrawLatticeDoorBay(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-4.4f, 0.78f, 0.0f}), yawDeg, 3.4f, 3.4f, false);
    ImperialKit_DrawLatticeDoorBay(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 4.4f, 0.78f, 0.0f}), yawDeg, 3.4f, 3.4f, false);
    ImperialKit_DrawLatticeDoorBay(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 0.0f, 0.0f,  0.0f}), yawDeg, 4.4f, 4.0f, true);

    // Chồng diêm double-tiered imperial roof with gold ridge & lưỡng long chầu nguyệt
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.78f + colH, 0.0f}),
                                 yawDeg, 16.4f, 12.6f, 3.4f, true, true);

    // Sculpted Đôi Nghê Đá flanking the front approach
    ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-3.8f, 0.0f, 7.2f}), yawDeg, IMP_STATUE_NGHE);
    ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 3.8f, 0.0f, 7.2f}), yawDeg, IMP_STATUE_NGHE);
    VillageKit_DrawFestivalFlag(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-6.8f, 0.0f, 6.6f}), 5.8f, (Color){188, 44, 34, 255}, 0.3f);
    VillageKit_DrawFestivalFlag(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 6.8f, 0.0f, 6.6f}), 5.8f, (Color){214, 158, 40, 255}, 1.7f);
}

void ImperialKit_DrawCorridorHall(Vector3 origin, float yawDeg, float length, float depth)
{
    // Tả Vu / Hữu Vu imperial side corridor framing Sân Rồng (front faces +Z)
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float plinthH = 0.58f;
    const float colH = 3.10f;

    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, 0.0f, length, plinthH, depth, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, 0.0f, plinthH, 0.0f, length - 0.2f, 0.10f, depth - 0.2f, VK_TEX_STONE, kImpBlueStoneHi);

    const int bays = (int)Clamp(roundf(length / 4.2f), 3.0f, 9.0f);
    for (int i = 0; i <= bays; ++i) {
        const float bx = -length * 0.45f + ((float)i / (float)bays) * (length * 0.90f);
        ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){bx, plinthH + 0.10f,  depth * 0.36f}), colH, 0.18f, true);
        ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){bx, plinthH + 0.10f, -depth * 0.36f}), colH, 0.18f, false);
    }
    // Rear vermilion brick wall & eaves tie-beam
    ImpBox(origin, cosY, sinY, 0.0f, plinthH + 0.10f, -depth * 0.42f, length - 0.8f, colH - 0.15f, 0.28f, VK_TEX_STONE, kImpBrick);
    ImpBox(origin, cosY, sinY, 0.0f, plinthH + colH - 0.20f, depth * 0.36f, length - 0.4f, 0.24f, 0.24f, VK_TEX_PLANK, kImpLimWood);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, plinthH + 0.10f + colH, 0.0f}),
                                 yawDeg, length + 2.2f, depth + 2.4f, 2.0f, false, false);
}

void ImperialKit_DrawChinhDienLamKinh(Vector3 origin, float yawDeg, bool withRepairScaffolding)
{
    // Archaeological Chính Điện Lam Kinh — Kiểu Chữ Công (工) (~1,645 m²):
    //   Điện Quang Đức (Tiền điện, z = +17.5)
    //   Điện Sùng Hiếu (Trung điện, z = 0)
    //   Điện Diên Khánh (Hậu điện, z = -17.5)
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // 1. Two-stepped Thanh Hóa bluestone imperial terrace (44m x 52m) + terracotta brick deck paving
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f,  0.0f, 44.0f, 0.72f, 52.0f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, cosY, sinY, 0.0f, 0.72f, 0.0f, 40.5f, 0.68f, 48.0f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, 0.0f, 1.40f, 0.0f, 40.7f, 0.12f, 48.2f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageKit_DrawAncientPaving(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.53f, 0.0f}),
                                 yawDeg, 39.0f, 46.5f, VK_PAVING_COURTYARD_BRICK, 651u);

    // Full carved stone terrace balustrade wrapping front, sides, and rear
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 4; ++i) {
            const float px = (float)side * (5.5f + (float)i * 4.4f);
            ImpBox(origin, cosY, sinY, px, 1.52f, 23.8f, 0.34f, 0.78f, 0.34f, VK_TEX_STONE, kImpBlueStoneHi);
            if (i < 3)
                ImpBox(origin, cosY, sinY, px + (float)side * 2.2f, 1.52f, 23.8f, 4.1f, 0.56f, 0.18f, VK_TEX_STONE, kImpBlueStone);
        }
        // Side balustrades along ±X
        for (int j = -4; j <= 4; ++j) {
            const float pz = (float)j * 5.2f;
            ImpBox(origin, cosY, sinY, (float)side * 20.0f, 1.52f, pz, 0.34f, 0.78f, 0.34f, VK_TEX_STONE, kImpBlueStoneHi);
            if (j < 4)
                ImpBox(origin, cosY, sinY, (float)side * 20.0f, 1.52f, pz + 2.6f, 0.18f, 0.56f, 4.9f, VK_TEX_STONE, kImpBlueStone);
        }
    }

    // 2. Central grand stone dragon staircase (thành bậc rồng đá) + 2 side staircases
    ImperialKit_DrawDragonStairs(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.0f, 27.6f}), yawDeg, 7.6f, 1.52f, 4.2f, 6);
    ImperialKit_DrawDragonStairs(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-13.5f, 0.0f, 27.2f}), yawDeg, 3.6f, 1.52f, 3.8f, 6);
    ImperialKit_DrawDragonStairs(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 13.5f, 0.0f, 27.2f}), yawDeg, 3.6f, 1.52f, 3.8f, 6);

    const float floorY = 1.52f;
    const float colH = 4.95f;

    // 3. Tiền Điện — Điện Quang Đức (z = +17.5, 7 bays wide, massive 0.72m lim columns)
    for (int ix = -3; ix <= 3; ++ix) {
        for (int iz = -1; iz <= 1; ++iz) {
            const bool mainCol = (iz == 0 || (ix >= -2 && ix <= 2));
            ImperialKit_DrawLotusColumn(
                ImpLocalToWorld(origin, cosY, sinY, (Vector3){(float)ix * 4.9f, floorY, 17.5f + (float)iz * 4.5f}),
                colH, mainCol ? 0.36f : 0.28f, iz == 1);
        }
        // Exposed dark-lim tie-beams (xà dọc)
        ImpBox(origin, cosY, sinY, (float)ix * 4.9f, floorY + colH - 0.36f, 17.5f, 0.28f, 0.34f, 9.6f, VK_TEX_PLANK, kImpLimWood);
    }
    ImpBox(origin, cosY, sinY, 0.0f, floorY + colH - 0.36f, 22.0f, 30.2f, 0.34f, 0.30f, VK_TEX_PLANK, kImpVermilion);
    // Front cửa bức bàn palace doors across the central 5 bays of Quang Đức
    for (int bay = -2; bay <= 2; ++bay) {
        ImperialKit_DrawLatticeDoorBay(
            ImpLocalToWorld(origin, cosY, sinY, (Vector3){(float)bay * 4.9f, floorY, 21.8f}),
            yawDeg, 4.3f, 3.6f, bay == 0);
    }
    // Front imperial plaque ("QUANG ĐỨC ĐIỆN")
    ImpBox(origin, cosY, sinY, 0.0f, floorY + colH - 0.85f, 22.1f, 3.6f, 0.96f, 0.14f, VK_TEX_PLANK, kImpVermilion);
    ImpBox(origin, cosY, sinY, 0.0f, floorY + colH - 0.77f, 22.16f, 3.1f, 0.76f, 0.08f, VK_TEX_PLANK, kImpGold);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, floorY + colH, 17.5f}),
                                 yawDeg, 35.8f, 13.8f, 4.1f, true, true);

    // 4. Trung Điện — Điện Sùng Hiếu (z = 0, connecting waist of 工, taller double-tier roof + Imperial Throne Dais)
    for (int ix = -1; ix <= 1; ++ix) {
        for (int iz = -2; iz <= 2; ++iz) {
            ImperialKit_DrawLotusColumn(
                ImpLocalToWorld(origin, cosY, sinY, (Vector3){(float)ix * 5.2f, floorY, (float)iz * 5.0f}),
                colH + 0.35f, 0.36f, false);
        }
    }
    // Gilded vermilion imperial throne dais & ancestral incense table (Long Ngai & Hương Án)
    ImpBox(origin, cosY, sinY, 0.0f, floorY, 0.0f, 5.4f, 0.42f, 4.2f, VK_TEX_PLANK, kImpVermilion);
    ImpBox(origin, cosY, sinY, 0.0f, floorY + 0.42f, -0.5f, 2.2f, 1.85f, 1.4f, VK_TEX_PLANK, kImpGold);
    ImpBox(origin, cosY, sinY, 0.0f, floorY + 0.42f,  1.6f, 3.2f, 1.05f, 1.0f, VK_TEX_PLANK, kImpVermilion);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, floorY + colH + 0.35f, 0.0f}),
                                 yawDeg, 18.2f, 24.0f, 4.4f, true, true);

    // 5. Hậu Điện — Điện Diên Khánh (z = -17.5, rear hall of 工)
    for (int ix = -3; ix <= 3; ++ix) {
        for (int iz = -1; iz <= 1; ++iz) {
            ImperialKit_DrawLotusColumn(
                ImpLocalToWorld(origin, cosY, sinY, (Vector3){(float)ix * 4.6f, floorY, -17.5f + (float)iz * 4.3f}),
                colH, 0.34f, false);
        }
    }
    ImpBox(origin, cosY, sinY, 0.0f, floorY, -21.8f, 28.5f, colH - 0.15f, 0.34f, VK_TEX_STONE, kImpBrick);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, floorY + colH, -17.5f}),
                                 yawDeg, 32.8f, 13.0f, 3.9f, true, true);

    // 6. Ep 6 Sec 4: Side-corridor bamboo roof repair scaffolding & stacked lim beams (Liên's work site)
    if (withRepairScaffolding) {
        const Color bamboo = {112, 132, 66, 255};
        for (int i = 0; i < 4; ++i) {
            const float sz = 12.0f + (float)i * 3.6f;
            ImpPost(origin, cosY, sinY, (Vector3){20.8f, 0.0f, sz}, (Vector3){20.8f, 5.4f, sz}, 0.06f, 0.055f, bamboo);
            ImpPost(origin, cosY, sinY, (Vector3){22.2f, 0.0f, sz}, (Vector3){22.2f, 5.4f, sz}, 0.06f, 0.055f, bamboo);
            ImpPost(origin, cosY, sinY, (Vector3){20.8f, 3.2f, sz}, (Vector3){22.2f, 3.2f, sz}, 0.05f, 0.05f, bamboo);
        }
        ImpPost(origin, cosY, sinY, (Vector3){20.8f, 3.2f, 11.5f}, (Vector3){20.8f, 3.2f, 23.4f}, 0.055f, 0.055f, bamboo);
        ImpPost(origin, cosY, sinY, (Vector3){22.2f, 3.2f, 11.5f}, (Vector3){22.2f, 3.2f, 23.4f}, 0.055f, 0.055f, bamboo);
        for (int b = 0; b < 3; ++b) {
            ImpPost(origin, cosY, sinY, (Vector3){23.0f + (float)b * 0.56f, 0.22f, 15.0f},
                    (Vector3){23.0f + (float)b * 0.56f, 0.22f, 20.5f}, 0.22f, 0.22f, kImpLimWood);
        }
    }
}

void ImperialKit_DrawThaiMieuHall(Vector3 origin, float yawDeg)
{
    // Individual Thái Miếu (Cửu Miếu) ancestral temple hall
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float plinthH = 0.65f;
    const float colH = 3.20f;

    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, 0.0f, 9.2f, plinthH, 7.0f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, 0.0f, plinthH, 0.0f, 9.0f, 0.12f, 6.8f, VK_TEX_STONE, kImpBlueStoneHi);
    // Front stone steps
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f,  4.0f, 2.8f, 0.24f, 0.9f, VK_TEX_STONE, kImpBlueStoneHi);
    ImpBox(origin, cosY, sinY, 0.0f, 0.24f, 3.6f, 2.6f, 0.24f, 0.7f, VK_TEX_STONE, kImpBlueStone);

    for (int ix = -1; ix <= 1; ++ix) {
        ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){(float)ix * 3.4f, plinthH + 0.12f,  2.4f}), colH, 0.20f, true);
        ImperialKit_DrawLotusColumn(ImpLocalToWorld(origin, cosY, sinY, (Vector3){(float)ix * 3.4f, plinthH + 0.12f, -2.4f}), colH, 0.20f, false);
    }
    // Rear & side brick walls + front lattice door + ancestral altar inside
    ImpBox(origin, cosY, sinY, 0.0f, plinthH + 0.12f, -2.8f, 7.6f, colH - 0.12f, 0.28f, VK_TEX_STONE, kImpBrick);
    ImpBox(origin, cosY, sinY, -3.75f, plinthH + 0.12f, 0.0f, 0.28f, colH - 0.12f, 5.6f, VK_TEX_STONE, kImpBrick);
    ImpBox(origin, cosY, sinY,  3.75f, plinthH + 0.12f, 0.0f, 0.28f, colH - 0.12f, 5.6f, VK_TEX_STONE, kImpBrick);
    ImperialKit_DrawLatticeDoorBay(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, plinthH + 0.12f, 2.4f}), yawDeg, 3.2f, 2.65f, false);
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, plinthH + 0.12f + colH, 0.0f}),
                                 yawDeg, 10.8f, 8.4f, 2.35f, false, true);
}

void ImperialKit_DrawVinhLang(Vector3 origin, float yawDeg)
{
    // Historical Vĩnh Lăng (tomb of King Lê Thái Tổ) + Đường Thần Đạo statues + Nhà Bia Vĩnh Lăng (Bia Rùa)
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // 1. Stepped bluestone-retained square tumulus with gentle tiered earthen mound (NOT a sharp cube)
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, -4.5f, 11.4f, 0.65f, 11.4f, VK_TEX_STONE, kImpBlueStoneDark);
    ImpBox(origin, cosY, sinY, 0.0f, 0.65f, -4.5f, 10.6f, 0.22f, 10.6f, VK_TEX_STONE, kImpBlueStoneHi);
    // Gentle stepped grass mound
    ImpBox(origin, cosY, sinY, 0.0f, 0.87f, -4.5f, 9.4f, 0.45f, 9.4f, VK_TEX_EARTH, kImpTurf);
    ImpBox(origin, cosY, sinY, 0.0f, 1.32f, -4.5f, 7.6f, 0.42f, 7.6f, VK_TEX_EARTH, kImpTurf);
    ImpBox(origin, cosY, sinY, 0.0f, 1.74f, -4.5f, 5.4f, 0.30f, 5.4f, VK_TEX_EARTH, kImpTurf);

    // Front ceremonial altar (bàn thờ đá) & stone incense urn
    VillageKit_DrawAncientPaving(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.0f, 10.5f}),
                                 yawDeg, 11.0f, 18.0f, VK_PAVING_DINH_FLAGSTONE, 711u);
    ImpBox(origin, cosY, sinY, 0.0f, 0.0f, 2.6f, 2.4f, 0.88f, 1.15f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, 0.0f, 0.88f, 2.6f, 2.6f, 0.14f, 1.32f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageBake_EmitCylinder(ImpLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 1.02f, 2.6f}),
                             0.24f, 0.18f, 0.32f, 12, ImpTint(kImpBlueStoneDark));

    // 2. Đường Thần Đạo — 4 historical pairs of stone statues + Trụ Biểu spirit gate pillars
    static const ImperialStatueKind kRowKinds[4] = {
        IMP_STATUE_MANDARIN, IMP_STATUE_HORSE, IMP_STATUE_ELEPHANT, IMP_STATUE_TIGER
    };
    for (int row = 0; row < 4; ++row) {
        const float sz = 5.4f + (float)row * 3.4f;
        ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-4.2f, 0.0f, sz}), yawDeg + 90.0f, kRowKinds[row]);
        ImperialKit_DrawStoneGuardian(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 4.2f, 0.0f, sz}), yawDeg - 90.0f, kRowKinds[row]);
    }
    ImperialKit_DrawSpiritPillar(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-4.8f, 0.0f, 19.6f}), 4.6f);
    ImperialKit_DrawSpiritPillar(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 4.8f, 0.0f, 19.6f}), 4.6f);
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-2.8f, 0.0f, 2.6f}));
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 2.8f, 0.0f, 2.6f}));

    // 3. Nhà Bia Vĩnh Lăng (2-tiered imperial stele pavilion housing Bia Vĩnh Lăng on a sculpted stone tortoise!)
    const Vector3 biaBase = ImpLocalToWorld(origin, cosY, sinY, (Vector3){13.5f, 0.0f, 11.5f});
    ImpBox(biaBase, cosY, sinY, 0.0f, 0.0f, 0.0f, 7.6f, 0.62f, 7.6f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(biaBase, cosY, sinY, 0.0f, 0.62f, 0.0f, 7.4f, 0.12f, 7.4f, VK_TEX_STONE, kImpBlueStoneHi);
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            ImperialKit_DrawLotusColumn(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){(float)ix * 2.6f, 0.74f, (float)iz * 2.6f}),
                                        3.8f, 0.22f, true);
        }
    }
    // Sculpted stone tortoise (Rùa đá) + massive Bia Vĩnh Lăng (2.79m tall x 1.94m wide!)
    const float ty = 0.74f;
    VillageBake_EmitSphereEx(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){0.0f, ty + 0.36f, 0.0f}), 1.15f, 7, 10, ImpTint(kImpBlueStoneDark));
    ImpPost(biaBase, cosY, sinY, (Vector3){0.0f, ty + 0.36f, 0.95f}, (Vector3){0.0f, ty + 0.56f, 1.55f}, 0.28f, 0.22f, kImpBlueStone);
    ImpBox(biaBase, cosY, sinY, 0.0f, ty + 0.65f, 0.0f, 1.94f, 2.65f, 0.34f, VK_TEX_STONE, kImpBlueStoneHi);
    VillageBake_EmitCylinder(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){0.0f, ty + 3.22f, 0.0f}),
                             0.96f, 0.96f, 0.26f, 12, ImpTint(kImpBlueStoneHi)); // Rounded stele crown (trán bia)
    ImperialKit_DrawImperialRoof(ImpLocalToWorld(biaBase, cosY, sinY, (Vector3){0.0f, 0.74f + 3.8f, 0.0f}),
                                 yawDeg, 9.2f, 9.2f, 3.1f, true, true);
}

void ImperialKit_DrawAncientWell(Vector3 origin, float yawDeg)
{
    // Giếng Cổ Lam Kinh: true octagonal mossy Thanh Hóa bluestone well curb + descending steps + bench
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    VillageKit_DrawAncientPaving(origin, yawDeg, 11.2f, 11.2f, VK_PAVING_DINH_FLAGSTONE, 601u);

    const int sides = 8;
    const float r = 2.35f;
    const float segW = 2.0f * r * tanf(PI / (float)sides) + 0.14f;
    for (int i = 0; i < sides; ++i) {
        const float ang = ((float)i + 0.5f) * (2.0f * PI / (float)sides);
        const float sx = cosf(ang) * r;
        const float sz = sinf(ang) * r;
        const float segYaw = yawDeg - ang * RAD2DEG + 90.0f;
        const float sRad = segYaw * DEG2RAD;
        const Vector3 segPos = ImpLocalToWorld(origin, cosY, sinY, (Vector3){sx, 0.0f, sz});
        // Leave narrow step gap on the -X side (i == 4)
        const float curbH = (i == 4) ? 0.24f : 0.72f;
        ImpBox(segPos, cosf(sRad), sinf(sRad), 0.0f, 0.0f, 0.0f, segW, curbH, 0.58f, VK_TEX_STONE, kImpBlueStone);
        ImpBox(segPos, cosf(sRad), sinf(sRad), 0.0f, curbH, 0.0f, segW + 0.06f, 0.12f, 0.68f, VK_TEX_STONE, kImpBlueStoneHi);
    }
    // Descending mossy bluestone water steps on the west side
    ImpBox(origin, cosY, sinY, -1.65f, -0.14f, 0.0f, 0.72f, 0.22f, 1.35f, VK_TEX_STONE, kImpBlueStone);
    ImpBox(origin, cosY, sinY, -1.05f, -0.36f, 0.0f, 0.68f, 0.22f, 1.35f, VK_TEX_STONE, kImpBlueStoneDark);
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){-3.8f, 0.0f, -3.8f}));
    VillageKit_DrawStoneLantern(ImpLocalToWorld(origin, cosY, sinY, (Vector3){ 3.8f, 0.0f,  3.8f}));
}

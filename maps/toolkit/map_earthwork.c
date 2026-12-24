// maps/toolkit/map_earthwork.c
// Reusable Polyline Earthen Rampart, Bastion, Gate & Water-Moat Toolkit.
// Strict C99, backend-agnostic VillageBake emitters, zero map-specific hardcoding.
// Geometry contract:
//   - MapEarthwork_ShapeTerrain excavates ONLY the exterior moat; ground beneath
//     the rampart stays flat at baseY so the solid mitered VillageBake rampart
//     shell NEVER Z-fights or interpenetrates terrain triangles.
//   - Adjacent spans share exact clamped mitered corner stations (zero corner gaps).
//   - Bastions anchor stone-revetted footings down past the moat floor when projecting
//     near water (zero overhanging geometry).
#include "maps/toolkit/map_earthwork.h"
#include "maps/toolkit/map_village_kit.h"
#include "raymath.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

static float EwSmooth(float e0, float e1, float v)
{
    const float span = e1 - e0;
    if (fabsf(span) < 1e-6f) return (v >= e1) ? 1.0f : 0.0f;
    const float t = Clamp((v - e0) / span, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static int EwEdgeCount(const MapEarthworkRing *ring)
{
    if (!ring || !ring->points) return 0;
    if (ring->closed) return (ring->pointCount >= 3) ? ring->pointCount : 0;
    return (ring->pointCount >= 2) ? (ring->pointCount - 1) : 0;
}

static void EwEdgePoints(const MapEarthworkRing *ring, int edgeIdx, Vector2 *a, Vector2 *b)
{
    const int n = ring->pointCount;
    *a = ring->points[edgeIdx % n];
    *b = ring->points[(edgeIdx + 1) % n];
}

float MapEarthwork_SignedArea(const Vector2 *points, int count)
{
    if (!points || count < 3) return 0.0f;
    double area = 0.0;
    for (int i = 0; i < count; ++i) {
        const Vector2 a = points[i];
        const Vector2 b = points[(i + 1) % count];
        area += (double)a.x * (double)b.y - (double)b.x * (double)a.y;
    }
    return (float)(0.5 * area);
}

float MapEarthwork_ResolveOutwardSign(const MapEarthworkRing *ring)
{
    if (!ring) return 1.0f;
    if (ring->outwardSign > 0.0f) return 1.0f;
    if (ring->outwardSign < 0.0f) return -1.0f;
    if (ring->closed && ring->pointCount >= 3) {
        return (MapEarthwork_SignedArea(ring->points, ring->pointCount) >= 0.0f) ? 1.0f : -1.0f;
    }
    return 1.0f;
}

static Vector2 EwEdgeOutward(Vector2 tangent, float outSign)
{
    return (Vector2){tangent.y * outSign, -tangent.x * outSign};
}

static Vector2 EwEdgeTangent(const MapEarthworkRing *ring, int edgeIdx)
{
    Vector2 a, b;
    EwEdgePoints(ring, edgeIdx, &a, &b);
    const float ex = b.x - a.x, ez = b.y - a.y;
    const float len = hypotf(ex, ez);
    return (len > 1e-5f) ? (Vector2){ex / len, ez / len} : (Vector2){1.0f, 0.0f};
}

// Clamped miter offset vector at polyline vertex vIdx so adjacent spans share exact corners.
static Vector2 EwVertexMiterOut(const MapEarthworkRing *ring, int vIdx, float outSign)
{
    const int n = ring->pointCount;
    const int edges = EwEdgeCount(ring);
    if (edges <= 0) return (Vector2){0.0f, 1.0f};
    if (!ring->closed && vIdx <= 0)
        return EwEdgeOutward(EwEdgeTangent(ring, 0), outSign);
    if (!ring->closed && vIdx >= n - 1)
        return EwEdgeOutward(EwEdgeTangent(ring, edges - 1), outSign);
    const int ePrev = (vIdx - 1 + edges) % edges;
    const int eNext = vIdx % edges;
    const Vector2 oPrev = EwEdgeOutward(EwEdgeTangent(ring, ePrev), outSign);
    const Vector2 oNext = EwEdgeOutward(EwEdgeTangent(ring, eNext), outSign);
    Vector2 sum = {oPrev.x + oNext.x, oPrev.y + oNext.y};
    const float sl = hypotf(sum.x, sum.y);
    if (sl < 1e-4f) return oNext;
    sum.x /= sl; sum.y /= sl;
    const float denom = sum.x * oNext.x + sum.y * oNext.y;
    const float scale = Clamp(1.0f / fmaxf(denom, 0.56f), 1.0f, 1.75f);
    return (Vector2){sum.x * scale, sum.y * scale};
}

static float EwUndulation(const MapEarthworkRing *ring, float arcMeters)
{
    if (!ring || ring->undulationAmp <= 0.0f) return 0.0f;
    const float ph = (float)(ring->seed & 0xfffu) * 0.137f;
    return ring->undulationAmp * (
        0.55f * sinf(arcMeters * 0.055f + ph) +
        0.30f * cosf(arcMeters * 0.135f - ph * 1.7f) +
        0.15f * sinf(arcMeters * 0.290f + ph * 0.6f)
    );
}

static float EwGateMaskOnEdge(const MapEarthworkRing *ring, int edgeIdx, float distFromEdgeStart, float edgeLen)
{
    if (!ring || !ring->gates || ring->gateCount <= 0) return 0.0f;
    float mask = 0.0f;
    for (int g = 0; g < ring->gateCount; ++g) {
        const MapEarthworkGate *gate = &ring->gates[g];
        if (gate->edgeIndex != edgeIdx) continue;
        const float center = Clamp(gate->tCenter, 0.0f, 1.0f) * edgeLen;
        const float half = fmaxf(gate->clearWidth * 0.5f, 1.0f);
        const float d = fabsf(distFromEdgeStart - center);
        if (d <= half) return 1.0f;
        const float cut = 1.0f - EwSmooth(half, half + 0.05f, d);
        if (cut > mask) mask = cut;
    }
    return mask;
}

static float EwBastionAt(const MapEarthworkRing *ring, int edgeIdx, float edgeT,
                         float edgeLen, float sd, float *outProj, float *outExtraH)
{
    if (outProj) *outProj = 0.0f;
    if (outExtraH) *outExtraH = 0.0f;
    if (!ring || !ring->bastions || ring->bastionCount <= 0) return 0.0f;
    const float halfCrest = ring->crestWidth * 0.5f;
    const float outerToe = halfCrest + fmaxf(ring->outerSlopeWidth, 0.8f);
    float best = 0.0f;
    for (int b = 0; b < ring->bastionCount; ++b) {
        const MapEarthworkBastion *bas = &ring->bastions[b];
        if (bas->edgeIndex != edgeIdx) continue;
        const float center = Clamp(bas->tCenter, 0.0f, 1.0f) * edgeLen;
        const float dAlong = fabsf(edgeT * edgeLen - center);
        const float halfW = fmaxf(bas->width * 0.5f, 2.0f);
        if (dAlong > halfW) continue;
        const float topFront = halfCrest + bas->projection * 0.68f;
        const float baseFront = outerToe + bas->projection;
        if (sd >= -halfCrest && sd <= baseFront) {
            float m = 1.0f;
            if (sd > topFront) m = Clamp(1.0f - (sd - topFront) / fmaxf(baseFront - topFront, 0.8f), 0.0f, 1.0f);
            if (m > best) {
                best = m;
                if (outProj) *outProj = bas->projection;
                if (outExtraH) *outExtraH = bas->extraHeight * m;
            }
        }
    }
    return best;
}

// Piecewise-linear trapezoidal profile matching rendered VillageBake cross-section EXACTLY.
static float EwProfileElevation(const MapEarthworkRing *ring, float sd, float arcMeters,
                                float gateMask, float bastionExtraH, float bastionProj)
{
    const float halfCrest = ring->crestWidth * 0.5f;
    const float outerSlope = fmaxf(ring->outerSlopeWidth, 0.8f);
    const float innerSlope = fmaxf(ring->innerSlopeWidth, 1.0f);
    const float outerCrest = halfCrest + bastionProj * 0.68f;
    const float outerToe = outerCrest + outerSlope;
    const float innerToe = -(halfCrest + innerSlope);

    float profile = 0.0f;
    if (sd >= -halfCrest && sd <= outerCrest) {
        profile = 1.0f;
    } else if (sd > outerCrest && sd < outerToe) {
        profile = 1.0f - (sd - outerCrest) / outerSlope;
    } else if (sd < -halfCrest && sd > innerToe) {
        profile = 1.0f - (-halfCrest - sd) / innerSlope;
    }
    const float crestH = fmaxf(0.0f, ring->height + EwUndulation(ring, arcMeters) + bastionExtraH);
    return profile * (1.0f - gateMask) * crestH;
}

bool MapEarthwork_Query(const MapEarthworkRing *ring, float x, float z, MapEarthworkSample *out)
{
    const int edges = EwEdgeCount(ring);
    if (edges <= 0) return false;
    const float outSign = MapEarthwork_ResolveOutwardSign(ring);

    float bestDistSq = 1.0e30f;
    float bestSd = 0.0f, bestT = 0.0f, bestArc = 0.0f, bestEdgeLen = 1.0f;
    int bestEdge = 0;
    Vector2 bestClosest = {0}, bestTangent = {1.0f, 0.0f}, bestOutward = {0.0f, 1.0f};

    float arcSoFar = 0.0f;
    const Vector2 p = {x, z};
    for (int i = 0; i < edges; ++i) {
        Vector2 a, b;
        EwEdgePoints(ring, i, &a, &b);
        const float ex = b.x - a.x, ez = b.y - a.y;
        const float lenSq = ex * ex + ez * ez;
        const float len = sqrtf(fmaxf(lenSq, 1e-8f));
        const Vector2 tang = {ex / len, ez / len};
        const Vector2 outN = EwEdgeOutward(tang, outSign);
        const float t = (lenSq > 1e-8f) ? Clamp(((p.x - a.x) * ex + (p.y - a.y) * ez) / lenSq, 0.0f, 1.0f) : 0.0f;
        const Vector2 c = {a.x + ex * t, a.y + ez * t};
        const float dx = p.x - c.x, dz = p.y - c.y;
        const float d2 = dx * dx + dz * dz;
        if (d2 < bestDistSq) {
            bestDistSq = d2;
            const float proj = dx * outN.x + dz * outN.y;
            bestSd = (proj >= 0.0f ? 1.0f : -1.0f) * sqrtf(d2);
            bestT = t;
            bestArc = arcSoFar + t * len;
            bestEdgeLen = len;
            bestEdge = i;
            bestClosest = c;
            bestTangent = tang;
            bestOutward = outN;
        }
        arcSoFar += len;
    }

    if (out) {
        const float gateMask = EwGateMaskOnEdge(ring, bestEdge, bestT * bestEdgeLen, bestEdgeLen);
        float moatMask = 0.0f;
        if (ring->moatWidth > 0.2f && ring->moatDepth > 0.05f) {
            const float moatNear = ring->crestWidth * 0.5f + ring->outerSlopeWidth + ring->moatOffset;
            const float moatFar = moatNear + ring->moatWidth;
            moatMask = EwSmooth(moatNear - 0.8f, moatNear + 2.4f, bestSd) *
                       (1.0f - EwSmooth(moatFar - 2.4f, moatFar + 1.4f, bestSd));
        }
        float bProj = 0.0f, bH = 0.0f;
        EwBastionAt(ring, bestEdge, bestT, bestEdgeLen, bestSd, &bProj, &bH);
        const float elev = EwProfileElevation(ring, bestSd, bestArc, gateMask, bH, bProj);
        const float rampMask = (ring->height > 0.05f) ? Clamp(elev / ring->height, 0.0f, 1.5f) : 0.0f;
        *out = (MapEarthworkSample){
            .signedDist = bestSd, .edgeT = bestT, .arcMeters = bestArc, .edgeIndex = bestEdge,
            .closest = bestClosest, .tangent = bestTangent, .outward = bestOutward,
            .gateMask = gateMask, .moatMask = moatMask, .rampartMask = rampMask,
        };
    }
    return true;
}

float MapEarthwork_ShapeTerrain(const MapEarthworkRing *ring, float x, float z, float baseY)
{
    MapEarthworkSample s;
    if (!MapEarthwork_Query(ring, x, z, &s)) return baseY;
    // Excavate ONLY the exterior moat. Ground under the rampart remains flat at baseY
    // so the solid mitered VillageBake rampart shell NEVER interpenetrates terrain.
    if (s.moatMask > 0.0f && ring->moatDepth > 0.0f) {
        return baseY - s.moatMask * ring->moatDepth;
    }
    return baseY;
}

bool MapEarthwork_SampleWalkHeight(const MapEarthworkRing *ring, float x, float z,
                                   float baseY, float *outY)
{
    MapEarthworkSample s;
    if (!MapEarthwork_Query(ring, x, z, &s)) return false;
    if (s.gateMask >= 0.99f) return false;
    const float halfCrest = ring->crestWidth * 0.5f;
    const float innerToe = -(halfCrest + fmaxf(ring->innerSlopeWidth, 1.0f));
    if (s.signedDist < innerToe) return false;

    Vector2 a, b;
    EwEdgePoints(ring, s.edgeIndex, &a, &b);
    const float edgeLen = hypotf(b.x - a.x, b.y - a.y);
    float bProj = 0.0f, bH = 0.0f;
    EwBastionAt(ring, s.edgeIndex, s.edgeT, edgeLen, s.signedDist, &bProj, &bH);
    const float outerLimit = halfCrest + bProj * 0.68f + fmaxf(ring->outerSlopeWidth, 0.8f);
    if (s.signedDist > outerLimit) return false;
    const float lift = EwProfileElevation(ring, s.signedDist, s.arcMeters, s.gateMask, bH, bProj);
    if (lift <= 0.04f) return false;
    if (outY) *outY = baseY + lift;
    return true;
}

bool MapEarthwork_SampleMoat(const MapEarthworkRing *ring, float x, float z,
                             float baseY, float waterY,
                             float *outSurfaceY, float *outDepth)
{
    if (!ring || ring->moatWidth <= 0.2f || ring->moatDepth <= 0.05f) return false;
    MapEarthworkSample s;
    if (!MapEarthwork_Query(ring, x, z, &s) || s.moatMask <= 0.01f) return false;
    const float bedY = baseY - s.moatMask * ring->moatDepth;
    const float depth = waterY - bedY;
    if (depth <= 0.01f) return false;
    if (outSurfaceY) *outSurfaceY = waterY;
    if (outDepth) *outDepth = depth;
    return true;
}

bool MapEarthwork_IsFoliageExcluded(const MapEarthworkRing *ring, float x, float z, float margin)
{
    MapEarthworkSample s;
    if (!MapEarthwork_Query(ring, x, z, &s)) return false;
    const float halfCrest = ring->crestWidth * 0.5f;
    const float innerLim = -(halfCrest + ring->innerSlopeWidth + margin);
    const float outerLim = halfCrest + ring->outerSlopeWidth + ring->moatOffset +
                           ((ring->moatWidth > 0.2f) ? (ring->moatWidth + 0.8f) : 0.8f) + margin;
    return (s.signedDist >= innerLim && s.signedDist <= outerLim);
}

bool MapEarthwork_GetGateFrame(const MapEarthworkRing *ring, int gateIndex,
                               Vector2 *outCenter, Vector2 *outTangent, Vector2 *outOutward)
{
    const int edges = EwEdgeCount(ring);
    if (edges <= 0 || !ring->gates || gateIndex < 0 || gateIndex >= ring->gateCount) return false;
    const MapEarthworkGate *gate = &ring->gates[gateIndex];
    if (gate->edgeIndex < 0 || gate->edgeIndex >= edges) return false;
    Vector2 a, b;
    EwEdgePoints(ring, gate->edgeIndex, &a, &b);
    const float ex = b.x - a.x, ez = b.y - a.y;
    const float len = hypotf(ex, ez);
    if (len < 1e-4f) return false;
    const Vector2 tang = {ex / len, ez / len};
    const float outSign = MapEarthwork_ResolveOutwardSign(ring);
    const Vector2 outN = EwEdgeOutward(tang, outSign);
    const float t = Clamp(gate->tCenter, 0.0f, 1.0f);
    if (outCenter) *outCenter = (Vector2){a.x + ex * t, a.y + ez * t};
    if (outTangent) *outTangent = tang;
    if (outOutward) *outOutward = outN;
    return true;
}

float MapEarthwork_GateDeckY(const MapEarthworkRing *ring, float baseY)
{
    return baseY + fminf(ring->height + .05f, 4.75f) + .22f;
}

bool MapEarthwork_GetGateBridge(const MapEarthworkRing *ring, int gateIndex,
                                float baseY, MapBridge *outBridge)
{
    if (!ring || !outBridge || !ring->gates || gateIndex < 0 || gateIndex >= ring->gateCount) return false;
    const MapEarthworkGate *gate = &ring->gates[gateIndex];
    if (!gate->hasMoatBridge || ring->moatWidth <= 0.2f) return false;
    Vector2 c, tang, outN;
    if (!MapEarthwork_GetGateFrame(ring, gateIndex, &c, &tang, &outN)) return false;
    (void)tang;
    const float nearD = ring->crestWidth * 0.5f + ring->outerSlopeWidth + ring->moatOffset - 1.4f;
    const float farD = nearD + ring->moatWidth + 3.2f;
    const Vector3 start = {c.x + outN.x * nearD, baseY, c.y + outN.y * nearD};
    const Vector3 end = {c.x + outN.x * farD, baseY, c.y + outN.y * farD};
    const float width = (gate->bridgeWidth > 0.5f) ? gate->bridgeWidth : fmaxf(gate->clearWidth * 0.58f, 3.8f);
    const float rise = (gate->bridgeRise > 0.0f) ? gate->bridgeRise : 0.40f;
    *outBridge = MapBridge_Foot(start, end, width, rise);
    return true;
}

// ============================================================================
// Continuous Mitered Archaeological Rampart Geometry (VillageBake)
// ============================================================================

static void EwEmitOrientedQuad(Texture2D tex, Vector3 a, Vector2 uva,
                               Vector3 b, Vector2 uvb,
                               Vector3 c, Vector2 uvc,
                               Vector3 d, Vector2 uvd,
                               Vector3 desiredNormal, Color baseCol, Color tint)
{
    const Vector3 e1 = Vector3Subtract(b, a);
    const Vector3 e2 = Vector3Subtract(c, a);
    Vector3 n = Vector3CrossProduct(e1, e2);
    const float nl = Vector3Length(n);
    if (nl < 1e-6f) return;
    n = Vector3Scale(n, 1.0f / nl);
    const Color col = ColorTint(VillageKit_FaceTint(baseCol, Vector3Normalize(desiredNormal)), tint);
    if (Vector3DotProduct(n, desiredNormal) >= 0.0f) {
        VillageBake_EmitQuad(tex, false, a, uva, col, b, uvb, col, c, uvc, col, d, uvd, col);
    } else {
        VillageBake_EmitQuad(tex, false, a, uva, col, d, uvd, col, c, uvc, col, b, uvb, col);
    }
}

typedef struct {
    Vector2 pos;
    Vector2 outVec; // mitered at corners, unit outward normal inside spans
    float   arc;
    float   baseY;
} EwStation;

static MapEarthworkStyle EwResolveStyle(const MapEarthworkRing *ring)
{
    if (ring && ring->style) return *ring->style;
    return (MapEarthworkStyle){
        .stoneCol    = {178, 182, 170, 255},
        .ramCol      = {210, 204, 188, 255},
        .sherdCol    = {184, 148, 128, 255},
        .crestCol    = {206, 200, 182, 255},
        .turfOuter   = {138, 162, 108, 255},
        .turfInner   = {130, 156, 102, 255},
        .bastionCap  = {152, 160, 114, 255},
        .timberDark  = { 92,  68,  48, 255},
        .timberLight = {142, 112,  82, 255},
        .cheekEarth  = {202, 194, 178, 255},
        .bronzeTrim  = false,
    };
}

// Follow the crest miters and heights, including the sloped intervals at gates.
// All lengths are in metres. The bottom is embedded in the masonry beneath.
static void EwParapetBlock(Vector3 a, Vector3 b, Vector2 outward, Texture2D tex,
                            float thickness, float bottom, float height, Color col, Color tint)
{
    const float length = Vector3Length(Vector3Subtract(b, a));
    const Vector3 n = {outward.x, 0.0f, outward.y};
    const Vector3 axis = Vector3Normalize(Vector3Subtract(b, a));
    Vector3 p[4], top[4];
    for (int i = 0; i < 4; ++i) {
        const float offset = (i < 2 ? 0.5f : -0.5f) * thickness;
        Vector3 q = (i == 0 || i == 3) ? a : b;
        p[i] = (Vector3){q.x + offset*n.x, q.y + bottom, q.z + offset*n.z};
        top[i] = (Vector3){p[i].x, p[i].y + height, p[i].z};
    }
    const Vector3 normals[4] = {n, axis, Vector3Scale(n, -1), Vector3Scale(axis, -1)};
    for (int i = 0; i < 4; ++i) {
        int j = (i+1) % 4;
        float u = 0.5f * (i%2 ? thickness : length);
        EwEmitOrientedQuad(tex, p[i], (Vector2){0,0}, p[j], (Vector2){u,0},
            top[j], (Vector2){u,height*0.5f}, top[i], (Vector2){0,height*0.5f}, normals[i], col, tint);
    }
    EwEmitOrientedQuad(tex, top[0], (Vector2){0,0}, top[1], (Vector2){0.5f*length,0},
        top[2], (Vector2){0.5f*length,0.5f*thickness}, top[3], (Vector2){0,0.5f*thickness},
        (Vector3){0,1,0}, col, tint);
}

static void EwParapet(Vector3 a, Vector3 b, Vector2 outward, Texture2D wall, Texture2D stone,
                       const MapEarthworkStyle *style, Color tint)
{
    const float span = Vector3Length(Vector3Subtract(b, a));
    if (span < 0.4f) return;
    EwParapetBlock(a,b,outward,wall,0.68f,-0.12f,0.60f,style->ramCol,tint);
    EwParapetBlock(a,b,outward,stone,0.77f,0.46f,0.13f,style->stoneCol,tint);
    const int count = (int)Clamp(roundf(span / 2.45f), 1, 32);
    for (int i = 0; i < count; ++i) {
        Vector3 x = Vector3Lerp(a,b,(i + 0.17f) / count);
        Vector3 y = Vector3Lerp(a,b,(i + 0.83f) / count);
        EwParapetBlock(x,y,outward,wall,0.58f,0.57f,0.53f,style->ramCol,tint);
        x = Vector3Lerp(a,b,(i + 0.14f) / count);
        y = Vector3Lerp(a,b,(i + 0.86f) / count);
        EwParapetBlock(x,y,outward,stone,0.67f,1.08f,0.12f,style->crestCol,tint);
    }
}

static void EwEmitStationBand(const MapEarthworkRing *ring, EwStation s0, EwStation s1,
                              Vector2 edgeOutUnit, Color tint, bool shadowPass, bool cutStart, bool cutEnd)
{
    const float segLen = hypotf(s1.pos.x - s0.pos.x, s1.pos.y - s0.pos.y);
    if (segLen < 0.08f) return;

    const float halfCrest = ring->crestWidth * 0.5f;
    const float outerSlope = fmaxf(ring->outerSlopeWidth, 0.8f);
    const float innerSlope = fmaxf(ring->innerSlopeWidth, 1.0f);
    const float toeH = fmaxf(ring->footStoneHeight, 0.0f);

    const float h0 = fmaxf(0.4f, ring->height + EwUndulation(ring, s0.arc));
    const float h1 = fmaxf(0.4f, ring->height + EwUndulation(ring, s1.arc));
    const float yC0 = s0.baseY + h0;
    const float yC1 = s1.baseY + h1;
    const float yFoot0 = s0.baseY - 1.35f;
    const float yFoot1 = s1.baseY - 1.35f;

    const Texture2D ramTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_RAMMED_EARTH);
    const Texture2D stoneTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const Texture2D earthTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_EARTH);

    const MapEarthworkStyle st = EwResolveStyle(ring);
    const Texture2D facing = st.lateriteParapet && !shadowPass ? VillageKit_GetTexture(VK_TEX_LATERITE) : ramTex;
    const Color stoneCol = st.stoneCol;
    const Color ramCol = st.ramCol;
    const Color sherdCol = st.sherdCol;
    const Color crestCol = st.crestCol;
    const Color turfOuter = st.turfOuter;
    const Color turfInner = st.turfInner;

    const float outerToeD = halfCrest + outerSlope;
    const float innerToeD = -(halfCrest + innerSlope);
    const float sherdD0 = Lerp(outerToeD, halfCrest, 0.48f);
    const float sherdD1 = Lerp(outerToeD, halfCrest, 0.48f);
    const float sherdTopD0 = Lerp(outerToeD, halfCrest, 0.57f);
    const float sherdTopD1 = Lerp(outerToeD, halfCrest, 0.57f);
    const float lipOutD0 = Lerp(outerToeD, halfCrest, 0.84f);
    const float lipOutD1 = Lerp(outerToeD, halfCrest, 0.84f);
    const float stoneTopD0 = Lerp(outerToeD, halfCrest, toeH / fmaxf(h0, 1.2f));
    const float stoneTopD1 = Lerp(outerToeD, halfCrest, toeH / fmaxf(h1, 1.2f));
    const float innerMidD = -(halfCrest + innerSlope * 0.28f);

    #define PT(st, dist, yy) (Vector3){(st).pos.x + (st).outVec.x * (dist), (yy), (st).pos.y + (st).outVec.y * (dist)}

    const Vector3 oFoot0 = PT(s0, outerToeD, yFoot0),  oFoot1 = PT(s1, outerToeD, yFoot1);
    const Vector3 oStn0  = PT(s0, stoneTopD0, s0.baseY + toeH), oStn1 = PT(s1, stoneTopD1, s1.baseY + toeH);
    const Vector3 oShd0  = PT(s0, sherdD0, Lerp(s0.baseY, yC0, 0.48f)), oShd1 = PT(s1, sherdD1, Lerp(s1.baseY, yC1, 0.48f));
    const Vector3 oShdT0 = PT(s0, sherdTopD0, Lerp(s0.baseY, yC0, 0.57f)), oShdT1 = PT(s1, sherdTopD1, Lerp(s1.baseY, yC1, 0.57f));
    const Vector3 oLip0  = PT(s0, lipOutD0, Lerp(s0.baseY, yC0, 0.84f)), oLip1 = PT(s1, lipOutD1, Lerp(s1.baseY, yC1, 0.84f));
    const Vector3 oCrs0  = PT(s0, halfCrest, yC0), oCrs1 = PT(s1, halfCrest, yC1);
    const Vector3 iCrs0  = PT(s0, -halfCrest, yC0), iCrs1 = PT(s1, -halfCrest, yC1);
    const Vector3 iMid0  = PT(s0, innerMidD, Lerp(yC0, s0.baseY, 0.24f)), iMid1 = PT(s1, innerMidD, Lerp(yC1, s1.baseY, 0.24f));
    const Vector3 iFoot0 = PT(s0, innerToeD, s0.baseY - 0.14f), iFoot1 = PT(s1, innerToeD, s1.baseY - 0.14f);

    #undef PT

    // Close gate cuts with the exact profile of the adjacent station. This also
    // seals openings with a separate masonry portal and no timber watch deck.
    for (int end = 0; end < 2; ++end) {
        if (!(end ? cutEnd : cutStart)) continue;
        const Vector3 profile[] = {
            end ? iFoot1 : iFoot0, end ? iMid1 : iMid0, end ? iCrs1 : iCrs0,
            end ? oCrs1 : oCrs0, end ? oLip1 : oLip0, end ? oShdT1 : oShdT0,
            end ? oShd1 : oShd0, end ? oStn1 : oStn0, end ? oFoot1 : oFoot0,
        };
        const float bottom = (end ? s1.baseY : s0.baseY) - 1.55f;
        Vector3 normal = Vector3Scale((Vector3){s1.pos.x-s0.pos.x,0,s1.pos.y-s0.pos.y},
                                      (end ? 1.0f : -1.0f)/segLen);
        float u = 0;
        Vector3 a = profile[0];
        for (int j = 1; j < (int)(sizeof(profile)/sizeof(profile[0])); ++j) {
            if (j == 7 && toeH <= .08f) continue;
            Vector3 b = profile[j];
            float next = u + .24f*hypotf(b.x-a.x,b.z-a.z);
            EwEmitOrientedQuad(ramTex,(Vector3){a.x,bottom,a.z},(Vector2){u,0},
                               (Vector3){b.x,bottom,b.z},(Vector2){next,0},
                               b,(Vector2){next,(b.y-bottom)*.28f},a,(Vector2){u,(a.y-bottom)*.28f},
                               normal,st.cheekEarth,tint);
            a = b;
            u = next;
        }
    }

    const float u0 = s0.arc * 0.22f, u1 = s1.arc * 0.22f;
    const Vector3 nOuter = Vector3Normalize((Vector3){edgeOutUnit.x * h0, outerSlope, edgeOutUnit.y * h0});
    const Vector3 nInner = Vector3Normalize((Vector3){-edgeOutUnit.x * h0, innerSlope, -edgeOutUnit.y * h0});
    const Vector3 nUp = {0.0f, 1.0f, 0.0f};

    // 1. Basal weathered limestone toe revetment ("kè đá chân thành").
    if (toeH > 0.08f) {
        EwEmitOrientedQuad(stoneTex, oFoot0, (Vector2){u0 * 1.4f, 0.0f}, oFoot1, (Vector2){u1 * 1.4f, 0.0f},
                           oStn1, (Vector2){u1 * 1.4f, 0.8f}, oStn0, (Vector2){u0 * 1.4f, 0.8f},
                           nOuter, stoneCol, tint);
    }
    // 2. Lower steep battered rammed-earth scarp.
    const Vector3 lo0 = toeH > 0.08f ? oStn0 : oFoot0;
    const Vector3 lo1 = toeH > 0.08f ? oStn1 : oFoot1;
    EwEmitOrientedQuad(facing, lo0, (Vector2){u0, 0.0f}, lo1, (Vector2){u1, 0.0f},
                       oShd1, (Vector2){u1, 0.9f}, oShd0, (Vector2){u0, 0.9f},
                       nOuter, ramCol, tint);
    // 3. Exposed weathered pottery-sherd/tile stabilizing course ("lớp gốm vỡ/ngói vụn").
    EwEmitOrientedQuad(facing, oShd0, (Vector2){u0 * 1.3f, 0.25f}, oShd1, (Vector2){u1 * 1.3f, 0.25f},
                       oShdT1, (Vector2){u1 * 1.3f, 0.48f}, oShdT0, (Vector2){u0 * 1.3f, 0.48f},
                       nOuter, sherdCol, tint);
    // 4. Upper steep rammed-earth face.
    EwEmitOrientedQuad(facing, oShdT0, (Vector2){u0, 0.9f}, oShdT1, (Vector2){u1, 0.9f},
                       oLip1, (Vector2){u1, 1.8f}, oLip0, (Vector2){u0, 1.8f},
                       nOuter, ramCol, tint);
    // 5. Outer mossy grass shoulder bevel softening the rim.
    EwEmitOrientedQuad(facing, oLip0, (Vector2){u0, 0.0f}, oLip1, (Vector2){u1, 0.0f},
                       oCrs1, (Vector2){u1, 0.45f}, oCrs0, (Vector2){u0, 0.45f},
                       Vector3Normalize((Vector3){edgeOutUnit.x * 0.5f, 0.85f, edgeOutUnit.y * 0.5f}),
                       st.lateriteParapet ? ramCol : turfOuter, tint);
    if (st.lateriteParapet) {
        float inset = fminf(0.30f / (2.0f * halfCrest), 0.4f);
        EwParapet(Vector3Lerp(oCrs0, iCrs0, inset), Vector3Lerp(oCrs1, iCrs1, inset),
                   edgeOutUnit, facing, stoneTex, &st, tint);
    }
    // 6. Compacted earth crest road ("mặt thành rộng 5-12 m").
    EwEmitOrientedQuad(ramTex, iCrs0, (Vector2){u0, 0.0f}, iCrs1, (Vector2){u1, 0.0f},
                       oCrs1, (Vector2){u1, ring->crestWidth * 0.25f}, oCrs0, (Vector2){u0, ring->crestWidth * 0.25f},
                       nUp, crestCol, tint);
    // 7. Inner mossy shoulder + gentle graded walkable slope.
    EwEmitOrientedQuad(ramTex, iCrs0, (Vector2){u0, 0.0f}, iCrs1, (Vector2){u1, 0.0f},
                       iMid1, (Vector2){u1, 0.8f}, iMid0, (Vector2){u0, 0.8f},
                       nInner, turfInner, tint);
    EwEmitOrientedQuad(ramTex, iMid0, (Vector2){u0, 0.8f}, iMid1, (Vector2){u1, 0.8f},
                       iFoot1, (Vector2){u1, 2.4f}, iFoot0, (Vector2){0.0f + u0, 2.4f},
                       nInner, turfInner, tint);
    (void)earthTex;
}

static void EwEmitBastion(Vector2 center, Vector2 tang, Vector2 outN,
                          float baseY, float wallH, float moatDepth,
                          const MapEarthworkBastion *bas,
                          const MapEarthworkStyle *st,
                          float halfCrest, float outerSlope, Color tint, bool shadowPass)
{
    const Texture2D ramTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(st->lateriteParapet ? VK_TEX_LATERITE : VK_TEX_RAMMED_EARTH);
    const Texture2D stoneTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const Texture2D earthTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_EARTH);
    const Color ramCol = st->ramCol;
    const Color sideCol = ColorTint(st->ramCol, (Color){228, 228, 228, 255});
    const Color stoneCol = st->stoneCol;
    const Color capCol = st->bastionCap;
    const Color sherdCol = st->sherdCol;

    const float hw = fmaxf(bas->width * 0.5f, 2.5f);
    const float topW = hw * 0.72f;
    const float baseBack = halfCrest;
    const float baseFront = halfCrest + outerSlope + bas->projection;
    const float topFront = halfCrest + bas->projection * 0.68f;
    const float topY = baseY + wallH + bas->extraHeight;
    // Anchor footing past moat bed so projecting bastions NEVER float over water.
    const float footY = baseY - fmaxf(moatDepth + 1.2f, 1.4f);
    const float stoneTopY = baseY + 1.05f;

    Vector3 bL = {center.x - tang.x * hw + outN.x * baseBack, footY, center.y - tang.y * hw + outN.y * baseBack};
    Vector3 bR = {center.x + tang.x * hw + outN.x * baseBack, footY, center.y + tang.y * hw + outN.y * baseBack};
    Vector3 fL = {center.x - hw * tang.x + outN.x * baseFront, footY, center.y - hw * tang.y + outN.y * baseFront};
    Vector3 fR = {center.x + hw * tang.x + outN.x * baseFront, footY, center.y + hw * tang.y + outN.y * baseFront};

    Vector3 sBL = {bL.x, stoneTopY, bL.z}, sBR = {bR.x, stoneTopY, bR.z};
    Vector3 sFL = {fL.x, stoneTopY, fL.z}, sFR = {fR.x, stoneTopY, fR.z};

    Vector3 tbL = {center.x - topW * tang.x + outN.x * baseBack, topY, center.y - topW * tang.y + outN.y * baseBack};
    Vector3 tbR = {center.x + topW * tang.x + outN.x * baseBack, topY, center.y + topW * tang.y + outN.y * baseBack};
    Vector3 tfL = {center.x - topW * tang.x + outN.x * topFront, topY, center.y - topW * tang.y + outN.y * topFront};
    Vector3 tfR = {center.x + topW * tang.x + outN.x * topFront, topY, center.y + topW * tang.y + outN.y * topFront};

    const Vector3 nFront = {outN.x, 0.25f, outN.y};
    const Vector3 nLeft = {-tang.x, 0.25f, -tang.y};
    const Vector3 nRight = {tang.x, 0.25f, tang.y};
    const Vector3 nUp = {0.0f, 1.0f, 0.0f};
    const float uLen = hw * 0.55f;
    const float vStn = (stoneTopY - footY) * 0.35f;
    const float vH = (topY - stoneTopY) * 0.36f;

    // Grounded limestone pier skirt reaching moat bed.
    EwEmitOrientedQuad(stoneTex, fL, (Vector2){0, 0}, fR, (Vector2){uLen, 0}, sFR, (Vector2){uLen, vStn}, sFL, (Vector2){0, vStn}, nFront, stoneCol, tint);
    EwEmitOrientedQuad(stoneTex, bL, (Vector2){0, 0}, fL, (Vector2){uLen, 0}, sFL, (Vector2){uLen, vStn}, sBL, (Vector2){0, vStn}, nLeft, stoneCol, tint);
    EwEmitOrientedQuad(stoneTex, fR, (Vector2){0, 0}, bR, (Vector2){uLen, 0}, sBR, (Vector2){uLen, vStn}, sFR, (Vector2){0, vStn}, nRight, stoneCol, tint);

    // Upper battered rammed-earth bastion body with matching sherd course & mossy cap.
    const float shdT0 = 0.46f, shdT1 = 0.56f;
    Vector3 mFL0 = Vector3Lerp(sFL, tfL, shdT0), mFR0 = Vector3Lerp(sFR, tfR, shdT0);
    Vector3 mFL1 = Vector3Lerp(sFL, tfL, shdT1), mFR1 = Vector3Lerp(sFR, tfR, shdT1);
    EwEmitOrientedQuad(ramTex, sFL, (Vector2){0, 0}, sFR, (Vector2){uLen, 0}, mFR0, (Vector2){uLen, vH * shdT0}, mFL0, (Vector2){0, vH * shdT0}, nFront, ramCol, tint);
    EwEmitOrientedQuad(ramTex, mFL0, (Vector2){0, 0.25f}, mFR0, (Vector2){uLen, 0.25f}, mFR1, (Vector2){uLen, 0.48f}, mFL1, (Vector2){0, 0.48f}, nFront, sherdCol, tint);
    EwEmitOrientedQuad(ramTex, mFL1, (Vector2){0, vH * shdT1}, mFR1, (Vector2){uLen, vH * shdT1}, tfR, (Vector2){uLen, vH}, tfL, (Vector2){0, vH}, nFront, ramCol, tint);
    EwEmitOrientedQuad(ramTex, sBL, (Vector2){0, 0}, sFL, (Vector2){uLen, 0}, tfL, (Vector2){uLen, vH}, tbL, (Vector2){0, vH}, nLeft, sideCol, tint);
    EwEmitOrientedQuad(ramTex, sFR, (Vector2){0, 0}, sBR, (Vector2){uLen, 0}, tbR, (Vector2){uLen, vH}, tfR, (Vector2){0, vH}, nRight, sideCol, tint);
    EwEmitOrientedQuad(ramTex, tbL, (Vector2){0, 0}, tfL, (Vector2){0, uLen * 0.7f}, tfR, (Vector2){uLen, uLen * 0.7f}, tbR, (Vector2){uLen, 0}, nUp, capCol, tint);
    if (st->lateriteParapet) EwParapet(tfL,tfR,outN,ramTex,stoneTex,st,tint);
    (void)earthTex;
}

void MapEarthwork_DrawRampart(const MapEarthworkRing *ring, float baseY,
                              MapEarthworkBaseHeightFn baseFn, void *ctx, Color tint)
{
    const int edges = EwEdgeCount(ring);
    if (edges <= 0) return;
    const bool shadowPass = VillageBake_IsShadow();
    const float outSign = MapEarthwork_ResolveOutwardSign(ring);

    float arc = 0.0f;
    for (int i = 0; i < edges; ++i) {
        Vector2 a, b;
        EwEdgePoints(ring, i, &a, &b);
        const float edgeLen = hypotf(b.x - a.x, b.y - a.y);
        if (edgeLen < 0.5f) continue;
        const Vector2 tang = {(b.x - a.x) / edgeLen, (b.y - a.y) / edgeLen};
        const Vector2 outUnit = EwEdgeOutward(tang, outSign);
        const Vector2 miterA = EwVertexMiterOut(ring, i, outSign);
        const Vector2 miterB = EwVertexMiterOut(ring, (i + 1) % ring->pointCount, outSign);

        // Collect sorted solid [d0, d1] intervals along this edge, split cleanly at exact gate edges.
        float cuts[18];
        int cutCount = 0;
        cuts[cutCount++] = 0.0f;
        cuts[cutCount++] = edgeLen;
        if (ring->gates && ring->gateCount > 0) {
            for (int g = 0; g < ring->gateCount; ++g) {
                const MapEarthworkGate *gate = &ring->gates[g];
                if (gate->edgeIndex != i) continue;
                const float gc = Clamp(gate->tCenter, 0.0f, 1.0f) * edgeLen;
                const float hw = fmaxf(gate->clearWidth * 0.5f, 1.0f);
                if (cutCount + 2 < 18) {
                    cuts[cutCount++] = Clamp(gc - hw, 0.0f, edgeLen);
                    cuts[cutCount++] = Clamp(gc + hw, 0.0f, edgeLen);
                }
            }
        }
        // Sort cuts ascending.
        for (int p = 0; p < cutCount - 1; ++p) {
            for (int q = p + 1; q < cutCount; ++q) {
                if (cuts[q] < cuts[p]) { const float tmp = cuts[p]; cuts[p] = cuts[q]; cuts[q] = tmp; }
            }
        }

        for (int cIdx = 0; cIdx < cutCount - 1; ++cIdx) {
            const float intA = cuts[cIdx], intB = cuts[cIdx + 1];
            if (intB - intA < 0.25f) continue;
            if (EwGateMaskOnEdge(ring, i, 0.5f * (intA + intB), edgeLen) > 0.5f) continue;

            const int steps = (int)Clamp(ceilf((intB - intA) / 8.0f), 1.0f, 32.0f);
            for (int s = 0; s < steps; ++s) {
                const float d0 = Lerp(intA, intB, (float)s / (float)steps);
                const float d1 = Lerp(intA, intB, (float)(s + 1) / (float)steps);
                const float t0 = d0 / edgeLen, t1 = d1 / edgeLen;
                // Exact corner miter at endpoints (t == 0 or t == 1); pure outward normal strictly inside.
                const Vector2 ov0 = (t0 < 1e-4f) ? miterA : ((t0 > 1.0f - 1e-4f) ? miterB : outUnit);
                const Vector2 ov1 = (t1 < 1e-4f) ? miterA : ((t1 > 1.0f - 1e-4f) ? miterB : outUnit);
                const Vector2 p0 = {a.x + tang.x * d0, a.y + tang.y * d0};
                const Vector2 p1 = {a.x + tang.x * d1, a.y + tang.y * d1};
                const EwStation st0 = {p0, ov0, arc + d0, baseFn ? baseFn(p0.x, p0.y, ctx) : baseY};
                const EwStation st1 = {p1, ov1, arc + d1, baseFn ? baseFn(p1.x, p1.y, ctx) : baseY};
                EwEmitStationBand(ring, st0, st1, outUnit, tint, shadowPass,
                                  s == 0 && intA > 0, s == steps-1 && intB < edgeLen);
            }
        }

        // Bastions protruding outward with grounded limestone moat piers.
        const MapEarthworkStyle st = EwResolveStyle(ring);
        for (int bi = 0; bi < ring->bastionCount; ++bi) {
            const MapEarthworkBastion *bas = &ring->bastions[bi];
            if (bas->edgeIndex != i) continue;
            const float t = Clamp(bas->tCenter, 0.0f, 1.0f);
            const Vector2 c = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            const float by = baseFn ? baseFn(c.x, c.y, ctx) : baseY;
            EwEmitBastion(c, tang, outUnit, by, ring->height, ring->moatDepth, bas, &st,
                          ring->crestWidth * 0.5f, fmaxf(ring->outerSlopeWidth, 0.8f), tint, shadowPass);
        }
        arc += edgeLen;
    }
}

void MapEarthwork_DrawGates(const MapEarthworkRing *ring, float baseY,
                            MapEarthworkBaseHeightFn baseFn, void *ctx, Color tint)
{
    if (!ring || !ring->gates || ring->gateCount <= 0) return;
    const bool shadowPass = VillageBake_IsShadow();
    const Texture2D plankTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_PLANK);
    const Texture2D stoneTex = shadowPass ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const MapEarthworkStyle st = EwResolveStyle(ring);
    const Color timberDark = ColorTint(st.timberDark, tint);
    const Color timberLight = ColorTint(st.timberLight, tint);
    const Color bronzeCol = ColorTint((Color){142, 134, 96, 255}, tint);
    const Color stoneCol = st.stoneCol;

    const float halfCrest = ring->crestWidth * 0.5f;
    const float outerSpan = halfCrest + fmaxf(ring->outerSlopeWidth, 0.8f);
    const float innerSpan = halfCrest + fmaxf(ring->innerSlopeWidth, 1.0f);

    for (int g = 0; g < ring->gateCount; ++g) {
        const MapEarthworkGate *gate = &ring->gates[g];
        Vector2 c, tang, outN;
        if (!MapEarthwork_GetGateFrame(ring, g, &c, &tang, &outN)) continue;
        const float gy = baseFn ? baseFn(c.x, c.y, ctx) : baseY;
        const float halfW = fmaxf(gate->clearWidth * 0.5f, 2.0f);
        const float cribH = ring->height;

        if (gate->hasTimberPortal) {
            for (int side = -1; side <= 1; side += 2) {
                const float sx = c.x + tang.x * ((float)side * halfW);
                const float sz = c.y + tang.y * ((float)side * halfW);
                const Vector3 faceN = {-tang.x * (float)side, 0.0f, -tang.y * (float)side};
                // Offset the curb from the closed section to avoid coplanar surfaces.
                const Vector3 iBot = {sx - outN.x * innerSpan + .02f*faceN.x, gy, sz - outN.y * innerSpan + .02f*faceN.z};
                const Vector3 oBot = {sx + outN.x * outerSpan + .02f*faceN.x, gy, sz + outN.y * outerSpan + .02f*faceN.z};

                // Timber retaining posts pinning the cut earthen cheek.
                for (int p = -1; p <= 1; ++p) {
                    const float off = (float)p * (halfCrest * 0.9f);
                    const Vector3 pb = {sx + outN.x * off, gy - 0.25f, sz + outN.y * off};
                    const Vector3 pt = {pb.x, gy + cribH + 0.30f, pb.z};
                    VillageBake_EmitCylinderEx(pb, pt, 0.21f, 0.18f, 8, timberDark);
                    if (st.bronzeTrim) {
                        // Cast-bronze binding collars & finial caps on gate retaining posts
                        VillageBake_EmitCylinderEx((Vector3){pb.x, gy + 1.05f, pb.z},
                                                   (Vector3){pb.x, gy + 1.24f, pb.z},
                                                   0.23f, 0.23f, 8, bronzeCol);
                        VillageBake_EmitCylinderEx((Vector3){pb.x, gy + cribH - 0.18f, pb.z},
                                                   (Vector3){pb.x, gy + cribH + 0.04f, pb.z},
                                                   0.22f, 0.22f, 8, bronzeCol);
                    }
                }
                // Stone curb sill along the gate passage floor edge.
                const Vector3 s0 = {iBot.x, gy - 0.15f, iBot.z};
                const Vector3 s1 = {oBot.x, gy - 0.15f, oBot.z};
                const Vector3 s2 = {oBot.x, gy + 0.62f, oBot.z};
                const Vector3 s3 = {iBot.x, gy + 0.62f, iBot.z};
                EwEmitOrientedQuad(stoneTex, s0, (Vector2){0, 0}, s1, (Vector2){3.6f, 0},
                                   s2, (Vector2){3.6f, 0.5f}, s3, (Vector2){0, 0.5f},
                                   faceN, stoneCol, tint);
                const float lx = sx + outN.x * (outerSpan - 0.5f) - tang.x * ((float)side * 0.7f);
                const float lz = sz + outN.y * (outerSpan - 0.5f) - tang.y * ((float)side * 0.7f);
                VillageKit_DrawStoneLantern((Vector3){lx, gy, lz});
            }
            // Low overhead timber watch-beam spanning the gateway opening.
            const float beamY = MapEarthwork_GateDeckY(ring, gy) - .22f;
            const Vector3 lA = {c.x - tang.x * (halfW + 0.5f), beamY, c.y - tang.y * (halfW + 0.5f)};
            const Vector3 lB = {c.x + tang.x * (halfW + 0.5f), beamY, c.y + tang.y * (halfW + 0.5f)};
            VillageBake_EmitCylinderEx(lA, lB, 0.22f, 0.22f, 8, timberDark);
            if (st.bronzeTrim) {
                // Cast-bronze midpoint clamp & end brackets along the overhead watch-beam
                const Vector3 m0 = {c.x - tang.x * 0.45f, beamY, c.y - tang.y * 0.45f};
                const Vector3 m1 = {c.x + tang.x * 0.45f, beamY, c.y + tang.y * 0.45f};
                VillageBake_EmitCylinderEx(m0, m1, 0.25f, 0.25f, 8, bronzeCol);
                for (int side = -1; side <= 1; side += 2) {
                    const float bx = c.x + tang.x * ((float)side * (halfW - 0.25f));
                    const float bz = c.y + tang.y * ((float)side * (halfW - 0.25f));
                    VillageBake_EmitCylinderEx((Vector3){bx - tang.x * 0.22f, beamY, bz - tang.y * 0.22f},
                                               (Vector3){bx + tang.x * 0.22f, beamY, bz + tang.y * 0.22f},
                                               0.245f, 0.245f, 8, bronzeCol);
                }
            }
            const Vector3 deck0 = {c.x - tang.x * (halfW + 0.35f) - outN.x * 1.45f, beamY + 0.22f,
                                   c.y - tang.y * (halfW + 0.35f) - outN.y * 1.45f};
            const Vector3 deck1 = {c.x + tang.x * (halfW + 0.35f) - outN.x * 1.45f, beamY + 0.22f,
                                   c.y + tang.y * (halfW + 0.35f) - outN.y * 1.45f};
            const Vector3 deck2 = {c.x + tang.x * (halfW + 0.35f) + outN.x * 1.45f, beamY + 0.22f,
                                   c.y + tang.y * (halfW + 0.35f) + outN.y * 1.45f};
            const Vector3 deck3 = {c.x - tang.x * (halfW + 0.35f) + outN.x * 1.45f, beamY + 0.22f,
                                   c.y - tang.y * (halfW + 0.35f) + outN.y * 1.45f};
            EwEmitOrientedQuad(plankTex, deck0, (Vector2){0, 0}, deck1, (Vector2){3.0f, 0},
                               deck2, (Vector2){3.0f, 1.0f}, deck3, (Vector2){0, 1.0f},
                               (Vector3){0, 1, 0}, (Color){206, 198, 182, 255}, tint);
            // The walk deck is seen from below when crossing the gate.
            EwEmitOrientedQuad(plankTex,deck3,(Vector2){0,1},deck2,(Vector2){3,1},
                               deck1,(Vector2){3,0},deck0,(Vector2){0,0},
                               (Vector3){0,-1,0},st.timberDark,tint);
            for (int side = -1; side <= 1; side += 2) {
                float dx = side*1.3f*outN.x, dz = side*1.3f*outN.y;
                VillageBake_EmitCylinderEx((Vector3){lA.x+dx,beamY+.08f,lA.z+dz},
                                           (Vector3){lB.x+dx,beamY+.08f,lB.z+dz},
                                           .15f,.15f,8,timberDark);
            }
            for (int r = 0; r <= 4; ++r) {
                const float u = Lerp(-halfW, halfW, (float)r / 4.0f);
                const float rx = c.x + tang.x * u, rz = c.y + tang.y * u;
                for (int side = -1; side <= 1; side += 2) {
                    const float px = rx + outN.x * ((float)side * 1.30f);
                    const float pz = rz + outN.y * ((float)side * 1.30f);
                    VillageBake_EmitCylinderEx((Vector3){px, beamY + 0.22f, pz},
                                               (Vector3){px, beamY + 1.08f, pz},
                                               0.065f, 0.055f, 6, timberDark);
                }
            }
            for (int side = -1; side <= 1; side += 2) {
                const Vector3 r0 = {c.x - tang.x * halfW + outN.x * ((float)side * 1.30f), beamY + 1.02f,
                                    c.y - tang.y * halfW + outN.y * ((float)side * 1.30f)};
                const Vector3 r1 = {c.x + tang.x * halfW + outN.x * ((float)side * 1.30f), beamY + 1.02f,
                                    c.y + tang.y * halfW + outN.y * ((float)side * 1.30f)};
                VillageBake_EmitCylinderEx(r0, r1, 0.06f, 0.06f, 6, timberLight);
            }
        }

        // Grounded timber moat bridge with stone bank abutments.
        MapBridge bridge;
        if (MapEarthwork_GetGateBridge(ring, g, gy, &bridge)) {
            if (st.lateriteParapet)
                VillageKit_DrawTimberDeck(&bridge, true, true, gy - ring->moatDepth - 0.5f);
            else VillageKit_DrawBridgeDeck(&bridge, tint);
            // Stone abutment slabs pinning both ends into the dry embankment.
            for (int end = 0; end < 2; ++end) {
                const Vector3 ap = end == 0 ? bridge.start : bridge.end;
                const float hw = bridge.width * 0.54f;
                const float dir = end == 0 ? -1.0f : 1.0f;
                // Close the bank-facing side too. The terrain grid can fall below
                // the nominal deck even when the analytic moat mask is dry here.
                Vector3 top[4], bottom[4];
                for (int j = 0; j < 4; ++j) {
                    float along = dir * (j < 2 ? 0.0f : 1.05f);
                    float across = (j == 0 || j == 3) ? -hw : hw;
                    top[j] = (Vector3){ap.x + tang.x*across + outN.x*along, gy + .025f,
                                       ap.z + tang.y*across + outN.y*along};
                    bottom[j] = (Vector3){top[j].x, gy - 1.5f, top[j].z};
                }
                EwEmitOrientedQuad(stoneTex, top[0], (Vector2){0,0}, top[1], (Vector2){2,0},
                                   top[2], (Vector2){2,.4f}, top[3], (Vector2){0,.4f},
                                   (Vector3){0,1,0}, stoneCol, tint);
                const Vector3 normals[] = {{-dir*outN.x,0,-dir*outN.y}, {tang.x,0,tang.y},
                                           {dir*outN.x,0,dir*outN.y}, {-tang.x,0,-tang.y}};
                for (int j = 0; j < 4; ++j) {
                    int k = (j+1)%4;
                    float u = (j%2 == 0) ? 2.0f : .4f;
                    EwEmitOrientedQuad(stoneTex, bottom[j], (Vector2){0,0}, bottom[k], (Vector2){u,0},
                                       top[k], (Vector2){u,.6f}, top[j], (Vector2){0,.6f},
                                       normals[j], stoneCol, tint);
                }
            }
            if (st.lateriteParapet) continue;
            const float drop = fmaxf(ring->moatDepth + 1.4f, 2.5f);
            for (int k = 1; k <= 3; k += 2) {
                const float t = (float)k / 4.0f;
                const float mx = Lerp(bridge.start.x, bridge.end.x, t);
                const float mz = Lerp(bridge.start.z, bridge.end.z, t);
                const float my = MapBridge_Height(&bridge, k * 2);
                for (int side = -1; side <= 1; side += 2) {
                    const float px = mx + tang.x * ((float)side * (bridge.width * 0.42f));
                    const float pz = mz + tang.y * ((float)side * (bridge.width * 0.42f));
                    VillageBake_EmitCylinderEx((Vector3){px, gy - drop, pz},
                                               (Vector3){px, my + 0.05f, pz},
                                               0.14f, 0.12f, 8, timberDark);
                }
            }
            for (int side = -1; side <= 1; side += 2) {
                const float sx = tang.x * ((float)side * (bridge.width * 0.48f));
                const float sz = tang.y * ((float)side * (bridge.width * 0.48f));
                for (int k = 0; k < MAP_BRIDGE_SPANS; ++k) {
                    const float t0 = (float)k / MAP_BRIDGE_SPANS;
                    const float t1 = (float)(k + 1) / MAP_BRIDGE_SPANS;
                    const float y0 = MapBridge_Height(&bridge, k) + 0.85f;
                    const float y1 = MapBridge_Height(&bridge, k + 1) + 0.85f;
                    const Vector3 p0 = {Lerp(bridge.start.x, bridge.end.x, t0) + sx, y0,
                                        Lerp(bridge.start.z, bridge.end.z, t0) + sz};
                    const Vector3 p1 = {Lerp(bridge.start.x, bridge.end.x, t1) + sx, y1,
                                        Lerp(bridge.start.z, bridge.end.z, t1) + sz};
                    VillageBake_EmitCylinderEx(p0, p1, 0.05f, 0.05f, 6, timberLight);
                    VillageBake_EmitCylinderEx((Vector3){p0.x, y0 - 0.85f, p0.z}, p0, 0.06f, 0.05f, 6, timberDark);
                    if (k == MAP_BRIDGE_SPANS - 1)
                        VillageBake_EmitCylinderEx((Vector3){p1.x, y1 - 0.85f, p1.z}, p1, 0.06f, 0.05f, 6, timberDark);
                }
            }
        }
    }
}

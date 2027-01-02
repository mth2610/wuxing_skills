#include "core/liquid/liquid_droplets.h"
#include "core/resource_manager.h"
#include "core/scene_targets.h"
#include "core/map_manager.h"
#include "core/gfx_quality.h"
#include "core/vfx_render.h"
#include "core/time_fx.h"
#include "environment/environment_system.h"
#include "environment/wind/wind_system.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif
#define LD_TAU (6.28318530717958647692f)

typedef struct {
    Vector3 pos;
    Vector3 vel;
    float radius;
    float alpha;
    float age;
    float lifetime;
    float gravity;
    float drag;
    float bounce;
    float windInfluence;
    float floorHint;
    unsigned char style;
    bool rippleOnWater;
} LiquidDroplet;

/* Compact contiguous active array [0 .. s_dropletActiveCount - 1] with O(1) swap-remove. */
static LiquidDroplet s_droplets[LIQUID_DROPLETS_MAX];
static int s_dropletActiveCount = 0;
static uint32_t s_dropletRng = 0x51A7BEEFu;
static float s_dropletRippleCooldown = 0.0f;

static Shader s_ldShader = {0};
static bool s_ldShaderReady = false;
static Texture2D s_ldSprayAtlas = {0};
static int s_ldLocSunColor = -1;
static int s_ldLocSkyAmbient = -1;
static int s_ldLocNightFactor = -1;
static int s_ldLocInvRes = -1;
static int s_ldLocHasSnap = -1;
static int s_ldLocSunScreenDir = -1;
static int s_ldLocSunBacklit = -1;
static int s_ldLocMistAtlas = -1;

static inline float LdRand01(void)
{
    uint32_t x = s_dropletRng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_dropletRng = x;
    return (float)(x & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

static inline float LdClamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float LdSmoothstep(float a, float b, float x)
{
    float t = LdClamp01((x - a) / fmaxf(b - a, 1e-6f));
    return t * t * (3.0f - 2.0f * t);
}

static inline unsigned char LdByte(float v)
{
    v = LdClamp01(v);
    return (unsigned char)(v * 255.0f + 0.5f);
}

static inline float LdAtlasRand01(uint32_t *state)
{
    uint32_t t = (*state += 0x6D2B79F5u);
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return (float)(t ^ (t >> 14)) * (1.0f / 4294967296.0f);
}

/* Procedural 512x512 4x4 (16-frame) coherently expanding micro-spray atlas (ported from
 * Thuy-Anh.html sprayAtlas()). Resetting the RNG per frame makes the 380 micro-droplets
 * expand outward coherently from frame 0..15 with zero cotton-ball haze artifacts. */
static void LdEnsureSprayAtlas(void)
{
    if (s_ldSprayAtlas.id != 0)
        return;

    const int W = 512;
    const int H = 512;
    const int CELL = 128;
    float *alphaBuf = (float *)calloc((size_t)(W * H), sizeof(float));
    unsigned char *rgba = (unsigned char *)calloc((size_t)(W * H * 4), sizeof(unsigned char));
    if (!alphaBuf || !rgba)
    {
        free(alphaBuf);
        free(rgba);
        return;
    }

    for (int f = 0; f < 16; f++)
    {
        float t = (float)f / 16.0f;
        int cellX0 = (f % 4) * CELL;
        int cellY0 = (f / 4) * CELL;
        int cellX1 = cellX0 + CELL - 1;
        int cellY1 = cellY0 + CELL - 1;
        float cx = (float)cellX0 + 64.0f;
        float cy = (float)cellY0 + 64.0f;

        /* Deterministic reset per frame so dots expand smoothly frame-to-frame */
        uint32_t rng = 918u;
        for (int i = 0; i < 380; i++)
        {
            float a = LdAtlasRand01(&rng) * LD_TAU;
            float rad = sqrtf(LdAtlasRand01(&rng)) * (29.0f + 23.0f * t);
            float px = cx + cosf(a) * rad;
            float py = cy + sinf(a) * rad;
            bool softHalo = (i > 345);
            float dotR = softHalo ? (5.5f + LdAtlasRand01(&rng) * 5.0f)
                                  : (0.60f + LdAtlasRand01(&rng) * 1.15f);
            float dotA = (softHalo ? 0.042f : 0.44f) * (1.0f - t * 0.45f) * LdAtlasRand01(&rng);
            float feather = softHalo ? (dotR * 0.85f) : 0.80f;
            float outerR = dotR + 0.65f;

            int minX = (int)floorf(px - outerR);
            int maxX = (int)ceilf(px + outerR);
            int minY = (int)floorf(py - outerR);
            int maxY = (int)ceilf(py + outerR);
            if (minX < cellX0 + 1) minX = cellX0 + 1;
            if (maxX > cellX1 - 1) maxX = cellX1 - 1;
            if (minY < cellY0 + 1) minY = cellY0 + 1;
            if (maxY > cellY1 - 1) maxY = cellY1 - 1;

            for (int y = minY; y <= maxY; y++)
            {
                float dy = ((float)y + 0.5f) - py;
                float dy2 = dy * dy;
                int rowOff = y * W;
                for (int x = minX; x <= maxX; x++)
                {
                    float dx = ((float)x + 0.5f) - px;
                    float d = sqrtf(dx * dx + dy2);
                    if (d >= outerR) continue;
                    float cov = 1.0f - LdSmoothstep(fmaxf(0.0f, dotR - feather), outerR, d);
                    float src = dotA * cov;
                    float dst = alphaBuf[rowOff + x];
                    alphaBuf[rowOff + x] = dst + src * (1.0f - dst);
                }
            }
        }
    }

    for (int i = 0; i < W * H; i++)
    {
        rgba[i * 4 + 0] = 255;
        rgba[i * 4 + 1] = 255;
        rgba[i * 4 + 2] = 255;
        rgba[i * 4 + 3] = LdByte(alphaBuf[i]);
    }
    free(alphaBuf);

    Image img = {
        .data = rgba,
        .width = W,
        .height = H,
        .mipmaps = 1,
        .format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
    };
    s_ldSprayAtlas = LoadTextureFromImage(img);
    if (s_ldSprayAtlas.id != 0)
    {
        SetTextureFilter(s_ldSprayAtlas, TEXTURE_FILTER_BILINEAR);
        SetTextureWrap(s_ldSprayAtlas, TEXTURE_WRAP_CLAMP);
    }
    free(rgba); /* Same allocator as calloc above. */
}

static inline Vector3 LdSafeNorm(Vector3 v, Vector3 fallback)
{
    float l2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (l2 > 1e-10f)
    {
        float inv = 1.0f / sqrtf(l2);
        return (Vector3){v.x * inv, v.y * inv, v.z * inv};
    }
    return fallback;
}

static inline float LdLodScale(void)
{
    GfxQuality q = GfxQuality_Get();
    if (q <= GFX_LOW) return 0.48f;
    if (q == GFX_MED) return 0.78f;
    return 1.0f;
}

static void LiquidDroplets_EnsureShader(void)
{
    if (s_ldShaderReady && s_ldShader.id != 0)
        return;
    s_ldShader = ResourceManager_LoadShader("core/liquid/shaders/liquid_droplets.vs",
                                            "core/liquid/shaders/liquid_droplets.fs");
    if (s_ldShader.id != 0 && s_ldShader.id != rlGetShaderIdDefault())
    {
        s_ldLocSunColor = GetShaderLocation(s_ldShader, "u_sunColor");
        s_ldLocSkyAmbient = GetShaderLocation(s_ldShader, "u_skyAmbient");
        s_ldLocNightFactor = GetShaderLocation(s_ldShader, "u_nightFactor");
        s_ldLocInvRes = GetShaderLocation(s_ldShader, "u_invRes");
        s_ldLocHasSnap = GetShaderLocation(s_ldShader, "u_hasSceneSnap");
        s_ldLocSunScreenDir = GetShaderLocation(s_ldShader, "u_sunScreenDir");
        s_ldLocSunBacklit = GetShaderLocation(s_ldShader, "u_sunBacklit");
        s_ldLocMistAtlas = GetShaderLocation(s_ldShader, "u_mistAtlas");
        s_ldShaderReady = true;
    }
    LdEnsureSprayAtlas();
}

void LiquidDroplets_Init(void)
{
    memset(s_droplets, 0, sizeof(s_droplets));
    s_dropletActiveCount = 0;
    s_dropletRippleCooldown = 0.0f;
    LiquidDroplets_EnsureShader();
}

void LiquidDroplets_Unload(void)
{
    if (s_ldSprayAtlas.id != 0)
    {
        UnloadTexture(s_ldSprayAtlas);
        s_ldSprayAtlas = (Texture2D){0};
    }
    memset(s_droplets, 0, sizeof(s_droplets));
    s_dropletActiveCount = 0;
    s_ldShader = (Shader){0};
    s_ldShaderReady = false;
}

void LiquidDroplets_Clear(void)
{
    s_dropletRippleCooldown = 0.0f;
    s_dropletActiveCount = 0;
}

bool LiquidDroplets_HasActive(void)
{
    return s_dropletActiveCount > 0;
}

int LiquidDroplets_GetActiveCount(void)
{
    return s_dropletActiveCount;
}

static void LdBuildOrientedBasis(Vector3 direction, Vector3 planeNormal, float rollRad,
                                 Vector3 *outFwd, Vector3 *outRight, Vector3 *outNormal)
{
    Vector3 n = LdSafeNorm(planeNormal, (Vector3){0.0f, 1.0f, 0.0f});
    Vector3 f = LdSafeNorm(direction, (Vector3){1.0f, 0.0f, 0.0f});
    /* Orthonormalize f against n so arbitrary direction/normal pairs never degenerate. */
    Vector3 fProj = Vector3Subtract(f, Vector3Scale(n, Vector3DotProduct(f, n)));
    if (Vector3LengthSqr(fProj) < 1e-5f)
    {
        Vector3 alt = (fabsf(n.y) < 0.90f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
        fProj = Vector3Subtract(alt, Vector3Scale(n, Vector3DotProduct(alt, n)));
    }
    f = LdSafeNorm(fProj, (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 r = LdSafeNorm(Vector3CrossProduct(n, f), (Vector3){0.0f, 0.0f, 1.0f});
    if (fabsf(rollRad) > 1e-4f)
    {
        float cr = cosf(rollRad);
        float sr = sinf(rollRad);
        Vector3 rNew = Vector3Add(Vector3Scale(r, cr), Vector3Scale(n, sr));
        Vector3 nNew = Vector3Subtract(Vector3Scale(n, cr), Vector3Scale(r, sr));
        r = LdSafeNorm(rNew, r);
        n = LdSafeNorm(nNew, n);
    }
    *outFwd = f;
    *outRight = r;
    *outNormal = n;
}

static float LdBatchFloor(Vector3 p)
{
    float floorY = MapManager_GetGroundHeightAt(p.x, p.z);
    float waterY = floorY, depth = 0.0f;
    if (MapManager_GetWaterInfoAt(p.x, p.z, &waterY, &depth) && depth > 0.01f && waterY > floorY)
        return waterY;
    return isfinite(floorY) ? floorY : p.y;
}

static void LdSpawn(Vector3 pos, Vector3 vel, float radius,
                    float alpha, float delaySec, float lifetime,
                    float gravity, float drag, float bounce,
                    float windInfluence, LiquidDropletStyle style,
                    bool rippleOnWater, float floorHint)
{
    if (!(lifetime > 0.01f && alpha > 0.005f && radius > 0.0004f) ||
        !isfinite(lifetime) || !isfinite(radius) || !isfinite(delaySec) ||
        !isfinite(pos.x) || !isfinite(pos.y) || !isfinite(pos.z) ||
        !isfinite(vel.x) || !isfinite(vel.y) || !isfinite(vel.z) ||
        !isfinite(gravity) || !isfinite(windInfluence))
        return;

    int slot;
    if (s_dropletActiveCount < LIQUID_DROPLETS_MAX)
    {
        slot = s_dropletActiveCount++;
    }
    else
    {
        /* Evict a uniformly selected droplet when saturated (O(1)). */
        slot = (int)(LdRand01() * (float)LIQUID_DROPLETS_MAX);
    }

    LiquidDroplet *d = &s_droplets[slot];
    d->pos = pos;
    d->vel = vel;
    d->radius = radius;
    d->alpha = LdClamp01(alpha);
    d->age = -fmaxf(0.0f, delaySec);
    d->lifetime = lifetime;
    d->gravity = gravity;
    d->drag = fmaxf(0.0f, drag);
    d->bounce = fmaxf(0.0f, fminf(0.65f, bounce));
    d->windInfluence = LdClamp01(windInfluence);
    d->floorHint = floorHint;
    d->style = (unsigned char)style;
    d->rippleOnWater = rippleOnWater;
}

void LiquidDroplets_SpawnDelayedEx(Vector3 pos, Vector3 vel, float radius,
                                   float alpha, float delaySec, float lifetime,
                                   float gravity, float drag, float bounce,
                                   float windInfluence, LiquidDropletStyle style,
                                   bool rippleOnWater)
{
    /* A standalone drop has no terrain cache. Sample on its first descent. */
    LdSpawn(pos, vel, radius, alpha, delaySec, lifetime, gravity, drag, bounce,
            windInfluence, style, rippleOnWater, INFINITY);
}

void LiquidDroplets_SpawnSingleEx(Vector3 pos, Vector3 vel, float radius,
                                  float alpha, float lifetime, float gravity,
                                  float drag, float bounce, float windInfluence,
                                  LiquidDropletStyle style, bool rippleOnWater)
{
    LiquidDroplets_SpawnDelayedEx(pos, vel, radius, alpha, 0.0f, lifetime, gravity,
                                  drag, bounce, windInfluence, style, rippleOnWater);
}

void LiquidDroplets_SpawnSingle(Vector3 pos, Vector3 vel, float radius,
                                float alpha, float lifetime, float gravity,
                                float drag, LiquidDropletStyle style,
                                bool rippleOnWater)
{
    LiquidDroplets_SpawnSingleEx(pos, vel, radius, alpha, lifetime, gravity, drag,
                                 0.0f, 0.35f, style, rippleOnWater);
}

void LiquidDroplets_SpawnOriented(const LiquidDropletEmitParams *params)
{
    if (!params || params->count <= 0)
        return;

    int scaledCount = (int)roundf((float)params->count * LdLodScale());
    if (scaledCount < 1) scaledCount = 1;
    if (scaledCount > 1200) scaledCount = 1200;

    /* Cache reference floor height once per batch to avoid per-droplet height queries while airborne. */
    float batchFloor = LdBatchFloor(params->origin);

    Vector3 fwd, right, normal;
    LdBuildOrientedBasis(params->direction, params->planeNormal, params->rollRad, &fwd, &right, &normal);
    /* For cone spray, keep exact 3D direction as cone axis (not projected onto horizontal plane). */
    Vector3 coneAxis = LdSafeNorm(params->direction, normal);
    Vector3 coneRef = (fabsf(coneAxis.y) < 0.90f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
    Vector3 coneRight = LdSafeNorm(Vector3CrossProduct(coneRef, coneAxis), (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 coneUp = Vector3CrossProduct(coneAxis, coneRight);

    const float sz = (params->sizeScale > 0.05f) ? params->sizeScale : 1.0f;
    const float sMin = fmaxf(0.05f, params->speedMin);
    const float sMax = fmaxf(sMin, params->speedMax);
    const float spread = fmaxf(0.01f, params->spreadRad);
    const float arcSpan = (params->arcSpanRad > 0.05f) ? params->arcSpanRad : PI;
    const float emitR = fmaxf(0.0f, params->emitRadius);
    const float lineLen = (params->lineLength > 0.05f) ? params->lineLength : 2.5f;
    const float lifeMin = (params->lifetimeMin > 0.05f) ? params->lifetimeMin : 0.38f;
    const float lifeMax = fmaxf(lifeMin, (params->lifetimeMax > 0.05f) ? params->lifetimeMax : 0.92f);
    const float grav = (params->gravity >= 0.0f) ? params->gravity : 9.81f;
    const float drag = (params->drag >= 0.0f) ? params->drag : 0.72f;
    const float bounce = fmaxf(0.0f, fminf(0.65f, params->bounce));
    const float windInf = LdClamp01(params->windInfluence);

    for (int i = 0; i < scaledCount; i++)
    {
        float u0 = LdRand01();
        float u1 = LdRand01();
        float u2 = LdRand01();

        Vector3 p = params->origin;
        Vector3 dir = coneAxis;

        switch (params->shape)
        {
        case LIQUID_EMIT_CONE_SPRAY: {
            float phi = u0 * LD_TAU;
            float theta = spread * sqrtf(u1);
            float st = sinf(theta);
            float ct = cosf(theta);
            dir = Vector3Add(Vector3Scale(coneAxis, ct),
                             Vector3Add(Vector3Scale(coneRight, cosf(phi) * st),
                                        Vector3Scale(coneUp, sinf(phi) * st)));
            float rOff = emitR * sqrtf(u2);
            p = Vector3Add(p, Vector3Add(Vector3Scale(coneRight, cosf(phi) * rOff),
                                         Vector3Scale(coneUp, sinf(phi) * rOff)));
            break;
        }
        case LIQUID_EMIT_DISC_RING: {
            float ang = u0 * LD_TAU;
            float ca = cosf(ang), sa = sinf(ang);
            Vector3 radial = Vector3Add(Vector3Scale(fwd, ca), Vector3Scale(right, sa));
            float rOff = emitR * (0.20f + 0.80f * sqrtf(u1));
            p = Vector3Add(p, Vector3Add(Vector3Scale(radial, rOff),
                                         Vector3Scale(normal, (u2 - 0.15f) * fmaxf(emitR * 0.25f, 0.06f))));
            float elev = (0.12f + 0.88f * u2) * spread;
            dir = Vector3Add(Vector3Scale(radial, cosf(elev)), Vector3Scale(normal, sinf(elev)));
            break;
        }
        case LIQUID_EMIT_ARC_FAN: {
            float frac = ((float)i + u0) / (float)scaledCount;
            float ang = (frac - 0.5f) * arcSpan;
            float ca = cosf(ang), sa = sinf(ang);
            Vector3 radial = Vector3Add(Vector3Scale(fwd, ca), Vector3Scale(right, sa));
            Vector3 tangent = Vector3Subtract(Vector3Scale(right, ca), Vector3Scale(fwd, sa));
            float rOff = emitR * (0.65f + 0.38f * u1);
            p = Vector3Add(p, Vector3Add(Vector3Scale(radial, rOff),
                                         Vector3Scale(normal, (u2 - 0.5f) * 0.12f)));
            /* Centrifugal + tangential whip fling off a swinging blade/wave */
            float jitter = (u2 - 0.5f) * spread;
            dir = LdSafeNorm(Vector3Add(Vector3Scale(radial, 0.72f),
                                        Vector3Add(Vector3Scale(tangent, 0.65f),
                                                   Vector3Scale(normal, jitter))),
                             radial);
            break;
        }
        case LIQUID_EMIT_LINE_CURTAIN: {
            float t = (u0 - 0.5f) * lineLen;
            float depthOff = (u1 - 0.5f) * emitR;
            p = Vector3Add(p, Vector3Add(Vector3Scale(right, t), Vector3Scale(fwd, depthOff)));
            float jx = (u2 - 0.5f) * spread;
            float jz = (LdRand01() - 0.5f) * spread;
            dir = LdSafeNorm(Vector3Add(coneAxis,
                                        Vector3Add(Vector3Scale(coneRight, jx), Vector3Scale(coneUp, jz))),
                             coneAxis);
            break;
        }
        case LIQUID_EMIT_VORTEX_SWIRL: {
            float ang = u0 * LD_TAU;
            float ca = cosf(ang), sa = sinf(ang);
            Vector3 radial = Vector3Add(Vector3Scale(fwd, ca), Vector3Scale(right, sa));
            Vector3 tangent = Vector3Subtract(Vector3Scale(right, ca), Vector3Scale(fwd, sa));
            float rOff = emitR * (0.45f + 0.60f * u1);
            float hOff = (u2 - 0.25f) * fmaxf(emitR * 1.4f, 0.6f);
            p = Vector3Add(p, Vector3Add(Vector3Scale(radial, rOff), Vector3Scale(normal, hOff)));
            dir = LdSafeNorm(Vector3Add(Vector3Scale(tangent, 0.85f),
                                        Vector3Add(Vector3Scale(radial, 0.28f),
                                                   Vector3Scale(normal, 0.42f * spread))),
                             tangent);
            break;
        }
        case LIQUID_EMIT_POINT_BURST:
        default: {
            float phi = u0 * LD_TAU;
            float cosT = 1.0f - 2.0f * u1;
            float sinT = sqrtf(fmaxf(0.0f, 1.0f - cosT * cosT));
            dir = (Vector3){cosf(phi) * sinT, cosT, sinf(phi) * sinT};
            if (emitR > 0.005f)
                p = Vector3Add(p, Vector3Scale(dir, emitR * powf(u2, 0.34f)));
            break;
        }
        }

        float spd = sMin + (sMax - sMin) * powf(LdRand01(), 0.72f);
        Vector3 vel = Vector3Add(Vector3Scale(dir, spd), Vector3Scale(normal, params->liftSpeed * (0.5f + 0.5f * u2)));
        float life = lifeMin + (lifeMax - lifeMin) * LdRand01();

        LiquidDropletStyle style = LIQUID_DROPLET_BEAD;
        float rad = 0.014f;
        float alpha = 0.82f;
        float dGrav = grav;
        float dDrag = drag;
        float dBounce = bounce;
        bool dRipple = params->rippleOnWater && ((i % 10) == 0);

        if (params->includeMist && ((i % 10) == 0))
        {
            style = LIQUID_DROPLET_MIST;
            vel = Vector3Scale(vel, 0.52f);
            vel.y += 0.36f;
            rad = (0.20f + 0.22f * LdRand01()) * sz;
            alpha = 0.42f + 0.24f * LdRand01();
            life *= 0.86f;
            dGrav = fminf(grav * 0.42f, 4.2f);
            dDrag = fmaxf(drag * 1.45f, 1.15f);
            dBounce = 0.0f;
            dRipple = false;
        }
        else if (params->includeFoam && ((i % 7) == 1))
        {
            style = LIQUID_DROPLET_FOAM_FLECK;
            vel = Vector3Scale(vel, 0.86f);
            rad = (0.018f + 0.032f * u1 * u1) * sz;
            alpha = 0.76f + 0.24f * LdRand01();
            dGrav = grav * 0.82f;
            dDrag = drag * 1.20f;
            dBounce = 0.0f;
            dRipple = false;
        }
        else if (params->includeStreaks && ((i % 5) == 2))
        {
            style = LIQUID_DROPLET_STREAK;
            vel = Vector3Scale(vel, 1.26f);
            rad = (0.012f + 0.020f * u1) * sz;
            alpha = 0.78f + 0.22f * LdRand01();
            life *= 0.74f;
            dBounce = 0.0f;
        }
        else
        {
            float w = LdRand01();
            /* Natural cubic drop-size distribution: dense crisp spray + realistic 1-3cm water drops (zero soap-bubble scale) */
            rad = (0.009f + 0.023f * w * w * w) * sz;
            alpha = 0.80f + 0.20f * LdRand01();
        }

        LdSpawn(p, vel, rad, alpha, 0.0f, life, dGrav, dDrag, dBounce, windInf, style, dRipple, batchFloor);
    }
}

void LiquidDroplets_SpawnFromSheet(const LiquidMeshSheetDesc *sheet, float now,
                                   int density, float amountScale,
                                   bool spawnMist, bool rippleOnWater)
{
    if (!sheet || density <= 0)
        return;

    const float scale = (amountScale > 0.05f) ? amountScale : 1.0f;
    int count = (int)floorf((float)density * scale * LdLodScale());
    if (count < 2) count = 2;
    if (count > 160) count = 160;

    const bool wake  = (sheet->mode == LIQUID_SHEET_WAKE_FAN);
    const bool slash = (sheet->mode == LIQUID_SHEET_SLASH_LEFT || sheet->mode == LIQUID_SHEET_SLASH_RIGHT);
    const int cols = wake ? 28 : 96;
    const int rows = wake ? 8 : 11;
    const float grav = (sheet->gravity > 0.1f) ? sheet->gravity : 9.81f;

    Vector3 axisF, axisR, axisN;
    LdBuildOrientedBasis(sheet->forward, sheet->surfaceNormal, sheet->rollRad, &axisF, &axisR, &axisN);

    float batchFloor = LdBatchFloor(sheet->origin);

    for (int i = 0; i < count; i++)
    {
        float u = fminf((float)(cols - 1), roundf(((float)i + LdRand01()) / (float)count * (float)cols)) / (float)cols;
        float v = ((i % 3) == 0) ? (floorf((0.54f + 0.46f * LdRand01()) * (float)rows) / (float)rows) : 1.0f;

        LiquidMeshSheetSample p = LiquidMesh_EvalSheetPoint(sheet, u, v, sheet->bornTime);
        float flight = p.flight;
        if (flight < 0.088f)
            continue;

        /* Meter-scale readable water beads (Thuy-Anh proportions scaled for 7-12m arena camera) */
        float size = (0.013f + 0.024f * LdRand01()) * fminf(1.15f, fmaxf(0.45f, sheet->upSpeed * 0.36f));
        float detach = p.born + flight * (0.035f + 0.157f * LdRand01());
        float delaySec = fmaxf(0.0f, detach - now);

        /* Detached beads start at exact parent sheet finger position & velocity at pinch-off */
        LiquidMeshSheetSample parent = LiquidMesh_EvalSheetPoint(sheet, u, v, detach);

        /* Compute sheet-normal speed component (excluding tangential forward drift) so child
         * velocity perturbations are capped at 0.78 * normalSpeed and never cross back through the sheet. */
        float vF = Vector3DotProduct(p.vel, axisF);
        float vR = Vector3DotProduct(p.vel, axisR);
        float driftF = slash ? (0.50f * cosf(sheet->arcSpanRad * (u - 0.5f))) : sheet->driftOrDur;
        float driftR = slash ? (0.50f * sinf(sheet->arcSpanRad * (u - 0.5f))) : 0.0f;
        float normalSpd = hypotf(vF - driftF, vR - driftR);
        float cap = 0.78f * normalSpd;

        int many = wake ? 3 : (3 + 2 * (LdRand01() > 0.52f ? 1 : 0));
        Vector3 pert = {0.0f, 0.0f, 0.0f};
        float grainSize = size;

        for (int j = 0; j < many; j++)
        {
            bool child = (j != 0);
            if ((j % 2) == 1)
            {
                float dir = LdRand01() * LD_TAU;
                float amp = fminf(cap, 0.23f + 0.78f * LdRand01());
                float pF = cosf(dir) * amp;
                float pR = sinf(dir) * amp;
                float pN = (LdRand01() - 0.5f) * 2.1f;
                pert = Vector3Add(Vector3Scale(axisF, pF),
                                  Vector3Add(Vector3Scale(axisR, pR), Vector3Scale(axisN, pN)));
                grainSize = size * (0.36f + 0.62f * LdRand01());
            }
            float sign = (j == 0) ? 0.0f : (((j % 2) == 1) ? 1.0f : -1.0f);
            Vector3 vel = Vector3Add(parent.vel, Vector3Scale(pert, sign));
            float hAbove = fmaxf(0.02f, parent.pos.y - batchFloor);
            float disc = vel.y * vel.y + 2.0f * grav * hAbove;
            float life = (vel.y + sqrtf(fmaxf(0.0f, disc))) / grav;
            life = fmaxf(0.24f, fminf(1.45f, life));

            LiquidDropletStyle style = child ? LIQUID_DROPLET_BEAD : LIQUID_DROPLET_STREAK;
            float rad = child ? grainSize : (size * 0.82f);
            bool doRipple = rippleOnWater && !child && ((i % 4) == 0);
            LdSpawn(parent.pos, vel, rad,
                    child ? (0.82f + 0.18f * LdRand01()) : 0.86f,
                    delaySec, life, grav, 0.32f, 0.18f, 0.28f,
                    style, doRipple, batchFloor);
        }

        if (spawnMist && ((i % 4) == 0))
        {
            float mLife = fmaxf(0.22f, fminf(flight * 0.72f, 0.52f));
            Vector3 mVel = {parent.vel.x * 0.82f, parent.vel.y * 0.76f, parent.vel.z * 0.82f};
            LdSpawn(parent.pos, mVel,
                    0.15f + size * 5.6f,
                    0.54f, delaySec, mLife,
                    grav * 0.62f, 1.05f, 0.0f, 0.52f,
                    LIQUID_DROPLET_MIST, false, batchFloor);
        }
    }
}

void LiquidDroplets_SpawnBurst(Vector3 origin, Vector3 direction, int count,
                               float speedMin, float speedMax, float spreadRad,
                               float sizeScale, bool includeMist)
{
    LiquidDropletEmitParams p = {0};
    p.shape = LIQUID_EMIT_CONE_SPRAY;
    p.origin = origin;
    p.direction = direction;
    p.planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
    p.spreadRad = spreadRad;
    p.emitRadius = 0.14f;
    p.count = (count > 640) ? 640 : count;
    p.speedMin = speedMin;
    p.speedMax = speedMax;
    p.sizeScale = sizeScale;
    p.lifetimeMin = 0.38f;
    p.lifetimeMax = 0.96f;
    p.gravity = 10.6f;
    p.drag = 0.76f;
    p.bounce = 0.24f;
    p.windInfluence = 0.35f;
    p.includeMist = includeMist;
    p.includeFoam = true;
    p.includeStreaks = false;
    p.rippleOnWater = true;
    LiquidDroplets_SpawnOriented(&p);
}

void LiquidDroplets_SpawnCrownSplash(Vector3 center, float radius, int count, float intensity)
{
    float gain = fmaxf(0.35f, intensity);
    LiquidDropletEmitParams p = {0};
    p.shape = LIQUID_EMIT_DISC_RING;
    p.origin = (Vector3){center.x, center.y + 0.06f, center.z};
    p.direction = (Vector3){1.0f, 0.0f, 0.0f};
    p.planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
    p.spreadRad = 1.18f;
    p.emitRadius = fmaxf(0.14f, radius * 0.58f);
    p.count = (count > 1200) ? 1200 : count;
    p.speedMin = 1.4f * gain;
    p.speedMax = 6.2f * gain;
    p.liftSpeed = 2.6f * gain;
    p.sizeScale = 0.85f + 0.28f * gain;
    p.lifetimeMin = 0.52f;
    p.lifetimeMax = 1.32f;
    p.gravity = 10.8f;
    p.drag = 0.74f;
    p.bounce = 0.20f;
    p.windInfluence = 0.32f;
    p.includeMist = true;
    p.includeFoam = true;
    p.includeStreaks = true;
    p.rippleOnWater = true;
    LiquidDroplets_SpawnOriented(&p);
}

void LiquidDroplets_SpawnStreamShed(Vector3 pos, Vector3 flowVel, float scatterRadius,
                                    int count, float sizeScale)
{
    if (count <= 0)
        return;
    int scaledCount = (int)roundf((float)count * LdLodScale());
    if (scaledCount < 1) scaledCount = 1;
    if (scaledCount > 128) scaledCount = 128;

    float rMax = fmaxf(0.06f, scatterRadius);
    float sz = (sizeScale > 0.05f) ? sizeScale : 1.0f;
    float batchFloor = LdBatchFloor(pos);

    for (int i = 0; i < scaledCount; i++)
    {
        bool isMist = (i % 8) == 0;
        bool isFoam = !isMist && ((i % 6) == 1);
        float a = LdRand01() * LD_TAU;
        float b = (LdRand01() - 0.5f) * PI;
        float cb = cosf(b);
        Vector3 radial = {cosf(a) * cb, sinf(b), sinf(a) * cb};
        float rOff = (0.25f + 0.75f * LdRand01()) * rMax;
        Vector3 p = Vector3Add(pos, Vector3Scale(radial, rOff));

        Vector3 vel = {
            flowVel.x * 0.28f + radial.x * (1.2f + 2.1f * LdRand01()),
            flowVel.y * 0.22f + radial.y * 1.8f + 0.95f + 1.35f * LdRand01(),
            flowVel.z * 0.28f + radial.z * (1.2f + 2.1f * LdRand01())};

        if (isMist)
        {
            float life = 0.35f + 0.42f * LdRand01();
            LdSpawn(p, Vector3Scale(vel, 0.45f),
                    (0.11f + 0.13f * LdRand01()) * sz,
                    0.20f, 0.0f, life, 1.8f, 1.25f, 0.0f, 0.55f,
                    LIQUID_DROPLET_MIST, false, batchFloor);
        }
        else if (isFoam)
        {
            float life = 0.28f + 0.38f * LdRand01();
            LdSpawn(p, Vector3Scale(vel, 0.85f),
                    (0.012f + 0.018f * LdRand01()) * sz,
                    0.74f, 0.0f, life, 9.2f, 0.95f, 0.0f, 0.42f,
                    LIQUID_DROPLET_FOAM_FLECK, false, batchFloor);
        }
        else
        {
            float w = LdRand01();
            float rad = (0.009f + 0.026f * w * w) * sz;
            float life = 0.32f + 0.48f * LdRand01();
            float alpha = 0.62f + 0.38f * LdRand01();
            LdSpawn(p, vel, rad, alpha, 0.0f, life, 10.8f, 0.78f,
                    0.18f, 0.32f, LIQUID_DROPLET_BEAD, (i % 10) == 0, batchFloor);
        }
    }
}

void LiquidDroplets_Update(float dt)
{
    if (!(dt > 0.0f) || !isfinite(dt))
        return;
    if (dt > 0.05f)
        dt = 0.05f;
    if (s_dropletRippleCooldown > 0.0f)
        s_dropletRippleCooldown = fmaxf(0.0f, s_dropletRippleCooldown - dt);

    if (s_dropletActiveCount <= 0)
        return;

    /* Sample world wind once per frame (O(1)) around the first active droplet. */
    Vector3 wind = Wind_EvaluateVelocity(s_droplets[0].pos, TimeFX_Elapsed());
    const float wx = wind.x;
    const float wy = wind.y;
    const float wz = wind.z;

    int i = 0;
    while (i < s_dropletActiveCount)
    {
        LiquidDroplet *d = &s_droplets[i];
        d->age += dt;
        if (d->age < 0.0f)
        {
            i++;
            continue;
        }
        if (d->age >= d->lifetime)
        {
            s_droplets[i] = s_droplets[--s_dropletActiveCount];
            continue;
        }

        float stepDt = (d->age < dt) ? d->age : dt;
        float damp = 1.0f / (1.0f + d->drag * stepDt);
        float wPull = d->windInfluence * stepDt * (d->style == LIQUID_DROPLET_MIST ? 1.45f : 0.42f);
        d->vel.x = (d->vel.x + (wx - d->vel.x) * wPull) * damp;
        d->vel.z = (d->vel.z + (wz - d->vel.z) * wPull) * damp;
        d->vel.y = (d->vel.y + (wy * wPull) - d->gravity * stepDt) * damp;

        d->pos.x += d->vel.x * stepDt;
        d->pos.y += d->vel.y * stepDt;
        d->pos.z += d->vel.z * stepDt;

        /* Only query DEM terrain/water height when descending near cached floor height. */
        if (d->vel.y < 0.0f && d->pos.y <= d->floorHint + 1.4f)
        {
            float floorY = MapManager_GetGroundHeightAt(d->pos.x, d->pos.z);
            float waterY = floorY;
            float waterDepth = 0.0f;
            bool overWater = MapManager_GetWaterInfoAt(d->pos.x, d->pos.z, &waterY, &waterDepth) &&
                             waterDepth > 0.02f && waterY > floorY;
            float hitY = overWater ? waterY : floorY;
            d->floorHint = hitY;

            if (d->pos.y < hitY)
            {
                if (overWater)
                {
                    if (d->rippleOnWater && s_dropletRippleCooldown <= 0.0f)
                    {
                        MapManager_AddWaterRipple((Vector3){d->pos.x, waterY, d->pos.z}, 1.35f, 0.34f);
                        s_dropletRippleCooldown = 0.055f;
                    }
                    s_droplets[i] = s_droplets[--s_dropletActiveCount];
                    continue;
                }
                else if (d->bounce > 0.05f && fabsf(d->vel.y) > 0.85f)
                {
                    /* Single realistic micro-bounce on solid ground/stone */
                    d->pos.y = hitY + 0.008f;
                    d->vel.y = -d->vel.y * d->bounce;
                    d->vel.x *= 0.62f;
                    d->vel.z *= 0.62f;
                    d->radius *= 0.72f;
                    d->bounce = 0.0f;
                }
                else
                {
                    s_droplets[i] = s_droplets[--s_dropletActiveCount];
                    continue;
                }
            }
        }

        i++;
    }
}

void LiquidDroplets_Draw(Camera3D cam)
{
    if (s_dropletActiveCount <= 0)
        return;

    LiquidDroplets_EnsureShader();
    if (!s_ldShaderReady || s_ldShader.id == 0)
        return;

    Vector3 camFwd = LdSafeNorm(Vector3Subtract(cam.target, cam.position), (Vector3){0.0f, 0.0f, 1.0f});
    Vector3 camRight = LdSafeNorm(Vector3CrossProduct(camFwd, cam.up), (Vector3){1.0f, 0.0f, 0.0f});
    Vector3 camUp = Vector3CrossProduct(camRight, camFwd);

    const bool ortho = cam.projection == CAMERA_ORTHOGRAPHIC;
    int viewportW = SceneTargets_GetWidth(), viewportH = SceneTargets_GetHeight();
    if (viewportW < 1 || viewportH < 1) {
        viewportW = GetScreenWidth();
        viewportH = GetScreenHeight();
    }
    const float screenW = (float)(viewportW > 0 ? viewportW : 1280);
    const float screenH = (float)(viewportH > 0 ? viewportH : 720);
    const float halfY = ortho ? cam.fovy * 0.5f : tanf(cam.fovy * DEG2RAD * 0.5f);
    const float halfX = halfY * (screenW / screenH);
    const float pxToWorldScale = (2.0f * halfY) / screenH;

    const Vector3 sunDir = LdSafeNorm(Vector3Negate(Environment_GetSunDirection()), (Vector3){0.45f, 0.82f, 0.35f});
    const Vector4 sunC = ColorNormalize(Environment_GetSunColor());
    const float sunI = Environment_GetSunIntensity();
    const Vector3 sunRgb = {sunC.x * sunI, sunC.y * sunI, sunC.z * sunI};
    const Vector4 skyC = ColorNormalize(Environment_GetSkyAmbient());
    const Vector3 skyRgb = {skyC.x, skyC.y, skyC.z};
    const float nightFactor = Environment_GetNightFactor();

    /* Project world sun direction into camera screen space so droplet glints track real lighting from any angle. */
    Vector2 sunScreenDir = {Vector3DotProduct(sunDir, camRight), Vector3DotProduct(sunDir, camUp)};
    float s2Len = sqrtf(sunScreenDir.x * sunScreenDir.x + sunScreenDir.y * sunScreenDir.y);
    if (s2Len > 1e-4f)
    {
        sunScreenDir.x /= s2Len;
        sunScreenDir.y /= s2Len;
    }
    else
    {
        sunScreenDir = (Vector2){0.35f, 0.85f};
    }
    /* Backlit factor: 1 when camera looks toward sun (silver-lining mist & bright backlit drops). */
    const float sunBacklit = LdClamp01((Vector3DotProduct(camFwd, sunDir) + 0.15f) / 1.15f);

    const Texture2D sceneSnap = SceneTargets_GetSceneSnapshotTexture();
    const int hasSnap = (sceneSnap.id > 0) ? 1 : 0;
    const unsigned int boundTexId = hasSnap ? sceneSnap.id : rlGetTextureIdDefault();
    const int snapW = (sceneSnap.id > 0 && sceneSnap.width > 0)
                          ? sceneSnap.width
                          : (SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : GetScreenWidth());
    const int snapH = (sceneSnap.id > 0 && sceneSnap.height > 0)
                          ? sceneSnap.height
                          : (SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : GetScreenHeight());
    const Vector2 invRes = {1.0f / (float)(snapW > 1 ? snapW : 1), 1.0f / (float)(snapH > 1 ? snapH : 1)};

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_ALPHA, false);
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    rlEnableDepthTest();
    rlDisableDepthMask();

    BeginShaderMode(s_ldShader);
    if (s_ldLocSunColor >= 0)
        SetShaderValue(s_ldShader, s_ldLocSunColor, &sunRgb, SHADER_UNIFORM_VEC3);
    if (s_ldLocSkyAmbient >= 0)
        SetShaderValue(s_ldShader, s_ldLocSkyAmbient, &skyRgb, SHADER_UNIFORM_VEC3);
    if (s_ldLocNightFactor >= 0)
        SetShaderValue(s_ldShader, s_ldLocNightFactor, &nightFactor, SHADER_UNIFORM_FLOAT);
    if (s_ldLocInvRes >= 0)
        SetShaderValue(s_ldShader, s_ldLocInvRes, &invRes, SHADER_UNIFORM_VEC2);
    if (s_ldLocHasSnap >= 0)
        SetShaderValue(s_ldShader, s_ldLocHasSnap, &hasSnap, SHADER_UNIFORM_INT);
    if (s_ldLocSunScreenDir >= 0)
        SetShaderValue(s_ldShader, s_ldLocSunScreenDir, &sunScreenDir, SHADER_UNIFORM_VEC2);
    if (s_ldLocSunBacklit >= 0)
        SetShaderValue(s_ldShader, s_ldLocSunBacklit, &sunBacklit, SHADER_UNIFORM_FLOAT);
    const unsigned int mistTexId = (s_ldSprayAtlas.id != 0) ? s_ldSprayAtlas.id : rlGetTextureIdDefault();
    int mistSlot = 1;
    if (s_ldLocMistAtlas >= 0)
        SetShaderValue(s_ldShader, s_ldLocMistAtlas, &mistSlot, SHADER_UNIFORM_INT);
    rlActiveTextureSlot(1);
    rlEnableTexture(mistTexId);
    rlActiveTextureSlot(0);
    rlSetTexture(boundTexId);

    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < s_dropletActiveCount; i++)
    {
        const LiquidDroplet *d = &s_droplets[i];
        if (d->age < 0.0f)
            continue;

        float frac = d->age / d->lifetime;
        float alpha = d->alpha;
        float rad = d->radius;
        if (d->style == LIQUID_DROPLET_BEAD || d->style == LIQUID_DROPLET_STREAK)
        {
            alpha *= LdSmoothstep(0.0f, 0.055f, frac) * (1.0f - LdSmoothstep(0.62f, 1.0f, frac));
            rad *= (1.0f - 0.36f * frac);
        }
        else if (d->style == LIQUID_DROPLET_MIST)
        {
            alpha *= LdSmoothstep(0.0f, 0.08f, frac) * (1.0f - LdSmoothstep(0.45f, 1.0f, frac));
            rad *= (0.58f + 0.72f * frac);
        }
        else
        {
            alpha *= (1.0f - LdSmoothstep(0.35f, 1.0f, frac));
        }
        if (alpha <= 0.008f)
            continue;

        /* Fast camera-plane frustum cull before trig/quad expansion. */
        Vector3 toDrop = Vector3Subtract(d->pos, cam.position);
        float zDist = Vector3DotProduct(toDrop, camFwd);
        if (zDist < 0.20f || zDist > 120.0f)
            continue;

        float xProj = Vector3DotProduct(toDrop, camRight);
        float yProj = Vector3DotProduct(toDrop, camUp);
        float projectionScale = ortho ? 1.0f : zDist;
        float minWorldRad = projectionScale * pxToWorldScale * (d->style == LIQUID_DROPLET_STREAK ? 1.15f : 1.50f);
        float w = (rad > minWorldRad) ? rad : minWorldRad;
        /* Include the maximum rotated and stretched billboard at the edge. */
        float pad = w * (d->style == LIQUID_DROPLET_STREAK ? 10.6f : 5.4f);
        if (fabsf(xProj) > projectionScale * halfX + pad || fabsf(yProj) > projectionScale * halfY + pad)
            continue;

        float lenHalf = w;
        float elong01 = 0.0f;

        Vector3 axisX = camRight;
        Vector3 axisY = camUp;
        if (d->style == LIQUID_DROPLET_BEAD || d->style == LIQUID_DROPLET_STREAK ||
            d->style == LIQUID_DROPLET_FOAM_FLECK)
        {
            float vx = Vector3DotProduct(d->vel, camRight);
            float vy = Vector3DotProduct(d->vel, camUp);
            float v2d = sqrtf(vx * vx + vy * vy);
            if (v2d > 0.30f)
            {
                float invV = 1.0f / v2d;
                float cx = vx * invV;
                float cy = vy * invV;
                axisX = Vector3Add(Vector3Scale(camRight, cx), Vector3Scale(camUp, cy));
                axisY = Vector3Add(Vector3Scale(camRight, -cy), Vector3Scale(camUp, cx));
                float maxRatio = (d->style == LIQUID_DROPLET_STREAK) ? 9.5f
                               : (d->style == LIQUID_DROPLET_FOAM_FLECK ? 2.4f : 4.2f);
                float stretchMul = (d->style == LIQUID_DROPLET_STREAK) ? 0.024f : 0.0115f;
                float stretch = fminf(w * maxRatio, v2d * stretchMul * (0.65f + 0.35f * (ortho ? 1.0f : zDist * 0.14f)));
                lenHalf = w + stretch;
                elong01 = LdClamp01(stretch / fmaxf(w * 2.5f, 1e-4f));
            }
        }

        Vector3 ex = Vector3Scale(axisX, lenHalf);
        Vector3 ey = Vector3Scale(axisY, w);

        Vector3 p00 = Vector3Subtract(Vector3Subtract(d->pos, ex), ey);
        Vector3 p10 = Vector3Subtract(Vector3Add(d->pos, ex), ey);
        Vector3 p01 = Vector3Add(Vector3Subtract(d->pos, ex), ey);
        Vector3 p11 = Vector3Add(Vector3Add(d->pos, ex), ey);

        unsigned char styleB = LdByte((float)d->style * 0.25f);
        unsigned char alphaB = LdByte(alpha);
        unsigned char propB = LdByte((d->style == LIQUID_DROPLET_MIST) ? frac : elong01);

        if (rlCheckRenderBatchLimit(6))
        {
            rlActiveTextureSlot(1);
            rlEnableTexture(mistTexId);
            rlActiveTextureSlot(0);
            rlSetTexture(boundTexId);
        }
        rlColor4ub(styleB, alphaB, propB, 255);
        rlTexCoord2f(-1.0f, -1.0f); rlVertex3f(p00.x, p00.y, p00.z);
        rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(p10.x, p10.y, p10.z);
        rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(p01.x, p01.y, p01.z);

        rlTexCoord2f(-1.0f,  1.0f); rlVertex3f(p01.x, p01.y, p01.z);
        rlTexCoord2f( 1.0f, -1.0f); rlVertex3f(p10.x, p10.y, p10.z);
        rlTexCoord2f( 1.0f,  1.0f); rlVertex3f(p11.x, p11.y, p11.z);
    }
    rlEnd();

    rlDrawRenderBatchActive();
    rlActiveTextureSlot(1);
    rlDisableTexture();
    rlActiveTextureSlot(0);
    rlSetTexture(0);
    EndShaderMode();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

// maps/worlds/nui_mat_rong/nui_mat_rong.c
// Standalone Open World Map: Hang Mắt Rồng (Động Long Quang) — Dãy Núi Hàm Rồng, Sông Mã, Thanh Hóa.
// Faithful to real-world geology & heritage:
//   - Limestone karst headland ("Đầu Rồng") overlooking the wide Sông Mã river (NE)
//   - Walkable 38m vaulted through-cave pierced SW -> NE ("Đôi Mắt Rồng": Mắt Phải SW, Mắt Trái NE)
//   - Organic ribbed limestone vault (width ~8.5m, height ~11.5m), stalactites (nhũ đá), stalagmites,
//     carved Bia Ma Nhai (Lê Thánh Tông 1478 "Thiên Nam Động Chủ", Lê Hiến Tông 1501), stone altar
//   - Carved bluestone mountainside staircase climbing to the SW mouth & Vọng Giang terrace at NE mouth

#include "maps/worlds/nui_mat_rong/nui_mat_rong.h"

#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
#include "maps/toolkit/map_village_kit.h"
#include "raymath.h"
#include "rlgl.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#define NMR_GRID_MIN    (-160.0f)
#define NMR_GRID_MAX    ( 160.0f)
#define NMR_GRID_STEP   2.5f
#define NMR_GRID_N      129
#define HMR_CAVE_FLOOR  22.0f
#define HMR_RIVER_Y     1.60f
#define NMR_MAX_SOLIDS  96

// Cave axis runs SW (-X, +Z) -> NE (+X, -Z) at 45 degrees (unit vector: (+0.7071, 0, -0.7071))
static const float kAxisX =  0.70710678f;
static const float kAxisZ = -0.70710678f;
static const float kPerpX =  0.70710678f;
static const float kPerpZ =  0.70710678f;

static const MapLightingPhase kNmrLighting[1] = {
    {
        .sky = {160, 192, 210, 255}, .propTint = {248, 242, 224, 255},
        .ambient = {164, 178, 192, 255}, .sun = {255, 236, 196, 255},
        .sunDirection = {0.55f, -0.62f, -0.56f}, .direct = 1.0f,
        .fogNear = 90.0f, .fogFar = 310.0f, .fogDensity = 0.0042f, .fogCoverage = 0.38f,
        .post = {.enabled = true, .exposure = 1.02f, .contrast = 1.05f, .saturation = 1.00f,
                 .bloomIntensity = 0.16f, .bloomThreshold = 1.24f, .bloomKnee = 0.34f, .bloomScatter = 0.54f,
                 .hueRestore = 0.18f, .highlightProtection = 0.54f, .gtaoStrength = 0.54f,
                 .shadowTint = {0.92f, 0.98f, 1.06f}, .highlightTint = {1.06f, 1.01f, 0.92f}, .gtaoTint = {0.72f, 0.76f, 0.64f}},
        .night = 0.0f, .moonOcclusion = 0.0f, .godRay = 0.68f, .cloud = 0.40f, .mist = 0.95f,
    },
};

static Model s_terrain;
static Texture2D s_terrainGrain;
static MapSurfaceShader s_terrainShader;
static MapSurfaceShader s_staticShader;
static MapSurfaceShader s_batchShader;
static MapSurfaceShader s_treeShader;
static MapRockSystem s_rocks;
static MapTreeSystem s_forest;
static MapLandmarkTree s_landmarks[2];
static MapWaterSurface s_songMa;
static MapSkyDome s_sky;
static MapMistSystem s_mist;
static MapLightingController s_lighting;
static VillageScene s_scene;
static MapSolidCollider s_solidItems[NMR_MAX_SOLIDS];
static MapSolidColliderSet s_solids = {s_solidItems, 0, NMR_MAX_SOLIDS};
static Vector3 s_focus;
static Camera3D s_camera;
static bool s_cameraValid;
static bool s_ready;
static float s_time;

static float NmrSmooth(float e0, float e1, float v)
{
    const float t = Clamp((v - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float NmrHash(uint32_t s)
{
    s ^= s >> 16; s *= 0x7feb352du; s ^= s >> 15; s *= 0x846ca68bu; s ^= s >> 16;
    return (float)(s & 0x00FFFFFFu) / 16777215.0f;
}

// Convert world (x, z) into cave-aligned coordinates:
//   along: -19 (SW Mắt Phải mouth) .. +19 (NE Mắt Trái mouth)
//   perp:  cross-tunnel distance (0 = tunnel centerline)
static inline void HmrCaveCoords(float x, float z, float *along, float *perp)
{
    *along = x * kAxisX + z * kAxisZ;
    *perp  = x * kPerpX + z * kPerpZ;
}

static inline Vector3 HmrCaveToWorld(float along, float y, float perp)
{
    return (Vector3){
        along * kAxisX + perp * kPerpX,
        y,
        along * kAxisZ + perp * kPerpZ
    };
}

static float NmrHeight(float x, float z)
{
    float along, perp;
    HmrCaveCoords(x, z, &along, &perp);

    // 1. Sông Mã broad river valley on the Northeast side (along > +34)
    if (along > 66.0f) return -1.8f;

    // 2. Hàm Rồng limestone promontory ("Đầu Rồng") jutting out toward Sông Mã
    //    Flanks rise to 34-42m on NW & SE sides of the cave tunnel; central tunnel floor stays at 22m!
    const float headland = 1.0f - NmrSmooth(0.18f, 1.05f, hypotf((along + 14.0f) / 68.0f, perp / 82.0f));
    float y = 2.4f + 26.0f * headland;

    // Twin high limestone flanks embracing the cave vault (perp around ±22m)
    const float flankL = 13.5f * (1.0f - NmrSmooth(0.12f, 1.0f, hypotf((along + 2.0f) / 28.0f, (perp + 24.0f) / 24.0f)));
    const float flankR = 14.5f * (1.0f - NmrSmooth(0.12f, 1.0f, hypotf((along + 2.0f) / 28.0f, (perp - 24.0f) / 24.0f)));
    y += flankL + flankR;

    // Steep cliff drop-off on the NE face overlooking Sông Mã (along = +24..+56)
    const float riverDrop = NmrSmooth(25.0f, 54.0f, along);
    y = Lerp(y, -1.8f, riverDrop);

    // 3. Flat walkable cave floor & NE/SW viewing terraces (along = -26..+26, |perp| < 6.5m)
    const float caveAlong = NmrSmooth(-30.0f, -23.0f, along) * (1.0f - NmrSmooth(22.0f, 27.5f, along));
    const float cavePerp  = 1.0f - NmrSmooth(4.8f, 11.5f, fabsf(perp));
    y = Lerp(y, HMR_CAVE_FLOOR, caveAlong * cavePerp);

    // 4. Gently sloped SW staircase approach ramp (along = -68..-24, |perp| < 4.5m)
    const float stairAlong = NmrSmooth(-74.0f, -66.0f, along) * (1.0f - NmrSmooth(-25.0f, -20.0f, along));
    const float stairPerp  = 1.0f - NmrSmooth(2.8f, 8.0f, fabsf(perp));
    const float tClimb = Clamp((along + 68.0f) / 44.0f, 0.0f, 1.0f);
    const float stairY = Lerp(4.2f, HMR_CAVE_FLOOR, tClimb);
    y = Lerp(y, stairY, stairAlong * stairPerp);

    return y;
}

static float NmrHeightCb(float x, float z, void *ctx)
{
    (void)ctx;
    return NmrHeight(x, z);
}

bool SampleGroundSurfaceNuiMatRongMap(float x, float z, Vector3 *outPosition, Vector3 *outNormal)
{
    const float y = NmrHeight(x, z);
    if (outPosition) *outPosition = (Vector3){x, y, z};
    if (outNormal) {
        const float dx = NmrHeight(x + 0.8f, z) - NmrHeight(x - 0.8f, z);
        const float dz = NmrHeight(x, z + 0.8f) - NmrHeight(x, z - 0.8f);
        *outNormal = Vector3Normalize((Vector3){-dx, 1.6f, -dz});
    }
    return true;
}

float GetGroundHeightNuiMatRongMap(float x, float z)
{
    return NmrHeight(x, z);
}

static Vector3 NmrGrounded(float x, float z)
{
    return (Vector3){x, NmrHeight(x, z), z};
}

bool GetWaterInfoNuiMatRongMap(float x, float z, float *outSurfaceY, float *outWaterDepth)
{
    float along, perp;
    HmrCaveCoords(x, z, &along, &perp);
    if (along >= 42.0f) {
        if (outSurfaceY) *outSurfaceY = HMR_RIVER_Y;
        if (outWaterDepth) *outWaterDepth = fmaxf(0.2f, HMR_RIVER_Y - NmrHeight(x, z));
        return true;
    }
    return false;
}

void SetWaterInteractorNuiMatRongMap(Vector3 position, Vector3 velocity, float radius)
{
    (void)position; (void)velocity; (void)radius;
}

void AddWaterRippleNuiMatRongMap(Vector3 position, float radius, float intensity)
{
    (void)position; (void)radius; (void)intensity;
}

void NuiMatRong_ResolveCollision(Vector3 *pos, float agentRadius, float stepHeight, float *inOutGroundY)
{
    if (!pos) return;
    MapProp_ResolveSolidCollisions(&s_solids, pos, agentRadius, stepHeight, inOutGroundY, NmrHeightCb, NULL);
}

static Color NmrTerrainColor(float x, float y, float z, Vector3 normal)
{
    float along, perp;
    HmrCaveCoords(x, z, &along, &perp);
    const float grain = Clamp(0.5f + 0.18f * sinf(x * 0.08f + z * 0.05f) + 0.14f * cosf(z * 0.09f - x * 0.06f), 0.0f, 1.0f);
    const float slope = 1.0f - normal.y;
    const float cliff = NmrSmooth(0.16f, 0.42f, slope);
    Color grass = ColorLerp((Color){66, 102, 56, 255}, (Color){104, 124, 70, 255}, grain);
    const Color limestone = ColorLerp((Color){114, 118, 110, 255}, (Color){154, 152, 140, 255}, grain);
    Color col = ColorLerp(grass, limestone, cliff * 0.90f);
    // Cave stone floor shading inside Động Long Quang
    if (fabsf(along) < 22.0f && fabsf(perp) < 6.0f) {
        col = ColorLerp(col, (Color){116, 118, 112, 255}, 0.85f);
    }
    // Riverbank alluvial sand
    if (y < HMR_RIVER_Y + 0.9f) {
        col = ColorLerp(col, (Color){142, 132, 106, 255}, 0.65f);
    }
    return col;
}

static Model NmrCreateTerrain(void)
{
    Mesh mesh = {0};
    mesh.vertexCount = NMR_GRID_N * NMR_GRID_N;
    mesh.triangleCount = 2 * (NMR_GRID_N - 1) * (NMR_GRID_N - 1);
    mesh.vertices = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.texcoords = MemAlloc((unsigned int)mesh.vertexCount * 2u * sizeof(float));
    mesh.normals = MemAlloc((unsigned int)mesh.vertexCount * 3u * sizeof(float));
    mesh.colors = MemAlloc((unsigned int)mesh.vertexCount * 4u);
    mesh.indices = MemAlloc((unsigned int)mesh.triangleCount * 3u * sizeof(unsigned short));
    for (int r = 0; r < NMR_GRID_N; ++r) {
        for (int c = 0; c < NMR_GRID_N; ++c) {
            const int i = r * NMR_GRID_N + c;
            const float x = NMR_GRID_MIN + (float)c * NMR_GRID_STEP;
            const float z = NMR_GRID_MIN + (float)r * NMR_GRID_STEP;
            Vector3 pos, norm;
            SampleGroundSurfaceNuiMatRongMap(x, z, &pos, &norm);
            const Color col = NmrTerrainColor(x, pos.y, z, norm);
            mesh.vertices[i * 3] = pos.x; mesh.vertices[i * 3 + 1] = pos.y; mesh.vertices[i * 3 + 2] = pos.z;
            mesh.texcoords[i * 2] = (x - NMR_GRID_MIN) / (NMR_GRID_MAX - NMR_GRID_MIN);
            mesh.texcoords[i * 2 + 1] = (z - NMR_GRID_MIN) / (NMR_GRID_MAX - NMR_GRID_MIN);
            mesh.normals[i * 3] = norm.x; mesh.normals[i * 3 + 1] = norm.y; mesh.normals[i * 3 + 2] = norm.z;
            mesh.colors[i * 4] = col.r; mesh.colors[i * 4 + 1] = col.g; mesh.colors[i * 4 + 2] = col.b; mesh.colors[i * 4 + 3] = 255;
        }
    }
    unsigned short *idx = mesh.indices;
    for (int r = 0; r < NMR_GRID_N - 1; ++r) {
        for (int c = 0; c < NMR_GRID_N - 1; ++c) {
            const unsigned short a = (unsigned short)(r * NMR_GRID_N + c);
            const unsigned short b = (unsigned short)(a + 1);
            const unsigned short d = (unsigned short)(a + NMR_GRID_N);
            const unsigned short e = (unsigned short)(d + 1);
            *idx++ = a; *idx++ = d; *idx++ = b;
            *idx++ = b; *idx++ = d; *idx++ = e;
        }
    }
    UploadMesh(&mesh, false);
    return LoadModelFromMesh(mesh);
}

// ============================================================================
// Hang Mắt Rồng (Động Long Quang) — Walkable 3D Limestone Vaulted Through-Cave
// ============================================================================

static void DrawHangMatRongVault(void)
{
    const Texture2D stoneTex = VillageBake_IsShadow() ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const Color tint = s_lighting.current.propTint;

    // 1. Organic double-walled limestone karst tunnel arch (along = -19m SW .. +19m NE)
    //    Inner ceiling: width ~8.8m, height ~11.2m (iconic oval "Dragon Eye" silhouette!)
    //    Outer mountain shell: width ~26m, height ~18.5m, seamlessly merging into the hillside flanks!
    const int lenSegs = 14;
    const int arcSegs = 14;
    const float halfLen = 19.0f;

    Vector3 inRing[15][15];
    Vector3 outRing[15][15];
    for (int i = 0; i <= lenSegs; ++i) {
        const float u = (float)i / (float)lenSegs;
        const float along = Lerp(-halfLen, halfLen, u);
        // Slightly wider at the two open Dragon Eye mouths, majestic vaulted dome in the middle
        const float mouthFlare = 1.0f + 0.14f * (2.0f * u - 1.0f) * (2.0f * u - 1.0f);
        const float domeLift   = 1.0f + 0.12f * sinf(u * PI);
        for (int j = 0; j <= arcSegs; ++j) {
            const float v = (float)j / (float)arcSegs;
            const float theta = v * PI; // 0 = right wall (+perp), PI/2 = ceiling apex, PI = left wall (-perp)
            const float noiseIn  = 0.45f * sinf(along * 0.42f + theta * 3.0f) + 0.25f * cosf(along * 0.75f - theta * 5.0f);
            const float noiseOut = 1.15f * sinf(along * 0.24f + theta * 2.5f) + 0.65f * cosf(along * 0.48f + theta * 4.0f);

            const float inR_x = (4.6f * mouthFlare + noiseIn * 0.55f);
            const float inR_y = (10.8f * domeLift  + noiseIn * 0.65f);
            const float inPerp = cosf(theta) * inR_x;
            const float inY    = HMR_CAVE_FLOOR - 0.6f + sinf(theta) * inR_y;
            inRing[i][j] = HmrCaveToWorld(along, inY, inPerp);

            // Outer limestone headland shell (forms the rocky mountain ridge above the cave)
            const float outR_x = (15.5f + noiseOut * 1.4f) * (0.86f + 0.14f * sinf(u * PI));
            const float outR_y = (17.2f + noiseOut * 1.2f) * (0.84f + 0.16f * sinf(u * PI));
            const float outPerp = cosf(theta) * outR_x;
            const float outY    = HMR_CAVE_FLOOR - 2.2f + sinf(theta) * outR_y;
            outRing[i][j] = HmrCaveToWorld(along, outY, outPerp);
        }
    }

    for (int i = 0; i < lenSegs; ++i) {
        const float u0 = (float)i / (float)lenSegs;
        const float u1 = (float)(i + 1) / (float)lenSegs;
        // Natural cavern lighting gradient: brighter near the two Dragon Eye mouths, cool deep rock inside
        const float depthShade0 = 0.52f + 0.48f * fabsf(2.0f * u0 - 1.0f);
        const float depthShade1 = 0.52f + 0.48f * fabsf(2.0f * u1 - 1.0f);

        for (int j = 0; j < arcSegs; ++j) {
            const float v0 = (float)j / (float)arcSegs;
            const float v1 = (float)(j + 1) / (float)arcSegs;

            // Inner vaulted cave ceiling & walls (facing inward toward the player!)
            const Vector3 ia = inRing[i][j], ib = inRing[i + 1][j], ic = inRing[i + 1][j + 1], id = inRing[i][j + 1];
            const Vector3 nIn = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(id, ia), Vector3Subtract(ib, ia)));
            const Color cIn0 = VillageKit_FaceTint(ColorTint((Color){(unsigned char)(146 * depthShade0), (unsigned char)(148 * depthShade0), (unsigned char)(138 * depthShade0), 255}, tint), nIn);
            const Color cIn1 = VillageKit_FaceTint(ColorTint((Color){(unsigned char)(146 * depthShade1), (unsigned char)(148 * depthShade1), (unsigned char)(138 * depthShade1), 255}, tint), nIn);
            VillageBake_EmitQuad(stoneTex, false,
                                 ia, (Vector2){u0 * 9.0f, v0 * 5.0f}, cIn0,
                                 id, (Vector2){u0 * 9.0f, v1 * 5.0f}, cIn0,
                                 ic, (Vector2){u1 * 9.0f, v1 * 5.0f}, cIn1,
                                 ib, (Vector2){u1 * 9.0f, v0 * 5.0f}, cIn1);

            // Outer limestone mountain shell (facing outward to sky & Sông Mã!)
            const Vector3 oa = outRing[i][j], ob = outRing[i + 1][j], oc = outRing[i + 1][j + 1], od = outRing[i][j + 1];
            const Vector3 nOut = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(od, oa), Vector3Subtract(ob, oa)));
            // Mossy limestone top blending into weathered gray-beige karst cliff sides
            const Color baseOut = (nOut.y > 0.55f) ? (Color){82, 108, 66, 255} : (Color){136, 138, 128, 255};
            const Color cOut = VillageKit_FaceTint(ColorTint(baseOut, tint), nOut);
            VillageBake_EmitQuad(stoneTex, false,
                                 oa, (Vector2){u0 * 10.0f, v0 * 6.0f}, cOut,
                                 od, (Vector2){u0 * 10.0f, v1 * 6.0f}, cOut,
                                 oc, (Vector2){u1 * 10.0f, v1 * 6.0f}, cOut,
                                 ob, (Vector2){u1 * 10.0f, v0 * 6.0f}, cOut);
        }
    }

    // Close the thick rocky cave-mouth rims at both Dragon Eye openings (SW i=0 and NE i=lenSegs)
    for (int end = 0; end < 2; ++end) {
        const int idx = (end == 0) ? 0 : lenSegs;
        const Vector3 nEnd = (end == 0) ? (Vector3){-kAxisX, 0.0f, -kAxisZ} : (Vector3){kAxisX, 0.0f, kAxisZ};
        const Color cRim = VillageKit_FaceTint(ColorTint((Color){128, 130, 120, 255}, tint), nEnd);
        for (int j = 0; j < arcSegs; ++j) {
            const Vector3 a = inRing[idx][j], b = inRing[idx][j + 1];
            const Vector3 c = outRing[idx][j + 1], d = outRing[idx][j];
            if (end == 0) {
                VillageBake_EmitQuad(stoneTex, false, a, (Vector2){0,0}, cRim, d, (Vector2){0,1}, cRim, c, (Vector2){1,1}, cRim, b, (Vector2){1,0}, cRim);
            } else {
                VillageBake_EmitQuad(stoneTex, false, a, (Vector2){0,0}, cRim, b, (Vector2){1,0}, cRim, c, (Vector2){1,1}, cRim, d, (Vector2){0,1}, cRim);
            }
        }
    }

    // 2. Hanging limestone stalactites (nhũ đá) along the vaulted ceiling & stalagmites along edges
    const Color stalCol = ColorTint((Color){156, 152, 136, 255}, tint);
    for (int k = 0; k < 28; ++k) {
        const uint32_t s = 8101u + (uint32_t)k * 43u;
        const float along = Lerp(-16.5f, 16.5f, NmrHash(s));
        const float perp  = Lerp(-2.8f, 2.8f, NmrHash(s + 11u));
        const float len   = 1.2f + 2.4f * NmrHash(s + 23u);
        const float rTop  = 0.22f + 0.28f * NmrHash(s + 31u);
        const float ceilY = HMR_CAVE_FLOOR + 10.6f * sqrtf(fmaxf(0.15f, 1.0f - (perp / 4.8f) * (perp / 4.8f)));
        const Vector3 top = HmrCaveToWorld(along, ceilY + 0.2f, perp);
        const Vector3 tip = HmrCaveToWorld(along, ceilY - len, perp);
        VillageBake_EmitCylinderEx(top, tip, rTop, 0.03f, 7, stalCol);
    }

    // 3. Hệ thống Bia Ma Nhai (carved imperial poems on cave walls: Lê Thánh Tông 1478, Lê Hiến Tông 1501)
    const Color steleFrame = ColorTint((Color){96, 98, 92, 255}, tint);
    const Color steleFace  = ColorTint((Color){168, 162, 144, 255}, tint);
    static const float kBiaAlong[4] = {-9.5f, -2.0f, 5.5f, 11.0f};
    for (int b = 0; b < 4; ++b) {
        const float side = (b % 2 == 0) ? -4.1f : 4.1f;
        const Vector3 p = HmrCaveToWorld(kBiaAlong[b], HMR_CAVE_FLOOR + 1.4f, side);
        VillageKit_DrawFinishBox(VK_TEX_STONE, p.x, p.y, p.z, 1.65f, 2.25f, 0.55f, steleFrame, steleFrame);
        VillageKit_DrawFinishBox(VK_TEX_STONE, p.x, p.y + 0.18f, p.z, 1.32f, 1.85f, 0.62f, steleFace, steleFace);
    }

    // 4. Ancient stone incense altar (bàn thờ đá cổ) & stone lanterns inside Động Long Quang
    const Vector3 altar = HmrCaveToWorld(0.0f, HMR_CAVE_FLOOR, -2.8f);
    VillageKit_DrawFinishBox(VK_TEX_STONE, altar.x, altar.y, altar.z, 2.2f, 0.95f, 1.1f, steleFrame, steleFrame);
    VillageBake_EmitCylinder((Vector3){altar.x, altar.y + 0.95f, altar.z}, 0.22f, 0.16f, 0.28f, 10, ColorTint((Color){82, 86, 74, 255}, tint));
    VillageKit_DrawStoneLantern(HmrCaveToWorld(-14.0f, HMR_CAVE_FLOOR, -3.2f));
    VillageKit_DrawStoneLantern(HmrCaveToWorld( 14.0f, HMR_CAVE_FLOOR,  3.2f));
    VillageKit_DrawAncientPaving(HmrCaveToWorld(0.0f, HMR_CAVE_FLOOR + 0.04f, 0.0f), 45.0f, 38.0f, 6.8f, VK_PAVING_DINH_FLAGSTONE, 921u);
}

static void DrawHangMatRongStairsAndTerrace(void)
{
    // 1. Carved Thanh Hóa bluestone staircase properly aligned along the 45° SW -> NE axis
    const Texture2D stoneTex = VillageBake_IsShadow() ? (Texture2D){0} : VillageKit_GetTexture(VK_TEX_STONE);
    const Color topCol = VillageKit_FaceTint(ColorTint((Color){154, 156, 146, 255}, s_lighting.current.propTint), (Vector3){0,1,0});
    const Color riserCol = VillageKit_FaceTint(ColorTint((Color){118, 120, 112, 255}, s_lighting.current.propTint), (Vector3){-kAxisX, 0, -kAxisZ});
    const int steps = 44;
    const float halfW = 2.1f;
    for (int i = 0; i < steps; ++i) {
        const float a0 = Lerp(-66.0f, -20.5f, (float)i / (float)steps);
        const float a1 = Lerp(-66.0f, -20.5f, (float)(i + 1) / (float)steps);
        const Vector3 mid = HmrCaveToWorld(0.5f * (a0 + a1), 0.0f, 0.0f);
        const float y = NmrHeight(mid.x, mid.z) + 0.14f;
        const Vector3 tl = HmrCaveToWorld(a0, y, -halfW), tr = HmrCaveToWorld(a0, y, halfW);
        const Vector3 bl = HmrCaveToWorld(a1, y, -halfW), br = HmrCaveToWorld(a1, y, halfW);
        const Vector3 fl = HmrCaveToWorld(a0, y - 0.55f, -halfW), fr = HmrCaveToWorld(a0, y - 0.55f, halfW);
        VillageBake_EmitQuad(stoneTex, false, tl, (Vector2){0,0}, topCol, tr, (Vector2){2,0}, topCol, br, (Vector2){2,1}, topCol, bl, (Vector2){0,1}, topCol);
        VillageBake_EmitQuad(stoneTex, false, fl, (Vector2){0,0}, riserCol, fr, (Vector2){2,0}, riserCol, tr, (Vector2){2,0.5f}, riserCol, tl, (Vector2){0,0.5f}, riserCol);
    }
    const Vector3 l1 = HmrCaveToWorld(-44.0f, 0.0f, -2.8f);
    const Vector3 l2 = HmrCaveToWorld(-24.0f, 0.0f,  2.8f);
    VillageKit_DrawStoneLantern(NmrGrounded(l1.x, l1.z));
    VillageKit_DrawStoneLantern(NmrGrounded(l2.x, l2.z));

    // 2. Vọng Giang Terrace & viewing pavilion outside Mắt Trái (NE mouth) overlooking Sông Mã
    const Vector3 nePos = HmrCaveToWorld(23.0f, HMR_CAVE_FLOOR, 0.0f);
    VillageKit_DrawAncientPaving(nePos, 45.0f, 10.0f, 12.0f, VK_PAVING_DINH_FLAGSTONE, 941u);
    const Vector3 pavPos = HmrCaveToWorld(22.0f, HMR_CAVE_FLOOR, 7.5f);
    VillageKit_DrawPavilion(pavPos, 45.0f, 2.8f, 2.8f, true);
    VillageKit_DrawStoneLantern(HmrCaveToWorld(24.5f, HMR_CAVE_FLOOR, -4.5f));
    VillageKit_DrawStoneLantern(HmrCaveToWorld(24.5f, HMR_CAVE_FLOOR,  4.5f));
}

static void NmrCreateRocks(void)
{
    s_rocks = MapProp_CreateRockSystem("assets/textures/rock_diffuse.png",
                                       "assets/textures/rock_normal.png",
                                       "assets/textures/rock_roughness.png", 140);
    // Broad natural limestone karst boulders clothing the Hàm Rồng headland & river cliff
    for (int i = 0; i < 110; ++i) {
        const uint32_t s = 5100u + (uint32_t)i * 41u;
        const float x = Lerp(-115.0f, 95.0f, NmrHash(s));
        const float z = Lerp(-95.0f, 115.0f, NmrHash(s + 11u));
        float along, perp;
        HmrCaveCoords(x, z, &along, &perp);
        // Keep the cave interior, both mouths, and SW staircase completely clear
        if (along > -68.0f && along < 28.0f && fabsf(perp) < 8.5f) continue;
        if (along > 52.0f) continue;
        Vector3 p = NmrGrounded(x, z);
        p.y -= 0.35f;
        const float r = 1.6f + 3.4f * NmrHash(s + 23u);
        const float h = r * (0.55f + 0.35f * NmrHash(s + 31u));
        MapProp_AddRockItem(&s_rocks, p, r, h, 360.0f * NmrHash(s + 41u),
                            (i % 3 == 0) ? MAP_ROCK_GRANITE : MAP_ROCK_BOULDER);
    }
}

static void NmrCreateForest(void)
{
    MapTreePlacement *trees = MemAlloc(420u * sizeof(MapTreePlacement));
    int count = 0;
    for (int i = 0; i < 760 && count < 400; ++i) {
        const uint32_t s = 7701u + (uint32_t)i * 53u;
        const float x = Lerp(-140.0f, 110.0f, NmrHash(s));
        const float z = Lerp(-110.0f, 140.0f, NmrHash(s + 7u));
        float along, perp;
        HmrCaveCoords(x, z, &along, &perp);
        if (along > -70.0f && along < 30.0f && fabsf(perp) < 12.5f) continue;
        if (along > 40.0f) continue;
        Vector3 pos, norm;
        SampleGroundSurfaceNuiMatRongMap(x, z, &pos, &norm);
        if (norm.y < 0.70f || pos.y < HMR_RIVER_Y + 1.0f) continue;
        const float scale = 0.88f + 0.55f * NmrHash(s + 19u);
        trees[count++] = (MapTreePlacement){
            .position = pos, .scaleXZ = scale, .scaleY = scale * (0.92f + 0.22f * NmrHash(s + 23u)),
            .rotationDeg = 360.0f * NmrHash(s + 29u), .phase = NmrHash(s + 37u),
            .canopyTint = ColorLerp((Color){196, 214, 186, 255}, (Color){236, 240, 214, 255}, NmrHash(s + 43u)),
            .archetype = (s % 5u == 0) ? MAP_TREE_BAMBOO : ((s % 2u == 0) ? MAP_TREE_VALLEY_BROADLEAF : MAP_TREE_MEADOW_OAK),
        };
    }
    s_forest = MapProp_CreateTreeSystem(trees, count, NULL, (Vector3){0}, 280.0f);
    MemFree(trees);
}

static void DrawNmrGroupCb(void *idxPtr);

static const VillageSceneGroup kNmrGroups[] = {
    {{{-36, 18, -36}, {36, 44, 36}}, DrawNmrGroupCb, NULL, (void *)(intptr_t)0, {0.0f, 23.8f, 0.0f, 0.0f}},
    {{{-60, 2, -32},  {34, 30, 60}}, DrawNmrGroupCb, NULL, (void *)(intptr_t)1, {16.0f, 23.2f, -16.0f, -16.0f}},
};

enum { NMR_GROUP_COUNT = (int)(sizeof(kNmrGroups) / sizeof(kNmrGroups[0])) };

static void DrawNmrGroupCb(void *idxPtr)
{
    static void (*const kFns[NMR_GROUP_COUNT])(void) = {
        DrawHangMatRongVault, DrawHangMatRongStairsAndTerrace,
    };
    const int idx = (int)(intptr_t)idxPtr;
    if (idx >= 0 && idx < NMR_GROUP_COUNT && kFns[idx]) kFns[idx]();
}

static void NmrSyncVillageContext(bool shadowPass)
{
    const VillageKitContext ctx = {
        .propTint = s_lighting.current.propTint,
        .nightFactor = s_lighting.current.night,
        .timeSec = s_time,
        .shadowPass = shadowPass,
        .sunDirection = s_lighting.current.sunDirection,
        .directLight = s_lighting.current.direct,
    };
    VillageKit_SetContext(&ctx);
}

static void NmrBeforeBakeCb(bool shadowPass, void *ctx)
{
    (void)ctx;
    NmrSyncVillageContext(shadowPass);
}

static void NmrDrawCasters(Shader depth, bool staticPass)
{
    if (!s_ready || depth.id == 0) return;
    NmrSyncVillageContext(true);
    const Matrix lightVP = EnvShadow_GetActiveLightVP();
    VillageScene_DrawShadowCasters(&s_scene, depth, staticPass, lightVP, s_staticShader.shader.id != 0);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxInLight(s_landmarks[i].bounds, lightVP))
            MapProp_DrawLandmarkTree(&s_landmarks[i], WHITE, (Shader){0}, depth, staticPass);
    }
    MapProp_DrawRockSystemShadowCasters(&s_rocks, depth);
    if (s_forest.ready) MapProp_DrawTreeSystemShadowCasters(&s_forest, depth, s_time, (Vector2){0.72f, 0.45f}, 0.24f);
}

static void NmrShadowCasterCb(Shader depth, void *user)
{
    (void)user;
    NmrDrawCasters(depth, false);
}

void NuiMatRong_PrepareFrame(Camera3D camera)
{
    s_camera = camera;
    s_cameraValid = true;
    for (int i = 0; i < 2; ++i) MapProp_PrepareLandmarkTree(&s_landmarks[i], camera);
    EnvShadow_SetFocus(camera.target, 34.0f);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, NmrBeforeBakeCb, NULL);
    if (s_ready && EnvShadow_NeedsStaticCapture()) {
        EnvShadow_BeginStaticCapture((Vector3){0.0f, 24.0f, 0.0f}, 110.0f);
        if (EnvShadow_IsCapturing()) {
            NmrDrawCasters(EnvShadow_GetDepthShader(), true);
            EnvShadow_EndStaticCapture();
        }
    }
    if (s_forest.ready) MapProp_PrepareTreeSystem(&s_forest, camera);
}

void InitNuiMatRongMap(void)
{
    UnloadNuiMatRongMap();
    VillageKit_Init();
    VillageScene_Init(&s_scene, kNmrGroups, NMR_GROUP_COUNT);
    s_terrainShader = MapSurface_LoadShader("#define MAP_SURFACE_TERRAIN 1\n", false);
    s_staticShader  = MapSurface_LoadShader("#define MAP_SURFACE_VILLAGE 1\n", false);
    s_batchShader   = MapSurface_LoadShader("#define MAP_SURFACE_BATCH 1\n", true);
    s_treeShader    = MapSurface_LoadShader("#define MAP_SURFACE_TREE 1\n", false);

    s_terrain = NmrCreateTerrain();
    s_ready = s_terrain.meshCount > 0;
    s_time = 0.0f;
    s_solids.count = 0;
    // Spawn at foot of the SW carved staircase looking up at the Southwest Dragon Eye mouth!
    s_focus = NmrGrounded(-46.0f, 46.0f);
    s_cameraValid = false;

    if (s_ready) {
        s_terrainGrain = MapProp_BakeTerrainMaskTexture(&(MapTerrainMaskBakeConfig){
            .width = 1024, .height = 1024,
            .minX = NMR_GRID_MIN, .maxX = NMR_GRID_MAX, .minZ = NMR_GRID_MIN, .maxZ = NMR_GRID_MAX,
            .grainImagePath = "assets/textures/grass_ground_diffuse.png",
        });
        if (s_terrainGrain.id && s_terrain.materialCount > 0)
            SetMaterialTexture(&s_terrain.materials[0], MATERIAL_MAP_DIFFUSE, s_terrainGrain);

        NmrCreateRocks();
        NmrCreateForest();
        // Ancient banyans framing the SW staircase base & NE cliffside terrace
        s_landmarks[0] = MapProp_BakeLandmarkTreeLods(NmrGrounded(-52.0f, 36.0f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 1.05f, .seed = 3109u,
            .barkStyle = MAP_BARK_MOSSY, .sampleGroundY = NmrHeightCb,
        });
        s_landmarks[1] = MapProp_BakeLandmarkTreeLods(NmrGrounded(8.0f, -26.0f), (MapLandmarkTreeConfig){
            .style = MAP_LANDMARK_TREE_BANYAN, .scale = 0.95f, .seed = 6217u,
            .barkStyle = MAP_BARK_FURROWED, .sampleGroundY = NmrHeightCb,
        });
        // Broad Sông Mã river flowing past the Northeast cliff base of Hàm Rồng
        s_songMa = MapProp_CreateWaterPatch(
            (Vector3){72.0f, HMR_RIVER_Y, -72.0f}, 180.0f, 180.0f,
            MapProp_DefaultPondWaterConfig((Vector3){72.0f, HMR_RIVER_Y, -72.0f}, 90.0f, 90.0f, -1.8f, 8911u));
        s_sky = MapProp_CreateSkyDome();
        MapMist_Init(&s_mist);
        MapMist_AddVolume(&s_mist, (MapMistVolumeDesc){
            .position = {58.0f, 3.6f, -58.0f}, .extents = {72.0f, 3.0f, 72.0f},
            .color = {232, 238, 240, 255}, .density = 0.016f, .edgeSoftness = 0.72f,
            .advectSpeed = 0.14f, .advectNoiseScale = 0.20f, .advectStrength = 0.48f,
        });
    }

    // Solid colliders for cave side walls so player walks cleanly through the vaulted tunnel
    for (int i = -3; i <= 3; ++i) {
        const float along = (float)i * 5.2f;
        const Vector3 wl = HmrCaveToWorld(along, HMR_CAVE_FLOOR, -5.6f);
        const Vector3 wr = HmrCaveToWorld(along, HMR_CAVE_FLOOR,  5.6f);
        MapProp_AddSolidCollider(&s_solids, wl.x, wl.z, 2.2f, 2.2f, HMR_CAVE_FLOOR + 11.0f, true);
        MapProp_AddSolidCollider(&s_solids, wr.x, wr.z, 2.2f, 2.2f, HMR_CAVE_FLOOR + 11.0f, true);
    }

    MapManager_SetActiveMetadata(&(MapSpatialMetadata){
        .spawnPoint = s_focus,
        .arenaCenter = {0.0f, 0.0f, 0.0f},
        .arenaRadius = 155.0f,
        .hasPlayableRect = true,
        .minX = NMR_GRID_MIN + 10.0f, .maxX = NMR_GRID_MAX - 10.0f,
        .minZ = NMR_GRID_MIN + 10.0f, .maxZ = NMR_GRID_MAX - 10.0f,
    });
    MapManager_RegisterCollisionHooks("NUI_MAT_RONG", NuiMatRong_ResolveCollision);
    Environment_SetTimeOfDaySpeed(0.0f);
    MapLighting_Init(&s_lighting, kNmrLighting, 1);
    MapLighting_SetPhase(&s_lighting, 0, false, &s_sky);
    MapLighting_Apply(&s_lighting, &s_sky);
    VillageScene_Sync(&s_scene, &s_lighting, NULL, NULL, NmrBeforeBakeCb, NULL);
    EnvShadow_SetFocus(s_focus, 34.0f);
    if (s_ready) EnvShadow_SetMapCasterCallback(NmrShadowCasterCb, NULL);
}

void UpdateNuiMatRongMap(float dt)
{
    if (!s_ready || !isfinite(dt) || dt < 0.0f) return;
    s_time += dt;
    MapLighting_Update(&s_lighting, dt, &s_sky);
    if (s_songMa.ready) {
        MapProp_UpdateWaterSurface(&s_songMa, dt);
        MapProp_PrepareWaterSurface(&s_songMa);
    }
}

void DrawNuiMatRongMap(void)
{
    if (!s_ready) return;
    const Vector3 eye = s_cameraValid ? s_camera.position : s_focus;
    const Color tint = s_lighting.current.propTint;
    const MapSurfaceLightingState surfaceState = MapLighting_GetSurfaceState(&s_lighting);
    const bool useBaked = (s_staticShader.shader.id != 0);

    VillageScene_DrawOpaque(&s_scene, eye, s_staticShader, &surfaceState, 0, useBaked);

    MapSurface_Begin(s_treeShader, &surfaceState, 0, false);
    for (int i = 0; i < 2; ++i) {
        if (MapProp_IsBoxVisible(s_landmarks[i].bounds))
            MapProp_DrawLandmarkTree(&s_landmarks[i], tint, s_treeShader.shader, (Shader){0}, false);
    }
    if (s_treeShader.shader.id) EndShaderMode();

    MapProp_DrawRockSystem(&s_rocks, false);

    MapSurface_Begin(s_terrainShader, &surfaceState, 0, false);
    const MapSurfaceTerrainParams tp = {
        .minX = NMR_GRID_MIN, .maxX = NMR_GRID_MAX, .minZ = NMR_GRID_MIN, .maxZ = NMR_GRID_MAX,
    };
    MapSurface_SetTerrainParams(s_terrainShader, &tp);
    if (s_terrain.materialCount > 0) s_terrain.materials[0].shader = s_terrainShader.shader;
    DrawModel(s_terrain, (Vector3){0}, 1.0f, tint);
    if (s_terrainShader.shader.id) EndShaderMode();

    NmrSyncVillageContext(false);
    VillageScene_DrawOverlayAndDynamic(&s_scene, s_staticShader, s_batchShader, &surfaceState, 0, useBaked);

    if (s_forest.ready) MapProp_DrawTreeSystem(&s_forest, s_time, (Vector2){0.72f, 0.45f}, 0.24f);
    MapProp_DrawSkyDome(&s_sky);
}

void DrawTransparentNuiMatRongMap(void)
{
    if (!s_ready) return;
    if (s_songMa.ready) MapProp_DrawWaterOverlay(&s_songMa, s_time);
}

void UnloadNuiMatRongMap(void)
{
    if (s_ready) {
        EnvShadow_SetMapCasterCallback(NULL, NULL);
        MapLighting_RestoreDefaults();
        MapMist_Unload(&s_mist);
        UnloadModel(s_terrain);
    }
    VillageScene_Unload(&s_scene);
    MapProp_UnloadSkyDome(&s_sky);
    for (int i = 0; i < 2; ++i) MapProp_UnloadLandmarkTree(&s_landmarks[i]);
    if (s_terrainGrain.id != 0) UnloadTexture(s_terrainGrain);
    s_terrainGrain = (Texture2D){0};
    MapProp_UnloadRockSystem(&s_rocks);
    MapProp_UnloadTreeSystem(&s_forest);
    s_forest = (MapTreeSystem){0};
    MapProp_UnloadWaterSurface(&s_songMa);
    s_terrain = (Model){0};
    s_ready = false;
    s_solids.count = 0;
    s_cameraValid = false;
}

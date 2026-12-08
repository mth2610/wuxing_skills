// ============================================================================
// vc_stone_formation_zone.inl — Hậu Thổ Trấn Nhạc Trận: AAA Octagonal Zone
//
// Strictly ground-hugging (y < 0.15m above terrain) for 35° camera readability:
// - 8 sculpted multi-faceted basalt monolith rim stones with stepped outer
//   buttresses, chamfered bevels, and carved central ridges (y <= 0.13m)
// - Ground fissures and eight inlaid trigrams around an open combat area.
// - Each pulse runs through the inlay and parts nearby grass.
// ============================================================================

#ifndef VC_STONE_FORMATION_ZONE_INL
#define VC_STONE_FORMATION_ZONE_INL

#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "core/composition/visual_composer.h"
#include "core/material/material_system.h"
#include "core/wind/wind_system.h"
#include "maps/map_manager.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#define VC_STONE_ZONE_MAX_INSTANCES 8

typedef struct {
    bool active;
    int id;
    Vector3 center;
    float radius;
    float elapsed;
    float duration;
    float pulse01;
    bool stopping;
    float fadeTimer;
    int fractureHandle[2];
} VC_StoneZoneInstance;

static VC_StoneZoneInstance s_stoneZones[VC_STONE_ZONE_MAX_INSTANCES];
static int s_stoneZoneNextId = 1;

/* Sculpted multi-faceted basalt border monolith (stepped outer buttress + beveled ridge, y <= 0.13m) */
static void StoneZone_ClearFractures(VC_StoneZoneInstance *inst)
{
    for (int i = 0; i < 2; i++) {
        if (inst->fractureHandle[i] > 0) VFX_KillEarthCrack(inst->fractureHandle[i]);
        inst->fractureHandle[i] = 0;
    }
}

static void StoneZone_DrawInlay(const VC_StoneZoneInstance *inst, float fade)
{
    static const unsigned int trigrams[8] = {7, 3, 5, 1, 0, 4, 2, 6};
    float r = inst->radius;
    Shader fracture = EarthFracture_Begin();
    rlBegin(RL_QUADS);
    for (int side = 0; side < 8; side++) {
        float angle = ((float)side + 0.5f) * PI / 4.0f;
        Vector2 outward = {sinf(angle), cosf(angle)};
        Vector2 tangent = {outward.y, -outward.x};
        float stagger = Clamp((inst->elapsed - (float)side * 0.028f) / 0.26f, 0.0f, 1.0f);
        float shimmer = inst->pulse01 * (0.76f + 0.24f * cosf(angle + inst->elapsed * 5.0f));
        Color bronze = Fade(ColorLerp((Color){126, 98, 65, 255},
                                      (Color){219, 174, 109, 255}, shimmer),
                            fade * stagger * (0.64f + 0.36f * shimmer));
        for (int bar = 0; bar < 3; bar++) {
            bool broken = (trigrams[side] & (1u << bar)) == 0;
            float radial = r * (0.67f + (float)bar * 0.052f);
            for (int segment = 0; segment < (broken ? 2 : 1); segment++) {
                float start = broken && segment == 1 ? 0.030f : -0.100f;
                float end = broken && segment == 0 ? -0.030f : 0.100f;
                for (int corner = 0; corner < 4; corner++) {
                    float u = r * ((corner == 0 || corner == 3) ? start : end);
                    float v = radial + r * (corner < 2 ? -0.008f : 0.008f);
                    Vector3 p = {inst->center.x + outward.x * v + tangent.x * u, 0.0f,
                                 inst->center.z + outward.y * v + tangent.y * u};
                    p.y = EarthFracture_ReceiverY(p.x, p.z) + 0.016f;
                    EarthFracture_Vertex(p, bronze, corner < 2 ? -0.42f : 0.42f, u + v);
                }
            }
        }
    }
    rlEnd();
    EarthFracture_End(fracture);
}

static void StoneZone_DrawSculptedBorderSlab(float length, float width, float height, int seed) {
    float hl = length * 0.5f;
    float hw = width * 0.5f;
    float th = fminf(0.13f, height); /* strictly < 0.15m */
    float midH = th * 0.62f;
    float j = ((seed & 1) ? 1.04f : 0.96f);

    /* Base octagonal footprint (6 vertices) */
    Vector3 base[6] = {
        { -hl * 0.96f, 0.0f, -hw * 0.65f },
        {  0.0f,       0.0f, -hw * 1.15f * j },
        {  hl * 0.96f, 0.0f, -hw * 0.65f },
        {  hl * 0.88f, 0.0f,  hw * 0.72f },
        {  0.0f,       0.0f,  hw * 0.95f },
        { -hl * 0.88f, 0.0f,  hw * 0.72f }
    };
    /* Chamfered mid tier */
    Vector3 mid[6] = {
        { -hl * 0.80f, midH, -hw * 0.45f },
        {  0.0f,       midH, -hw * 0.82f * j },
        {  hl * 0.80f, midH, -hw * 0.45f },
        {  hl * 0.74f, midH,  hw * 0.50f },
        {  0.0f,       midH,  hw * 0.66f },
        { -hl * 0.74f, midH,  hw * 0.50f }
    };
    /* Chiseled dorsal crest ridge */
    Vector3 ridgeL = { -hl * 0.52f, th, 0.0f };
    Vector3 ridgeC = {  0.0f,       th * 1.08f, -hw * 0.08f };
    Vector3 ridgeR = {  hl * 0.52f, th, 0.0f };

    float variation = (float)(seed & 31) * 0.173f;
    rlCheckRenderBatchLimit(63);
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < 6; i++) {
        int ni = (i + 1) % 6;
        EarthStone_EmitFace(base[i], mid[ni], base[ni], variation);
        EarthStone_EmitFace(base[i], mid[i], mid[ni], variation);
    }
    /* Top chiseled facets */
    EarthStone_EmitFace(mid[0], ridgeC, mid[1], variation);
    EarthStone_EmitFace(mid[0], ridgeL, ridgeC, variation);
    EarthStone_EmitFace(mid[1], ridgeR, mid[2], variation);
    EarthStone_EmitFace(mid[1], ridgeC, ridgeR, variation);
    EarthStone_EmitFace(mid[2], ridgeR, mid[3], variation);
    EarthStone_EmitFace(mid[3], ridgeC, mid[4], variation);
    EarthStone_EmitFace(mid[3], ridgeR, ridgeC, variation);
    EarthStone_EmitFace(mid[4], ridgeL, mid[5], variation);
    EarthStone_EmitFace(mid[4], ridgeC, ridgeL, variation);
    EarthStone_EmitFace(mid[5], ridgeL, mid[0], variation);
    rlEnd();
}

int VFX_StoneFormationZone_Spawn(Vector3 center, float radius, float duration) {
    int slot = -1;
    for (int i = 0; i < VC_STONE_ZONE_MAX_INSTANCES; i++) {
        if (!s_stoneZones[i].active) { slot = i; break; }
    }
    if (slot < 0) slot = 0;

    VC_StoneZoneInstance *inst = &s_stoneZones[slot];
    StoneZone_ClearFractures(inst);
    memset(inst, 0, sizeof(*inst));
    inst->active = true;
    inst->id = s_stoneZoneNextId++;
    inst->center = center;
    inst->radius = (radius > 0.5f) ? radius : 4.0f;
    inst->elapsed = 0.0f;
    inst->duration = (duration > 0.2f) ? duration : 5.0f;
    inst->pulse01 = 1.0f;
    inst->stopping = false;
    inst->fadeTimer = 0.0f;

    VFX_EarthCrackConfig crack = VFX_EarthCrack_DefaultConfig();
    crack.spreadDuration = 0.31f;
    crack.holdDuration = fmaxf(0.10f, inst->duration - 0.48f);
    crack.fadeDuration = 0.45f;
    crack.depth = 0.033f;
    crack.jaggedness = 0.14f;
    crack.subBranchDensity = 0;
    crack.windShockwave = false;
    crack.veinGlowIntensity = 0.37f;
    for (int side = 0; side < 2; side++) {
        Vector3 path[5];
        for (int point = 0; point < 5; point++) {
            float angle = (float)point * (side == 0 ? PI / 4.0f : -PI / 4.0f);
            float r = inst->radius * 0.94f;
            path[point] = (Vector3){center.x + sinf(angle) * r, center.y, center.z + cosf(angle) * r};
        }
        inst->fractureHandle[side] = VFX_ComposeEarthCrackPath(path, 5, 0.17f, &crack);
    }

    Wind_SpawnRadialBlast(center, inst->radius * 1.15f, 4.5f, 0.25f);
    return inst->id;
}

static VC_StoneZoneInstance *StoneZone_Find(int handle) {
    if (handle <= 0) return NULL;
    for (int i = 0; i < VC_STONE_ZONE_MAX_INSTANCES; i++) {
        if (s_stoneZones[i].active && s_stoneZones[i].id == handle) {
            return &s_stoneZones[i];
        }
    }
    return NULL;
}

void VFX_StoneFormationZone_SetPulse(int handle, float pulse01) {
    VC_StoneZoneInstance *inst = StoneZone_Find(handle);
    if (!inst) return;
    if (pulse01 < 0.0f) pulse01 = 0.0f;
    if (pulse01 > 1.0f) pulse01 = 1.0f;
    inst->pulse01 = pulse01;
    if (pulse01 >= 0.85f) {
        Wind_SpawnRadialBlast(inst->center, inst->radius * 1.05f, 2.8f, 0.20f);
    }
}

void VFX_StoneFormationZone_Stop(int handle) {
    VC_StoneZoneInstance *inst = StoneZone_Find(handle);
    if (!inst) return;
    if (!inst->stopping) {
        inst->stopping = true;
        inst->fadeTimer = 0.35f;
    }
}

void VFX_StoneFormationZone_Kill(int handle) {
    VC_StoneZoneInstance *inst = StoneZone_Find(handle);
    if (!inst) return;
    StoneZone_ClearFractures(inst);
    inst->active = false;
}

void VC_StoneFormationZone_Update(float dt) {
    for (int i = 0; i < VC_STONE_ZONE_MAX_INSTANCES; i++) {
        VC_StoneZoneInstance *inst = &s_stoneZones[i];
        if (!inst->active) continue;
        inst->elapsed += dt;
        inst->pulse01 = fmaxf(0.0f, inst->pulse01 - dt * 1.8f);
        if (inst->stopping) {
            inst->fadeTimer -= dt;
            if (inst->fadeTimer <= 0.0f) VFX_StoneFormationZone_Kill(inst->id);
        } else if (inst->elapsed >= inst->duration) {
            inst->stopping = true;
            inst->fadeTimer = 0.35f;
        }
    }
}

void VC_StoneFormationZone_Draw3D(Camera3D cam) {
    for (int i = 0; i < VC_STONE_ZONE_MAX_INSTANCES; i++) {
        const VC_StoneZoneInstance *inst = &s_stoneZones[i];
        if (!inst->active) continue;

        float fade01 = inst->stopping ? fmaxf(0.0f, inst->fadeTimer / 0.35f) : 1.0f;
        if (fade01 <= 0.01f) continue;

        float r = inst->radius;
        float slabLen = 2.0f * r * tanf(PI / 8.0f) * 0.90f;

        /* 1. 8 sculpted low-profile octagonal monolith border slabs (staggered rise, y <= 0.13m) */
        EarthStone_Begin(cam, (Color){111, 102, 85, 255}, (Color){165, 141, 96, 255},
                         0.48f, 0.20f, 0.20f + inst->pulse01 * 0.30f, 0.78f);
        for (int s = 0; s < 8; s++) {
            float localT = fmaxf(0.0f, inst->elapsed - (float)s * 0.025f);
            float rise01 = fminf(1.0f, localT / 0.20f);
            float vis = rise01 * fade01;
            if (vis <= 0.02f) continue;

            float angle = ((float)s + 0.5f) * (2.0f * PI / 8.0f);
            float midDist = r * cosf(PI / 8.0f);
            float sx = inst->center.x + sinf(angle) * midDist;
            float sz = inst->center.z + cosf(angle) * midDist;
            float sy = MapManager_GetGroundHeightAt(sx, sz) - 0.01f;
            float height = (0.090f + 0.030f * (float)(s & 1));
            float slabHeight = height;
            sy -= (1.0f - vis) * height;

            rlPushMatrix();
            rlTranslatef(sx, sy, sz);
            rlRotatef(angle * RAD2DEG, 0.0f, 1.0f, 0.0f);
            float length = slabLen * (0.91f + 0.08f * (float)((s * 5) % 4));
            StoneZone_DrawSculptedBorderSlab(length, 0.40f + 0.06f * (float)(s & 1),
                                            slabHeight, s + inst->id);
            rlPopMatrix();
        }
        EarthStone_End();

        StoneZone_DrawInlay(inst, fade01);
    }
}

#endif /* VC_STONE_FORMATION_ZONE_INL */

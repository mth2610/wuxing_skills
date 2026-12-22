#include "skills/skill_helper.h"
#include "core/time_fx.h"
#include "skills/skill_manager.h"
#include "core/vfx_light.h"
#include "core/decals/decal_system.h"
#include "post_process/screen_distort.h"
#include "post_process/camera_fx.h"
#include "post_process/camera_context.h"
#include "core/particles/particle_system.h"
#include "core/force_field.h"
#include "core/procedural_mesh_utils.h"
#include "core/resource_manager.h"
#include "core/trails/trail_system.h"
#include "core/ribbon_strip.h"
#include "entities/entities.h"
#include "character/character_model.h"
#include "core/composition/visual_composer.h"
#include "environment/wind/wind_system.h"
#include "raymath.h"
#include "rlgl.h"
#include <stdlib.h>
#include <math.h>
#include <stdio.h>

#define MAX_VOLUMES 32

static DamageVolume s_volumes[MAX_VOLUMES];

#include "core/presets/vfx_presets.h"

// Pools for SpawnLightningTrail / SpawnLightningFollowerTrail, same
// round-robin-slot pattern as s_flightFlds. Separate from s_lightningFld
// (used by particle emitter presets) because trail zigzag needs a much
// sharper/faster noise profile than particle spark jitter.

static bool s_helpersInitialized = false;

void InitHelperResources(void)
{
    if (s_helpersInitialized)
        return;
    VFX_Presets_Init();
    s_helpersInitialized = true;
}
// Audio Preset Implementation — per-EffectPresetType cast/impact SFX under
// assets/audio/presets/ with 4-voice LoadSoundAlias polyphony and pitch jitter.
#define PRESET_SFX_VOICES 4

typedef struct {
    bool  loaded;
    bool  missing;
    int   cursor;
    Sound base;
    Sound aliases[PRESET_SFX_VOICES - 1];
} PresetSfxSlot;

static const char *kPresetCastPaths[8] = {
    [EFFECT_PRESET_FIRE_EXPLOSION]   = "assets/audio/presets/fire_cast.wav",
    [EFFECT_PRESET_ICE_SHATTER]      = "assets/audio/presets/ice_cast.wav",
    [EFFECT_PRESET_WATER_SPLASH]     = "assets/audio/presets/water_cast.wav",
    [EFFECT_PRESET_LIGHTNING_IMPACT] = "assets/audio/presets/lightning_cast.wav",
    [EFFECT_PRESET_EARTH_CRACK]      = "assets/audio/presets/earth_cast.wav",
    [EFFECT_PRESET_WOOD_BLOOM]       = "assets/audio/presets/wood_cast.wav",
    [EFFECT_PRESET_METAL_SHARD]      = "assets/audio/presets/metal_cast.wav",
    [EFFECT_PRESET_TAIJI_BURST]      = "assets/audio/presets/taiji_cast.wav",
};

static const char *kPresetImpactPaths[8] = {
    [EFFECT_PRESET_FIRE_EXPLOSION]   = "assets/audio/presets/fire_impact.wav",
    [EFFECT_PRESET_ICE_SHATTER]      = "assets/audio/presets/ice_impact.wav",
    [EFFECT_PRESET_WATER_SPLASH]     = "assets/audio/presets/water_impact.wav",
    [EFFECT_PRESET_LIGHTNING_IMPACT] = "assets/audio/presets/lightning_impact.wav",
    [EFFECT_PRESET_EARTH_CRACK]      = "assets/audio/presets/earth_impact.wav",
    [EFFECT_PRESET_WOOD_BLOOM]       = "assets/audio/presets/wood_impact.wav",
    [EFFECT_PRESET_METAL_SHARD]      = "assets/audio/presets/metal_impact.wav",
    [EFFECT_PRESET_TAIJI_BURST]      = "assets/audio/presets/taiji_impact.wav",
};

static PresetSfxSlot s_castSfx[8] = { 0 };
static PresetSfxSlot s_impactSfx[8] = { 0 };

static void PlayPresetSlot(PresetSfxSlot *slot, const char *path,
                           const char *stageName, EffectPresetType preset)
{
    if (!IsAudioDeviceReady() || path == NULL) return;
    if (slot->missing) return;
    if (!slot->loaded)
    {
        slot->base = ResourceManager_LoadSound(path);
        slot->loaded = true;
        if (!IsSoundValid(slot->base))
        {
            slot->missing = true;
            TraceLog(LOG_WARNING, "AUDIO: no %s SFX asset for EffectPresetType %d (%s)",
                     stageName, preset, path);
            return;
        }
        for (int v = 0; v < PRESET_SFX_VOICES - 1; v++)
            slot->aliases[v] = LoadSoundAlias(slot->base);
    }
    int idx = slot->cursor;
    slot->cursor = (idx + 1) % PRESET_SFX_VOICES;
    Sound *voice = (idx == 0) ? &slot->base : &slot->aliases[idx - 1];
    if (!IsSoundValid(*voice)) voice = &slot->base;
    if (!IsSoundValid(*voice)) return;
    SetSoundVolume(*voice, 1.0f);
    SetSoundPitch(*voice, 1.0f + ((float)GetRandomValue(-6, 6) * 0.01f));
    PlaySound(*voice);
}

void PlayCastSound(EffectPresetType preset)
{
    if (preset < 0 || preset >= 8) return;
    PlayPresetSlot(&s_castSfx[preset], kPresetCastPaths[preset], "cast", preset);
}

void PlayImpactSound(EffectPresetType preset)
{
    if (preset < 0 || preset >= 8) return;
    PlayPresetSlot(&s_impactSfx[preset], kPresetImpactPaths[preset], "impact", preset);
}

// 2. Damage Volume Implementation
void DamageVolume_Init(void)
{
    for (int i = 0; i < MAX_VOLUMES; i++)
    {
        s_volumes[i].active = false;
    }
}

void DamageVolume_Update(float dt)
{
    for (int i = 0; i < MAX_VOLUMES; i++)
    {
        if (!s_volumes[i].active)
            continue;

        s_volumes[i].timer += dt;
        s_volumes[i].tickTimer += dt;

        if (s_volumes[i].tickTimer >= s_volumes[i].tickInterval)
        {
            s_volumes[i].tickTimer = 0.0f;
            float damage = s_volumes[i].damagePerSecond * s_volumes[i].tickInterval;
            ApplyAoEDamage(s_volumes[i].center, s_volumes[i].radius, damage, 0.0f);
        }

        if (s_volumes[i].timer >= s_volumes[i].duration)
        {
            s_volumes[i].active = false;
        }
    }
}

int SpawnDamageVolume(DamageVolume config)
{
    for (int i = 0; i < MAX_VOLUMES; i++)
    {
        if (!s_volumes[i].active)
        {
            s_volumes[i] = config;
            s_volumes[i].timer = 0.0f;
            s_volumes[i].tickTimer = 0.0f;
            s_volumes[i].active = true;
            return i;
        }
    }
    return -1;
}

void DamageVolume_Unload(void)
{
    DamageVolume_Init();
}

// 3. Skill Timeline Implementation
void Timeline_Start(SkillTimeline *t, float duration)
{
    t->current = 0.0f;
    t->duration = duration;
}

bool Timeline_Event(SkillTimeline *t, float triggerTime, float dt)
{
    return (t->current - dt < triggerTime) && (t->current >= triggerTime);
}

bool Timeline_Finished(SkillTimeline *t)
{
    return t->current >= t->duration;
}

// 3b. Layered Timeline Implementation
void Timeline_LayeredStart(LayeredTimeline *t)
{
    t->current = 0.0f;
    t->layerCount = 0;
}

bool Timeline_AddLayer(LayeredTimeline *t, const char *tag, float start, float duration)
{
    if (t->layerCount >= TIMELINE_MAX_LAYERS)
        return false;
    t->layers[t->layerCount].tag = tag;
    t->layers[t->layerCount].start = start;
    t->layers[t->layerCount].duration = duration;
    t->layerCount++;
    return true;
}

bool Timeline_IsLayerActive(const LayeredTimeline *t, int layerIndex)
{
    if (layerIndex < 0 || layerIndex >= t->layerCount)
        return false;
    const TimelineLayer *layer = &t->layers[layerIndex];
    return (t->current >= layer->start) && (t->current < layer->start + layer->duration);
}

float Timeline_LayerProgress(const LayeredTimeline *t, int layerIndex)
{
    if (layerIndex < 0 || layerIndex >= t->layerCount)
        return 0.0f;
    const TimelineLayer *layer = &t->layers[layerIndex];
    if (layer->duration <= 0.0f)
        return (t->current >= layer->start) ? 1.0f : 0.0f;
    return Clamp((t->current - layer->start) / layer->duration, 0.0f, 1.0f);
}

bool Timeline_LayerEvent(const LayeredTimeline *t, int layerIndex, float dt)
{
    if (layerIndex < 0 || layerIndex >= t->layerCount)
        return false;
    float triggerTime = t->layers[layerIndex].start;
    return (t->current - dt < triggerTime) && (t->current >= triggerTime);
}

// 3c. Curve-driven flight implementation
void SkillHelper_StepCurveFlight(const SkillCurve *speedCurve, float elapsed, float dt,
                                 float maxDuration, float maxRange, float targetDistance,
                                 float *traveled, bool *arrived)
{
    float capDistance = fminf(targetDistance, maxRange);
    float t01 = (maxDuration > 0.0f) ? Clamp(elapsed / maxDuration, 0.0f, 1.0f) : 1.0f;
    float speed = SkillCurve_Eval(speedCurve, t01);

    *traveled += speed * dt;
    if (*traveled > maxRange)
        *traveled = maxRange;

    bool timeUp = (elapsed + dt) >= maxDuration;
    *arrived = (*traveled >= capDistance) || timeUp;
    if (*arrived && *traveled > capDistance)
        *traveled = capDistance;
}

// 3d. Single-force-layer evaluation
Vector3 SkillHelper_EvaluateForceLayer(const ForceLayer *layer, Vector3 pos, Vector3 vel,
                                       float time, Vector3 axisOrigin, Vector3 axisDir)
{
    ForceField ff = {0};
    ForceField_AddLayer(&ff, *layer);
    return ForceField_Evaluate(&ff, pos, vel, time, axisOrigin, axisDir);
}

// 3e. Configurable, always-additive tunable force mix
void SkillForceMix_AddLayers(const SkillForceMix *mix, ForceField *ff)
{
    if (mix->windStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){
                                    .type = FORCE_WIND, .strength = mix->windStrength, .direction = {mix->windDirX, mix->windDirY, mix->windDirZ}, .noiseScale = mix->windNoiseScale, .noiseSpeed = mix->windNoiseSpeed});
    if (mix->perlinStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){
                                    .type = FORCE_NOISE_PERLIN, .strength = mix->perlinStrength, .noiseScale = mix->perlinNoiseScale, .noiseSpeed = mix->perlinNoiseSpeed});
    if (mix->curlStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){
                                    .type = FORCE_NOISE_CURL, .strength = mix->curlStrength, .noiseScale = mix->curlNoiseScale, .noiseSpeed = mix->curlNoiseSpeed});
    if (mix->gravDirStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){
                                    .type = FORCE_GRAVITY_DIR, .strength = mix->gravDirStrength, .direction = {mix->gravDirX, mix->gravDirY, mix->gravDirZ}});
    if (mix->gravPtStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){
                                    .type = FORCE_GRAVITY_POINT, .strength = mix->gravPtStrength, .origin = {mix->gravPtOriginX, mix->gravPtOriginY, mix->gravPtOriginZ}});
    if (mix->vortexStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){
                                    .type = FORCE_VORTEX, .strength = mix->vortexStrength, .origin = {mix->vortexOriginX, mix->vortexOriginY, mix->vortexOriginZ}, .direction = {mix->vortexDirX, mix->vortexDirY, mix->vortexDirZ}});
    if (mix->dragStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){.type = FORCE_DRAG, .strength = mix->dragStrength});
    if (mix->viscosityStrength != 0.0f)
        ForceField_AddLayer(ff, (ForceLayer){.type = FORCE_VISCOSITY, .strength = mix->viscosityStrength});
}

int SkillForceMix_MakeTunables(SkillForceMix *mix, const char *labelPrefix,
                               const char *phase, SkillTunableEntry *outEntries)
{
    int n = 0;
    // dir_y-type fields default to 1.0 (not 0) — FORCE_WIND/FORCE_GRAVITY_DIR
    // compute their base force as direction*strength (core/force_field.c),
    // so an all-zero direction would silently make strength alone do ~nothing
    // even at max value. A default "mostly upward" direction means dialing
    // up just that type's strength already produces a visible push.
    struct
    {
        const char *suffix;
        float *field;
        float min, max, def;
    } fields[] = {
        {"wind_strength", &mix->windStrength, -8.0f, 8.0f, 0.0f},
        {"wind_dir_x", &mix->windDirX, -1.0f, 1.0f, 0.0f},
        {"wind_dir_y", &mix->windDirY, -1.0f, 1.0f, 1.0f},
        {"wind_dir_z", &mix->windDirZ, -1.0f, 1.0f, 0.0f},
        {"wind_noise_scale", &mix->windNoiseScale, 0.0f, 5.0f, 1.5f},
        {"wind_noise_speed", &mix->windNoiseSpeed, 0.0f, 5.0f, 0.6f},
        {"perlin_strength", &mix->perlinStrength, -8.0f, 8.0f, 0.0f},
        {"perlin_noise_scale", &mix->perlinNoiseScale, 0.0f, 5.0f, 1.5f},
        {"perlin_noise_speed", &mix->perlinNoiseSpeed, 0.0f, 5.0f, 0.6f},
        {"curl_strength", &mix->curlStrength, -8.0f, 8.0f, 0.0f},
        {"curl_noise_scale", &mix->curlNoiseScale, 0.0f, 5.0f, 2.0f},
        {"curl_noise_speed", &mix->curlNoiseSpeed, 0.0f, 5.0f, 1.0f},
        {"gravdir_strength", &mix->gravDirStrength, -8.0f, 8.0f, 0.0f},
        {"gravdir_x", &mix->gravDirX, -1.0f, 1.0f, 0.0f},
        {"gravdir_y", &mix->gravDirY, -1.0f, 1.0f, 1.0f},
        {"gravdir_z", &mix->gravDirZ, -1.0f, 1.0f, 0.0f},
        {"gravpt_strength", &mix->gravPtStrength, -8.0f, 8.0f, 0.0f},
        {"gravpt_origin_x", &mix->gravPtOriginX, -5.0f, 5.0f, 0.0f},
        {"gravpt_origin_y", &mix->gravPtOriginY, -5.0f, 5.0f, 0.0f},
        {"gravpt_origin_z", &mix->gravPtOriginZ, -5.0f, 5.0f, 0.0f},
        {"vortex_strength", &mix->vortexStrength, -8.0f, 8.0f, 0.0f},
        {"vortex_origin_x", &mix->vortexOriginX, -5.0f, 5.0f, 0.0f},
        {"vortex_origin_y", &mix->vortexOriginY, -5.0f, 5.0f, 0.0f},
        {"vortex_origin_z", &mix->vortexOriginZ, -5.0f, 5.0f, 0.0f},
        {"vortex_dir_x", &mix->vortexDirX, -1.0f, 1.0f, 0.0f},
        {"vortex_dir_y", &mix->vortexDirY, -1.0f, 1.0f, 1.0f},
        {"vortex_dir_z", &mix->vortexDirZ, -1.0f, 1.0f, 0.0f},
        {"drag_strength", &mix->dragStrength, 0.0f, 20.0f, 0.0f},
        {"viscosity_strength", &mix->viscosityStrength, 0.0f, 20.0f, 0.0f},
    };
    for (int i = 0; i < SKILL_FORCE_MIX_TUNABLE_COUNT; i++)
    {
        *fields[i].field = fields[i].def; // seed the struct field itself — RegisterSkillTunables
                                          // never applies defaultValue on its own (unlike
                                          // Tuning_RegisterFloat); SkillTunables_LoadPersisted,
                                          // called right after this, overwrites from a saved
                                          // .tuning file if present, same ordering as SkillCurve_SetConstant.
        snprintf(outEntries[n].label, sizeof(outEntries[n].label), "%s%s", labelPrefix, fields[i].suffix);
        outEntries[n].value = fields[i].field;
        outEntries[n].min = fields[i].min;
        outEntries[n].max = fields[i].max;
        outEntries[n].defaultValue = fields[i].def;
        outEntries[n].phase = phase;
        outEntries[n].curve = NULL;
        n++;
    }
    return n;
}

static void DrawCorePyramid(Vector3 pos, float radius, float height, Color color)
{
    Vector3 top = {pos.x, pos.y + height, pos.z};
    Vector3 base[4];
    for (int i = 0; i < 4; i++)
    {
        float angle = i * 0.5f * 3.14159265f;
        base[i] = (Vector3){pos.x + cosf(angle) * radius, pos.y, pos.z + sinf(angle) * radius};
    }

    rlColor4ub(color.r, color.g, color.b, color.a);
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < 4; i++)
    {
        int next = (i + 1) % 4;

        // Tính face normal cho mặt bên
        Vector3 edge1 = Vector3Subtract(base[next], base[i]);
        Vector3 edge2 = Vector3Subtract(top, base[i]);
        Vector3 normal = Vector3Normalize(Vector3CrossProduct(edge1, edge2));

        rlNormal3f(normal.x, normal.y, normal.z);
        rlVertex3f(base[i].x, base[i].y, base[i].z);
        rlVertex3f(base[next].x, base[next].y, base[next].z);
        rlVertex3f(top.x, top.y, top.z);
    }

    // Đáy hình vuông (2 tam giác)
    Vector3 edgeB1 = Vector3Subtract(base[1], base[0]);
    Vector3 edgeB2 = Vector3Subtract(base[3], base[0]);
    Vector3 baseNormal = Vector3Normalize(Vector3CrossProduct(edgeB2, edgeB1)); // Hướng xuống dưới
    rlNormal3f(baseNormal.x, baseNormal.y, baseNormal.z);

    rlVertex3f(base[0].x, base[0].y, base[0].z);
    rlVertex3f(base[2].x, base[2].y, base[2].z);
    rlVertex3f(base[1].x, base[1].y, base[1].z);

    rlVertex3f(base[0].x, base[0].y, base[0].z);
    rlVertex3f(base[3].x, base[3].y, base[3].z);
    rlVertex3f(base[2].x, base[2].y, base[2].z);
    rlEnd();
}

static void DrawCoreTetrahedron(Vector3 pos, float radius, float height, Color color)
{
    Vector3 top = {pos.x, pos.y + height, pos.z};
    Vector3 base[3];
    for (int i = 0; i < 3; i++)
    {
        float angle = i * (2.0f * 3.14159265f / 3.0f);
        base[i] = (Vector3){pos.x + cosf(angle) * radius, pos.y, pos.z + sinf(angle) * radius};
    }

    rlColor4ub(color.r, color.g, color.b, color.a);
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < 3; i++)
    {
        int next = (i + 1) % 3;

        // Tính face normal cho mặt bên
        Vector3 edge1 = Vector3Subtract(base[next], base[i]);
        Vector3 edge2 = Vector3Subtract(top, base[i]);
        Vector3 normal = Vector3Normalize(Vector3CrossProduct(edge1, edge2));

        rlNormal3f(normal.x, normal.y, normal.z);
        rlVertex3f(base[i].x, base[i].y, base[i].z);
        rlVertex3f(base[next].x, base[next].y, base[next].z);
        rlVertex3f(top.x, top.y, top.z);
    }

    // Đáy tam giác
    Vector3 edgeB1 = Vector3Subtract(base[1], base[0]);
    Vector3 edgeB2 = Vector3Subtract(base[2], base[0]);
    Vector3 baseNormal = Vector3Normalize(Vector3CrossProduct(edgeB2, edgeB1));
    rlNormal3f(baseNormal.x, baseNormal.y, baseNormal.z);

    rlVertex3f(base[0].x, base[0].y, base[0].z);
    rlVertex3f(base[2].x, base[2].y, base[2].z);
    rlVertex3f(base[1].x, base[1].y, base[1].z);
    rlEnd();
}

// 5. Mesh Preset Implementation
void DrawEffectMesh(MeshPresetType type, Vector3 pos, Vector3 scale, Color color)
{
    // Đảm bảo reset vertex color để shader chạy đúng
    rlColor4ub(color.r, color.g, color.b, color.a);

    switch (type)
    {
    case MESH_PRESET_DISC:
        DrawCorePlanePolygon(pos, scale.x, 24, color);
        break;
    case MESH_PRESET_RING:
        DrawCoreTorus(pos, scale.x * 0.85f, scale.x, 16, 24, color);
        break;
    case MESH_PRESET_CONE:
        DrawCoreCone(pos, scale.x, scale.y, 16, color);
        break;
    case MESH_PRESET_TORNADO:
    {
        for (int i = 0; i < 3; i++)
        {
            float r = scale.x * (1.0f + i * 0.15f);
            DrawCoreCylinder(pos, (Vector3){pos.x, pos.y + scale.y, pos.z}, r * 0.5f, r, 12, color);
        }
        break;
    }
    case MESH_PRESET_CYLINDER:
        DrawCoreCylinder(pos, (Vector3){pos.x, pos.y + scale.y, pos.z}, scale.x, scale.x, 16, color);
        break;
    case MESH_PRESET_SPHERE:
        DrawCoreSphere(pos, scale.x, 16, 16, color);
        break;
    case MESH_PRESET_SHOCKWAVE:
        DrawCoreTorus(pos, scale.x * 0.92f, scale.x, 8, 24, color);
        break;
    case MESH_PRESET_PYRAMID:
        DrawCorePyramid(pos, scale.x, scale.y, color);
        break;
    case MESH_PRESET_TETRAHEDRON:
        DrawCoreTetrahedron(pos, scale.x, scale.y, color);
        break;
    }
}

// 6. Shader Material System Implementation
void Material_LoadElement(EffectMaterial *outMat, EffectPresetType element)
{
    if (!outMat) return;
    EffectMaterialParams p = {0};
    switch (element)
    {
    case EFFECT_PRESET_WATER_SPLASH:
        p.baseColor = ELEMENT_COLOR_WATER;
        p.rimStrength = 1.0f;
        p.fresnelPower = 4.0f;
        p.emissiveIntensity = 0.6f;
        p.distortionStrength = 0.25f;
        p.translucency = 0.85f;
        break;
    case EFFECT_PRESET_WOOD_BLOOM:
        p.baseColor = ELEMENT_COLOR_WOOD;
        p.rimStrength = 0.8f;
        p.fresnelPower = 3.5f;
        p.emissiveIntensity = 0.7f;
        p.distortionStrength = 0.15f;
        p.translucency = 0.3f;
        break;
    case EFFECT_PRESET_FIRE_EXPLOSION:
        p.baseColor = ELEMENT_COLOR_FIRE;
        p.rimStrength = 1.2f;
        p.fresnelPower = 3.0f;
        p.emissiveIntensity = 1.5f;
        p.distortionStrength = 0.4f;
        p.translucency = 0.0f;
        break;
    case EFFECT_PRESET_EARTH_CRACK:
        p.baseColor = ELEMENT_COLOR_EARTH;
        p.rimStrength = 0.5f;
        p.fresnelPower = 2.5f;
        p.emissiveIntensity = 0.4f;
        p.distortionStrength = 0.05f;
        p.translucency = 0.0f;
        break;
    case EFFECT_PRESET_METAL_SHARD:
        p.baseColor = ELEMENT_COLOR_METAL;
        p.rimStrength = 1.8f;
        p.fresnelPower = 6.0f;
        p.emissiveIntensity = 1.0f;
        p.distortionStrength = 0.08f;
        p.translucency = 0.2f;
        break;
    case EFFECT_PRESET_TAIJI_BURST:
        p.baseColor = ELEMENT_COLOR_TAIJI;
        p.rimStrength = 2.0f;
        p.fresnelPower = 2.0f;
        p.emissiveIntensity = 2.0f;
        p.distortionStrength = 0.6f;
        p.translucency = 0.3f;
        break;
    default:
        break;
    }
    Material_LoadCustom(outMat, &p);
}

// 7. Ground Decal Implementation
void SpawnGroundDecal(DecalPresetType type, Vector3 pos, float radius, float duration)
{
    Texture2D tex = {0};
    Color tint = WHITE;

    switch (type)
    {
    // Earth
    case DECAL_PRESET_CRACK:
        tex = ResourceManager_LoadTexture("assets/textures/crack.png");
        tint = ColorAlpha(ELEMENT_COLOR_EARTH, 0.7f);
        break;
    case DECAL_PRESET_EARTH_SHATTER:
        tex = ResourceManager_LoadTexture("assets/textures/tex_crack_mask.png");
        tint = ColorAlpha(ELEMENT_COLOR_EARTH, 0.75f);
        break;
    case DECAL_PRESET_EARTH_RUNE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_earth_rune.png");
        tint = ColorAlpha(ELEMENT_COLOR_EARTH, 0.85f);
        break;

    // Fire
    case DECAL_PRESET_BURN:
        tex = ResourceManager_LoadTexture("assets/textures/scorch_mark.png");
        tint = ColorAlpha(ELEMENT_COLOR_FIRE, 0.65f);
        break;
    case DECAL_PRESET_FIRE_LAVA:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_lava_crack.png");
        tint = ColorAlpha(ELEMENT_COLOR_FIRE, 0.8f);
        break;

    // Water
    case DECAL_PRESET_WATER:
        tex = ResourceManager_LoadTexture("assets/textures/water_caustics.png");
        tint = ColorAlpha(ELEMENT_COLOR_WATER, 0.5f);
        break;
    case DECAL_PRESET_WATER_SPLASH:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_splash_ring.png");
        tint = ColorAlpha(ELEMENT_COLOR_WATER, 0.6f);
        break;
    case DECAL_PRESET_WATER_RIPPLE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_water_ripple.png");
        tint = ColorAlpha(ELEMENT_COLOR_WATER, 0.5f);
        break;
    case DECAL_PRESET_ICE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_frost_ring.png");
        tint = ColorAlpha(WHITE, 0.55f);
        break;

    // Wood
    case DECAL_PRESET_WOOD_ROOT:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_root_mark.png");
        tint = ColorAlpha(ELEMENT_COLOR_WOOD, 0.75f);
        break;
    case DECAL_PRESET_WOOD_MOSS:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_moss_stain.png");
        tint = ColorAlpha(ELEMENT_COLOR_WOOD, 0.6f);
        break;

    // Metal
    case DECAL_PRESET_METAL_SLASH:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_slash_mark.png");
        tint = ColorAlpha(ELEMENT_COLOR_METAL, 0.8f);
        break;
    case DECAL_PRESET_METAL_CRATER:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_impact_crater.png");
        tint = ColorAlpha(ELEMENT_COLOR_METAL, 0.75f);
        break;
    case DECAL_PRESET_METAL_RUNE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_metal_rune.png");
        tint = ColorAlpha(ELEMENT_COLOR_METAL, 0.85f);
        break;

    // Taiji
    case DECAL_PRESET_TAIJI_RING:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_taiji_ring.png");
        tint = ColorAlpha(ELEMENT_COLOR_TAIJI, 0.8f);
        break;
    case DECAL_PRESET_TAIJI_LIGHTNING:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_lightning_char.png");
        tint = ColorAlpha(ELEMENT_COLOR_TAIJI, 0.85f);
        break;
    case DECAL_PRESET_TAIJI_WIND:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_wind_groove.png");
        tint = ColorAlpha(ELEMENT_COLOR_TAIJI, 0.5f);
        break;

    // Generic — no element tint baked in, caller adjusts via radius/duration only
    case DECAL_PRESET_GENERIC_IMPACT_RING:
        tex = ResourceManager_LoadTexture("assets/textures/generic/impact_ring.png");
        tint = ColorAlpha(WHITE, 0.7f);
        break;
    case DECAL_PRESET_GENERIC_GLOW:
        tex = ResourceManager_LoadTexture("assets/textures/generic/glow_circle.png");
        tint = ColorAlpha(WHITE, 0.4f);
        break;
    case DECAL_PRESET_GENERIC_SHADOW:
        tex = ResourceManager_LoadTexture("assets/textures/generic/shadow_blob.png");
        tint = ColorAlpha(BLACK, 0.5f);
        break;
    }

    Vector3 decalPos = {pos.x, pos.y + 0.02f, pos.z};
    float rotation = (float)GetRandomValue(0, 360);

    // CORE_ISSUES.md Item 4b — lava crack / ripple decal cuộn ra ngoài tâm
    // theo thời gian (decal_flow.fs) thay vì texture đứng yên như mọi preset
    // khác. Glow chỉ bật cho FIRE_LAVA (khe nứt phát sáng) — WATER_RIPPLE
    // cuộn nhưng không cần glow.
    if (type == DECAL_PRESET_FIRE_LAVA)
    {
        DecalSystem_AddFlowEx(decalPos, rotation, 0.0f, radius, radius, tex,
                              duration, tint, BLEND_ALPHA, 0.02f, 0.6f, 0.8f, 1.5f);
    }
    else if (type == DECAL_PRESET_WATER_RIPPLE)
    {
        DecalSystem_AddFlowEx(decalPos, rotation, 0.0f, radius, radius, tex,
                              duration, tint, BLEND_ALPHA, 0.02f, 0.6f, 0.8f, 0.0f);
    }
    else
    {
        DecalSystem_Add(decalPos, rotation, radius, tex, duration, tint);
    }
}

void SpawnGroundDecalEx(DecalPresetType type, Vector3 pos,
                        float scaleStart, float scaleEnd, float lifetime,
                        float rotSpeed, float yOffset)
{
    Texture2D tex = {0};
    Color tint = WHITE;

    switch (type)
    {
    case DECAL_PRESET_CRACK:
        tex = ResourceManager_LoadTexture("assets/textures/crack.png");
        tint = ColorAlpha(ELEMENT_COLOR_EARTH, 0.7f);
        break;
    case DECAL_PRESET_EARTH_SHATTER:
        tex = ResourceManager_LoadTexture("assets/textures/tex_crack_mask.png");
        tint = ColorAlpha(ELEMENT_COLOR_EARTH, 0.75f);
        break;
    case DECAL_PRESET_EARTH_RUNE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_earth_rune.png");
        tint = ColorAlpha(ELEMENT_COLOR_EARTH, 0.85f);
        break;
    case DECAL_PRESET_BURN:
        tex = ResourceManager_LoadTexture("assets/textures/scorch_mark.png");
        tint = ColorAlpha(ELEMENT_COLOR_FIRE, 0.65f);
        break;
    case DECAL_PRESET_FIRE_LAVA:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_lava_crack.png");
        tint = ColorAlpha(ELEMENT_COLOR_FIRE, 0.8f);
        break;
    case DECAL_PRESET_WATER:
        tex = ResourceManager_LoadTexture("assets/textures/water_caustics.png");
        tint = ColorAlpha(ELEMENT_COLOR_WATER, 0.5f);
        break;
    case DECAL_PRESET_WATER_SPLASH:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_splash_ring.png");
        tint = ColorAlpha(ELEMENT_COLOR_WATER, 0.6f);
        break;
    case DECAL_PRESET_WATER_RIPPLE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_water_ripple.png");
        tint = ColorAlpha(ELEMENT_COLOR_WATER, 0.5f);
        break;
    case DECAL_PRESET_ICE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_frost_ring.png");
        tint = ColorAlpha(WHITE, 0.55f);
        break;
    case DECAL_PRESET_WOOD_ROOT:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_root_mark.png");
        tint = ColorAlpha(ELEMENT_COLOR_WOOD, 0.75f);
        break;
    case DECAL_PRESET_WOOD_MOSS:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_moss_stain.png");
        tint = ColorAlpha(ELEMENT_COLOR_WOOD, 0.6f);
        break;
    case DECAL_PRESET_METAL_SLASH:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_slash_mark.png");
        tint = ColorAlpha(ELEMENT_COLOR_METAL, 0.8f);
        break;
    case DECAL_PRESET_METAL_CRATER:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_impact_crater.png");
        tint = ColorAlpha(ELEMENT_COLOR_METAL, 0.75f);
        break;
    case DECAL_PRESET_METAL_RUNE:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_metal_rune.png");
        tint = ColorAlpha(ELEMENT_COLOR_METAL, 0.85f);
        break;
    case DECAL_PRESET_TAIJI_RING:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_taiji_ring.png");
        tint = ColorAlpha(ELEMENT_COLOR_TAIJI, 0.8f);
        break;
    case DECAL_PRESET_TAIJI_LIGHTNING:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_lightning_char.png");
        tint = ColorAlpha(ELEMENT_COLOR_TAIJI, 0.85f);
        break;
    case DECAL_PRESET_TAIJI_WIND:
        tex = ResourceManager_LoadTexture("assets/textures/decals/decal_wind_groove.png");
        tint = ColorAlpha(ELEMENT_COLOR_TAIJI, 0.5f);
        break;
    case DECAL_PRESET_GENERIC_IMPACT_RING:
        tex = ResourceManager_LoadTexture("assets/textures/generic/impact_ring.png");
        tint = ColorAlpha(WHITE, 0.7f);
        break;
    case DECAL_PRESET_GENERIC_GLOW:
        tex = ResourceManager_LoadTexture("assets/textures/generic/glow_circle.png");
        tint = ColorAlpha(WHITE, 0.4f);
        break;
    case DECAL_PRESET_GENERIC_SHADOW:
        tex = ResourceManager_LoadTexture("assets/textures/generic/shadow_blob.png");
        tint = ColorAlpha(BLACK, 0.5f);
        break;
    }

    Vector3 decalPos = {pos.x, pos.y + yOffset, pos.z};
    float rotation = (float)GetRandomValue(0, 360);
    DecalSystem_AddEx(decalPos, rotation, rotSpeed, scaleStart, scaleEnd, tex,
                      lifetime, tint, BLEND_ALPHA, yOffset);
}

// 8. Camera Impulse Implementation (camera shake disabled across all skills)
void CameraFX_AddImpulse(Vector3 origin, CameraImpulse impulse)
{
    (void)origin;
    (void)impulse;
}

// 9. ForceField Preset Implementation
ForceField ForceField_CreatePreset(ForceFieldPreset preset)
{
    ForceField fld;
    ForceField_Clear(&fld);

    switch (preset)
    {
    case FORCE_PRESET_FIRE_UPDRAFT:
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_WIND, .direction = {0.0f, 1.0f, 0.0f}, .strength = 20.0f});
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 12.0f, .noiseScale = 0.06f, .noiseSpeed = 1.2f});
        break;
    case FORCE_PRESET_SNOW_BLIZZARD:
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_WIND, .direction = {0.6f, -1.0f, 0.3f}, .strength = 14.0f});
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 8.0f, .noiseScale = 0.08f, .noiseSpeed = 0.9f});
        break;
    case FORCE_PRESET_WATER_VORTEX:
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_GRAVITY_DIR, .direction = {0.0f, -1.0f, 0.0f}, .strength = 30.0f});
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 18.0f, .noiseScale = 0.05f, .noiseSpeed = 2.2f});
        break;
    case FORCE_PRESET_EARTH_RUMBLE:
        // Heavy downward pull + low-freq curl — debris/rubble feel
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_GRAVITY_DIR, .direction = {0.0f, -1.0f, 0.0f}, .strength = 40.0f});
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 6.0f, .noiseScale = 0.04f, .noiseSpeed = 0.5f});
        break;
    case FORCE_PRESET_WOOD_GROWTH:
        // Slow upward drift + mid-freq swaying curl — vines/spores feel
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_WIND, .direction = {0.0f, 1.0f, 0.0f}, .strength = 8.0f});
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 10.0f, .noiseScale = 0.07f, .noiseSpeed = 0.8f});
        break;
    case FORCE_PRESET_METAL_IMPLOSION:
        // Radial inward pull — shards/sparks sucked to impact point
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_GRAVITY_DIR, .direction = {0.0f, -1.0f, 0.0f}, .strength = 25.0f});
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 22.0f, .noiseScale = 0.1f, .noiseSpeed = 3.5f});
        break;
    case FORCE_PRESET_TAIJI_ORBIT:
        // Persistent high-speed curl — yin-yang orbital motion
        ForceField_AddLayer(&fld, (ForceLayer){.type = FORCE_NOISE_CURL, .strength = 35.0f, .noiseScale = 0.06f, .noiseSpeed = 4.0f});
        break;
    }
    return fld;
}

// 10. Skill Builder Implementation
void SkillBuilder_Start(SkillBuildContext *ctx, Vector3 target, float scale)
{
    ctx->target = target;
    ctx->scale = scale;
    ctx->hasExplosion = false;
    ctx->hasDecal = false;
    ctx->hasDamageVolume = false;
}

void SkillBuilder_AddExplosion(SkillBuildContext *ctx, EffectPresetType vfx)
{
    ctx->hasExplosion = true;
    ctx->explosionEffect = vfx;
}

void SkillBuilder_AddDecal(SkillBuildContext *ctx, DecalPresetType decal, float radius, float duration)
{
    ctx->hasDecal = true;
    ctx->decalType = decal;
    ctx->decalRadius = radius;
    ctx->decalDuration = duration;
}

void SkillBuilder_AddDamageVolume(SkillBuildContext *ctx, float radius, float dps, float duration)
{
    ctx->hasDamageVolume = true;
    ctx->damageRadius = radius;
    ctx->damageDps = dps;
    ctx->damageDuration = duration;
}

// Cast-stage hook — its own trigger point, separate from SkillBuilder_Build()
// which fires at impact. Call after SkillBuilder_Start() (needs ctx->target/
// ctx->scale already set) at cast time; fires SpawnCastEffect immediately
// rather than deferring it, since cast happens earlier in the skill
// lifecycle than the impact-time Build() call.
void SkillBuilder_AddCastEffect(SkillBuildContext *ctx, EffectPresetType preset)
{
    (void)ctx;
    (void)preset;
}

void SkillBuilder_Build(SkillBuildContext *ctx)
{
    if (ctx->hasExplosion)
    {
        // The impact package was intentionally removed; preserve the gameplay
        // branch while leaving presentation to the owning skill.
    }
    if (ctx->hasDecal)
    {
        SpawnGroundDecal(ctx->decalType, ctx->target, ctx->decalRadius * ctx->scale, ctx->decalDuration);
    }
    if (ctx->hasDamageVolume)
    {
        DamageVolume vol = {
            .shape = SHAPE_CIRCLE,
            .center = ctx->target,
            .radius = ctx->damageRadius * ctx->scale,
            .damagePerSecond = ctx->damageDps,
            .tickInterval = 0.25f,
            .duration = ctx->damageDuration};
        SpawnDamageVolume(vol);
    }
}

// ============================================================
// 12. Chain-targeting helper (Item 28)
// ============================================================

int SkillHelper_ChainTargets(Vector3 origin, float jumpRadius,
                             int maxJumps, Vector3 *outPoints, int maxOut)
{
    if (!outPoints || maxOut <= 0 || maxJumps <= 0)
        return 0;
    int visited[16] = {-1, -1, -1, -1, -1, -1, -1, -1,
                       -1, -1, -1, -1, -1, -1, -1, -1};
    int visitedCount = 0;
    int found = 0;
    Vector3 current = origin;

    while (found < maxJumps && found < maxOut)
    {
        int ids[16];
        int n = SkillManager_GetNearbyTargets(current, jumpRadius, ids, 16);
        if (n == 0)
            break;

        int best = -1;
        float bestDist = 1e30f;
        for (int i = 0; i < n; i++)
        {
            bool alreadyHit = false;
            for (int v = 0; v < visitedCount; v++)
                if (visited[v] == ids[i])
                {
                    alreadyHit = true;
                    break;
                }
            if (alreadyHit)
                continue;
            Vector3 p;
            if (!SkillManager_GetAgentPos(ids[i], &p))
                continue;
            float dx = p.x - current.x, dz = p.z - current.z;
            float d = sqrtf(dx * dx + dz * dz);
            if (d < bestDist)
            {
                bestDist = d;
                best = ids[i];
            }
        }
        if (best < 0)
            break;

        Vector3 nextPos;
        if (!SkillManager_GetAgentPos(best, &nextPos))
            break;
        outPoints[found++] = nextPos;
        if (visitedCount < 16)
            visited[visitedCount++] = best;
        current = nextPos;
    }
    return found;
}

// ============================================================
// Item 32: DamageVolume stats
// ============================================================
void DamageVolume_GetStats(int *active, int *max)
{
    int n = 0;
    for (int i = 0; i < MAX_VOLUMES; i++)
        if (s_volumes[i].active)
            n++;
    *active = n;
    *max = MAX_VOLUMES;
}

// ============================================================
// Melee basic attack hand/foot trails & impact VFX
// ============================================================
#define MELEE_TRAIL_LIMBS 2
#define MAX_MELEE_TRAIL_SLOTS 16

typedef struct {
    bool active;
    int  agentId;
    float timer;
    float duration;
    int handles[MELEE_TRAIL_LIMBS];
    Matrix matrices[MELEE_TRAIL_LIMBS];
    const char *bones[MELEE_TRAIL_LIMBS];
} MeleeTrailState;

static MeleeTrailState s_meleeTrails[MAX_MELEE_TRAIL_SLOTS];
static bool s_meleeTrailsInit = false;

static void EnsureMeleeTrailsInit(void)
{
    if (s_meleeTrailsInit) return;
    for (int i = 0; i < MAX_MELEE_TRAIL_SLOTS; i++) {
        s_meleeTrails[i].active = false;
        s_meleeTrails[i].agentId = -1;
        s_meleeTrails[i].handles[0] = -1;
        s_meleeTrails[i].handles[1] = -1;
    }
    s_meleeTrailsInit = true;
}

static VC_MaterialId ResolveAgentTrailMaterial(int agentId)
{
    const Agent *ag = Entity_GetAgent(agentId);
    if (!ag) return VC_MAT_WATER;
    if (ag->taijiActive) return VC_MAT_TAIJI;
    switch (ag->currentElement) {
        case 0:  return VC_MAT_WATER;
        case 1:  return VC_MAT_WOOD;
        case 2:  return VC_MAT_FIRE;
        case 3:  return VC_MAT_EARTH;
        case 4:  return VC_MAT_METAL;
        default: return VC_MAT_WATER;
    }
}

static Matrix ComputeLimbWorldMatrix(const char *boneName, const CharacterAnimState *anim,
                                     Vector3 charPos, float yaw)
{
    Matrix boneLocal = MatrixIdentity();
    if (anim != NULL && boneName != NULL) {
        CharacterModel_GetBoneTransform(boneName, anim, &boneLocal);
    }
    Matrix worldXf = MatrixMultiply(MatrixRotateY(yaw), MatrixTranslate(charPos.x, charPos.y, charPos.z));
    return MatrixMultiply(boneLocal, worldXf);
}

void SkillHelper_StartMeleeTrails(int agentId, const struct CharacterAnimState *anim,
                                  Vector3 charPos, float yaw, int attackType, float duration)
{
    EnsureMeleeTrailsInit();
    int slot = -1;
    for (int i = 0; i < MAX_MELEE_TRAIL_SLOTS; i++) {
        if (s_meleeTrails[i].active && s_meleeTrails[i].agentId == agentId) {
            slot = i;
            break;
        }
        if (!s_meleeTrails[i].active && slot < 0)
            slot = i;
    }
    if (slot < 0) slot = 0;

    MeleeTrailState *tr = &s_meleeTrails[slot];
    for (int i = 0; i < MELEE_TRAIL_LIMBS; i++) {
        if (tr->handles[i] >= 0) {
            VFX_TrailSetWidth(tr->handles[i], 0.0f);
            tr->handles[i] = -1;
        }
    }

    bool isKick = (attackType == BASIC_ATTACK_KICK);
    tr->bones[0] = isKick ? "mixamorig:RightFoot" : "mixamorig:RightHand";
    tr->bones[1] = isKick ? "mixamorig:LeftFoot"  : "mixamorig:LeftHand";
    tr->agentId  = agentId;
    tr->timer    = 0.0f;
    tr->duration = (duration > 0.12f) ? duration : 0.35f;
    tr->active   = true;

    VC_MaterialId mat = ResolveAgentTrailMaterial(agentId);
    for (int i = 0; i < MELEE_TRAIL_LIMBS; i++) {
        tr->matrices[i] = ComputeLimbWorldMatrix(tr->bones[i], anim, charPos, yaw);
        tr->handles[i] = VFX_ComposeTrail(&tr->matrices[i], mat,
                                          0.18f, 0.22f, TRAIL_PRESET_BLADE);
        if (tr->handles[i] >= 0) {
            VFX_TrailSetHdrGain(tr->handles[i], 1.75f);
        }
    }
}

void SkillHelper_UpdateMeleeTrails(int agentId, float dt, const struct CharacterAnimState *anim,
                                   Vector3 charPos, float yaw)
{
    EnsureMeleeTrailsInit();
    for (int s = 0; s < MAX_MELEE_TRAIL_SLOTS; s++) {
        MeleeTrailState *tr = &s_meleeTrails[s];
        if (!tr->active || tr->agentId != agentId) continue;

        tr->timer += dt;
        float t01 = tr->timer / tr->duration;

        for (int i = 0; i < MELEE_TRAIL_LIMBS; i++) {
            if (tr->handles[i] < 0) continue;
            tr->matrices[i] = ComputeLimbWorldMatrix(tr->bones[i], anim, charPos, yaw);
            if (t01 >= 0.72f) {
                float fade = 1.0f - (t01 - 0.72f) / 0.28f;
                if (fade < 0.0f) fade = 0.0f;
                VFX_TrailSetWidth(tr->handles[i], fade);
            }
        }

        if (t01 >= 1.0f) {
            for (int i = 0; i < MELEE_TRAIL_LIMBS; i++) {
                if (tr->handles[i] >= 0) {
                    VFX_TrailSetWidth(tr->handles[i], 0.0f);
                    tr->handles[i] = -1;
                }
            }
            tr->active = false;
        }
    }
}

bool SkillHelper_PlayRequestedAnimation(int agentId, struct CharacterAnimState *anim)
{
    char name[64];
    float seconds;
    bool exact;
    if (!anim || !Skill_ConsumeAnimTriggerEx(agentId, name, sizeof(name), &seconds, &exact))
        return false;
    return exact ? CharacterModel_TriggerByNameExact(anim, name, seconds)
                 : CharacterModel_TriggerByName(anim, name, seconds);
}

bool SkillHelper_GetBoneWorldPos(const struct CharacterAnimState *anim,
                                 Vector3 charPos, float yaw, const char *boneName,
                                 Vector3 localOffset, Vector3 *outWorldPos)
{
    if (!outWorldPos || !CharacterModel_IsLoaded() || !boneName)
        return false;
    Matrix m = ComputeLimbWorldMatrix(boneName, anim, charPos, yaw);
    *outWorldPos = Vector3Transform(localOffset, m);
    return true;
}

bool SkillHelper_GetBoneWorldPosTilted(const struct CharacterAnimState *anim,
                                       Vector3 charPos, float yaw,
                                       float pitchRad, float rollRad, float pivotY,
                                       const char *boneName, Vector3 localOffset,
                                       Vector3 *outWorldPos)
{
    if (!outWorldPos || !CharacterModel_IsLoaded() || !boneName)
        return false;
    Matrix boneLocal = MatrixIdentity();
    if (anim != NULL) {
        CharacterModel_GetBoneTransform(boneName, anim, &boneLocal);
    }
    Matrix rot = MatrixRotateY(yaw);
    if (fabsf(pitchRad) > 1e-4f || fabsf(rollRad) > 1e-4f) {
        Matrix toPivot   = MatrixTranslate(0.0f, -pivotY, 0.0f);
        Matrix rotLocal  = MatrixMultiply(MatrixRotateZ(rollRad), MatrixRotateX(pitchRad));
        Matrix fromPivot = MatrixTranslate(0.0f,  pivotY, 0.0f);
        Matrix matTilt   = MatrixMultiply(MatrixMultiply(toPivot, rotLocal), fromPivot);
        rot = MatrixMultiply(matTilt, rot);
    }
    Matrix worldXf = MatrixMultiply(rot, MatrixTranslate(charPos.x, charPos.y, charPos.z));
    Matrix m = MatrixMultiply(boneLocal, worldXf);
    *outWorldPos = Vector3Transform(localOffset, m);
    return true;
}

bool SkillHelper_SampleBoneSwingPlane(const struct CharacterAnimState *anim,
                                      Vector3 charPos, float yaw, const char *boneName,
                                      Vector3 localTipOffset, Vector3 *outPivot,
                                      Vector3 *outSlashDir, Vector3 *outPlaneNormal)
{
    if (!CharacterModel_IsLoaded() || !boneName || !anim)
        return false;

    Matrix curMat = ComputeLimbWorldMatrix(boneName, anim, charPos, yaw);
    Vector3 curBase = Vector3Transform((Vector3){ 0.0f, 0.0f, 0.0f }, curMat);
    Vector3 curTip  = Vector3Transform(localTipOffset, curMat);
    Vector3 bladeVec = Vector3Subtract(curTip, curBase);

    CharacterAnimState prevState = *anim;
    if (prevState.frame > 0) prevState.frame -= 1;
    else prevState.frame = 1;
    Matrix prevMat = ComputeLimbWorldMatrix(boneName, &prevState, charPos, yaw);
    Vector3 prevTip = Vector3Transform(localTipOffset, prevMat);

    Vector3 tipDelta = Vector3Subtract(curTip, prevTip);
    if (Vector3LengthSqr(tipDelta) < 1e-6f || Vector3LengthSqr(bladeVec) < 1e-6f)
        return false;

    Vector3 planeNormal = Vector3Normalize(Vector3CrossProduct(bladeVec, tipDelta));
    if (outPivot)       *outPivot       = curBase;
    if (outSlashDir)    *outSlashDir    = Vector3Normalize(tipDelta);
    if (outPlaneNormal) *outPlaneNormal = planeNormal;
    return true;
}

void SkillHelper_SpawnMeleeImpact(int agentId, Vector3 hitPos)
{
    VC_MaterialId mat = ResolveAgentTrailMaterial(agentId);
    Vector3 chestPos = { hitPos.x, hitPos.y + 0.90f, hitPos.z };
    Vector3 groundPos = {
        hitPos.x,
        VFX_GroundHeightFromMap(hitPos.x, hitPos.z, NULL) + 0.06f,
        hitPos.z
    };

    VFX_ComposeRibbonBurst(chestPos, mat, 1.15f, 0.85f);
    VFX_ComposeImpactDust(groundPos, mat, 0.85f, 0.60f);
    Wind_SpawnRadialBlast(chestPos, 4.5f, 4.5f, 0.45f);
}

int SkillHelper_SpawnWeaponSlash(const struct CharacterAnimState *anim,
                                 Vector3 charPos, float yaw,
                                 VFX_SlashPreset preset, float arcDeg,
                                 float duration, float scale)
{
    Vector3 fwd = { sinf(yaw), 0.0f, cosf(yaw) };
    Vector3 basePos = { charPos.x, charPos.y + 1.05f, charPos.z };
    Vector3 tipPos  = Vector3Add(basePos, Vector3Scale(fwd, 0.85f));
    Vector3 swingDir = fwd;
    Vector3 planeNormal = { 0.0f, 1.0f, 0.0f };

    if (anim && CharacterModel_IsLoaded()) {
        Vector3 bBase = {0}, bTip = {0}, sDir = {0}, pNorm = {0};
        if (SkillHelper_GetBoneWorldPos(anim, charPos, yaw, "mixamorig:RightHand",
                                        (Vector3){ 0.0f, 0.10f, 0.0f }, &bBase) &&
            SkillHelper_GetBoneWorldPos(anim, charPos, yaw, "mixamorig:RightHand",
                                        (Vector3){ 0.0f, 0.85f, 0.0f }, &bTip)) {
            basePos = bBase;
            tipPos  = bTip;
        }
        if (SkillHelper_SampleBoneSwingPlane(anim, charPos, yaw, "mixamorig:RightHand",
                                             (Vector3){ 0.0f, 0.85f, 0.0f },
                                             NULL, &sDir, &pNorm)) {
            swingDir    = sDir;
            planeNormal = pNorm;
        }
    }

    return VFX_Slash_SpawnFromWeapon(preset, basePos, tipPos, swingDir, planeNormal,
                                     arcDeg, duration, scale);
}

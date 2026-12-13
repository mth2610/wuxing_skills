#ifndef VC_MARTIAL_ENV_BURST_INL
#define VC_MARTIAL_ENV_BURST_INL

#include <limits.h>
#include <string.h>
#include "core/motion/motion_env_recipe.h"

#define VC_MARTIAL_BURST_CAPACITY 8
#define VC_MARTIAL_BURST_SEGMENTS 64
#define VC_MARTIAL_BURST_ROWS 7

typedef struct {
    const char *name;
    const char *selector;
    Color tint;
    float duration;
    float speed;
} VC_MartialBurstStyle;

static const VC_MartialBurstStyle k_martialBurstStyles[VFX_MARTIAL_ENV_PRESET_COUNT] = {
    [VFX_MARTIAL_ENV_GROUND_WAVE] = {
        "Ground Wave", "ground-wave", {192, 150, 105, 255}, 0.88f, 5.9f
    },
    [VFX_MARTIAL_ENV_WIND_SWEEP] = {
        "Wind Sweep", "wind-sweep", {142, 198, 216, 255}, 0.74f, 8.2f
    },
    [VFX_MARTIAL_ENV_RISING_BURST] = {
        "Rising Burst", "rising-burst", {184, 222, 180, 255}, 0.94f, 3.2f
    }
};

typedef struct {
    int handle;
    bool loop;
    bool livePreview;
    Vector3 origin;
    Vector3 direction;
    Vector3 ground;
    VFX_MartialEnvBurstConfig cfg;
    float age;
    MotionRecipeInstance recipe;
    MotionFieldHandle field;
    int mistId;
} VC_MartialBurstInstance;

static VC_MartialBurstInstance s_martialBursts[VC_MARTIAL_BURST_CAPACITY];
static VFX_MartialEnvBurstConfig s_liveMartialEnvCfg;
static bool s_liveMartialEnvInit;
static int s_martialBurstNextHandle;
static Shader s_martialBurstShader;
static bool s_martialBurstShaderAttempted;

static VFX_MartialEnvPreset VC_MartialBurst_ValidPreset(VFX_MartialEnvPreset preset)
{
    return (unsigned int)preset < VFX_MARTIAL_ENV_PRESET_COUNT ? preset : VFX_MARTIAL_ENV_GROUND_WAVE;
}

const char *VFX_MartialEnvBurstPreset_Name(VFX_MartialEnvPreset preset)
{
    return k_martialBurstStyles[VC_MartialBurst_ValidPreset(preset)].name;
}

VFX_MartialEnvBurstConfig VFX_MartialEnvBurst_DefaultConfig(void)
{
    return (VFX_MartialEnvBurstConfig){
        .preset = VFX_MARTIAL_ENV_GROUND_WAVE,
        .scale = 1.0f,
        .forceGain = 1.0f,
        .loopSeconds = 1.7f
    };
}

void VFX_MartialEnvBurst_ApplyPreset(VFX_MartialEnvBurstConfig *cfg, VFX_MartialEnvPreset preset)
{
    if (cfg) cfg->preset = VC_MartialBurst_ValidPreset(preset);
}

VFX_MartialEnvBurstConfig *VFX_MartialEnvBurst_GetLiveConfig(void)
{
    if (!s_liveMartialEnvInit) {
        s_liveMartialEnvCfg = VFX_MartialEnvBurst_DefaultConfig();
        const char *selector = getenv("WUXING_MARTIAL_ENV_PRESET");
        if (selector) {
            for (int i = 0; i < VFX_MARTIAL_ENV_PRESET_COUNT; ++i) {
                const char numeric[] = { (char)('0' + i), '\0' };
                if (strcmp(selector, k_martialBurstStyles[i].selector) == 0 ||
                    strcmp(selector, numeric) == 0) {
                    VFX_MartialEnvBurst_ApplyPreset(&s_liveMartialEnvCfg, (VFX_MartialEnvPreset)i);
                    break;
                }
            }
        }
        s_liveMartialEnvInit = true;
    }
    return &s_liveMartialEnvCfg;
}

int VFX_MartialEnvBurst_GetParams(VFX_MartialEnvBurstConfig *cfg, VFX_ParamDef *outParams, int maxParams)
{
    if (!cfg || !outParams || maxParams <= 0) return 0;
    static const char *names[VFX_MARTIAL_ENV_PRESET_COUNT];
    for (int i = 0; i < VFX_MARTIAL_ENV_PRESET_COUNT; ++i)
        names[i] = k_martialBurstStyles[i].name;
    const VFX_ParamDef params[] = {
        { .name = "Preset", .group = "Burst", .type = VFX_PARAM_ENUM,
          .valPtr = &cfg->preset, .minInt = 0, .maxInt = VFX_MARTIAL_ENV_PRESET_COUNT - 1,
          .enumNames = names, .enumCount = VFX_MARTIAL_ENV_PRESET_COUNT },
        { .name = "Scale", .group = "Burst", .type = VFX_PARAM_FLOAT,
          .valPtr = &cfg->scale, .minFloat = 0.4f, .maxFloat = 2.5f, .stepFloat = 0.1f },
        { .name = "Force Gain", .group = "Motion", .type = VFX_PARAM_FLOAT,
          .valPtr = &cfg->forceGain, .minFloat = 0.0f, .maxFloat = 3.0f, .stepFloat = 0.1f },
        { .name = "Repeat (s)", .group = "Timing", .type = VFX_PARAM_FLOAT,
          .valPtr = &cfg->loopSeconds, .minFloat = 1.2f, .maxFloat = 6.0f, .stepFloat = 0.2f },
        { .name = "Carve Mist", .group = "Environment", .type = VFX_PARAM_BOOL,
          .valPtr = &cfg->carveMist },
        { .name = "Ambient Mist", .group = "Environment", .type = VFX_PARAM_BOOL,
          .valPtr = &cfg->spawnAmbientMist },
        { .name = "Wet Zone (Ground Wave)", .group = "Environment", .type = VFX_PARAM_BOOL,
          .valPtr = &cfg->applySurfaceZone }
    };
    const int count = (int)(sizeof(params) / sizeof(params[0]));
    const int written = maxParams < count ? maxParams : count;
    memcpy(outParams, params, (size_t)written * sizeof(params[0]));
    return written;
}

static Color VC_MartialBurst_Tint(const VC_MartialBurstInstance *burst)
{
    return burst->cfg.tint.a ? burst->cfg.tint : k_martialBurstStyles[burst->cfg.preset].tint;
}

static void VC_MartialBurst_StopPulse(VC_MartialBurstInstance *burst)
{
    MotionRecipe_Stop(&burst->recipe);
    if (burst->field != MOTION_FIELD_INVALID) MotionFields_Stop(burst->field);
    if (burst->mistId > 0) FogVolume_Destroy(burst->mistId);
    burst->field = MOTION_FIELD_INVALID;
    burst->mistId = 0;
}

static bool VC_MartialBurst_SampleGround(float x, float z, void *data, float *height)
{
    (void)data;
    *height = VFX_GroundHeightFromMap(x, z, NULL);
    return isfinite(*height);
}

static void VC_MartialBurst_StartPulse(VC_MartialBurstInstance *burst)
{
    VFX_MartialEnvBurstConfig *cfg = &burst->cfg;
    cfg->preset = VC_MartialBurst_ValidPreset(cfg->preset);
    cfg->scale = isfinite(cfg->scale) && cfg->scale > 0.0f ? Clamp(cfg->scale, 0.4f, 2.5f) : 1.0f;
    cfg->forceGain = isfinite(cfg->forceGain) ? Clamp(cfg->forceGain, 0.0f, 3.0f) : 1.0f;
    cfg->loopSeconds = isfinite(cfg->loopSeconds) && cfg->loopSeconds > 0.0f
        ? Clamp(cfg->loopSeconds, 1.2f, 6.0f) : 1.7f;
    const VC_MartialBurstStyle *style = &k_martialBurstStyles[cfg->preset];
    const float scale = cfg->scale;
    const float speed = style->speed * scale;
    const float force = cfg->forceGain;
    const float duration = style->duration;
    burst->age = 0.0f;

    burst->ground = burst->origin;
    if (cfg->preset == VFX_MARTIAL_ENV_GROUND_WAVE) {
        VC_MartialBurst_SampleGround(burst->origin.x, burst->origin.z, NULL, &burst->ground.y);
        if (!isfinite(burst->ground.y)) burst->ground.y = burst->origin.y;
    }

    if (cfg->preset == VFX_MARTIAL_ENV_GROUND_WAVE && (force > 0.0f || cfg->applySurfaceZone || cfg->carveMist)) {
        MotionRecipeGroundWaveDesc wave = MotionRecipe_GroundWaveDefault();
        wave.origin = burst->ground;
        wave.speedMps = speed;
        wave.halfWidthM = 0.7f * scale;
        wave.heightBandM = 1.1f * scale;
        wave.peakForceN = 28.0f * force;
        wave.durationSec = duration;
        wave.terrainFn = VC_MartialBurst_SampleGround;
        wave.carveFog = cfg->carveMist;
        wave.applySurfaceState = cfg->applySurfaceZone;
        wave.surfaceKind = MOTION_SURFACE_WET;
        wave.surfaceDurationSec = 2.0f;
        burst->recipe = MotionRecipe_GroundWave(&wave);
    } else if (cfg->preset == VFX_MARTIAL_ENV_WIND_SWEEP && (force > 0.0f || cfg->carveMist)) {
        const MotionDirectionalWaveDesc wave = {
            .origin = burst->origin, .axis = burst->direction, .speedMps = speed,
            .halfWidthM = 0.65f * scale, .peakForceN = 24.0f * force,
            .decayDistanceM = speed * duration, .startRadiusM = 2.0f * scale,
            .endRadiusM = 2.3f * scale, .durationSec = duration,
            .attackSec = 0.07f, .fadeSec = 0.28f, .receiverMask = MOTION_RECEIVER_ALL_ENV,
            .suppressFogCarver = !cfg->carveMist
        };
        burst->field = MotionFields_SpawnDirectionalPressureWave(&wave);
    } else if (cfg->preset == VFX_MARTIAL_ENV_RISING_BURST && force > 0.0f) {
        const MotionThermalPlumeDesc plume = {
            .origin = burst->origin, .axis = {0.0f, 1.0f, 0.0f},
            .heightM = 3.4f * scale, .baseRadiusM = 0.65f * scale, .topRadiusM = 1.55f * scale,
            .updraftMps = 4.9f * force, .entrainmentMps = 1.6f * force, .swirlMps = 2.0f,
            .durationSec = duration, .attackSec = 0.08f, .fadeSec = 0.36f,
            .priority = 8, .receiverMask = MOTION_RECEIVER_ALL_ENV
        };
        burst->field = MotionFields_SpawnThermalPlume(&plume);
    }
    if (cfg->spawnAmbientMist) {
        Vector3 center = burst->ground;
        center.y += 0.3f * scale;
        if (cfg->preset == VFX_MARTIAL_ENV_WIND_SWEEP)
            center = Vector3Add(center, Vector3Scale(burst->direction, 1.1f * scale));
        const LocalFogVolume mist = {
            .shape = FOG_SHAPE_CYLINDER, .position = center,
            .extents = {1.7f * scale, 0.45f * scale, 1.7f * scale},
            .color = VC_MartialBurst_Tint(burst), .density = 0.30f, .edgeSoftness = 0.65f,
            .lifetime = duration, .maxLifetime = duration, .active = true
        };
        burst->mistId = FogVolume_Create(&mist);
        if (burst->mistId > 0)
            FogVolume_SetFlags(burst->mistId, FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE);
    }
}

static int VC_MartialBurst_Spawn(Vector3 origin, Vector3 dir, const VFX_MartialEnvBurstConfig *cfg,
                               bool loop, bool livePreview)
{
    if (!isfinite(origin.x) || !isfinite(origin.y) || !isfinite(origin.z)) return -1;
    for (int i = 0; i < VC_MARTIAL_BURST_CAPACITY; ++i) {
        VC_MartialBurstInstance *burst = &s_martialBursts[i];
        if (burst->handle) continue;

        const float len = hypotf(dir.x, dir.z);
        const Vector3 fwd = isfinite(len) && len > 1e-4f
            ? (Vector3){dir.x / len, 0.0f, dir.z / len} : (Vector3){0.0f, 0.0f, 1.0f};
        if (s_martialBurstNextHandle == INT_MAX) s_martialBurstNextHandle = 0;
        *burst = (VC_MartialBurstInstance){
            .handle = ++s_martialBurstNextHandle, .loop = loop, .livePreview = livePreview,
            .origin = origin, .direction = fwd, .cfg = *cfg, .field = MOTION_FIELD_INVALID
        };
        VC_MartialBurst_StartPulse(burst);
        return burst->handle;
    }
    return -1;
}

int VFX_ComposeMartialEnvBurstEx(Vector3 origin, Vector3 dir, const VFX_MartialEnvBurstConfig *cfg, bool loop)
{
    const VFX_MartialEnvBurstConfig defaults = VFX_MartialEnvBurst_DefaultConfig();
    return VC_MartialBurst_Spawn(origin, dir, cfg ? cfg : &defaults, loop, false);
}

int VFX_ComposeMartialEnvBurst(Vector3 origin)
{
    return VC_MartialBurst_Spawn(origin, (Vector3){0.97f, 0.0f, 0.24f},
                                VFX_MartialEnvBurst_GetLiveConfig(), true, true);
}

void VFX_KillMartialEnvBurst(int handle)
{
    if (handle <= 0) return;
    for (int i = 0; i < VC_MARTIAL_BURST_CAPACITY; ++i) {
        VC_MartialBurstInstance *burst = &s_martialBursts[i];
        if (burst->handle != handle) continue;
        VC_MartialBurst_StopPulse(burst);
        burst->handle = 0;
        return;
    }
}

static void VC_MartialEnvBurst_Update(float dt)
{
    if (!(dt > 0.0f) || !isfinite(dt)) return;
    for (int i = 0; i < VC_MARTIAL_BURST_CAPACITY; ++i) {
        VC_MartialBurstInstance *burst = &s_martialBursts[i];
        if (!burst->handle) continue;
        const float duration = k_martialBurstStyles[burst->cfg.preset].duration;
        const float previousAge = burst->age;
        burst->age += dt;
        if (previousAge < duration && burst->age >= duration) {
            VC_MartialBurst_StopPulse(burst);
            if (!burst->loop) burst->handle = 0;
        }
        if (burst->loop && burst->age >= burst->cfg.loopSeconds) {
            if (burst->livePreview) burst->cfg = *VFX_MartialEnvBurst_GetLiveConfig();
            VC_MartialBurst_StartPulse(burst);
        }
    }
}

// All three surfaces share the same premultiplied draw. UV.y selects
// rolling dust (0..1), a lifted filament (2..3), or a flying fleck (4..5).
static void VC_MartialBurst_Vertex(Vector3 p, float u, float v, Color tint, float opacity)
{
    rlColor4ub(tint.r, tint.g, tint.b, (unsigned char)(tint.a * Clamp(opacity, 0.0f, 1.0f)));
    rlTexCoord2f(u, v);
    rlVertex3f(p.x, p.y, p.z);
}

static void VC_MartialBurst_Fleck(Vector3 p, Vector3 velocity, Vector3 eye, float size,
                                  float opacity, Color tint)
{
    Vector3 axis = Vector3Normalize(velocity);
    Vector3 across = Vector3CrossProduct(Vector3Subtract(eye, p), axis);
    if (Vector3LengthSqr(across) < 1e-6f) return;
    across = Vector3Scale(Vector3Normalize(across), size);
    axis = Vector3Scale(axis, size * 3.8f);
    Vector3 tail = Vector3Subtract(p, axis);
    Vector3 head = Vector3Add(p, axis);
    VC_MartialBurst_Vertex(Vector3Subtract(tail, across), 0, 4, tint, opacity);
    VC_MartialBurst_Vertex(Vector3Add(tail, across), 0, 5, tint, opacity);
    VC_MartialBurst_Vertex(Vector3Add(head, across), 1, 5, tint, opacity);
    VC_MartialBurst_Vertex(Vector3Subtract(head, across), 1, 4, tint, opacity);
}

static void VC_MartialBurst_DrawShell(const VC_MartialBurstInstance *burst, Vector3 eye)
{
    static const float offsets[VC_MARTIAL_BURST_ROWS] = {-1.26f, -0.91f, -0.57f, -0.26f, -0.035f, 0.13f, 0.32f};
    static const float heights[VC_MARTIAL_BURST_ROWS] = {0.0f, 0.12f, 0.44f, 0.87f, 1.0f, 0.76f, 0.0f};
    const VFX_MartialEnvPreset preset = burst->cfg.preset;
    const VC_MartialBurstStyle *style = &k_martialBurstStyles[preset];
    const float t = burst->age / style->duration;
    const float opacity = SmoothStep01(t / 0.105f) * (1.0f - SmoothStep01((t - 0.29f) / 0.71f));
    if (opacity < 0.006f) return;

    const float scale = burst->cfg.scale;
    const float travel = burst->age * style->speed;
    const bool wind = preset == VFX_MARTIAL_ENV_WIND_SWEEP;
    const bool rising = preset == VFX_MARTIAL_ENV_RISING_BURST;
    const float seed = (float)(burst->handle % 37) * 0.73f;
    const Vector3 side = {-burst->direction.z, 0.0f, burst->direction.x};
    const Color tint = VC_MartialBurst_Tint(burst);
    const float radius = rising ? 0.47f + t * 1.02f : fmaxf(0.14f, travel);
    const float depth = wind ? 0.76f + 0.36f * t : fminf(radius * 0.66f, 0.64f + t);
    const float drift = seed + t * (rising ? 2.7f : 0.68f);
    const float lift = SmoothStep01(t / 0.22f) * (1.0f - 0.62f * t);
    Vector3 columns[2][VC_MARTIAL_BURST_ROWS + 2];
    float alpha[2], thread[2], along[2];

    rlCheckRenderBatchLimit(VC_MARTIAL_BURST_SEGMENTS * (VC_MARTIAL_BURST_ROWS + 1) * 4);
    rlBegin(RL_QUADS);
    for (int i = 0; i <= VC_MARTIAL_BURST_SEGMENTS; ++i) {
        const int current = i % 2;
        const int previous = 1 - current;
        const float u = (float)i / VC_MARTIAL_BURST_SEGMENTS;
        const float angle = i == VC_MARTIAL_BURST_SEGMENTS ? 0.0f : u * 2.0f * PI;
        const float lateral = 2.0f * u - 1.0f;
        const float tip = wind ? 1.0f - lateral * lateral : 1.0f;
        const float curl = sinf(3.0f * angle + drift);
        const float crest = 0.18f * curl + 0.11f * sinf(5.0f * angle - drift)
                          + 0.045f * sinf(11.0f * angle + seed);
        const float height = (0.56f + crest) * (0.20f + lift);
        const Vector3 radial = {cosf(angle), 0.0f, sinf(angle)};
        const Vector3 outward = wind ? burst->direction : radial;
        const float reach = radius + crest * depth * 0.36f;
        float groundY = burst->ground.y;
        float slope = 0.0f;
        if (!wind && !rising) {
            Vector3 front = Vector3Add(burst->ground, Vector3Scale(radial, reach * scale));
            Vector3 back = Vector3Subtract(front, Vector3Scale(radial, depth * scale));
            float backY;
            if (!VC_MartialBurst_SampleGround(front.x, front.z, NULL, &groundY))
                groundY = burst->ground.y;
            if (VC_MartialBurst_SampleGround(back.x, back.z, NULL, &backY))
                slope = groundY - backY;
        }
        along[current] = u + drift * 0.049f;
        alpha[current] = opacity * tip;
        float sweep = sinf(2.0f * angle - 1.4f * drift);
        thread[current] = opacity * tip * SmoothStep01(0.55f + 0.61f * sweep);

        for (int j = 0; j < VC_MARTIAL_BURST_ROWS; ++j) {
            const float offset = offsets[j];
            Vector3 p = burst->origin;
            if (wind) {
                float across = lateral * (2.0f + 0.30f * t) * scale;
                float forward = travel - lateral * lateral * 1.72f + offset * depth + crest * 0.16f;
                p = Vector3Add(p, Vector3Add(Vector3Scale(side, across),
                                             Vector3Scale(outward, forward * scale)));
                p.y += (0.09f + (0.13f + 0.42f * lateral * lateral + height * 0.53f) * heights[j]) * scale;
            } else if (rising) {
                // Wind the base into the shoulder of the updraft. Neighbouring
                // rows turn together, so the paint rises with the mesh.
                float v = (float)j / (VC_MARTIAL_BURST_ROWS - 1);
                float twist = angle + v * 1.46f + t * 2.5f;
                float flare = radius * (0.36f + 0.71f * v) + heights[j] * (0.16f + crest * 0.38f);
                p.x += cosf(twist) * flare * scale;
                p.z += sinf(twist) * flare * scale;
                p.y += (0.045f + travel * 0.10f + v * (0.65f + travel * 0.88f + crest * 0.85f)) * scale;
            } else {
                p = Vector3Add(burst->ground, Vector3Scale(radial, (reach + offset * depth) * scale));
                p.y = groundY + slope * offset + (0.035f + heights[j] * height * 0.88f) * scale;
            }
            columns[current][j] = p;
        }

        // The leading curl peels clear of the dust and frays into a fine tip.
        Vector3 lip = columns[current][4];
        Vector3 tangent = outward;
        if (rising) tangent = (Vector3){-sinf(angle + 0.97f + t * 2.5f), 0, cosf(angle + 0.97f + t * 2.5f)};
        float lag = (wind ? -0.38f : 0.06f) + 0.22f * cosf(2.0f * angle - 1.4f * drift);
        Vector3 strand = Vector3Add(lip, Vector3Scale(tangent, lag * scale));
        float heightOffset = rising ? 0.19f + 0.45f * sweep : 0.055f + 0.17f * sweep;
        strand.y += heightOffset * scale * lift;
        Vector3 span = Vector3Scale(tangent, scale * (0.022f + 0.052f * thread[current]));
        span.y = scale * (0.038f + 0.039f * thread[current]);
        columns[current][VC_MARTIAL_BURST_ROWS] = Vector3Subtract(strand, span);
        columns[current][VC_MARTIAL_BURST_ROWS + 1] = Vector3Add(strand, span);

        if (i == 0) continue;
        for (int j = 0; j <= VC_MARTIAL_BURST_ROWS; ++j) {
            if (j == VC_MARTIAL_BURST_ROWS - 1) continue;
            bool filament = j == VC_MARTIAL_BURST_ROWS;
            float *a = filament ? thread : alpha;
            float v0 = filament ? 2.0f : (float)j / (VC_MARTIAL_BURST_ROWS - 1);
            float v1 = filament ? 3.0f : (float)(j + 1) / (VC_MARTIAL_BURST_ROWS - 1);
            VC_MartialBurst_Vertex(columns[previous][j], along[previous], v0, tint, a[previous]);
            VC_MartialBurst_Vertex(columns[current][j], along[current], v0, tint, a[current]);
            VC_MartialBurst_Vertex(columns[current][j+1], along[current], v1, tint, a[current]);
            VC_MartialBurst_Vertex(columns[previous][j+1], along[previous], v1, tint, a[previous]);
        }
        // Individual grains leave the crest at staggered times. Keep the
        // trajectories deterministic and local to this cast (no particle pool).
        float scatter = 0.5f + 0.5f * sinf(i * 17.19f + seed);
        float age = burst->age - 0.41f * scatter;
        if (age > 0.0f && age < 0.44f && tip > 0.05f) {
            float speed = (1.93f + 0.86f * sinf(i * 9.72f)) * (rising ? 1.5f : 1.0f);
            float driftSpeed = (rising ? 1.1f : -0.9f) + 2.13f * cosf(i * 23.87f + seed);
            Vector3 velocity = Vector3Scale(tangent, driftSpeed);
            velocity.y = speed - 4.905f * age;
            Vector3 p = Vector3Add(lip, Vector3Scale(velocity, age * scale));
            velocity.y -= 4.905f * age;
            float fade = SmoothStep01(age / 0.06f) * (1.0f - SmoothStep01((age - 0.16f) / 0.28f));
            VC_MartialBurst_Fleck(p, velocity, eye, scale * (0.009f + 0.015f * scatter),
                                  fade * alpha[current], tint);
        }
    }
    rlEnd();
}

static void VC_MartialEnvBurst_Draw3D(Camera3D cam)
{
    bool visible = false;
    for (int i = 0; i < VC_MARTIAL_BURST_CAPACITY; ++i) {
        const VC_MartialBurstInstance *burst = &s_martialBursts[i];
        if (burst->handle && burst->age < k_martialBurstStyles[burst->cfg.preset].duration) {
            visible = true;
            break;
        }
    }
    if (!visible) return;

    if (!s_martialBurstShaderAttempted) {
        s_martialBurstShaderAttempted = true;
        s_martialBurstShader = ResourceManager_LoadShader("core/shaders/martial_burst.vs",
                                                         "core/shaders/martial_burst.fs");
    }
    if (!s_martialBurstShader.id || s_martialBurstShader.id == rlGetShaderIdDefault()) return;

    VFXRenderScope scope = VFXRender_BeginDraw(VFX_RENDER_PASS_BODY, VFX_SURFACE_PREMULTIPLIED, false);
    if (!scope.active) return;
    rlDisableBackfaceCulling();
    BeginShaderMode(s_martialBurstShader);
    for (int i = 0; i < VC_MARTIAL_BURST_CAPACITY; ++i) {
        const VC_MartialBurstInstance *burst = &s_martialBursts[i];
        if (burst->handle && burst->age < k_martialBurstStyles[burst->cfg.preset].duration)
            VC_MartialBurst_DrawShell(burst, cam.position);
    }
    rlDrawRenderBatchActive();
    EndShaderMode();
    rlEnableBackfaceCulling();
    VFXRender_EndDraw(&scope);
}

#endif

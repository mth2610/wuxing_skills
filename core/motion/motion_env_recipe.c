#include "core/motion/motion_env_recipe.h"
#include <math.h>
#include <string.h>

static MotionRecipeEnvHooks s_hooks = {0};

static bool Recipe_Finite3(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static Vector3 Recipe_UnitOr(Vector3 v, Vector3 fallback)
{
    if (!Recipe_Finite3(v)) return fallback;
    float d = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!(d > 1e-8f) || !isfinite(d)) return fallback;
    float inv = 1.0f / sqrtf(d);
    return (Vector3){v.x * inv, v.y * inv, v.z * inv};
}

static bool Recipe_FlatGroundFallback(float x, float z, void *userData, float *outHeight)
{
    (void)x;
    (void)z;
    if (!outHeight) return false;
    *outHeight = userData ? *(const float *)userData : 0.0f;
    return true;
}

static void Recipe_AddField(MotionRecipeInstance *inst, MotionFieldHandle h)
{
    if (!inst || h == MOTION_FIELD_INVALID || inst->fieldCount >= MOTION_RECIPE_MAX_FIELDS)
        return;
    inst->fields[inst->fieldCount++] = h;
    inst->valid = true;
}

static void Recipe_AddFogVolume(MotionRecipeInstance *inst, int id)
{
    if (!inst || id <= 0 || inst->fogVolumeCount >= MOTION_RECIPE_MAX_FOG_VOLUMES)
        return;
    inst->fogVolumeIds[inst->fogVolumeCount++] = id;
    inst->valid = true;
}

static void Recipe_AddFogCarver(MotionRecipeInstance *inst, int id)
{
    if (!inst || id <= 0 || inst->fogCarverCount >= MOTION_RECIPE_MAX_FOG_CARVERS)
        return;
    inst->fogCarverIds[inst->fogCarverCount++] = id;
    inst->valid = true;
}

void MotionRecipe_SetEnvHooks(const MotionRecipeEnvHooks *hooks)
{
    if (hooks) s_hooks = *hooks;
    else memset(&s_hooks, 0, sizeof(s_hooks));
}

void MotionRecipe_Stop(MotionRecipeInstance *inst)
{
    if (!inst) return;
    for (int i = 0; i < inst->fieldCount; ++i) {
        if (inst->fields[i] != MOTION_FIELD_INVALID)
            MotionFields_Stop(inst->fields[i]);
    }
    if (s_hooks.destroyFogVolume) {
        for (int i = 0; i < inst->fogVolumeCount; ++i) {
            if (inst->fogVolumeIds[i] > 0)
                s_hooks.destroyFogVolume(inst->fogVolumeIds[i]);
        }
    }
    if (s_hooks.destroyFogCarver) {
        for (int i = 0; i < inst->fogCarverCount; ++i) {
            if (inst->fogCarverIds[i] > 0)
                s_hooks.destroyFogCarver(inst->fogCarverIds[i]);
        }
    }
    memset(inst, 0, sizeof(*inst));
}

/* ── 1. ConeBlast ────────────────────────────────────────────────────────── */
MotionRecipeConeBlastDesc MotionRecipe_ConeBlastDefault(void)
{
    return (MotionRecipeConeBlastDesc){
        .origin = {0.0f, 1.0f, 0.0f},
        .direction = {0.0f, 0.0f, 1.0f},
        .speedMps = 18.0f,
        .startRadiusM = 0.8f,
        .endRadiusM = 3.6f,
        .peakForceN = 28.0f,
        .swirlMps = 9.0f,
        .durationSec = 0.85f,
        .receiverMask = MOTION_RECEIVER_ALL_ENV,
        .carveFog = true
    };
}

MotionRecipeInstance MotionRecipe_ConeBlast(const MotionRecipeConeBlastDesc *desc)
{
    MotionRecipeInstance inst = {0};
    if (!desc || !Recipe_Finite3(desc->origin) || !(desc->durationSec > 0.0f) || !isfinite(desc->durationSec))
        return inst;

    const Vector3 dir = Recipe_UnitOr(desc->direction, (Vector3){0.0f, 0.0f, 1.0f});
    const unsigned int mask = desc->receiverMask ? desc->receiverMask : MOTION_RECEIVER_ALL_ENV;
    const float speed = fmaxf(1.0f, isfinite(desc->speedMps) ? desc->speedMps : 18.0f);
    const float startR = fmaxf(0.25f, isfinite(desc->startRadiusM) ? desc->startRadiusM : 0.8f);
    const float endR = fmaxf(startR, isfinite(desc->endRadiusM) ? desc->endRadiusM : 3.6f);

    MotionDirectionalWaveDesc wave = {
        .origin = desc->origin,
        .axis = dir,
        .speedMps = speed,
        .halfWidthM = fmaxf(0.6f, startR * 0.85f),
        .peakForceN = isfinite(desc->peakForceN) ? desc->peakForceN : 28.0f,
        .decayDistanceM = speed * desc->durationSec,
        .startRadiusM = startR,
        .endRadiusM = endR,
        .durationSec = desc->durationSec,
        .attackSec = fminf(0.08f, desc->durationSec * 0.2f),
        .fadeSec = fminf(0.22f, desc->durationSec * 0.35f),
        .receiverMask = mask
    };
    Recipe_AddField(&inst, MotionFields_SpawnDirectionalPressureWave(&wave));

    if (isfinite(desc->swirlMps) && fabsf(desc->swirlMps) > 0.1f) {
        MotionToroidalDesc torus = {
            .center = desc->origin,
            .axis = dir,
            .majorRadiusM = fmaxf(0.6f, startR),
            .tubeRadiusM = fmaxf(0.25f, startR * 0.45f),
            .circulationMps = desc->swirlMps * 0.7f,
            .swirlMps = desc->swirlMps,
            .travelSpeedMps = speed * 0.72f,
            .expansionMps = (endR - startR) / fmaxf(desc->durationSec, 0.1f),
            .durationSec = desc->durationSec,
            .attackSec = fminf(0.08f, desc->durationSec * 0.2f),
            .fadeSec = fminf(0.25f, desc->durationSec * 0.35f),
            .priority = 10,
            .receiverMask = mask
        };
        Recipe_AddField(&inst, MotionFields_SpawnToroidalFlow(&torus));
    }

    /* Note: MotionDirectionalWaveDesc already emits a live moving fog carver via
     * MotionFields_CollectFogCarvers; avoid spawning a duplicate static capsule carver. */
    (void)desc->carveFog;
    return inst;
}

/* ── 2. GroundWave ───────────────────────────────────────────────────────── */
MotionRecipeGroundWaveDesc MotionRecipe_GroundWaveDefault(void)
{
    return (MotionRecipeGroundWaveDesc){
        .origin = {0.0f, 0.0f, 0.0f},
        .speedMps = 14.0f,
        .halfWidthM = 1.2f,
        .heightBandM = 2.6f,
        .peakForceN = 32.0f,
        .liftRatio = 0.45f,
        .durationSec = 1.1f,
        .receiverMask = MOTION_RECEIVER_ALL_ENV,
        .terrainFn = NULL,
        .terrainUserData = NULL,
        .carveFog = true,
        .applySurfaceState = false,
        .surfaceKind = MOTION_SURFACE_SCORCH,
        .surfaceDurationSec = 6.0f
    };
}

MotionRecipeInstance MotionRecipe_GroundWave(const MotionRecipeGroundWaveDesc *desc)
{
    MotionRecipeInstance inst = {0};
    if (!desc || !Recipe_Finite3(desc->origin) || !(desc->durationSec > 0.0f) || !isfinite(desc->durationSec))
        return inst;

    const unsigned int mask = desc->receiverMask ? desc->receiverMask : MOTION_RECEIVER_ALL_ENV;
    const float speed = fmaxf(1.0f, isfinite(desc->speedMps) ? desc->speedMps : 14.0f);
    const float halfW = fmaxf(0.35f, isfinite(desc->halfWidthM) ? desc->halfWidthM : 1.2f);
    const float heightB = fmaxf(0.5f, isfinite(desc->heightBandM) ? desc->heightBandM : 2.6f);

    float fallbackY = desc->origin.y;
    MotionTerrainWaveDesc tw = {
        .origin = desc->origin,
        .speedMps = speed,
        .halfWidthM = halfW,
        .peakForceN = isfinite(desc->peakForceN) ? desc->peakForceN : 32.0f,
        .decayDistanceM = speed * desc->durationSec,
        .heightBandM = heightB,
        .liftRatio = isfinite(desc->liftRatio) ? desc->liftRatio : 0.45f,
        .durationSec = desc->durationSec,
        .attackSec = fminf(0.06f, desc->durationSec * 0.15f),
        .fadeSec = fminf(0.28f, desc->durationSec * 0.35f),
        .receiverMask = mask
    };
    MotionTerrainHeightFn fn = desc->terrainFn ? desc->terrainFn : Recipe_FlatGroundFallback;
    void *ud = desc->terrainFn ? desc->terrainUserData : &fallbackY;
    Recipe_AddField(&inst, MotionFields_SpawnTerrainPressureWave(&tw, fn, ud));

    /* Terrain pressure wave emits its own live expanding carver via MotionFields_CollectFogCarvers. */
    (void)desc->carveFog;
    if (desc->applySurfaceState && s_hooks.addSurfaceStateZone) {
        float surfR = fminf(fmaxf(halfW * 2.5f, speed * desc->durationSec * 0.4f), 10.0f);
        s_hooks.addSurfaceStateZone(desc->origin, surfR, (int)desc->surfaceKind, 0.90f,
                                    fmaxf(0.0f, desc->surfaceDurationSec));
    }
    return inst;
}

/* ── 3. BladeWake ────────────────────────────────────────────────────────── */
MotionRecipeBladeWakeDesc MotionRecipe_BladeWakeDefault(void)
{
    return (MotionRecipeBladeWakeDesc){
        .startPos = {0.0f, 1.2f, 0.0f},
        .endPos = {0.0f, 1.2f, 6.0f},
        .bladeVelocityMps = {0.0f, 0.0f, 22.0f},
        .radiusM = 0.85f,
        .tailLifetimeSec = 0.75f,
        .emissionDurationSec = 0.45f,
        .velocityScale = 0.85f,
        .swirlMps = 4.5f,
        .receiverMask = MOTION_RECEIVER_ALL_ENV,
        .carveFog = true
    };
}

MotionRecipeInstance MotionRecipe_BladeWake(const MotionRecipeBladeWakeDesc *desc)
{
    MotionRecipeInstance inst = {0};
    if (!desc || !Recipe_Finite3(desc->startPos) || !Recipe_Finite3(desc->endPos) ||
        !(desc->tailLifetimeSec > 0.0f) || !(desc->emissionDurationSec > 0.0f))
        return inst;

    const unsigned int mask = desc->receiverMask ? desc->receiverMask : MOTION_RECEIVER_ALL_ENV;
    MotionWakeDesc wd = {
        .radiusM = fmaxf(0.25f, isfinite(desc->radiusM) ? desc->radiusM : 0.85f),
        .tailLifetimeSec = desc->tailLifetimeSec,
        .emissionDurationSec = desc->emissionDurationSec,
        .velocityScale = isfinite(desc->velocityScale) ? desc->velocityScale : 0.85f,
        .swirlMps = isfinite(desc->swirlMps) ? desc->swirlMps : 4.5f,
        .priority = 12,
        .receiverMask = mask
    };
    MotionFieldHandle wh = MotionFields_CreateWake(&wd);
    if (wh != MOTION_FIELD_INVALID) {
        Vector3 vel = Recipe_Finite3(desc->bladeVelocityMps) ? desc->bladeVelocityMps : (Vector3){0};
        MotionFields_RecordWake(wh, desc->startPos, vel, false);
        MotionFields_RecordWake(wh, desc->endPos, vel, false);
        Recipe_AddField(&inst, wh);
    }

    if (desc->carveFog && s_hooks.spawnFogCarver) {
        /* shape 1 = capsule sword-qi rift carving cleanly through mist */
        int cid = s_hooks.spawnFogCarver(1, desc->startPos, desc->endPos,
                                         wd.radiusM, 0.96f, 1.45f, wd.tailLifetimeSec);
        Recipe_AddFogCarver(&inst, cid);
    }
    return inst;
}

/* ── 4. ThermalPlume ─────────────────────────────────────────────────────── */
MotionRecipeThermalPlumeDesc MotionRecipe_ThermalPlumeDefault(void)
{
    return (MotionRecipeThermalPlumeDesc){
        .origin = {0.0f, 0.0f, 0.0f},
        .heightM = 6.0f,
        .baseRadiusM = 1.4f,
        .topRadiusM = 3.2f,
        .updraftMps = 8.5f,
        .entrainmentMps = 3.2f,
        .swirlMps = 3.5f,
        .durationSec = 3.0f,
        .smokeColor = {48, 32, 26, 255},
        .emissionColor = {255, 112, 24, 255},
        .emissionStrength = 2.6f,
        .receiverMask = MOTION_RECEIVER_ALL_ENV,
        .spawnFogVolume = true,
        .scorchGround = true,
        .scorchDurationSec = 8.0f
    };
}

MotionRecipeInstance MotionRecipe_ThermalPlume(const MotionRecipeThermalPlumeDesc *desc)
{
    MotionRecipeInstance inst = {0};
    if (!desc || !Recipe_Finite3(desc->origin) || !(desc->durationSec > 0.0f) || !isfinite(desc->durationSec))
        return inst;

    const unsigned int mask = desc->receiverMask ? desc->receiverMask : MOTION_RECEIVER_ALL_ENV;
    MotionThermalPlumeDesc tp = {
        .origin = desc->origin,
        .axis = {0.0f, 1.0f, 0.0f},
        .heightM = fmaxf(1.0f, isfinite(desc->heightM) ? desc->heightM : 6.0f),
        .baseRadiusM = fmaxf(0.35f, isfinite(desc->baseRadiusM) ? desc->baseRadiusM : 1.4f),
        .topRadiusM = fmaxf(0.5f, isfinite(desc->topRadiusM) ? desc->topRadiusM : 3.2f),
        .updraftMps = fmaxf(0.5f, isfinite(desc->updraftMps) ? desc->updraftMps : 8.5f),
        .entrainmentMps = fmaxf(0.0f, isfinite(desc->entrainmentMps) ? desc->entrainmentMps : 3.2f),
        .swirlMps = isfinite(desc->swirlMps) ? desc->swirlMps : 3.5f,
        .durationSec = desc->durationSec,
        .attackSec = fminf(0.25f, desc->durationSec * 0.2f),
        .fadeSec = fminf(0.65f, desc->durationSec * 0.35f),
        .priority = 8,
        .receiverMask = mask
    };
    Recipe_AddField(&inst, MotionFields_SpawnThermalPlume(&tp));

    if (desc->spawnFogVolume && s_hooks.spawnFogVolume) {
        /* advectMode 4 = FOG_ADVECT_THERMAL_PLUME; center elevated so the rising column stands above ground */
        Vector3 plumeCenter = { desc->origin.x, desc->origin.y + tp.heightM * 0.48f, desc->origin.z };
        int vid = s_hooks.spawnFogVolume(plumeCenter, fmaxf(tp.baseRadiusM, tp.topRadiusM * 0.85f),
                                         tp.heightM, desc->smokeColor, 0.62f, desc->durationSec,
                                         (Vector3){0.0f, tp.updraftMps * 0.04f, 0.0f},
                                         4, 0.92f, desc->emissionColor, fmaxf(0.0f, desc->emissionStrength));
        Recipe_AddFogVolume(&inst, vid);
    }
    if (desc->scorchGround && s_hooks.addSurfaceStateZone) {
        s_hooks.addSurfaceStateZone(desc->origin, tp.baseRadiusM * 1.35f,
                                    (int)MOTION_SURFACE_SCORCH, 0.95f, fmaxf(0.0f, desc->scorchDurationSec));
    }
    return inst;
}

/* ── 5. ColdDowndraft ────────────────────────────────────────────────────── */
MotionRecipeColdDowndraftDesc MotionRecipe_ColdDowndraftDefault(void)
{
    return (MotionRecipeColdDowndraftDesc){
        .origin = {0.0f, 0.0f, 0.0f},
        .radiusM = 4.2f,
        .heightM = 2.2f,
        .downdraftMps = 4.5f,
        .outwardSpeedMps = 5.5f,
        .durationSec = 3.5f,
        .mistColor = {170, 220, 255, 255},
        .receiverMask = MOTION_RECEIVER_ALL_ENV,
        .spawnFogVolume = true,
        .frostGround = true,
        .frostDurationSec = 7.0f
    };
}

MotionRecipeInstance MotionRecipe_ColdDowndraft(const MotionRecipeColdDowndraftDesc *desc)
{
    MotionRecipeInstance inst = {0};
    if (!desc || !Recipe_Finite3(desc->origin) || !(desc->durationSec > 0.0f) || !isfinite(desc->durationSec))
        return inst;

    const unsigned int mask = desc->receiverMask ? desc->receiverMask : MOTION_RECEIVER_ALL_ENV;
    const float rad = fmaxf(0.6f, isfinite(desc->radiusM) ? desc->radiusM : 4.2f);
    const float h = fmaxf(0.5f, isfinite(desc->heightM) ? desc->heightM : 2.2f);

    MotionToroidalDesc coldRing = {
        .center = {desc->origin.x, desc->origin.y + h * 0.35f, desc->origin.z},
        .axis = {0.0f, -1.0f, 0.0f},
        .majorRadiusM = rad * 0.55f,
        .tubeRadiusM = fmaxf(0.35f, rad * 0.25f),
        .circulationMps = fmaxf(0.5f, isfinite(desc->downdraftMps) ? desc->downdraftMps : 4.5f),
        .swirlMps = isfinite(desc->outwardSpeedMps) ? desc->outwardSpeedMps * 0.35f : 1.8f,
        .travelSpeedMps = 0.0f,
        .expansionMps = fmaxf(0.0f, isfinite(desc->outwardSpeedMps) ? desc->outwardSpeedMps * 0.25f : 1.0f),
        .durationSec = desc->durationSec,
        .attackSec = fminf(0.25f, desc->durationSec * 0.2f),
        .fadeSec = fminf(0.75f, desc->durationSec * 0.35f),
        .priority = 6,
        .receiverMask = mask
    };
    Recipe_AddField(&inst, MotionFields_SpawnToroidalFlow(&coldRing));

    if (desc->spawnFogVolume && s_hooks.spawnFogVolume) {
        /* advectMode 1 = FOG_ADVECT_CURL, low ground-hugging frost mist blanket */
        float mistH = fmaxf(0.95f, h * 0.55f);
        Vector3 mistCenter = { desc->origin.x, desc->origin.y + mistH * 0.45f, desc->origin.z };
        int vid = s_hooks.spawnFogVolume(mistCenter, rad * 1.12f, mistH, desc->mistColor, 0.58f, desc->durationSec,
                                         (Vector3){0.0f, -0.04f, 0.0f},
                                         1, 0.92f, (Color){145, 220, 255, 255}, 0.50f);
        Recipe_AddFogVolume(&inst, vid);
    }
    if (desc->spawnFogVolume && s_hooks.spawnFogCarver) {
        /* Central cold downdraft impact depression with compressed rim */
        Vector3 eyePos = { desc->origin.x, desc->origin.y + 0.35f, desc->origin.z };
        int cid = s_hooks.spawnFogCarver(0, eyePos, eyePos,
                                         fmaxf(0.45f, rad * 0.24f), 0.72f, 1.15f, desc->durationSec);
        Recipe_AddFogCarver(&inst, cid);
    }
    if (desc->frostGround && s_hooks.addSurfaceStateZone) {
        s_hooks.addSurfaceStateZone(desc->origin, rad * 1.1f,
                                    (int)MOTION_SURFACE_FROST, 0.90f, fmaxf(0.0f, desc->frostDurationSec));
    }
    return inst;
}

/* ── 6. FormationRing ────────────────────────────────────────────────────── */
MotionRecipeFormationRingDesc MotionRecipe_FormationRingDefault(void)
{
    return (MotionRecipeFormationRingDesc){
        .center = {0.0f, 0.8f, 0.0f},
        .axis = {0.0f, 1.0f, 0.0f},
        .majorRadiusM = 4.5f,
        .tubeRadiusM = 1.2f,
        .circulationMps = 4.0f,
        .swirlMps = 9.5f,
        .durationSec = 5.0f,
        .qiColor = {115, 235, 210, 255},
        .emissionStrength = 1.9f,
        .receiverMask = MOTION_RECEIVER_ALL_ENV,
        .spawnFogVolume = true,
        .carveCenterEye = true
    };
}

MotionRecipeInstance MotionRecipe_FormationRing(const MotionRecipeFormationRingDesc *desc)
{
    MotionRecipeInstance inst = {0};
    if (!desc || !Recipe_Finite3(desc->center) || !(desc->durationSec > 0.0f) || !isfinite(desc->durationSec))
        return inst;

    const unsigned int mask = desc->receiverMask ? desc->receiverMask : MOTION_RECEIVER_ALL_ENV;
    const Vector3 axis = Recipe_UnitOr(desc->axis, (Vector3){0.0f, 1.0f, 0.0f});
    const float majorR = fmaxf(0.8f, isfinite(desc->majorRadiusM) ? desc->majorRadiusM : 4.5f);
    const float tubeR = fminf(majorR * 0.85f, fmaxf(0.25f, isfinite(desc->tubeRadiusM) ? desc->tubeRadiusM : 1.2f));

    MotionToroidalDesc ring = {
        .center = desc->center,
        .axis = axis,
        .majorRadiusM = majorR,
        .tubeRadiusM = tubeR,
        .circulationMps = isfinite(desc->circulationMps) ? desc->circulationMps : 4.0f,
        .swirlMps = isfinite(desc->swirlMps) ? desc->swirlMps : 9.5f,
        .travelSpeedMps = 0.0f,
        .expansionMps = 0.0f,
        .durationSec = desc->durationSec,
        .attackSec = fminf(0.35f, desc->durationSec * 0.2f),
        .fadeSec = fminf(0.8f, desc->durationSec * 0.3f),
        .priority = 10,
        .receiverMask = mask
    };
    Recipe_AddField(&inst, MotionFields_SpawnToroidalFlow(&ring));

    if (desc->spawnFogVolume && s_hooks.spawnFogVolume) {
        /* advectMode 3 = FOG_ADVECT_TOROIDAL (sculpted hollow 3D swirling qi ring) */
        int vid = s_hooks.spawnFogVolume(desc->center, majorR + tubeR, fmaxf(1.35f, tubeR * 1.45f),
                                         desc->qiColor, 0.56f, desc->durationSec, (Vector3){0},
                                         3, 0.95f, desc->qiColor, fmaxf(0.0f, desc->emissionStrength));
        Recipe_AddFogVolume(&inst, vid);
    }
    if (desc->carveCenterEye && s_hooks.spawnFogCarver) {
        /* shape 0 = sphere calm eye in center of formation */
        int cid = s_hooks.spawnFogCarver(0, desc->center, desc->center,
                                         fmaxf(0.6f, majorR * 0.52f), 0.92f, 0.85f, desc->durationSec);
        Recipe_AddFogCarver(&inst, cid);
    }
    return inst;
}

// DRAGON QI — GPU-skinned animated 3D Asian Dragon VFX compositions & curve presets
// (shared foundation for Giáng Long Thập Bát Chưởng and spirit summons).

static int s_dragonQiAssetHandle = -1;

int VFX_DragonQi_GetAsset(void)
{
    if (s_dragonQiAssetHandle < 0 || !VFXModel_IsAssetValid(s_dragonQiAssetHandle)) {
        s_dragonQiAssetHandle = VFXModel_RegisterAsset("assets/vfx/models/dragon_v12_gold.glb");
    }
    return s_dragonQiAssetHandle;
}

int VFX_ComposeDragonQi(Vector3 origin, VC_MaterialId material)
{
    (void)material;
    int asset = VFX_DragonQi_GetAsset();
    if (asset < 0) return -1;

    VFXModelSpawnParams params = { 0 };
    params.position      = (Vector3){ origin.x, origin.y + 1.35f, origin.z };
    params.rotationEuler = (Vector3){ 0.0f, 0.45f, 0.0f };
    params.scale         = 0.52f;
    params.clipName      = "swim_s";
    params.loop          = true;
    params.animSpeed     = 1.2f;
    params.lifetime      = 0.0f;
    params.fadeInTime    = 0.25f;
    params.fadeOutTime   = 0.35f;
    params.style         = VFX_MODEL_STYLE_QI_SPIRIT;
    params.tint          = (Color){ 242, 188, 62, 255 };
    params.glowColor     = (Color){ 250, 190, 42, 255 };
    params.glowIntensity = 2.20f;
    params.opacity       = 0.82f;

    return VFXModel_Spawn(asset, &params);
}

void VFX_KillDragonQi(int handle)
{
    VFXModel_Kill(handle);
}

Vector3 VFX_DragonCurve_Evaluate(float s, void *userData)
{
    const VFX_DragonCurveSpec *spec = (const VFX_DragonCurveSpec *)userData;
    if (!spec) return (Vector3){ 0.0f, 1.2f, 0.0f };

    float sc = (spec->scale > 0.05f) ? spec->scale : 1.0f;
    Vector3 dir   = spec->dir;
    Vector3 right = spec->right;

    if (spec->kind == VFX_DRAGON_CURVE_ORBIT) {
        float rad = (spec->radius > 0.2f) ? spec->radius : (2.2f * sc);
        float ang = spec->phaseOffset + (s / fmaxf(rad, 0.25f)) * spec->waveSign;
        Vector3 p = {
            spec->origin.x + cosf(ang) * rad,
            spec->origin.y + sinf(ang * 2.0f) * spec->verAmp,
            spec->origin.z + sinf(ang) * rad
        };
        return p;
    }

    if (spec->kind == VFX_DRAGON_CURVE_KICK_ARC) {
        /* 3D tilted crescent-kick arc around caster origin, matching inside_crescent_kick's
         * oblique leg sweep plane (ang=0: +dir front, -PI/2: +right, +PI/2: -right left, +PI: behind).
         * phaseOffset holds the azimuth (rad) of the tilted plane's vertical crest (+65 deg for RFoot). */
        float rad      = (spec->radius > 0.2f) ? spec->radius : (1.26f * sc);
        float vAmp     = (spec->verAmp > 0.01f) ? spec->verAmp : (0.64f * sc);
        float arcScale = sqrtf(rad * rad + 0.5f * vAmp * vAmp);
        float sign     = (spec->waveSign < 0.0f) ? -1.0f : 1.0f;
        float ang      = s / fmaxf(arcScale, 0.25f);
        float rLocal   = rad + sinf(ang * 3.0f) * spec->latAmp;
        Vector3 p = spec->origin;
        p = Vector3Add(p, Vector3Scale(dir,   cosf(ang) * rLocal));
        p = Vector3Add(p, Vector3Scale(right, -sinf(ang) * rLocal * sign));
        p.y = spec->groundY + 0.84f * sc + vAmp * cosf(ang - spec->phaseOffset);
        return p;
    }

    if (spec->kind == VFX_DRAGON_CURVE_RISING_ERUPT) {
        float rise = Clamp(s / 3.2f, 0.0f, 1.0f);
        float ang  = spec->phaseOffset + s * 1.15f * spec->waveSign;
        float rad  = spec->latAmp * (1.0f - 0.35f * rise);
        Vector3 p = Vector3Add(spec->origin, Vector3Scale(dir, fmaxf(s, 0.0f) * 0.72f));
        p = Vector3Add(p, Vector3Scale(right, sinf(ang) * rad));
        float gY = MapManager_GetGroundHeightAt(p.x, p.z);
        p.y = gY - 0.65f + s * 0.85f + cosf(ang) * spec->verAmp;
        return p;
    }

    if (spec->kind == VFX_DRAGON_CURVE_DIVE_SLAM) {
        /* Single C-infinity analytic curve (zero piecewise kinks, true chord-length speed).
         * spec->range is the horizontal distance from spec->origin to impactPoint.
         * Smooth aerial arch for u < 1, hits exact impactPoint at u == 1, plunges into ground for u > 1. */
        float horizDist = fmaxf(spec->range, 1.5f);
        float dropH     = 3.2f * sc;
        float startY    = spec->origin.y + dropH;
        float endY      = spec->groundY + 0.08f;
        float dy        = startY - endY;
        float chordLen  = sqrtf(horizDist * horizDist + dy * dy);
        if (chordLen < 0.5f) chordLen = 0.5f;

        float u = s / chordLen;

        /* Linear chord advance + smooth Gaussian aerial arch that vanishes cleanly at u == 1 */
        float fwdDist  = u * horizDist;
        float archLift = 0.68f * sc * (1.0f - u) * expf(-3.2f * (u - 0.25f) * (u - 0.25f));
        float baseY    = startY + (endY - startY) * u + archLift;

        /* Smooth C-infinity lateral serpentine taper (full S-wave in sky -> 0 at impact) */
        float waveEnv = 0.5f * (1.0f - tanhf((u - 0.72f) * 4.8f));
        float ang     = spec->phaseOffset + s * 1.05f * spec->waveSign;
        float lat     = sinf(ang) * spec->latAmp * waveEnv;

        Vector3 p = Vector3Add(spec->origin, Vector3Scale(dir, fwdDist));
        p = Vector3Add(p, Vector3Scale(right, lat));
        p.y = baseY + cosf(ang) * spec->verAmp * waveEnv * 0.45f;
        return p;
    }

    /* S_SURGE or HELIX */
    if (s < 0.0f) {
        float back = -s;
        float coilAngle = back * 0.85f * spec->waveSign + spec->phaseOffset;
        float coilRad   = fminf(back * 0.42f, 1.10f) * sc;
        Vector3 p = Vector3Add(spec->origin, Vector3Scale(dir, -back * 0.55f));
        p = Vector3Add(p, Vector3Scale(right, sinf(coilAngle) * coilRad));
        p.y = spec->groundY + 1.15f + (1.0f - cosf(coilAngle)) * 0.22f * sc;
        return p;
    }

    float ramp = Clamp(s / 1.6f, 0.0f, 1.0f);
    ramp = ramp * ramp * (3.0f - 2.0f * ramp);
    float freq  = (spec->kind == VFX_DRAGON_CURVE_HELIX) ? 1.25f : 0.92f;
    float phase = s * freq + spec->phaseOffset;
    float lat   = sinf(phase) * spec->latAmp * ramp * spec->waveSign;
    float ver   = ((spec->kind == VFX_DRAGON_CURVE_HELIX) ? cosf(phase) : cosf(phase - 0.7f)) * spec->verAmp * ramp;

    float impactRise = 0.0f;
    if (spec->impacted && s > spec->impactArc - 0.4f) {
        impactRise = fmaxf(0.0f, s - (spec->impactArc - 0.4f)) * 0.55f;
    }

    Vector3 p = Vector3Add(spec->origin, Vector3Scale(dir, s));
    p = Vector3Add(p, Vector3Scale(right, lat));
    float gY = MapManager_GetGroundHeightAt(p.x, p.z);
    p.y = gY + 1.22f + 0.16f * ramp + ver + impactRise;
    return p;
}

static ForceField s_dragonWakeField;
static bool       s_dragonWakeFieldReady = false;
static const ParticleDynamicsProfile s_dragonWakeDynamics = {
    .inverseMassKg = 3.8f,
    .gravityScale = -0.14f,  /* Gentle golden thermal lift */
    .linearDragPerSecond = 2.0f,
    .terminalSpeedMps = 14.0f,
    .windCouplingHz = 7.5f,  /* Responsive aerodynamic coupling to the dragon's MotionWake vortex */
    .windSusceptibility = 1.0f,
};

MotionFieldHandle VFX_DragonQi_CreateMotionWake(float radiusM, float emissionDurationSec,
                                                float tailLifetimeSec, float swirlMps)
{
    MotionWakeDesc wd = { 0 };
    wd.radiusM             = Clamp(radiusM, 0.8f, 4.5f);
    wd.emissionDurationSec = fmaxf(emissionDurationSec, 0.15f);
    wd.tailLifetimeSec     = Clamp(tailLifetimeSec, 0.35f, 2.0f);
    wd.velocityScale       = 0.72f;
    wd.swirlMps            = Clamp(swirlMps, -16.0f, 16.0f);
    wd.priority            = 7;
    wd.receiverMask        = MOTION_RECEIVER_ALL_ENV;
    return MotionFields_CreateWake(&wd);
}

void VFX_DragonQi_UpdateMotionWake(MotionFieldHandle handle, Vector3 headPos, Vector3 headVel)
{
    if (handle == MOTION_FIELD_INVALID) return;
    MotionFields_RecordWake(handle, headPos, headVel, false);
}

void VFX_DragonQi_EndMotionWake(MotionFieldHandle *handle, bool immediate)
{
    if (!handle || *handle == MOTION_FIELD_INVALID) return;
    if (immediate) {
        MotionFields_Stop(*handle);
    } else {
        MotionFields_EndWake(*handle);
    }
    *handle = MOTION_FIELD_INVALID;
}

void VFX_DragonQi_EmitWakeSparks(Vector3 pos, Vector3 velDir, float scale, int count)
{
    if (scale <= 0.05f || count <= 0) return;
    if (count > 24) count = 24;

    if (!s_dragonWakeFieldReady) {
        ForceField_Clear(&s_dragonWakeField);
        ForceField_AddLayer(&s_dragonWakeField, (ForceLayer){
            .type = FORCE_NOISE_CURL,
            .strength = 0.85f,
            .noiseScale = 2.1f,
            .noiseSpeed = 1.8f
        });
        s_dragonWakeFieldReady = true;
    }

    Vector3 fwdDir = (Vector3LengthSqr(velDir) > 1e-4f)
        ? Vector3Normalize(velDir)
        : (Vector3){ 0.0f, 1.0f, 0.0f };
    Vector3 refUp = (fabsf(fwdDir.y) < 0.90f) ? (Vector3){ 0.0f, 1.0f, 0.0f } : (Vector3){ 1.0f, 0.0f, 0.0f };
    Vector3 basisR = Vector3Normalize(Vector3CrossProduct(refUp, fwdDir));
    Vector3 basisU = Vector3Normalize(Vector3CrossProduct(fwdDir, basisR));
    Texture2D sparkTex = ParticleSystem_SparkCapsuleSprite();

    for (int i = 0; i < count; i++) {
        /* Spawn in an outer 3D ring around the dragon's body so MotionWake's swirl whips
         * embers around the silhouette without blocking or outshining the dragon's face. */
        float ang = Random01() * 6.2831853f;
        float ringR = Math_Mix(0.32f, 0.72f, Random01()) * scale;
        float axial = (Random01() - 0.5f) * 0.45f * scale;
        Vector3 radial = Vector3Add(Vector3Scale(basisR, cosf(ang)), Vector3Scale(basisU, sinf(ang)));
        Vector3 spawnPos = Vector3Add(pos, Vector3Add(Vector3Scale(radial, ringR), Vector3Scale(fwdDir, axial)));

        /* Subtle initial outward/forward puff; the dragon's MotionWake field drives the sweeping swirl */
        Vector3 vel = Vector3Add(
            Vector3Scale(fwdDir, Math_Mix(0.8f, 2.6f, Random01()) * scale),
            Vector3Scale(radial, Math_Mix(0.6f, 2.0f, Random01()) * scale)
        );
        vel.y += Math_Mix(0.20f, 0.85f, Random01()) * scale;

        ParticleConfig p = {
            .position = spawnPos,
            .velocity = { 0 },
            .radius = Math_Mix(0.032f, 0.064f, Random01()) * scale,
            .lifetime = Math_Mix(0.46f, 0.88f, Random01()),
            .forceField = &s_dragonWakeField,
            .windInfluence = 1.0f,
            .physics.dynamics = &s_dragonWakeDynamics,
            .physics.initialImpulseNs = Vector3Scale(vel, 0.26f),
            .physics.spatialMotionOnly = true,
            .physics.receiveMotionFields = true,
            .colorStart = (Color){ 238, 168, 42, 205 },
            .colorEnd = (Color){ 196, 72, 12, 0 },
            .physics.collisionEnabled = false,
            .render.texture = sparkTex,
            .render.blendMode = VFX_BLEND_PREMULTIPLIED,
            .render.unlit = 1,
            .render.contrastProfile = VFX_CONTRAST_FIRE,
            .render.emissiveBoost = 1.55f,
            .render.stretchStrength = 0.11f,
            .render.stretchMinSpeed = 0.6f,
            .render.facingMode = VFX_FACING_VELOCITY,
            .render.trailLength = 0,
        };
        SpawnParticle(p);
    }
}

void VFX_ComposeDragonSlam(Vector3 impactPos, float scale, bool withGroundCrack)
{
    float sc = (scale > 0.1f) ? scale : 1.0f;
    float groundY = MapManager_GetGroundHeightAt(impactPos.x, impactPos.z);
    Vector3 gp = { impactPos.x, groundY + 0.16f, impactPos.z };
    Vector3 burstPos = { impactPos.x, fmaxf(impactPos.y, groundY + 0.85f * sc), impactPos.z };

    /* 1. Volumetric Raymarched Energy Burst (unified Imperial Dragon Qi gold, zero smoke) */
    VFX_VolumetricEnergyBurstConfig burst = VFX_VolumetricEnergyBurst_DefaultConfig();
    burst.position           = burstPos;
    burst.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
    burst.scale              = (withGroundCrack ? 0.64f : 0.54f) * sc;
    burst.duration           = withGroundCrack ? 1.05f : 0.84f;
    burst.exposure           = withGroundCrack ? 1.06f : 0.96f;
    burst.smokeDensity       = 0.0f;
    burst.turbulence         = withGroundCrack ? 1.38f : 1.24f;
    burst.refractionStrength = withGroundCrack ? 1.05f : 0.85f;
    burst.maxSteps           = withGroundCrack ? 28 : 26;
    burst.enableLight        = false; /* Dedicated DragonSlam VFXLight below */
    VFX_ComposeVolumetricEnergyBurst(&burst);

    /* 2. Ground-hugging Raymarch Mach Shockwave (Double Pulse on ultimate, Ground Ring on standard) */
    VFX_RaymarchShockwaveConfig shock = VFX_RaymarchShockwave_DefaultConfig();
    shock.position           = gp;
    shock.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
    shock.shape              = withGroundCrack ? VFX_RAYMARCH_SHOCK_DOUBLE_PULSE
                                               : VFX_RAYMARCH_SHOCK_GROUND_RING;
    shock.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
    shock.scale              = (withGroundCrack ? 0.78f : 0.64f) * sc;
    shock.duration           = withGroundCrack ? 0.88f : 0.70f;
    shock.exposure           = withGroundCrack ? 1.00f : 0.96f;
    shock.smokeDensity       = 0.0f;
    shock.turbulence         = 1.22f;
    shock.refractionStrength = 0.95f;
    shock.maxSteps           = 22;
    shock.enableLight        = false;
    VFX_ComposeRaymarchShockwave(&shock);

    /* 2b. Ultimate slams add a crisp 3D spherical shock dome framing the volumetric detonation */
    if (withGroundCrack) {
        VFX_RaymarchShockwaveConfig dome = VFX_RaymarchShockwave_DefaultConfig();
        dome.position           = burstPos;
        dome.direction          = (Vector3){ 0.0f, 1.0f, 0.0f };
        dome.shape              = VFX_RAYMARCH_SHOCK_SPHERE_DOME;
        dome.palette            = VFX_VOL_ENERGY_PALETTE_GOLDEN_METAL;
        dome.scale              = 0.46f * sc;
        dome.duration           = 0.46f;
        dome.exposure           = 0.90f;
        dome.smokeDensity       = 0.0f;
        dome.turbulence         = 1.15f;
        dome.refractionStrength = 0.55f;
        dome.maxSteps           = 18;
        dome.enableLight        = false;
        VFX_ComposeRaymarchShockwave(&dome);
    }

    /* 3. Two-tier bouncing golden ember cascade, radial foliage wind & bright Imperial Gold flash */
    VFX_ComposeEmberBurst(impactPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY,
                          (withGroundCrack ? 1.02f : 0.84f) * sc, withGroundCrack ? 0.85f : 0.65f);

    Wind_SpawnRadialBlast(impactPos, (withGroundCrack ? 3.6f : 3.0f) * sc,
                          withGroundCrack ? 9.5f : 8.0f, 0.24f);
    VFXLight_Spawn(impactPos, (Color){ 255, 218, 98, 255 },
                   (withGroundCrack ? 4.4f : 3.6f) * sc, 0.28f, VFX_PRIORITY_HIGH_ULTIMATE);
}

void VFX_ComposePalmPrint(Vector3 pos, Vector3 normal, float radius, float duration)
{
    /* Replaced flat 2D ground ink gather with pure 3D rising golden sparks + dynamic light */
    float r = (radius > 0.1f) ? radius : 1.4f;
    float d = (duration > 0.05f) ? duration : 0.32f;
    Vector3 n = (Vector3Length(normal) > 1e-4f) ? Vector3Normalize(normal) : (Vector3){ 0.0f, 1.0f, 0.0f };

    VFX_DragonQi_EmitWakeSparks(pos, Vector3Negate(n), r * 0.65f, 8);
    VFXLight_Spawn(pos, (Color){ 255, 212, 92, 255 }, r * 1.15f, d, VFX_PRIORITY_HIGH_ULTIMATE);
}

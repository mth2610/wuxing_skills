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
    params.tint          = (Color){ 228, 192, 86, 255 };
    params.glowColor     = (Color){ 255, 242, 166, 255 };
    params.glowIntensity = 3.10f;
    params.opacity       = 0.80f;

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

void VFX_ComposeDragonSlam(Vector3 impactPos, float scale, bool withGroundCrack)
{
    (void)withGroundCrack;
    float sc = (scale > 0.1f) ? scale : 1.0f;
    Vector3 gp = { impactPos.x, MapManager_GetGroundHeightAt(impactPos.x, impactPos.z) + 0.04f, impactPos.z };

    /* 1. Ground-hugging Holy Bloom ink & Golden Qi wash + silky Golden Energy Wisp ring moving outward */
    VFX_InkSpreadConfig slamWash = VFX_InkSpread_DefaultConfig();
    slamWash.variant  = VFX_INK_HOLY_BLOOM;
    slamWash.radius   = 2.65f * sc;
    slamWash.swirl    = 1.15f;
    slamWash.density  = 1.15f;
    slamWash.speed    = 1.25f;
    slamWash.emission = 1.15f;
    slamWash.qiSwirl  = 0.38f;
    slamWash.inward   = false;
    VFX_InkSpread_SpawnEx(gp, &slamWash, 0.42f);

    VFX_ComposeSurfaceParticleRing(gp, VC_MAT_HOLY, 1.30f * sc, 0.85f,
                                   VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP);

    /* 2. Translucent upward Golden Qi pressure cone where the dragon plunges into the earth */
    VFX_MartialShockCone_Spawn(gp, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY,
                               2.10f * sc, 1.55f * sc, 0.28f);

    /* 3. Refined golden sparks */
    VFX_ComposeEmberBurst(impactPos, (Vector3){ 0.0f, 1.0f, 0.0f }, VC_MAT_HOLY, 0.85f * sc, 0.62f);

    Wind_SpawnRadialBlast(impactPos, 3.2f * sc, 8.5f, 0.22f);
    VFXLight_Spawn(impactPos, (Color){ 255, 234, 146, 255 }, 3.8f * sc, 0.30f, VFX_PRIORITY_HIGH_ULTIMATE);
}

void VFX_ComposePalmPrint(Vector3 pos, Vector3 normal, float radius, float duration)
{
    float r = (radius > 0.1f) ? radius : 1.4f;
    float d = (duration > 0.05f) ? duration : 0.32f;
    Vector3 n = (Vector3Length(normal) > 1e-4f) ? Vector3Normalize(normal) : (Vector3){ 0.0f, 1.0f, 0.0f };

    /* Single clean inward-converging Holy Bloom ink & Golden Qi wash drawing energy into the landing point */
    VFX_InkSpreadConfig gather = VFX_InkSpread_DefaultConfig();
    gather.variant  = VFX_INK_HOLY_BLOOM;
    gather.radius   = r;
    gather.swirl    = 1.10f;
    gather.density  = 1.05f;
    gather.speed    = 1.00f;
    gather.emission = 0.95f;
    gather.qiSwirl  = 0.35f;
    gather.inward   = true;
    VFX_InkSpread_SpawnNormalEx(pos, n, &gather, d);

    VFXLight_Spawn(pos, (Color){ 255, 228, 134, 255 }, r * 1.15f, d, VFX_PRIORITY_HIGH_ULTIMATE);
}

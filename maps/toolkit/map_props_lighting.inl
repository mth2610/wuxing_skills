// Generalized Multi-Phase Lighting, Atmosphere & PostFX Controller
// Included into map_props.c — not a standalone compilation unit.

static MapLightingPhase MapLighting_BlendPhase(MapLightingPhase a, MapLightingPhase b, float t)
{
    MapLightingPhase out = b;
    out.sky = ColorLerp(a.sky, b.sky, t);
    out.propTint = ColorLerp(a.propTint, b.propTint, t);
    out.ambient = ColorLerp(a.ambient, b.ambient, t);
    out.sun = ColorLerp(a.sun, b.sun, t);
    out.direct = Lerp(a.direct, b.direct, t);
    out.fogNear = Lerp(a.fogNear, b.fogNear, t);
    out.fogFar = Lerp(a.fogFar, b.fogFar, t);
    out.fogDensity = Lerp(a.fogDensity, b.fogDensity, t);
    out.fogCoverage = Lerp(a.fogCoverage, b.fogCoverage, t);
    out.post.exposure = Lerp(a.post.exposure, b.post.exposure, t);
    out.post.contrast = Lerp(a.post.contrast, b.post.contrast, t);
    out.post.saturation = Lerp(a.post.saturation, b.post.saturation, t);
    out.post.bloomIntensity = Lerp(a.post.bloomIntensity, b.post.bloomIntensity, t);
    out.post.bloomThreshold = Lerp(a.post.bloomThreshold, b.post.bloomThreshold, t);
    out.post.bloomKnee = Lerp(a.post.bloomKnee, b.post.bloomKnee, t);
    out.post.bloomScatter = Lerp(a.post.bloomScatter, b.post.bloomScatter, t);
    out.post.hueRestore = Lerp(a.post.hueRestore, b.post.hueRestore, t);
    out.post.highlightProtection = Lerp(a.post.highlightProtection, b.post.highlightProtection, t);
    out.post.gtaoStrength = Lerp(a.post.gtaoStrength, b.post.gtaoStrength, t);
    out.post.shadowTint = Vector3Lerp(a.post.shadowTint, b.post.shadowTint, t);
    out.post.highlightTint = Vector3Lerp(a.post.highlightTint, b.post.highlightTint, t);
    out.post.gtaoTint = Vector3Lerp(a.post.gtaoTint, b.post.gtaoTint, t);
    out.night = Lerp(a.night, b.night, t);
    out.moonOcclusion = Lerp(a.moonOcclusion, b.moonOcclusion, t);
    out.godRay = Lerp(a.godRay, b.godRay, t);
    out.cloud = Lerp(a.cloud, b.cloud, t);
    out.mist = Lerp(a.mist, b.mist, t);
    out.sunDirection = Vector3Normalize(Vector3Lerp(a.sunDirection, b.sunDirection, t));
    return out;
}

void MapLighting_Init(MapLightingController *ctrl, const MapLightingPhase *phases, int phaseCount)
{
    if (!ctrl) return;
    memset(ctrl, 0, sizeof(*ctrl));
    ctrl->phases = phases;
    ctrl->phaseCount = phaseCount;
    ctrl->transitionSeconds = 2.5f;
    ctrl->groundBounceTint = (Vector3){0.93f, 0.88f, 0.79f};
    ctrl->shadowColor = (Color){21, 27, 33, 122};
    ctrl->cloudWorldSize = 150.0f;
    ctrl->cloudPlaneHeight = 90.0f;
    ctrl->cloudCoverage = 0.42f;
    ctrl->cloudSoftness = 0.30f;
    ctrl->cloudWindSpeedScale = 0.70f;
    ctrl->progress = 1.0f;
    if (phases && phaseCount > 0) {
        ctrl->current = phases[0];
        ctrl->from = phases[0];
    }
}

void MapLighting_Apply(const MapLightingController *ctrl, MapSkyDome *sky)
{
    if (!ctrl) return;
    const MapLightingPhase *p = &ctrl->current;
    if (sky) {
        sky->nightFloor = p->night;
        sky->moonOcclusion = p->moonOcclusion;
    }
    Environment_SetAmbientColor(p->ambient);
    Environment_SetGroundBounceTint(ctrl->groundBounceTint);
    VolumetricFog_SetDistantCoverage(p->fogCoverage);
    Environment_SetSunColor(p->sun);
    Environment_SetSunDirection(p->sunDirection);
    Environment_SetSunIntensity(p->direct);
    Environment_SetShadowColor(ctrl->shadowColor);

    const EnvFogConfig fog = {
        .color = p->sky,
        .start = p->fogNear,
        .end = p->fogFar,
        .density = p->fogDensity,
        .enabled = true,
    };
    const AtmosphereProfile atmosphere = Environment_DeriveAtmosphere(fog, p->direct);
    Environment_SetAtmosphereProfile(&atmosphere);
    VolumetricFog_SetGodRayIntensity(p->godRay);

    const EnvCloudShadowConfig cloud = {
        .enabled = p->cloud > 0.0f,
        .strength = p->cloud,
        .worldSize = ctrl->cloudWorldSize,
        .planeHeight = ctrl->cloudPlaneHeight,
        .coverage = ctrl->cloudCoverage,
        .softness = ctrl->cloudSoftness,
        .windSpeedScale = ctrl->cloudWindSpeedScale,
    };
    Environment_SetCloudShadowConfig(&cloud);
    PostFX_SetMapProfile(p->post);
    if (ctrl->applyMistCallback)
        ctrl->applyMistCallback(p, ctrl->applyMistCtx);
}

void MapLighting_SetPhase(MapLightingController *ctrl, int phase, bool allowBlend, MapSkyDome *sky)
{
    if (!ctrl || !ctrl->phases || phase < 0 || phase >= ctrl->phaseCount) return;
    if (ctrl->initialized && phase == ctrl->currentPhase) return;
    const bool blend = ctrl->initialized && allowBlend && phase == ctrl->currentPhase + 1;
    ctrl->initialized = true;
    ctrl->currentPhase = phase;
    if (blend) {
        ctrl->from = ctrl->current;
        ctrl->progress = 0.0f;
        return;
    }
    ctrl->progress = 1.0f;
    ctrl->current = ctrl->phases[phase];
    MapLighting_Apply(ctrl, sky);
    EnvShadow_InvalidateStaticCache();
    VolumetricFog_InvalidateTemporal();
    SceneTargets_InvalidateViewHistory();
}

void MapLighting_Update(MapLightingController *ctrl, float dt, MapSkyDome *sky)
{
    if (!ctrl || !ctrl->phases || ctrl->phaseCount <= 0 || ctrl->progress >= 1.0f || dt <= 0.0f) return;
    const float duration = fmaxf(ctrl->transitionSeconds, 0.05f);
    ctrl->progress = fminf(1.0f, ctrl->progress + dt / duration);
    const MapLightingPhase target = ctrl->phases[ctrl->currentPhase];
    if (ctrl->progress < 1.0f) {
        const float u = MapSurface_Smooth(0.0f, 1.0f, ctrl->progress);
        ctrl->current = MapLighting_BlendPhase(ctrl->from, target, u);
    } else {
        ctrl->current = target;
        EnvShadow_InvalidateStaticCache();
    }
    MapLighting_Apply(ctrl, sky);
}

MapSurfaceLightingState MapLighting_GetSurfaceState(const MapLightingController *ctrl)
{
    if (!ctrl) return (MapSurfaceLightingState){0};
    return (MapSurfaceLightingState){
        .sky = ctrl->current.sky,
        .propTint = ctrl->current.propTint,
        .sun = ctrl->current.sun,
        .sunDirection = ctrl->current.sunDirection,
        .direct = ctrl->current.direct,
        .night = ctrl->current.night,
        .moonOcclusion = ctrl->current.moonOcclusion,
    };
}

void MapLighting_RestoreDefaults(void)
{
    Environment_ResetGroundBounceTint();
    VolumetricFog_SetDistantCoverage(1.0f);
    PostFX_ClearMapProfile();
    Environment_SetSunIntensity(1.0f);
    Environment_SetCloudShadowConfig(NULL);
    VolumetricFog_SetGodRayIntensity(1.0f);
    const AtmosphereProfile restored = Environment_DeriveAtmosphere((EnvFogConfig){
        .color = {30, 30, 40, 255}, .start = 200.0f, .end = 1200.0f,
        .density = 0.001f, .enabled = false}, 1.0f);
    Environment_SetAtmosphereProfile(&restored);
}

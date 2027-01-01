// Generalized Multi-Phase Lighting, Atmosphere & PostFX Controller
// Included into map_props.c — not a standalone compilation unit.

static MapLightingController *s_devLighting;
static MapSkyDome *s_devLightingSky;
static const float *s_devLightingTimes;
static MapLightingController s_devSavedLighting;
static bool s_devLightingPreview;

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
    out.post.gtaoRadius = Lerp(a.post.gtaoRadius, b.post.gtaoRadius, t);
    out.post.gamutCompression = Lerp(a.post.gamutCompression, b.post.gamutCompression, t);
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
    ctrl->groundBounceTint = (Vector3){0.62f, 0.58f, 0.50f};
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
    const AtmosphereProfile atmosphere = ctrl->riverAtmosphere
        ? Environment_DeriveRiverAtmosphere(fog, p->direct, ctrl->waterAltitude)
        : Environment_DeriveAtmosphere(fog, p->direct);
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
        .detailStrength = ctrl->cloudDetailStrength,
    };
    Environment_SetCloudShadowConfig(&cloud);
    PostFX_SetMapProfile(p->post);
    if (ctrl->applyMistCallback)
        ctrl->applyMistCallback(p, ctrl->applyMistCtx);
}

void MapLighting_SetPhase(MapLightingController *ctrl, int phase, bool allowBlend, MapSkyDome *sky)
{
    if (!ctrl || !ctrl->phases || phase < 0 || phase >= ctrl->phaseCount) return;
    if (ctrl == s_devLighting && s_devLightingPreview)
    {
        // Story phase changes still arrive while its lighting is previewed.
        ctrl->currentPhase = phase;
        return;
    }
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
    if (ctrl == s_devLighting && s_devLightingPreview) return;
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

static MapLightingPhase MapLighting_SampleClock(const MapLightingController *ctrl,
                                                  const float *phaseTimes, float time)
{
    time -= floorf(time);
    int before = 0, after = 0;
    float elapsed = 1.0f, remaining = 1.0f;
    for (int i = 0; i < ctrl->phaseCount; ++i)
    {
        const float delta = time - phaseTimes[i];
        const float from = delta < 0.0f ? delta + 1.0f : delta;
        const float to = delta > 0.0f ? 1.0f - delta : -delta;
        if (from < elapsed)
        {
            before = i;
            elapsed = from;
        }
        if (to < remaining)
        {
            after = i;
            remaining = to;
        }
    }
    if (before == after) return ctrl->phases[before];
    return MapLighting_BlendPhase(ctrl->phases[before], ctrl->phases[after], elapsed / (elapsed + remaining));
}

static bool MapLighting_GetDevTime(float *time)
{
    if (!s_devLighting || !s_devLightingTimes) return false;
    *time = s_devLightingTimes[s_devLighting->currentPhase];
    return true;
}

static void MapLighting_PreviewTime(const float *time)
{
    MapLightingController *ctrl = s_devLighting;
    if (!time)
    {
        const int storyPhase = ctrl->currentPhase;
        *ctrl = s_devSavedLighting;
        s_devLightingPreview = false;
        if (storyPhase != ctrl->currentPhase)
            MapLighting_SetPhase(ctrl, storyPhase, false, s_devLightingSky);
        else
            MapLighting_Apply(ctrl, s_devLightingSky);
        return;
    }
    if (!s_devLightingPreview) s_devSavedLighting = *ctrl;
    s_devLightingPreview = true;
    ctrl->current = MapLighting_SampleClock(ctrl, s_devLightingTimes, *time);
    MapLighting_Apply(ctrl, s_devLightingSky);
}

void MapLighting_UseDevTime(MapLightingController *ctrl, MapSkyDome *sky, const float *phaseTimes)
{
    MapManager_SetDevTimeSource(NULL, NULL);
    if (!ctrl || !ctrl->phases || ctrl->phaseCount < 2 || !phaseTimes) return;
    s_devLighting = ctrl;
    s_devLightingSky = sky;
    s_devLightingTimes = phaseTimes;
    MapManager_SetDevTimeSource(MapLighting_GetDevTime, MapLighting_PreviewTime);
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

// --- Phase-Responsive Local Mist System ---

void MapMist_Init(MapMistSystem *sys)
{
    if (!sys) return;
    memset(sys, 0, sizeof(*sys));
}

bool MapMist_AddVolume(MapMistSystem *sys, MapMistVolumeDesc desc)
{
    if (!sys || sys->count >= MAP_MIST_MAX_VOLUMES) return false;
    LocalFogVolume volume = {
        .shape = FOG_SHAPE_SPHERE,
        .position = desc.position,
        .extents = desc.extents,
        .color = desc.color,
        .density = desc.density,
        .edgeSoftness = desc.edgeSoftness > 0.0f ? desc.edgeSoftness : 0.68f,
        .active = true,
    };
    const int id = FogVolume_Create(&volume);
    if (!id) return false;
    sys->base[sys->count] = desc;
    sys->ids[sys->count++] = id;
    if (desc.advectSpeed > 0.0f || desc.advectStrength > 0.0f) {
        FogVolume_SetAdvection(id, &(FogVolumeAdvection){
            .mode = FOG_ADVECT_WIND,
            .speed = desc.advectSpeed > 0.0f ? desc.advectSpeed : 0.14f,
            .noiseScale = desc.advectNoiseScale > 0.0f ? desc.advectNoiseScale : 0.23f,
            .strength = desc.advectStrength > 0.0f ? desc.advectStrength : 0.52f,
        });
    }
    return true;
}

void MapMist_ApplyLightingPhase(const MapLightingPhase *phase, void *mistSysCtx)
{
    MapMistSystem *sys = (MapMistSystem *)mistSysCtx;
    if (!phase || !sys) return;
    const Color tint = ColorLerp(phase->sky, ColorLerp(phase->sun, WHITE, 0.35f),
                                 0.42f * (1.0f - phase->night));
    const float densityScale = fmaxf(0.0f, phase->mist);
    for (int i = 0; i < sys->count; ++i) {
        LocalFogVolume volume = {
            .shape = FOG_SHAPE_SPHERE,
            .position = sys->base[i].position,
            .extents = sys->base[i].extents,
            .color = tint,
            .density = sys->base[i].density * densityScale,
            .edgeSoftness = sys->base[i].edgeSoftness > 0.0f ? sys->base[i].edgeSoftness : 0.68f,
            .active = densityScale > 0.001f,
        };
        FogVolume_Update(sys->ids[i], &volume);
    }
}

void MapMist_DrawBillboardFallback(const MapMistSystem *sys, int expectedFullCount,
                                   Camera3D camera, Texture2D hazePuff,
                                   const Vector2 *locations, int locationCount,
                                   float minSurfaceY, float time, float moonOcclusion,
                                   float (*sampleGroundY)(float x, float z, void *ctx), void *ctx)
{
    if (sys && expectedFullCount > 0 && sys->count >= expectedFullCount &&
        VolumetricFog_IsEnabled() && Fog_GetRenderMode() != FOG_MODE_OFF)
        return;
    if (moonOcclusion <= 0.0f || hazePuff.id == 0 || !locations || locationCount <= 0) return;

    const Rectangle source = {0, 0, (float)hazePuff.width, (float)hazePuff.height};
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    for (int i = 0; i < locationCount; ++i) {
        const float drift = sinf(time * 0.15f + (float)i * 1.16f);
        const float wx = locations[i].x + 2.2f * drift;
        const float wz = locations[i].y;
        const float gy = sampleGroundY ? sampleGroundY(wx, wz, ctx) : minSurfaceY;
        const Vector3 p = {wx, fmaxf(gy, minSurfaceY) + 0.56f + 0.26f * drift, wz};
        const int alpha = (int)((38 - 2 * i) * moonOcclusion);
        if (alpha <= 0) continue;
        DrawBillboardRec(camera, hazePuff, source, p, (Vector2){26.0f + 4.0f * drift, 2.5f},
                         (Color){178, 190, 193, (unsigned char)alpha});
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

void MapMist_Unload(MapMistSystem *sys)
{
    if (!sys) return;
    for (int i = 0; i < sys->count; ++i)
        FogVolume_Destroy(sys->ids[i]);
    memset(sys, 0, sizeof(*sys));
}

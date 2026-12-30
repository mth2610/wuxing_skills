#include "post_process/camera_fx.h"
#include "audio/audio_system.h"
#include "audio/voice_system.h"
#include "story/story_loc.h"
#include "core/decals/decal_system.h"
#include "core/liquid/liquid_impact.h"
#include "core/liquid/liquid_surface.h"
#include "core/liquid/liquid_metaball3d.h"
#include "core/liquid/liquid_flow.h"
#include "core/liquid/liquid_mesh.h"
#include "core/liquid/liquid_droplets.h"
#include "core/metaball_fx.h"
#include "core/particles/particle_manager.h"
#include "core/granular/granular_sim.h"
#include "post_process/post_fx.h"
#include "post_process/taa.h"
#include "post_process/hiz_pyramid.h"
#include "post_process/contact_shadows.h"
#include "post_process/ssr.h"
#include "post_process/ssgi.h"
#include "post_process/exposure_histogram.h"
#include "post_process/dof.h"
#include "post_process/motion_blur.h"
#include "character/compute_skinning.h"
#include "maps/toolkit/gpu_scene_cull.h"
#include "environment/local_shadow_atlas.h"
#include "post_process/render_scale.h"
#include "sandbox/sandbox_core.h"
#include "post_process/scene_targets.h"
#include "post_process/camera_context.h"
#include "post_process/screen_distort.h"
#include "core/vfx_render.h"
#include "core/surface_material.h"
#include "core/gfx_quality.h"
#include "core/gfx_debug.h"
#include "environment/atmosphere.h"
#include "environment/atmosphere_lut.h"
#include "environment/volumetric/volumetric.h"
#include "environment/volumetric/froxel_fog.h"
#include "environment/volumetric/volumetric_clouds.h"
#include "environment/wind/wind_system.h"
#include "core/motion/motion_fields.h"
#include "core/motion/motion_env_recipe.h"
#include "maps/toolkit/map_props.h"
#include "sandbox/skill_debugger.h"
#include "skills/skill_manager.h"
#include "core/trails/trail_system.h"
#include "sandbox/ui_panel.h"
#include "ui/ui_wardrobe.h"
#include "ui/ui_hub.h"
#include "ui/ui_char_create.h"
#include "character/appearance_recipe.h"
#include "ui/ui_dev_drawer.h"
#include "ui/ui_theme.h"
#include "core/vfx_light.h"
#include "core/ibl_system.h"
#include "core/clustered_lights.h"
#include "post_process/gtao.h"
#include "sandbox/vfx_test.h" // MỚI: Chỉ giữ duy nhất file test này để điều phối
#include "sandbox/vfx_recorder.h"
#include "core/resource_manager.h"
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
#include <sys/stat.h>
#endif
#include "skills/skill_helper.h"
#include "core/composition/visual_composer.h"
#include "core/time_fx.h"
#include "core/tuning.h"
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
#include "third_party/vulkan/rlvk.h"
#endif
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "maps/toolkit/ground_shadow.h"
#include "maps/toolkit/map_props.h"
#include "maps/map_manager.h"
#include "maps/worlds/bai_dau/bai_dau.h"
#include "maps/worlds/nui_mat_rong/nui_mat_rong.h"
#include "maps/worlds/co_loa/co_loa.h"
#include "maps/worlds/do_ban/do_ban.h"
#include "maps/worlds/gia_dinh/gia_dinh.h"
#include "maps/worlds/ho_citadel/ho_citadel.h"
#include "game/bai_dau_episode.h"
#include "game/tests/bai_dau_walkthrough.h"
#include "sandbox/auto_test.h"
#include "sandbox/auto_test_cases.h"
#include "sandbox/visual_verify.h"
#include "sandbox/pool_stats.h"
#include "sandbox/gradient_probe.h"
#include "core/status_vfx.h"
#include "core/afterimage.h"
#include "core/vfx_model/vfx_model.h"
#include "game/game_screen.h"
#include "entities/entities.h"
#include "combat/combat.h"
#include "control/control.h"
#include "boss/boss_system.h"
#include "game/game_rules.h"
#include "ai/ai.h"
#include "ui/ui.h"
#include "ui/ui_settings.h"
#include "core/gfx_settings.h"
#include "post_process/gtao.h"
#include "net/net_transport.h"
#include "formations/formation_system.h"
#include "net/net.h"
#include "character/character_model.h"
#include "character/modular_character.h"
#include "character/wardrobe_system.h"
#include "character/player_profile.h"
#include <stdio.h>

// Biến camera toàn cục
Camera3D camera = {0};
PlayerEntity player = {0};
static float s_vfxPlayerYaw = 0.0f;
static int   s_vfxAnimIndex = -1;
static float s_vfxAnimBannerTimer = 0.0f;

static void BuildVfxTouchSlots(UITouchSkillSlot outSlots[7]) {
    static const char *kTouchSkills[7] = {
        "TVKP_SO_TUYET_DIEM_KIEM",
        "TVKP_HAN_MANG_TIET_ANH",
        "TVKP_TAP_TUYET_LUOC_ANH",
        "TVKP_BANG_LUAN_TOA_DIA",
        "TVKP_THIEN_SUONG_TOAI_VUC",
        "TVKP_TUYET_KINH_HOAN_KIEM",
        "TVKP_TUYET_VUC_TINH_TAM"
    };
    for (int k = 0; k < 7; k++) {
        int idx = Skill_GetIndexByName(kTouchSkills[k]);
        if (idx < 0) idx = GetSkillAtOrderIndex(k);
        outSlots[k].skillIndex = idx;
        if (idx >= 0) {
            UI_FormatShortSkillName(GetRegisteredSkillName(idx), outSlots[k].shortLabel, sizeof(outSlots[k].shortLabel));
            outSlots[k].color = GetRegisteredSkillColor(idx);
            outSlots[k].ready = true;
        } else {
            outSlots[k].shortLabel[0] = '\0';
            outSlots[k].color = GRAY;
            outSlots[k].ready = false;
        }
    }
}

/* Field-only environment probe: no synthetic particles or arrival blast. */
static void CastEnvironmentGuide(Vector3 origin, float yaw)
{
    Vector3 forward = {sinf(yaw), 0.0f, cosf(yaw)};
    Vector3 right = {forward.z, 0.0f, -forward.x};
    Vector3 points[33];
    origin.y += 0.85f;
    for (int i = 0; i < 33; ++i) {
        float t = (float)i / 32.0f;
        float bend = 0.55f * sinf(t * 2.0f * PI) * sinf(t * PI);
        points[i] = Vector3Add(origin, Vector3Add(Vector3Scale(forward, 12.0f * t), Vector3Scale(right, bend)));
        points[i].y += 0.40f * sinf(t * PI);
    }
    MotionGuideDesc guide = MotionGuide_Default();
    if (!MotionPath_Build(&guide.path, points, 33)) return;
    guide.mode = MOTION_GUIDE_PULSE;
    guide.formation = MOTION_FORMATION_STREAM;
    /* About one character height in radius; a broad pickup mouth narrows
     * into a readable stream. Velocities are m/s, actuator budget is Newtons. */
    guide.radius = 2.0f;
    guide.radiusScaleStart = 1.20f;
    guide.radiusScaleEnd = 0.85f;
    guide.preserveStreamLanes = true;
    guide.pulseLength = 5.0f;
    guide.speed = 3.0f;
    // 0.22 N is about 4.5 times the weight of a 5 g leaf; acceleration
    // remains F/m and gravity/buoyancy stay in the shared body integration.
    guide.maxForceNewtons = 0.22f;
    guide.duration = guide.path.length / guide.speed + 0.8f;
    guide.attackTime = 0.25f;
    guide.fadeTime = 0.8f;
    guide.flow.turbulenceSpeedMps = 0.35f;
    guide.flow.swirlSpeedMps = 1.8f;
    guide.affectWind = true;
    MotionFieldHandle handle = MotionFields_CreateGuide(&guide);
    TraceLog(handle ? LOG_INFO : LOG_WARNING, "[MOTION] environment guide %s: 12m forward, swirl + turbulence, no blast", handle ? "cast" : "pool full");
}

#define WIND_TERRAIN_HALF_EXTENT 24.0f
#define WIND_TERRAIN_RECENTER_DISTANCE 8.0f

static int s_windTerrainMapIndex = -1;
static Vector2 s_windTerrainCenter = {0};
static bool s_windTerrainGridReady = false;

static void WindRefreshTerrainGrid(Vector3 focus, bool force)
{
  if (MapManager_GetCount() <= 0 || !isfinite(focus.x) || !isfinite(focus.z)) {
    s_windTerrainGridReady = false;
    return;
  }
  int mapIndex = MapManager_GetActiveIndex();
  float dx = focus.x - s_windTerrainCenter.x;
  float dz = focus.z - s_windTerrainCenter.y;
  bool moved = dx * dx + dz * dz >=
               WIND_TERRAIN_RECENTER_DISTANCE * WIND_TERRAIN_RECENTER_DISTANCE;
  if (!force && s_windTerrainGridReady && mapIndex == s_windTerrainMapIndex && !moved)
    return;

  s_windTerrainCenter = (Vector2){focus.x, focus.z};
  s_windTerrainMapIndex = mapIndex;
  s_windTerrainGridReady = true;
  Wind_RebuildTerrainGrid(s_windTerrainCenter,
                          (Vector2){WIND_TERRAIN_HALF_EXTENT,
                                    WIND_TERRAIN_HALF_EXTENT});
}

// Capture coordinates are explicit world metres, independent of arena layout.
static bool ParseCaptureVector(const char *text, Vector3 *out)
{
    char trailing;
    return sscanf(text, "%f,%f,%f%c", &out->x, &out->y, &out->z, &trailing) == 3 &&
           isfinite(out->x) && isfinite(out->y) && isfinite(out->z);
}

// RLVK_PASS_MARK=1: drain-after-pass GPU timing (rlvk). Weak so GL builds still link.
extern void rlvkPassMark(const char *label) __attribute__((weak));
#define PASS_MARK(label) do { if (rlvkPassMark) rlvkPassMark(label); } while (0)

typedef struct RenderPrewarmTargets {
    unsigned int sceneFbo;
    unsigned int shadowFbo;
    Shader shadowShader;
    int width, height, samples;
} RenderPrewarmTargets;

#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
typedef struct RenderPrewarmStats {
    RenderPrewarmTargets targets;
    unsigned int created, hits, skipped;
} RenderPrewarmStats;

static void CountPipelinePrewarm(RenderPrewarmStats *stats, rlvkPipelinePrewarmResult result)
{
    if (result == RLVK_PREWARM_PIPELINE_CREATED) stats->created++;
    else if (result == RLVK_PREWARM_PIPELINE_HIT) stats->hits++;
    else stats->skipped++;
}

static void PrewarmWardrobePipeline(const Mesh *mesh, Shader shader, bool socket, void *userData)
{
    RenderPrewarmStats *stats = userData;
    const RenderPrewarmTargets *targets = &stats->targets;
    if (targets->sceneFbo != 0)
        CountPipelinePrewarm(stats, rlvkPrewarmMeshPipeline(shader.id, mesh->vaoId,
            targets->sceneFbo, true, true, RL_BLEND_ALPHA, RL_CULL_FACE_BACK));
    if (targets->shadowFbo != 0 && targets->shadowShader.id != 0)
        CountPipelinePrewarm(stats, rlvkPrewarmMeshPipeline(targets->shadowShader.id, mesh->vaoId,
            targets->shadowFbo, false, false, RLVK_PREWARM_BLEND_MIN,
            socket ? RLVK_PREWARM_CULL_DISABLED : RL_CULL_FACE_BACK));
}
#endif

static void Main_OnBeforeMapSwitch(void) {
    MotionFields_Reset();
    MotionFrame_Reset();
    WindZone_Clear();
    GranularSim_ClearMapBed();
    GranularSim_Reset();
    SceneTargets_InvalidateViewHistory();
    TAA_InvalidateHistory();
    HiZ_InvalidateHistory();
    SSR_InvalidateHistory();
    SSGI_InvalidateHistory();
    FroxelFog_InvalidateHistory();
}

static int Main_RecipeSpawnFogVolume(Vector3 pos, float radius, float height, Color color,
                                     float density, float lifetimeSec, Vector3 driftVel,
                                     int advectMode, float advectStrength,
                                     Color emissionColor, float emissionStrength) {
    LocalFogVolume vol = {0};
    vol.shape = FOG_SHAPE_CYLINDER;
    vol.position = pos;
    vol.extents = (Vector3){ fmaxf(0.4f, radius), fmaxf(0.35f, height * 0.5f), fmaxf(0.4f, radius) };
    vol.color = color;
    vol.density = density;
    vol.edgeSoftness = (advectMode == FOG_ADVECT_THERMAL_PLUME) ? 0.48f : 0.55f;
    vol.driftVelocity = driftVel;
    vol.lifetime = lifetimeSec;
    vol.maxLifetime = lifetimeSec;
    vol.active = true;

    int id = FogVolume_Create(&vol);
    if (id <= 0) return 0;
    FogVolume_SetFlags(id, FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE);
    if (advectMode > 0 && advectStrength > 0.0f) {
        float advSpeed = (advectMode == FOG_ADVECT_THERMAL_PLUME) ? 2.8f :
                         ((advectMode == FOG_ADVECT_TOROIDAL) ? 2.6f : 2.0f);
        float advScale = (advectMode == FOG_ADVECT_CURL) ? 0.68f :
                         ((advectMode == FOG_ADVECT_TOROIDAL) ? 0.58f : 0.52f);
        FogVolumeAdvection adv = {
            .mode = (FogAdvectionMode)advectMode,
            .speed = advSpeed,
            .noiseScale = advScale,
            .strength = advectStrength,
            .axis = {0.0f, 1.0f, 0.0f}
        };
        FogVolume_SetAdvection(id, &adv);
    }
    if (emissionStrength > 0.0f) {
        FogEmissionProfile eProf = (advectMode == FOG_ADVECT_THERMAL_PLUME)
            ? FOG_EMIT_TEMPERATURE
            : FOG_EMIT_DENSITY;
        float albedo = (advectMode == FOG_ADVECT_THERMAL_PLUME) ? 0.45f :
                       ((advectMode == FOG_ADVECT_CURL) ? 0.92f : 0.82f);
        FogVolumeOptics opt = {
            .scatteringAlbedo = albedo,
            .absorptionScale = 1.0f - albedo,
            .emissionColor = {emissionColor.r / 255.0f, emissionColor.g / 255.0f, emissionColor.b / 255.0f},
            .emissionIntensity = emissionStrength,
            .phaseG = 0.45f,
            .emissionProfile = eProf,
            .lifetimeFadeEmission = true
        };
        FogVolume_SetOptics(id, &opt);
    }
    return id;
}

static void Main_RecipeDestroyFogVolume(int id) {
    FogVolume_Destroy(id);
}

static int Main_RecipeSpawnFogCarver(int shape, Vector3 start, Vector3 end, float radius,
                                     float strength, float rimBoost, float durationSec) {
    FogCarverDesc d = {0};
    d.shape = (FogCarverShape)shape;
    d.start = start;
    d.end = end;
    d.radius = radius;
    d.strength = strength;
    d.softness = 0.40f;
    d.rimCompression = rimBoost;
    d.rimWidth = 0.55f;
    d.duration = durationSec;
    d.attackSec = 0.08f;
    d.fadeSec = 0.30f;
    return FogCarver_Create(&d);
}

static void Main_RecipeDestroyFogCarver(int id) {
    FogCarver_Destroy(id);
}

static void Main_RecipeAddSurfaceStateZone(Vector3 pos, float radius, int kind,
                                           float strength, float durationSec) {
    MapProp_AddSurfaceStateZone(pos, radius, (MapSurfaceStateKind)kind, strength, durationSec);
}

static void Main_RegisterMotionRecipeHooks(void) {
    MotionRecipeEnvHooks hooks = {
        .spawnFogVolume = Main_RecipeSpawnFogVolume,
        .destroyFogVolume = Main_RecipeDestroyFogVolume,
        .spawnFogCarver = Main_RecipeSpawnFogCarver,
        .destroyFogCarver = Main_RecipeDestroyFogCarver,
        .addSurfaceStateZone = Main_RecipeAddSurfaceStateZone
    };
    MotionRecipe_SetEnvHooks(&hooks);
}

static void MyBeginMode3D(Camera3D camera, bool publishDepth) {
  rlDrawRenderBatchActive();
  rlMatrixMode(RL_PROJECTION);
  rlPushMatrix();
  rlLoadIdentity();
  int tw = SceneTargets_GetWidth(), th = SceneTargets_GetHeight();
  if (tw <= 0) tw = GetScreenWidth();
  if (th <= 0) th = GetScreenHeight();
  const float aspect = (float)(tw > 0 ? tw : 1) / (float)(th > 0 ? th : 1);
  Matrix depthProjection = MatrixIdentity();
  float nearPlane = SceneTargets_GetNearPlane(), farPlane = SceneTargets_GetFarPlane();

  if (camera.projection == CAMERA_PERSPECTIVE) {
    // near/far real-world-scaled (root CLAUDE.md "Standard coordinates &
    // scale") — NOT a straight ÷100 of the old 10.0/15000.0. Empirically,
    // near values below ~1.0 render a fully blank scene in this project's
    // rlFrustum() setup (bisected via autotest screenshots; root cause not
    // identified — suspected precision issue at very small frustum extents,
    // not a near/far *ratio* problem since the same ratio at 0.1/150 also
    // failed). sandbox_core.c's g_camDist is clamped with margin above this
    // near plane — SceneTargets_GetNearPlane/FarPlane keeps all passes in sync.
    double top = (double)nearPlane * tan(camera.fovy * 0.5 * DEG2RAD);
    double right = top * aspect;
    float jx = 0.0f, jy = 0.0f;
    TAA_GetJitterPixels(&jx, &jy);
    if (tw <= 0) tw = 1;
    if (th <= 0) th = 1;
    if (!isfinite(jx)) jx = 0.0f;
    if (!isfinite(jy)) jy = 0.0f;
    double jitX = (double)jx * (2.0 * right) / (double)tw;
    double jitY = (double)jy * (2.0 * top) / (double)th;
    rlFrustum(-right - jitX, right - jitX, -top - jitY, top - jitY, (double)nearPlane, (double)farPlane);
    if (publishDepth)
      depthProjection = MatrixFrustum(-right - jitX, right - jitX, -top - jitY, top - jitY, (double)nearPlane, (double)farPlane);
  } else if (camera.projection == CAMERA_ORTHOGRAPHIC) {
    double top = camera.fovy / 2.0;
    double right = top * aspect;
    nearPlane = 0.0001f; farPlane = 150.0f;
    rlOrtho(-right, right, -top, top, 0.0001, 150.0);
    if (publishDepth)
      depthProjection = MatrixOrtho(-right, right, -top, top, 0.0001, 150.0);
  }

  rlMatrixMode(RL_MODELVIEW);
  rlPushMatrix();
  rlLoadIdentity();
  Matrix matView = MatrixLookAt(camera.position, camera.target, camera.up);
  rlMultMatrixf(MatrixToFloat(matView));
  if (publishDepth) {
    // Build from the exact frustum arguments, before any backend clip remap.
    Matrix vp = MatrixMultiply(matView, depthProjection);
    SceneDepthCamera dc = { .camera = camera,
      .inverseViewProjection = MatrixInvert(vp),
      .nearPlane = nearPlane, .farPlane = farPlane,
      .viewProjection = vp, .hasViewProjection = true };
    if (!SceneTargets_SetDepthCamera(&dc)) SceneTargets_InvalidateDepthHistory();
  }
  rlEnableDepthTest();
}

static void MyEndMode3D(void) {
  rlDrawRenderBatchActive();
  // Projection and modelview share one stack: unwind in reverse push order.
  rlMatrixMode(RL_MODELVIEW);
  rlPopMatrix();
  rlLoadIdentity();
  rlMatrixMode(RL_PROJECTION);
  rlPopMatrix();
  rlMatrixMode(RL_MODELVIEW);
  rlDisableDepthTest();
}

// Smoke test for the autotest harness itself (sandbox/auto_test.h) — proves
// the whole pipeline (env var -> headless window -> fixed-dt frames ->
// registration -> step -> log -> summary -> exit code) works end to end.
// Real-Shading debug toggles, laid out as TAP TARGETS. Android has no keyboard, so the two status
// labels double as buttons (raylib reports a touch as mouse button 0), which is the only way to
// exercise the shadow path on device — EnvShadow ships DISABLED and `J` was its only switch.
// PLACEMENT is the whole difficulty on a phone. The bottom-left belongs to the virtual joystick
// (sandbox_core.c: centre {150*s, h-150*s}, radius 65*s — and `s` scales up on big screens, so
// "just above it" is not safe either), the bottom-right to attack/dash/jump, the top-right to the
// camera buttons, and the top 84 px is the OS's mandatory gesture strip (ENGINE_LANDMINES §5,
// verified on the A33: a finger there never reaches the app, though `adb tap` does — so this is
// NOT something device testing via adb will catch). That leaves the top-left, below y=90.
//   index 0 = frame time, 1 = GFX, 2 = shadow, 3 = Taiji (outside VFX tester).
// VFX performance/camera readouts belong to its toolbar; optional debug labels sit left.
static Rectangle DebugToggleRect(int index, bool vfxTester) {
  const float y[4] = {96.0f, 122.0f, 148.0f, 174.0f};
  if (index < 0 || index >= (int)(sizeof(y) / sizeof(y[0])))
    return (Rectangle){0};
  const float vfxY[4] = {96.0f, 164.0f, 190.0f, 216.0f};
  return (Rectangle){vfxTester ? 12.0f : 10.0f,
                     vfxTester ? vfxY[index] : y[index], 300.0f, 24.0f};
}

static void CycleGraphicsQuality(void)
{
    GfxQuality next = GfxQuality_Cycle();
    GfxSettings_SyncFromExternalQuality(next);
}

static void ApplyGfxSettingsToEngine(PostFXConfig *postFXCfg)
{
    const GfxSettings *s = GfxSettings_Get();
    if (!s) return;

    if (GfxQuality_Get() != GFX_UNLIT) {
        EnvShadow_SetEnabled(s->shadowQuality != GFX_SHADOW_OFF);
        if (s->shadowQuality != GFX_SHADOW_OFF) {
            EnvShadow_SetQuality((int)s->shadowQuality - 1);
        }
    }

    RenderScale_SetScale(s->renderScale);
    RenderScale_SetAdaptive(s->adaptiveScale);
    ContactShadows_SetEnabled(s->contactShadows);

    if (!s->gtaoEnabled) {
        GTAO_SetUserOverride(0);
    } else if (s->preset == GFX_PRESET_CUSTOM) {
        GTAO_SetUserOverride(1);
    } else {
        GTAO_SetUserOverride(-1);
    }

    SSR_SetEnabled(s->ssrEnabled);
    SSGI_SetEnabled(s->ssgiEnabled);

    if (s->fogQuality == GFX_FOG_OFF) {
        Fog_SetRenderMode(FOG_MODE_OFF);
        FroxelFog_SetEnabled(false);
    } else if (s->fogQuality == GFX_FOG_HEIGHT) {
        Fog_SetRenderMode(FOG_MODE_HEIGHT);
        FroxelFog_SetEnabled(false);
    } else {
        Fog_SetRenderMode(FOG_MODE_VOLUMETRIC);
        FroxelFog_SetEnabled(true);
    }

    VolumetricClouds_SetEnabled(s->volumetricClouds);

    TAA_SetEnabled(s->aaMode == GFX_AA_TAA);
    PostFX_SetSMAAEnabled(s->aaMode == GFX_AA_SMAA);
    PostFX_SetFXAAEnabled(s->aaMode == GFX_AA_FXAA || s->aaMode == GFX_AA_TAA);
    PostFX_SetTonemapMode((PostFXTonemapMode)s->tonemapMode);
    if (postFXCfg) {
        postFXCfg->bloomEnabled = s->bloomEnabled;
    }

    DoFConfig dofCfg = DoF_GetConfig();
    dofCfg.enabled = s->dofEnabled;
    DoF_SetConfig(dofCfg);
    MotionBlur_SetEnabled(s->motionBlurEnabled);
    GameScreen_SetTargetFPS(s->fpsCap);
}

/* Manager-owned VFX uses the common semantic passes. Standalone skills and
 * compositions own VFXRender scopes, so main remains render-graph
 * orchestration rather than an effect list. */
static void DrawDecalVFXLayers(Camera3D camera)
{
  if (!g_debugHideDecals) {
    int activeDecals = 0;
    DecalSystem_GetStats(&activeDecals, NULL);
    if (activeDecals == 0) return;
    DecalSystem_SetCamera(camera);

    // Pigment/material coverage belongs to BODY. Emissive cracks/runes are
    // submitted separately below so their blend and contrast policy cannot
    // contaminate the material pass.
    VFXRender_BeginPass(VFX_RENDER_PASS_BODY);
    DecalSystem_DrawBody();
    VFXRender_EndPass();

    if (DecalSystem_HasEmission()) {
      VFXRender_BeginPass(VFX_RENDER_PASS_EMISSION);
      DecalSystem_DrawEmission();
      VFXRender_EndPass();
    }
  }
}

static void DrawParticleTrailVFXLayers(Camera3D camera, Texture2D particleTexture)
{
  /* Skip this pass only when both debug categories are hidden. */
  if (g_debugHideParticles && g_debugHideTrails) return;
  ParticleManagerStats particleStats = {0};
  ParticleManager_GetStats(&particleStats);
  bool hasTrails = !g_debugHideTrails && GetActiveTrailCount() > 0;
  bool hasParticles = !g_debugHideParticles &&
                      (particleStats.activeCpuParticles > 0 || particleStats.activeGpuParticles > 0);
  bool hasEmissionParticles = hasParticles && ParticleManager_HasEmissionParticles();
  bool hasEmissionTrails = hasTrails;
  if (!hasTrails && !hasParticles) return;

  // Particle/trail bodies share BODY semantics with decals, water and
  // afterimages. Edge shaping happens in each producer before alpha-over.
  VFXRender_BeginPass(VFX_RENDER_PASS_BODY);
  if (hasTrails) DrawTrailEntitiesBody(camera);
  if (hasParticles) ParticleManager_DrawBody(camera, particleTexture);
  VFXRender_EndPass();

  // Trail/particle radiance is a separate semantic layer. Keeping HDR out of
  // BODY preserves soft smoke edges and lets energy trails carry a yellow
  // core over their darker material body.
  if (hasEmissionTrails || hasEmissionParticles) {
    VFXRender_BeginPass(VFX_RENDER_PASS_EMISSION);
    if (hasEmissionTrails) DrawTrailEntitiesEmission(camera);
    if (hasEmissionParticles)
      ParticleManager_DrawEmission(camera, particleTexture);
  }
  if (hasEmissionTrails || hasEmissionParticles) VFXRender_EndPass();
}

static int s_defaultVpX = 0, s_defaultVpY = 0, s_defaultVpW = 0, s_defaultVpH = 0;

static inline void RestoreDefaultFramebufferViewport(void) {
  int w = (s_defaultVpW > 0) ? s_defaultVpW : GetRenderWidth();
  int h = (s_defaultVpH > 0) ? s_defaultVpH : GetRenderHeight();
  rlViewport(s_defaultVpX, s_defaultVpY, w, h);
}

/* Post-scene VFX that need screen-space preparation before their body pass. */
static void CompositeScreenSpaceVFX(Camera3D camera)
{
  bool hasLiquid = LiquidSurface_HasPending();
  bool hasMetaballs = MetaballFX_HasRegisteredBlobs();
  bool hasVolumetricVFX = Volumetric_HasPendingVFX();
  if (!hasLiquid && !hasMetaballs && !hasVolumetricVFX) return;
  if (hasLiquid) LiquidSurface_Capture(camera);
  if (hasMetaballs) MetaballFX_Prepare(camera, ELEMENT_COLOR_WATER, 0.3f, 0.12f);
  if (hasVolumetricVFX) Volumetric_PrepareVFX(camera);

  rlDrawRenderBatchActive();
  rlViewport(0, 0, SceneTargets_GetWidth(), SceneTargets_GetHeight());
  rlMatrixMode(RL_PROJECTION);
  rlPushMatrix();
  rlLoadIdentity();
  rlOrtho(0, SceneTargets_GetWidth(), SceneTargets_GetHeight(), 0, 0.0f, 1.0f);
  rlMatrixMode(RL_MODELVIEW);
  rlPushMatrix();
  rlLoadIdentity();

  VFXRender_BeginPass(VFX_RENDER_PASS_BODY);
  if (hasLiquid) LiquidSurface_Composite();
  if (hasMetaballs) MetaballFX_Composite();
  if (hasVolumetricVFX) Volumetric_CompositeVFX();
  VFXRender_EndPass();

  rlDrawRenderBatchActive();
  rlMatrixMode(RL_PROJECTION);
  rlPopMatrix();
  rlMatrixMode(RL_MODELVIEW);
  rlPopMatrix();
  RestoreDefaultFramebufferViewport();
}

int main(int argc, char **argv) {
  // Widened/heightened from 1200x700 so the sandbox tuning panel
  // (sandbox/ui_panel.c) has room for multi-column tunable layouts as skills
  // gain more sandbox-tunable parameters (CORE_ISSUES.md Item 34 follow-up).
  // Non-const: on Android these are reassigned to the native display size after
  // InitWindow so raylib does NOT upscale (render size == display size). A
  // render≠display mismatch makes raylib blit through an offscreen target that
  // renders black on some devices (Mali), so the whole app (even 2D menu) shows
  // black. Everything downstream (RTs, camera, UI) reads these, so it adapts.
  int screenWidth = 1280;
  int screenHeight = 720;

  // --render-vfx <index|name> [--warmup <frames>] [--record-frames <N>] [--record-fps <fps>] [--out <path>]
  // Renders NEWFX tab entry <index|name> headlessly, saves PNG or MP4, exits.
  bool        renderVFXMode   = false;
  bool        captureVFXUI    = false;
  bool        captureSizeSet  = false;
  int         renderVFXIndex  = 0;
  const char *renderVFXName   = NULL;
  bool        captureGuide = false; // --render-guide: key-7 cast, without emitted fixture particles
  int         renderVFXWarmup = 90;
  bool        warmupSet       = false;
  int         recordVFXFrames = 0;
  int         recordVFXFps    = 60;
  const char *renderVFXOut    = "autotest_output/vfx_eval.png";
  bool        captureOutSet   = false;
  const char *customMapName   = NULL;
  Vector3 captureOrigin = {6.0f, 0.0f, 4.4f};
  bool captureOriginSet = false;
  Vector3 captureEye = {0};
  bool captureEyeSet = false;
  Vector3 captureTarget = {0};
  bool captureTargetSet = false;
  bool captureExportFailed = false;
  bool captureNeutralSmoke = false;
  bool benchmarkVisible = false;
  bool benchmarkReplay = false;
  int benchmarkStartFrame = 60;
  double benchmarkSeconds = 0.0;
  int         netHostPort     = 0;      // --host [port]
  const char *netJoinIp       = NULL;   // --join <ip> [port]
  int         netJoinPort     = NET_DEFAULT_PORT;
  bool        netHostOnline   = false;  // --host-online (EOS, prints join code)
  const char *netJoinCode     = NULL;   // --join-online <code>
  bool        baiDauRequested = false;
  const char *verifyDir = NULL;
  const char *verifyHairDir = NULL;
  const char *verifyGroomDir = NULL;
  const char *verifyUIDir = NULL;
  char verifySave[1024];
  BaiDauVerifyResult storyResult = BAI_DAU_VERIFY_RUNNING;
  const char *baiDauSavePath = "assets/saves/bai_dau_episode_1.sav";
  int         exploreRealmArg = -1;     // --explore-realm <0..4>
  int         exploreMaxFrames= 0;      // --explore-frames <N> (0 = interactive)
  for (int i = 1; i < argc; i++) {
      if (strcmp(argv[i], "--host") == 0)
          netHostPort = (i + 1 < argc && argv[i+1][0] != '-') ? atoi(argv[++i]) : NET_DEFAULT_PORT;
      else if (strcmp(argv[i], "--join") == 0 && i + 1 < argc) {
          netJoinIp = argv[++i];
          if (i + 1 < argc && argv[i+1][0] != '-') netJoinPort = atoi(argv[++i]);
      }
      else if (strcmp(argv[i], "--host-online") == 0)
          netHostOnline = true;
      else if (strcmp(argv[i], "--join-online") == 0 && i + 1 < argc)
          netJoinCode = argv[++i];
      else if (strcmp(argv[i], "--bai-dau") == 0)
          baiDauRequested = true;
      else if (strcmp(argv[i], "--bai-dau-verify") == 0) {
          if (i + 1 >= argc || argv[i + 1][0] == '-' || !argv[i + 1][0]) {
              fprintf(stderr, "--bai-dau-verify requires a new output directory.\n");
              return 2;
          }
          verifyDir = argv[++i];
          baiDauRequested = true;
      }
      else if (strcmp(argv[i], "--verify-hair") == 0 && i + 1 < argc) {
          verifyHairDir = argv[++i];
      }
      else if (strcmp(argv[i], "--verify-groom") == 0 && i + 1 < argc) {
          verifyGroomDir = argv[++i];
      }
      else if (strcmp(argv[i], "--verify-ui") == 0 && i + 1 < argc) {
          verifyUIDir = argv[++i];
      }
      else if (strcmp(argv[i], "--bai-dau-save") == 0) {
          if (i + 1 >= argc || argv[i + 1][0] == '-' || !argv[i + 1][0]) {
              fprintf(stderr, "--bai-dau-save requires a file path.\n");
              return 2;
          }
          baiDauSavePath = argv[++i];
      }
      else if (strcmp(argv[i], "--quest-ep") == 0 && i + 1 < argc) {
          setenv("WUXING_QUEST_EP", argv[++i], 1);
          baiDauRequested = true;
      }
      else if (strcmp(argv[i], "--quest-beat") == 0 && i + 1 < argc) {
          setenv("WUXING_QUEST_BEAT", argv[++i], 1);
          baiDauRequested = true;
      }
      else if (strcmp(argv[i], "--explore-realm") == 0 && i + 1 < argc)
          exploreRealmArg = atoi(argv[++i]);
      else if (strcmp(argv[i], "--explore-frames") == 0 && i + 1 < argc)
          exploreMaxFrames = atoi(argv[++i]);
      else if (strcmp(argv[i], "--unlock-all") == 0)
          PlayerProfile_SetDevUnlockAll(true);
      else if (strcmp(argv[i], "--render-vfx") == 0 && i + 1 < argc) {
          const char *arg = argv[++i];
          char *end = NULL;
          long val = strtol(arg, &end, 10);
          if (arg[0] && end && *end == '\0') renderVFXIndex = (int)val;
          else renderVFXName = arg;
          renderVFXMode = true;
      }
      else if (strcmp(argv[i], "--record-frames") == 0 && i + 1 < argc) {
          recordVFXFrames = atoi(argv[++i]);
          if (recordVFXFrames < 1 || recordVFXFrames > 36000) {
              fprintf(stderr, "--record-frames must be within 1..36000.\n");
              return 2;
          }
      }
      else if (strcmp(argv[i], "--record-fps") == 0 && i + 1 < argc) {
          recordVFXFps = atoi(argv[++i]);
          if (recordVFXFps < 1 || recordVFXFps > 240) {
              fprintf(stderr, "--record-fps must be within 1..240.\n");
              return 2;
          }
      }
      else if (strcmp(argv[i], "--render-guide") == 0)
          { captureGuide = true; renderVFXMode = true; }
      else if (strcmp(argv[i], "--render-neutral-smoke") == 0)
          { captureNeutralSmoke = true; renderVFXMode = true; }
      else if (strcmp(argv[i], "--capture-ui") == 0)
          captureVFXUI = true;
      else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
          char trailing;
          if (sscanf(argv[++i], "%d,%d%c", &screenWidth, &screenHeight, &trailing) != 2 ||
              screenWidth < 320 || screenWidth > 3840 || screenHeight < 240 || screenHeight > 2160) {
              fprintf(stderr, "Capture size must be width,height within 320x240..3840x2160.\n");
              return 2;
          }
          captureSizeSet = true;
      }
      else if (strcmp(argv[i], "--benchmark-visible") == 0)
          benchmarkVisible = true;
      else if (strcmp(argv[i], "--benchmark-replay") == 0)
          benchmarkReplay = true;
      else if (strcmp(argv[i], "--benchmark-seconds") == 0) {
          char *end = NULL;
          if (i + 1 < argc) benchmarkSeconds = strtod(argv[++i], &end);
          if (!end || end == argv[i] || *end || !isfinite(benchmarkSeconds) || benchmarkSeconds <= 0.0) {
              fprintf(stderr, "--benchmark-seconds needs a positive finite duration.\n");
              return 2;
          }
      }
      else if (strcmp(argv[i], "--profile-start-frame") == 0 && i + 1 < argc) {
          char *end=NULL;long frame=strtol(argv[++i],&end,10);
          if(!argv[i][0] || *end || frame<0 || frame>1000000) {
              fprintf(stderr,"Profile start frame must be an integer within 0..1000000.\n");
              return 2;
          }
          benchmarkStartFrame=(int)frame;
      }
      else if (strcmp(argv[i], "--warmup") == 0 && i + 1 < argc)
          { renderVFXWarmup = atoi(argv[++i]); warmupSet = true; }
      else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
          { renderVFXOut = argv[++i]; captureOutSet = true; }
      else if (strcmp(argv[i], "--map") == 0 && i + 1 < argc)
          customMapName = argv[++i];
      else if (strcmp(argv[i], "--origin") == 0 || strcmp(argv[i], "--eye") == 0 ||
               strcmp(argv[i], "--target") == 0) {
          bool eye = strcmp(argv[i], "--eye") == 0;
          bool target = strcmp(argv[i], "--target") == 0;
          Vector3 value;
          if (i + 1 >= argc || !ParseCaptureVector(argv[++i], &value)) {
              fprintf(stderr, "Capture coordinates must be finite x,y,z world metres.\n");
              return 2;
          }
          if (eye) { captureEye = value; captureEyeSet = true; }
          else if (target) { captureTarget = value; captureTargetSet = true; }
          else { captureOrigin = value; captureOriginSet = true; }
      }
  }

  const bool benchmarkGameplay = benchmarkVisible && !renderVFXMode &&
      (baiDauRequested || (exploreRealmArg >= 0 && exploreRealmArg < 5)) &&
      (exploreMaxFrames > 0 || benchmarkSeconds > 0.0);
  if (benchmarkSeconds > 0.0 && !benchmarkVisible) {
      fprintf(stderr, "--benchmark-seconds requires --benchmark-visible.\n");
      return 2;
  }
  if ((captureVFXUI && !renderVFXMode) ||
      (captureSizeSet && !renderVFXMode && !benchmarkGameplay && !baiDauRequested)) {
      fprintf(stderr, "--capture-ui requires a fixture. --size supports fixtures, gameplay benchmarks and --bai-dau.\n");
      return 2;
  }
  if (benchmarkVisible && !renderVFXMode && !benchmarkGameplay) {
      fprintf(stderr, "--benchmark-visible requires a fixture, --bai-dau or --explore-realm <0..4> with --explore-frames or --benchmark-seconds.\n");
      return 2;
  }
  if (benchmarkReplay && !benchmarkGameplay) {
      fprintf(stderr, "--benchmark-replay requires a visible gameplay benchmark.\n");
      return 2;
  }
  if (benchmarkGameplay &&
      (netHostPort || netJoinIp || netHostOnline || netJoinCode || customMapName ||
       (exploreMaxFrames > 0 && benchmarkStartFrame >= exploreMaxFrames) ||
       captureOriginSet || captureEyeSet)) {
      fprintf(stderr, "Gameplay benchmarks use the selected realm offline and need frames after --profile-start-frame.\n");
      return 2;
  }
  if (captureTargetSet && (!renderVFXMode || !captureEyeSet)) {
      fprintf(stderr, "--target requires --render-vfx and --eye.\n");
      return 2;
  }
  Vector3 resolvedCaptureTarget = captureTargetSet ? captureTarget
      : Vector3Add(captureOrigin, (Vector3){0, 0.2f, 0});
  if (recordVFXFrames > 0) {
      if (!renderVFXMode) {
          fprintf(stderr, "--record-frames requires --render-vfx, --render-guide, or --render-neutral-smoke.\n");
          return 2;
      }
      if (!warmupSet) renderVFXWarmup = 0;
      if (!captureOutSet) renderVFXOut = "autotest_output/vfx_record.mp4";
  }
  if (renderVFXMode && ((recordVFXFrames == 0 && renderVFXWarmup < 1) ||
      (recordVFXFrames > 0 && renderVFXWarmup < 0) ||
      (captureEyeSet && (Vector3Distance(captureEye,
          resolvedCaptureTarget) < 0.35f ||
          hypotf(captureEye.x - resolvedCaptureTarget.x,
                 captureEye.z - resolvedCaptureTarget.z) < 0.001f)))) {
      fprintf(stderr, "Capture needs positive warmup (or >=0 with --record-frames), eye >= 0.35 metre from target and a nonvertical view.\n");
      return 2;
  }

  bool autoTestMode     = AutoTest_IsEnabled();
  bool cleanCapture = AutoTest_HideUI();
  bool visualVerifyMode = VisualVerify_IsEnabled();
  if (baiDauRequested && (netHostPort || netJoinIp || netHostOnline || netJoinCode ||
      exploreRealmArg >= 0 || autoTestMode || visualVerifyMode || renderVFXMode)) {
      fprintf(stderr, "--bai-dau starts a local story playthrough. Select a single mode.\n");
      return 2;
  }
  if (benchmarkGameplay && (autoTestMode || visualVerifyMode)) {
      fprintf(stderr, "Gameplay benchmarks require the normal game loop.\n");
      return 2;
  }
  if (verifyDir) {
      if (benchmarkVisible || exploreMaxFrames || customMapName ||
          strlen(verifyDir) > sizeof(verifySave) - 64 || DirectoryExists(verifyDir) ||
          FileExists(verifyDir) || MakeDirectory(verifyDir) != 0) {
          fprintf(stderr, "Story verification requires a fresh directory and an exclusive run.\n");
          return 2;
      }
      snprintf(verifySave, sizeof(verifySave), "%s/episode.sav", verifyDir);
      baiDauSavePath = verifySave;
  }
  if (verifyHairDir && !DirectoryExists(verifyHairDir)) MakeDirectory(verifyHairDir);
  if (verifyGroomDir && !DirectoryExists(verifyGroomDir)) MakeDirectory(verifyGroomDir);
  if (verifyUIDir && !DirectoryExists(verifyUIDir)) MakeDirectory(verifyUIDir);
  bool headlessMode = autoTestMode || visualVerifyMode || renderVFXMode || verifyDir != NULL || verifyHairDir != NULL || verifyGroomDir != NULL || verifyUIDir != NULL;

  unsigned int configFlags = 0;
  if (headlessMode && !benchmarkVisible) {
      // Off-screen SetWindowPosition was tried first, but produced the exact
      // same GetWorldToScreen() output as FLAG_WINDOW_HIDDEN below (proving
      // the odd coordinates aren't a window-position artifact) — kept
      // FLAG_WINDOW_HIDDEN since it doesn't touch window placement at all,
      // closer to normal interactive behavior.
      configFlags |= FLAG_WINDOW_HIDDEN;
  }
  SetConfigFlags(configFlags);
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  // Ensure rlvk persists its VkPipelineCache and SPIR-V cache to the app's
  // writable cache dir (Android's inherited TMPDIR is often non-writable).
  mkdir("/data/data/com.mth2610.wuxing/cache", 0755);
  setenv("TMPDIR", "/data/data/com.mth2610.wuxing/cache", 1);
#endif
  InitWindow(screenWidth, screenHeight, "Avatar: True 3D Element Testbed");
  if (!headlessMode) {
      BeginDrawing();
      ClearBackground((Color){10, 12, 18, 255});
      int sw = GetScreenWidth(), sh = GetScreenHeight();
      const char *title = "NGU HANH TY VO";
      const char *sub   = "Dang khoi tao shader & tai nguyen...";
      DrawText(title, sw / 2 - MeasureText(title, 36) / 2, sh / 2 - 36, 36, (Color){235, 210, 130, 255});
      DrawText(sub, sw / 2 - MeasureText(sub, 18) / 2, sh / 2 + 16, 18, (Color){170, 180, 200, 255});
      EndDrawing();
  }

  // Second half of making a headless capture reproducible (the first is the
  // pinned timestep — see TimeFX_SetRawDelta below). raylib seeds its RNG from
  // time(NULL) inside InitWindow, so Random01() — every particle's jitter,
  // lifetime and size variation — returns a different sequence every run. With
  // the timestep pinned but the RNG free, particle-heavy fixtures still varied
  // enough between two identical runs to swamp the parameter under test.
  //
  // Normal play must keep its variety. The seed value is
  // arbitrary and only has to be STABLE, since its whole job is that two runs
  // of one fixture produce the same image.
  if (headlessMode || benchmarkReplay) {
      SetRandomSeed(20260814u);   // raylib's own generator (Random01 -> GetRandomValue)
      // ...and libc's, which is a SEPARATE stream that SetRandomSeed does not
      // touch. InitWindow seeds it from time(NULL), and several places draw
      // from it directly (core/atmosphere.c's motes and stars,
      // core/skill_helper.c, galaxy_spiral_skill). Seeding only raylib's left
      // scattered sprites landing a few pixels apart between two runs — small
      // in area, but up to 166/255 per pixel, which is not a noise floor you
      // can measure a parameter against.
      srand(20260814u);
  }
  // Third leg: load-shedding gates whose input is wall clock decide differently
  // between two runs, which changes what is DRAWN. They consult this and admit
  // the work while capturing.
  TimeFX_SetDeterministic(headlessMode || benchmarkReplay);

  // Audio device + SFX/music framework (no-op & silent until the user drops
  // assets under assets/audio/). Headless autotest/render modes skip it.
  if (!headlessMode) Audio_Init();

  rlSetClipPlanes(1.0f, 1000.0f);

#ifndef PLATFORM_ANDROID
  // Tự động sinh các texture cơ bản nếu thiếu trong thư mục assets/textures
  if (!FileExists("assets/textures/noise.png")) {
      Image noiseImg = GenImagePerlinNoise(256, 256, 0, 0, 16.0f);
      ExportImage(noiseImg, "assets/textures/noise.png");
      UnloadImage(noiseImg);
  }
  if (!FileExists("assets/textures/flare.png")) {
      Image flareImg = GenImageGradientRadial(128, 128, 0.0f, WHITE, BLANK);
      ExportImage(flareImg, "assets/textures/flare.png");
      UnloadImage(flareImg);
  }
  if (!FileExists("assets/textures/crack.png")) {
      Image crackImg = GenImageCellular(256, 256, 32);
      ExportImage(crackImg, "assets/textures/crack.png");
      UnloadImage(crackImg);
  }
  if (!FileExists("assets/textures/water_caustics.png")) {
      Image causticsImg = GenImageCellular(256, 256, 16);
      ExportImage(causticsImg, "assets/textures/water_caustics.png");
      UnloadImage(causticsImg);
  }
#endif

  // -----------------------------------------------------------------
  // KHỞI TẠO CÁC HỆ THỐNG ĐỒ HỌA VFX
  // -----------------------------------------------------------------
  ParticleManager_Init();
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  InitTrailSystem();
  VFXLight_Init();
  DecalSystem_Init();
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  /* Scene targets FIRST: PostFX_Init reads SceneTargets_IsHDR(), and the distort
     pass reads the colour target this creates. Both are sized by the adaptive
     render scale rather than the window: the frame is fill-bound, and the post
     composite upscales to the swapchain (that blit already existed for the
     Android native-size mismatch). See post_process/render_scale.h. */
  GfxQuality_InitDefault();
  if (headlessMode || verifyUIDir != NULL || verifyDir != NULL ||
      verifyHairDir != NULL || verifyGroomDir != NULL ||
      autoTestMode || visualVerifyMode || renderVFXMode || benchmarkGameplay) {
      GfxSettings_SetPersistenceEnabled(false);
  }
  GfxSettings_InitGlobal(GFX_SETTINGS_DEFAULT_PATH);
  RenderScale_Init(GetRenderWidth(), GetRenderHeight());
  RenderScale_SetScale(GfxSettings_Get()->renderScale);
  RenderScale_SetAdaptive(GfxSettings_Get()->adaptiveScale);
  SceneTargets_Init(RenderScale_GetWidth(), RenderScale_GetHeight());
  ScreenDistort_Init();
  LiquidSurface_Init(screenWidth, screenHeight);
  LiquidMetaball3D_Init();
  LiquidMesh_Init();
  LiquidDroplets_Init();
  PostFX_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
              SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  HiZ_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
           SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  ContactShadows_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
                      SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  SSR_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
           SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  SSGI_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
            SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  ExposureHistogram_Init();
  DoF_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
           SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  MotionBlur_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
                  SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
  ComputeSkinning_Init();
  GpuSceneCull_Init();
  IBL_Init();
  ClusteredLights_Init();
  SurfaceMaterial_Init(); // G2 — must precede InitSandbox (CharacterModel_Load applies it)
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  Atmosphere_Init();      // G3 — ambient dust motes over the arena
  Atmosphere_Configure((Vector3){6.0f, 3.0f, 4.4f}, (Vector3){15.0f, 5.0f, 15.0f},
                       340, (Color){160, 190, 235, 255});
  Volumetric_Init(screenWidth, screenHeight);
  AtmosphereLUT_Init();
  FroxelFog_Init();
  VolumetricClouds_Init(SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : RenderScale_GetWidth(),
                        SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : RenderScale_GetHeight());
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  Wind_Init();            // Ghost of Tsushima: Global Macro Wind + Vorticles System
  MetaballFX_Init(screenWidth, screenHeight);
  if (renderVFXMode || benchmarkGameplay) {
      PlayerProfile_SetGlobalPersistenceEnabled(false);
      Wardrobe_SetGlobalPersistenceEnabled(false);
  }
  Wardrobe_InitGlobal(WARDROBE_DEFAULT_SAVE_PATH);
  PlayerProfile_InitGlobal(PLAYER_PROFILE_DEFAULT_SAVE_PATH);
  {
      const PlayerProfile *bootProf = PlayerProfile_GetGlobal();
      if (bootProf) {
          Appearance_ApplyToInstance(Wardrobe_GetGlobalModularInstance(),
                                     bootProf->skinToneIdx, bootProf->hairColorIdx,
                                     bootProf->faceDetailId, bootProf->faceMorphs, 11);
      }
  }
  /* THE DEFAULT PARTICLE SPRITE.
   *
   * Was GenImageGradientRadial(64, 64, 0.0f, WHITE, BLANK) — raylib's built-in,
   * whose alpha falls off LINEARLY. Two things were wrong with it and the second
   * is the one that matters:
   *
   *   64 px, magnified. A large billboard stretches 64 texels, which is why
   *   BILINEAR had to be forced below (the note there records the hard square
   *   edges it produced on Android).
   *
   *   A LINEAR CONE HAS NO CORE. Alpha falling off evenly makes the bright
   *   region WIDE AND DIM. A glowing particle needs the opposite — a small
   *   region hot enough to cross the bloom threshold (1.25 scene-referred,
   *   BRIGHT_BACKGROUND_VFX_SPEC.md §7.6) sitting inside a much fainter halo.
   *   No emissiveBoost can fix the shape: it scales the whole disc together.
   *
   * The formula below is the one scripts/gen_default_particle_sprite.py wrote
   * and nothing ever loaded — a compact Gaussian core, a faint wide halo, and a
   * smoothstep edge. It is generated here rather than shipped as an asset
   * because this IS the fallback: a fallback that can fail to load is not one.
   *
   * RGB stays white through the entire falloff on purpose. Baking a dark rim
   * turns alpha-blended fire into a dirty brown ring on coloured backgrounds;
   * the particle's own tint decides the colour. */
  const int kPartTexSize = 256;
  Image img = GenImageColor(kPartTexSize, kPartTexSize, BLANK);
  {
    const float half = kPartTexSize * 0.5f;
    for (int y = 0; y < kPartTexSize; y++) {
      for (int x = 0; x < kPartTexSize; x++) {
        float px = ((float)x + 0.5f - half) / half;
        float py = ((float)y + 0.5f - half) / half;
        float r2 = px * px + py * py;
        float r = sqrtf(r2);
        /* smoothstep(0.66, 0.94, r), inverted: the sprite is gone by its own
           edge, so a square texel never shows at the quad's corner. */
        float t = (r - 0.66f) / (0.94f - 0.66f);
        t = (t < 0.0f) ? 0.0f : (t > 1.0f ? 1.0f : t);
        float edge = 1.0f - t * t * (3.0f - 2.0f * t);
        float core = expf(-r2 / 0.034f);   /* compact — this is what blooms */
        float halo = expf(-r2 / 0.20f);    /* wide and faint — this is the glow */
        float cov = edge * (0.92f * core + 0.08f * halo);
        if (cov < 0.0f) cov = 0.0f; else if (cov > 1.0f) cov = 1.0f;
        ImageDrawPixel(&img, x, y, (Color){255, 255, 255, (unsigned char)(255.0f * cov)});
      }
    }
  }
  Texture2D globalParticleTex = LoadTextureFromImage(img);
  // BILINEAR bắt buộc: mặc định raylib là POINT (GL_NEAREST) — hạt billboard
  // phóng to (vd Fire) stretch texel 64x64 thành khối vuông cứng lộ viền rõ
  // (thấy trên path CPU/VBO Android; path COMPUTE desktop ít lộ hơn do hạt
  // thường nhỏ hơn). Cùng quy ước với atmosphere/flow_map/metaball_fx/post_fx.
  SetTextureFilter(globalParticleTex, TEXTURE_FILTER_BILINEAR);
  Image trailImg = GenImageColor(64, 64, BLANK);
  for (int y = 0; y < 64; y++) {
    for (int x = 0; x < 64; x++) {
      float u = x / 63.0f;
      float dist = fabsf(u - 0.5f) * 2.0f;
      float alpha = fmaxf(0.0f, 1.0f - dist * dist);
      ImageDrawPixel(&trailImg, x, y, (Color){255, 255, 255, (unsigned char)(255 * alpha)});
    }
  }
  Texture2D globalTrailTex = LoadTextureFromImage(trailImg);
  UnloadImage(trailImg);
  SetTextureFilter(globalTrailTex, TEXTURE_FILTER_BILINEAR);
  SetTextureWrap(globalTrailTex, TEXTURE_WRAP_CLAMP);
  TrailSystem_SetGlobalTexture(globalTrailTex);
  UnloadImage(img);

  Image atlasImg = GenImageColor(128, 128, BLANK);
  ImageDrawCircle(&atlasImg, 32, 32, 20, WHITE);
  ImageDrawRectangle(&atlasImg, 64 + 12, 12, 40, 40, WHITE);
  ImageDrawCircle(&atlasImg, 32, 96, 12, WHITE);
  ImageDrawRectangle(&atlasImg, 64 + 16, 64 + 16, 32, 32, WHITE);
  Texture2D testAtlasTex = LoadTextureFromImage(atlasImg);
  UnloadImage(atlasImg);

  ResourceManager_Init();
  /* WUXING_TUNING pins the live-tuning file for a measurement run.
   *
   * tuning.cfg PERSISTS ACROSS SESSIONS and silently rescales what any capture
   * shows. It is loaded here, before the headless branch, so --render-vfx and
   * scripts/render_vfx_matrix.sh inherit whatever it happens to hold — and the
   * harness recorded none of it, which means §11b's "objective oracle" was not
   * reproducible. Found parked mid-sweep at bloom_threshold = 0.9: below 1.0
   * every diffuse surface blooms itself and veils the frame, which costs every
   * effect chroma no matter how the effect is authored
   * (BRIGHT_BACKGROUND_VFX_SPEC.md §7.3 — the threshold must sit ABOVE the
   * brightest expected background in exposed space).
   *
   *   unset      -> tuning.cfg, the interactive behaviour, unchanged
   *   <path>     -> that file instead
   *   "none"     -> no file at all: code defaults, i.e. the SHIPPING values
   */
  const char *tuningPath = getenv("WUXING_TUNING");
  if (tuningPath == NULL) {
    tuningPath = "tuning.cfg";
  } else {
    if (strcmp(tuningPath, "none") == 0) tuningPath = "";
    TraceLog(LOG_INFO, "TUNING: pinned to '%s' via WUXING_TUNING%s",
             tuningPath, tuningPath[0] ? "" : " (code defaults)");
  }
  Tuning_Init(tuningPath);
  InitSkillManager(screenWidth, screenHeight);
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  if (autoTestMode) AutoTestCases_Register(&player);
  DamageVolume_Init();
  EmitterSystem_Init();
  Afterimage_Init();
  VFXModel_Init();
  PoolStats_Init();
  RegisterStaticOccluder((Vector3){4.0f, 0.0f, 3.2f}, 0.25f, 0.625f);
  RegisterStaticOccluder((Vector3){8.0f, 0.0f, 5.2f}, 0.3f, 0.75f);
  RegisterStaticOccluder((Vector3){6.0f, 0.0f, 2.6f}, 0.2f, 0.5f);
  InitUIPanel();
  SkillDebugger_Init();
  Environment_Init();
  EnvShadow_Init(); // Real Shading P6 — depth-only shadow map, OFF until toggled
  LocalShadowAtlas_Init();
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  // Dev: WUXING_MAP_SCALE=open_world|moba sets MapScaleMode before WUXING_MAP init
  {
    const char *wantScale = getenv("WUXING_MAP_SCALE");
    if (!benchmarkGameplay && wantScale != NULL && wantScale[0] != '\0') {
      if (strcasecmp(wantScale, "open_world") == 0 || strcasecmp(wantScale, "ow") == 0) {
        MapManager_SetScaleMode(MAP_SCALE_OPEN_WORLD);
        TraceLog(LOG_INFO, "WUXING_MAP_SCALE: MAP_SCALE_OPEN_WORLD");
      } else if (strcasecmp(wantScale, "moba") == 0) {
        MapManager_SetScaleMode(MAP_SCALE_MOBA);
        TraceLog(LOG_INFO, "WUXING_MAP_SCALE: MAP_SCALE_MOBA");
      }
    }
  }
  MapManager_SetBeforeSwitchCallback(Main_OnBeforeMapSwitch);
  Main_RegisterMotionRecipeHooks();
  MapManager_Init();
  // MapManager V4 owns the static/base-height provider; do not replace it with a displaced mesh sampler.
  Combat_Init();

  EnemyEntity enemy;
  InitSandbox(&player, &enemy);
#if defined(PLATFORM_ANDROID) || defined(__ANDROID__)
  PollInputEvents();
#endif
  WindRefreshTerrainGrid(player.position, true);
  GameScreen_Init(&player);

  // --host / --join (ENet, LAN) or --host-online / --join-online (EOS,
  // internet): bring the endpoint up and drop into the LOBBY screen (Đợt
  // A2 — the room gathers there; the host's BAT DAU moves everyone into
  // the match together).
  bool netRequested = false;
  char roomCode[16] = { 0 }; // shown in the lobby + match HUD (host only)
  if (netHostPort > 0) netRequested = Net_StartHost(netHostPort);
  else if (netJoinIp != NULL) netRequested = Net_StartClient(netJoinIp, netJoinPort);
  else if (netHostOnline) {
      netRequested = Net_StartHostOnline(roomCode, (int)sizeof(roomCode));
      if (netRequested) {
          GameScreen_SetOnlineCode(roomCode); // HUD shows it while waiting

          // The one line the host reads to their friend — keep it loud.
          printf("\n==============================\n"
                 "  WUXING ONLINE — JOIN CODE: %s\n"
                 "  (ban be: ./wuxing --join-online %s)\n"
                 "==============================\n\n", roomCode, roomCode);
      }
  }
  else if (netJoinCode != NULL) netRequested = Net_JoinOnline(netJoinCode);
  if ((netHostPort > 0 || netJoinIp || netHostOnline || netJoinCode) && !netRequested) {
      TraceLog(LOG_WARNING, "[NET] failed to start %s",
               (netHostPort > 0 || netHostOnline) ? "host" : "client");
  }

  UIPanelState uiState = {0};
  uiState.activeSkillIndex = 0;
  uiState.currentParams.level = 1;
  uiState.currentParams.milestone = 1;
  uiState.currentParams.sizeScale = 1.0f;
  uiState.currentParams.quantity = 3;
  uiState.currentParams.anchorType = CAST_ANCHOR_TARGET;
  uiState.currentParams.pathType = CAST_PATH_PROJECTILE;
  uiState.currentParams.showPortal = true;
  uiState.currentParams.damage = 100.0f;
  uiState.isPanelOpen = false;

  PostFXConfig postFXConfig = {.bloomEnabled = true,
                               // Diffuse surfaces live in the 0..1 range. Keeping the
                               // bloom threshold above that range prevents a bright map
                               // from feeding its own full-screen haze into the composite;
                               // HDR emissive VFX still exceed it and bloom normally.
                               .bloomThreshold = 1.25f,
                               .bloomIntensity = 0.24f,
                               .chromaticEnabled = false,
                               .chromaticStrength = 0.15f,
                               .vignetteEnabled = true,
                               .vignetteRadius = 1.15f,
                               .vignetteSoftness = 0.65f,
                               .colorGradeEnabled = true,
                               .contrast = 1.12f,
                               /* 1.55, up from 1.28 on 19/08/2026. ACES desaturates, and
                                  this is now the ONLY thing correcting for it: the
                                  tone map's hue restoration shipped at 0.6 and was turned
                                  off (see core/post_fx.c), because it bought chroma by
                                  subtracting the non-peak channels, which fakes occlusion
                                  on bright scenery and costs ~23% of internal structure
                                  everywhere. Saturation buys the same chroma for about an
                                  eighth of the structure, and multiplies all three channels
                                  around luma instead of pulling two of them down. */
                               .saturation = 1.55f,
                               .colorTint = {1.0f, 1.0f, 1.0f},
                               // Split-tone: cool moonlit shadows, warm highlights (Moonlight Blade mood).
                               .shadowTint = {0.90f, 0.97f, 1.12f},
                               /* MAX CHANNEL 1.0, not 1.10 (19/08/2026). This is a
                                  multiply applied AFTER the tone map, so any channel
                                  above 1.0 spends display range the curve had already
                                  allocated: at 1.10, R reached white at scene-referred
                                  2.0 against ACES's own 7.2, and 2.0 / 5.0 / 8.0 / 12.0
                                  all came out the same colour. Measured with REF BANDS
                                  (fixture 20) — see §7.6b. The warmth now comes from
                                  LOWERING G and B rather than raising R, so the tint
                                  redistributes colour instead of amplifying it. B lands
                                  at 0.90, the same value it already had. */
                               .highlightTint = {1.00f, 0.96f, 0.90f},
                               // Đợt G1 — cinematic tone mapping on by default.
                               .tonemapEnabled = true,
                               .exposure = 1.00f,
                               // The authored strip is selected for Verdant Path
                               // below; other maps retain their existing grade.
                               .lutEnabled = false,
                               .lutStrength = 1.00f};

  if (visualVerifyMode) {
      VisualVerify_Init(Skill_GetIndexByName(VisualVerify_GetSkillName()));
  }

  bool g_gamePaused = false;
  bool g_stepNextFrame = false;
  bool g_slowMotion = false;

  float g_totalElapsed = 0.0f;

  typedef enum {
      SCREEN_TEST_HUB,     // Instant-boot 4-choice Test Launchpad (no 3D preload)
      SCREEN_MAIN_MENU,
      SCREEN_CHAR_CREATE,
      SCREEN_SKILL_SANDBOX,
      SCREEN_VFX_TESTER,
      SCREEN_GAME,
      SCREEN_LOBBY   // net room (Đợt A2) — waits for the host's BAT DAU
  } GameScreen;
  GameScreen currentScreen = SCREEN_TEST_HUB;
  GameScreen homeReturnScreen = SCREEN_TEST_HUB;
  UI_DevDrawer_SetDevHudEnabled(true);
  float menuFadeAlpha = 0.0f;
  int   menuFadePhase = 0; // 0 idle, 1 fading out, 2 fading in
  int   pendingTransition = 0; // 0 none, 1 char_create, 2 bai_dau_new, 3 bai_dau_continue, 4 moba_1v1, 5 moba_2v2, 6 title
  bool  charCreateAllowBack = true;
  bool  titleBackdropReady = false;
  int   devJumpEpPending = 0;
  if (netRequested) currentScreen = SCREEN_LOBBY; // PvP run: gather in the room
  if (exploreRealmArg >= 0 && exploreRealmArg < 5) {
      if (!benchmarkGameplay && Net_OnlineAvailable() && Net_GetMode() == NET_MODE_OFF) {
          if (Net_JoinOrHostExploreRealm(exploreRealmArg, roomCode, (int)sizeof(roomCode))) {
              GameScreen_SetOnlineCode(roomCode);
          }
      }
      GameScreen_SetExploreRealm(exploreRealmArg);
      GameScreen_SetMode(GAME_MODE_EXPLORE);
      GameScreen_SetBenchmarkReplay(benchmarkReplay);
      GameScreen_Init(&player);
      currentScreen = SCREEN_GAME;
  }

  // Main-menu online (EOS) UI state — TAO PHONG / NHAP MA buttons. Actions
  // are queued one frame (menuOnlinePending) so the "DANG KET NOI" overlay
  // renders before the blocking EOS setup call freezes the thread.
  char menuOnlineMsg[64] = "";
  char menuJoinInput[8]  = "";
  int  menuJoinLen       = 0;
  bool menuJoinOpen      = false;
  int  menuOnlinePending = 0; // 0 none, 1 host, 2 join
  // Headless modes never click through the menu — drop straight into the
  // sandbox screen so AutoTest_RunFrame/VisualVerify actually tick (the menu
  // branch `continue;`s past them, which used to hang autotest forever).
  if (autoTestMode || visualVerifyMode) currentScreen = SCREEN_SKILL_SANDBOX;
  if (verifyHairDir || verifyGroomDir) {
      currentScreen = SCREEN_CHAR_CREATE;
      menuFadeAlpha = 0.0f;
      menuFadePhase = 0;
      UI_CharCreate_Open(true);
  }
  if (verifyUIDir) {
      menuFadeAlpha = 0.0f;
      menuFadePhase = 0;
      currentScreen = SCREEN_TEST_HUB;
      if (Entity_GetAgent(player.agentId) == NULL) {
          player.agentId = Entity_SpawnAgent((Vector3){ 0, 0, 0 }, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
      }
  }
  // Dev: WUXING_MAP=<name substring> forces the active map (case-insensitive)
  // so headless verify/screenshot runs can target a specific world.
  {
    const char *wantMap = customMapName ? customMapName : getenv("WUXING_MAP");
    if (!benchmarkGameplay && wantMap != NULL && wantMap[0] != '\0') {
      for (int i = 0; i < MapManager_GetCount(); i++) {
        if (strcasestr(MapManager_GetName(i), wantMap) != NULL) {
          MapManager_SetActiveIndex(i);
          Vector3 center; float radius;
          MapManager_GetActiveBounds(&center, &radius);
          Entity_SetArenaBounds(center, radius);
          TraceLog(LOG_INFO, "WUXING_MAP: active map -> %s", MapManager_GetName(i));
          break;
        }
      }
    }
  }
  if (baiDauRequested) {
      // Offline benchmarks must never read or advance the player’s chapter.
      GameScreen_SetExploreLamKinh(true, benchmarkGameplay ? NULL : baiDauSavePath);
      GameScreen_SetBenchmarkReplay(benchmarkReplay);
      GameScreen_SetMode(GAME_MODE_EXPLORE);
      GameScreen_Init(&player);
      currentScreen = SCREEN_GAME;
  }
  int renderVFXFrame = 0;
  int exploreFrame = 0;
  uint64_t renderFrameSerial = 0;
  if (renderVFXMode) {
      currentScreen    = SCREEN_VFX_TESTER;
      if (renderVFXName) {
          int resolved = VFXTest_FindNewFxByName(renderVFXName);
          if (resolved < 0) {
              fprintf(stderr, "Unknown NEWFX fixture name: '%s'\n", renderVFXName);
              CloseWindow();
              return 2;
          }
          renderVFXIndex = resolved;
      }
      if (!captureOriginSet) {
          captureOrigin = MapManager_GetActiveSpawnPoint();
      }
      player.position  = captureOrigin;
      player.position.y = MapManager_GetGroundHeightAt(player.position.x, player.position.z);
      const char *phase = getenv("WUXING_BAI_DAU_PHASE");
      const char *active = MapManager_GetName(MapManager_GetActiveIndex());
      if (active && strcmp(active, "LAM_KINH") == 0) {
          if (phase && (phase[0] < '0' || phase[0] > '6' || phase[1])) {
              fprintf(stderr, "WUXING_BAI_DAU_PHASE requires 0..6.\n");
              CloseWindow();
              return 2;
          }
          if (phase) BaiDau_SetStoryLighting(phase[0] - '0');
          // An exterior camera often aims through the doorway. Treat its
          // target as a cutaway only for explicit interior captures.
          if (getenv("WUXING_BAI_DAU_INTERIOR")) BaiDau_SetInteriorFocus(player.position);
          TraceLog(LOG_INFO, "LAM_KINH_CAPTURE: phase=%d", phase ? phase[0] - '0' : 1);
      }
      if (captureGuide) {
          VFXTest_SetRenderTarget(999, player.position); // rendered background plate + character
          CastEnvironmentGuide(player.position, s_vfxPlayerYaw);
      }
      else if (captureNeutralSmoke) VFXTest_SetNeutralSmokeRenderTarget(player.position);
      else VFXTest_SetRenderTarget(renderVFXIndex, player.position);
      TraceLog(LOG_INFO, "CAPTURE: fixture=%s index=%d",
          captureGuide ? "environment-guide" : captureNeutralSmoke ? "neutral-smoke" : "newfx",
          captureNeutralSmoke ? -1 : renderVFXIndex);
      TraceLog(LOG_INFO, "CAPTURE: map=%s origin=%.3f,%.3f,%.3f warmup=%d tuning=%s",
          customMapName ? customMapName : (getenv("WUXING_MAP") ? getenv("WUXING_MAP") : "default"),
          captureOrigin.x, captureOrigin.y, captureOrigin.z, renderVFXWarmup,
          getenv("WUXING_TUNING") ? getenv("WUXING_TUNING") : "tuning.cfg");
      TraceLog(LOG_INFO, "CAPTURE: visible=%d render=%dx%d quality=%d sim_dt=%.8f seed=%u",
          benchmarkVisible, GetRenderWidth(), GetRenderHeight(), GfxQuality_Get(),
          1.0 / 60.0, 20260814u);
  }
  const char *vfxCharacterRef = getenv("WUXING_VFX_CHARACTER_REF");
  const bool captureCharacterRef = renderVFXIndex == -1 ||
      (renderVFXMode && renderVFXIndex >= 0 && renderVFXIndex != 999 &&
       vfxCharacterRef && strcmp(vfxCharacterRef, "1") == 0) ||
      (benchmarkSeconds > 0.0 && !captureGuide && !captureNeutralSmoke && renderVFXIndex != 999);
  double benchmarkWallStart = -1.0;
  int appliedTargetFPS = 0;
  bool combatAssetsReady = false;
  int refractionWarmFrames = 0;
  uint64_t wardrobeEpoch = 0;
  RenderPrewarmTargets previousPrewarmTargets = {0};
  ModularLoadout previousWarmLoadout = {0};
  uint32_t previousWarmOccupancy = 0;
  bool previousWarmHideBody = false;
  uint64_t localWarmEpoch = 0;
  while (autoTestMode     ? !AutoTest_IsFinished()      :
         visualVerifyMode ? !VisualVerify_IsFinished()  :
         renderVFXMode    ? (benchmarkSeconds > 0.0 || renderVFXFrame <= renderVFXWarmup + recordVFXFrames) :
         !WindowShouldClose()) {
#if !defined(PERFORMANCE_CAPTURE)
    if (!headlessMode) {
      int targetFPS = 0;
      if (currentScreen == SCREEN_MAIN_MENU || currentScreen == SCREEN_LOBBY) {
          targetFPS = 30;
          TAA_ReleaseTargets();
      }
      else if (currentScreen == SCREEN_GAME && !benchmarkGameplay)
          targetFPS = GameScreen_GetTargetFPS();
      static int previousTargetFPS = -1;
      if (targetFPS != previousTargetFPS) {
        SetTargetFPS(targetFPS);
        appliedTargetFPS = targetFPS;
        previousTargetFPS = targetFPS;
      }
    }
#endif
    if ((!headlessMode || benchmarkVisible) && !combatAssetsReady &&
        (currentScreen == SCREEN_GAME || currentScreen == SCREEN_SKILL_SANDBOX ||
         currentScreen == SCREEN_VFX_TESTER)) {
        VFX_Compose_PrewarmCombat();
        // Prime the two native-depth history slots and one scene snapshot
        // through the normal frame loop before a refractive cast needs them.
        refractionWarmFrames = 2;
        // The menu can already have prepared this same framebuffer before
        // the combat shader handles were available.
        previousPrewarmTargets.sceneFbo = 0;
        combatAssetsReady = true;
    }
    /* Profile the visible window, including any implicit waits. Fixture
     * captures use fixed simulation steps and gameplay uses the live clock. */
    double profileTime[12] = {0};
    double updateTime[9] = {0};
    double profileAcquireSeconds = 0;
    double profileMapDrawSeconds = 0;
    double profileMapTransparentSeconds = 0;
    double profileScreenVfxSeconds = 0;
    if (benchmarkVisible) profileTime[0] = GetTime();

    /* A map switch or a screen change (menu -> arena) is the ONLY moment the
     * render-scale rung may be re-decided: the screen is already changing, so the
     * one-time resize hitch has nothing to ruin. Between those the rung is
     * frozen, which is what keeps the frame rate from oscillating across the
     * vsync boundary. */
    {
      static int lastMapIndex = -1;
      static int lastScreen = -1;
      const int mapIndex = MapManager_GetActiveIndex();
      const int screenNow = (int)currentScreen;
      if (mapIndex != lastMapIndex || screenNow != lastScreen)
      {
        if (lastMapIndex >= 0)
          RenderScale_NotifyMapChange();
        lastMapIndex = mapIndex;
        lastScreen = screenNow;
      }
    }

    /* ADAPTIVE RENDER SCALE, part 1: apply a pending size change HERE, before
     * anything is bound. SceneTargets_Resize/PostFX_Resize only rebuild
     * textures (no shader reload, no uniform re-read), so a step costs an
     * allocation rather than a compile. Sizes are chosen at the end of the
     * previous frame; see part 2 near EndDrawing. */
    {
      int rw = 0, rh = 0;
      if (RenderScale_TakeResize(&rw, &rh))
      {
        int oldW = SceneTargets_GetWidth(), oldH = SceneTargets_GetHeight();
        SceneTargets_Resize(rw, rh);
        int actualW = SceneTargets_GetWidth(), actualH = SceneTargets_GetHeight();
        // A failed transactional scene resize retains the old dimensions.
        if (actualW > 0 && actualH > 0 && (actualW != oldW || actualH != oldH))
        {
          PostFX_Resize(actualW, actualH);
          HiZ_Resize(actualW, actualH);
          ContactShadows_Resize(actualW, actualH);
          SSR_Resize(actualW, actualH);
          SSGI_Resize(actualW, actualH);
          DoF_Resize(actualW, actualH);
          MotionBlur_Resize(actualW, actualH);
          VolumetricClouds_Resize(actualW, actualH);
        }
      }
    }
    const double frameClockStart = GetTime();
    // The headless paths pin dt so a capture is reproducible. That pin only ever
    // covered THIS variable, while VFX/composition code re-read GetFrameTime()
    // on its own — free-running here, since headless also skips SetTargetFPS —
    // so every capture landed on a different animation phase. Publishing the raw
    // delta through TimeFX is what makes the pin actually reach them; see
    // TimeFX_RawDelta in core/time_fx.h.
    const bool headlessFixedStep = headlessMode;
    float rawDt = (headlessFixedStep || benchmarkReplay) ? (1.0f / 60.0f) : GetFrameTime();
    if (!headlessFixedStep) GfxQuality_UpdateAuto(GetFrameTime());
    GfxQuality resolvedQuality = GfxQuality_Get();
    if (GfxQuality_IsAuto()) {
        GfxSettings_SyncFromAutoQuality(resolvedQuality);
    }
    static uint32_t s_appliedGfxRev = 0u;
    uint32_t gfxRevNow = GfxSettings_GetRevision();
    if (gfxRevNow != s_appliedGfxRev) {
        s_appliedGfxRev = gfxRevNow;
        ApplyGfxSettingsToEngine(&postFXConfig);
    }
    ModularSystem_BeginFrame(++renderFrameSerial, rawDt);

    // Android EGL present diagnostic (WUXING_PRESENT_TEST=1): bypasses ALL game
    // rendering and draws only a solid color + shapes. RESOLVED 14/07/2026:
    // the "black + uncapped fps" this test exposed was raylib built with
    // -DCUSTOMIZE_BUILD=ON (EndDrawing neither swapped nor paced — see
    // Makefile.Android compile_raylib_android + ANDROID_NOTICES.md §D2).
    // Kept as a cheap present-path sanity toggle.
    if (getenv("WUXING_PRESENT_TEST")) {
        BeginDrawing();
        ClearBackground(RED);
        DrawCircle(GetScreenWidth()/2, GetScreenHeight()/2, 200, WHITE);
        DrawText("PRESENT OK", 60, 60, 60, GREEN);
        EndDrawing();
        continue;
    }

    // -------------------------------------------------------------------------
    // TIME CONTROL FOR DEBUGGING / SCREENSHOTTING
    // Resolved BEFORE TimeFX_SetStep so pause/slow-mo/hitstop/debugger freeze
    // govern TimeFX_Elapsed(), g_totalElapsed, and all simulation phases consistently.
    // -------------------------------------------------------------------------
    if (!renderVFXMode) {
        bool allowDevHotkeys = (currentScreen != SCREEN_GAME) || IsKeyDown(KEY_LEFT_CONTROL);
        if (allowDevHotkeys && IsKeyPressed(KEY_V)) g_gamePaused = !g_gamePaused;
        if (g_gamePaused && (IsKeyPressed(KEY_PERIOD) || IsKeyPressed(KEY_N))) g_stepNextFrame = true;
        if (IsKeyPressed(KEY_B) && !UI_Wardrobe_IsOpen() &&
            currentScreen != SCREEN_MAIN_MENU && currentScreen != SCREEN_LOBBY) {
            PlayerWardrobe *pw = Sandbox_GetPlayerWardrobe();
            ModularInstance *inst = Sandbox_GetPlayerModularInstance();
            if (pw && inst) UI_Wardrobe_Open(pw, inst);
        }
        if (allowDevHotkeys && IsKeyPressed(KEY_M)) g_slowMotion = !g_slowMotion;
        if ((allowDevHotkeys && IsKeyPressed(KEY_K)) || (VFXTest_ConsumeMapCycleRequest() && MapManager_GetCount() > 0)) {
            if (MapManager_GetCount() > 0) {
                int nextMap = (MapManager_GetActiveIndex() + 1) % MapManager_GetCount();
                MapManager_SetActiveIndex(nextMap);
                Vector3 center; float radius;
                MapManager_GetActiveBounds(&center, &radius);
                Entity_SetArenaBounds(center, radius);

                // Re-anchor the player to the active map's valid spawn / forest zone
                if (currentScreen == SCREEN_VFX_TESTER) {
                    player.position = MapManager_GetActiveSpawnPoint();
                    Entity_SetPosition(player.agentId, player.position);
                }
            }
        }
        if (allowDevHotkeys && IsKeyPressed(KEY_L)) {
            CycleGraphicsQuality();
        }
        if (IsKeyPressed(KEY_J)) {
            EnvShadow_SetEnabled(!EnvShadow_IsEnabled()); // Real Shading P6 — toggle real shadow map
        }
        // Same two toggles by TOUCH, for Android (no keyboard). Only while the labels are actually
        // drawn (they are hidden on SCREEN_GAME), so gameplay taps are never swallowed.
        // SCREEN_VFX_TESTER has its own dedicated top-bar GFX button and pointer hit-test.
        if (currentScreen != SCREEN_GAME &&
            currentScreen != SCREEN_VFX_TESTER &&
            IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            Vector2 tap = GetMousePosition();
            if (CheckCollisionPointRec(tap, DebugToggleRect(1, false))) {
                CycleGraphicsQuality();
            } else if (CheckCollisionPointRec(tap, DebugToggleRect(2, false))) {
                EnvShadow_SetEnabled(!EnvShadow_IsEnabled());
            }
        }
        if (allowDevHotkeys && IsKeyPressed(KEY_H) && EnvShadow_IsEnabled()) {
            EnvShadow_DebugDump(player.position); // P6 diag — numeric shadow-map readback (see notes)
        }
    }

    if (!renderVFXMode) SkillDebugger_CheckInput();

    float unscaledSimDt = rawDt;
    float dt = TimeFX_Apply(rawDt);
    if (g_gamePaused) {
        if (g_stepNextFrame) {
            unscaledSimDt = 1.0f / 60.0f;
            dt = 1.0f / 60.0f; // Force exactly 1 frame of time
            g_stepNextFrame = false;
        } else {
            unscaledSimDt = 0.0f;
            dt = 0.0f;
        }
    } else if (g_slowMotion) {
        dt *= 0.1f; // Slow motion 10% speed
    }
    if (g_isDebuggerCapturing) {
        unscaledSimDt = 0.0f;
        dt = 0.0f; // Freeze time during automated screenshot capture
    }
    TimeFX_SetStep(rawDt, unscaledSimDt, dt);
    g_totalElapsed += dt;

    // Combat event frame boundary: last frame's clash events stay peekable
    // through this frame's skill updates, then get cleared here.
    Combat_BeginFrame();

    Audio_Update(dt); // streams the music bed (SFX are fire-and-forget)

    // Global Dev / Test Drawer toggle ([F12] outside headless/capture runs)
    if (!cleanCapture && !renderVFXMode && !autoTestMode && !visualVerifyMode && !verifyDir &&
        currentScreen != SCREEN_TEST_HUB && IsKeyPressed(KEY_F12)) {
        UI_DevDrawer_Toggle();
    }

    // Smooth ink-black screen fade state machine (Title <-> CharCreate <-> Bãi Dâu <-> MOBA)
    if (menuFadePhase == 1) {
        menuFadeAlpha += unscaledSimDt * 3.8f;
        if (menuFadeAlpha >= 1.0f) {
            menuFadeAlpha = 1.0f;
            int tr = pendingTransition;
            pendingTransition = 0;
            menuFadePhase = 2;
            if (tr == 1) {
                UI_CharCreate_Open(charCreateAllowBack);
                currentScreen = SCREEN_CHAR_CREATE;
            } else if (tr == 2) {
                BaiDauEpisode_ResetSaveFile(baiDauSavePath);
                GameScreen_SetExploreLamKinh(true, baiDauSavePath);
                GameScreen_SetMode(GAME_MODE_EXPLORE);
                GameScreen_Init(&player);
                currentScreen = SCREEN_GAME;
            } else if (tr == 3) {
                PlayerProfile *pf = PlayerProfile_GetGlobal();
                if (!PlayerProfile_IsChapter1Completed()) {
                    GameScreen_SetExploreLamKinh(true, baiDauSavePath);
                } else {
                    int rId = (pf && pf->lastRealmId >= 0 && pf->lastRealmId < 5) ? pf->lastRealmId : 1;
                    GameScreen_SetExploreRealm(rId);
                }
                GameScreen_SetMode(GAME_MODE_EXPLORE);
                GameScreen_Init(&player);
                currentScreen = SCREEN_GAME;
            } else if (tr == 4) {
                GameScreen_SetMode(GAME_MODE_PVP_ESCORT_1V1);
                GameScreen_Init(&player);
                currentScreen = SCREEN_GAME;
            } else if (tr == 5) {
                GameScreen_SetMode(GAME_MODE_PVP_ESCORT_2V2);
                GameScreen_Init(&player);
                currentScreen = SCREEN_GAME;
            } else if (tr == 6) {
                titleBackdropReady = false;
                currentScreen = homeReturnScreen;
            }
        }
    } else if (menuFadePhase == 2) {
        menuFadeAlpha -= unscaledSimDt * 3.0f;
        if (menuFadeAlpha <= 0.0f) {
            menuFadeAlpha = 0.0f;
            menuFadePhase = 0;
        }
    }

    if (verifyUIDir) {
        static int s_uiIdx = 0;
        static int s_uiWarm = 0;
        if (s_uiIdx >= 8) break;
        if (s_uiWarm == 0) {
            UI_Hub_CloseModal();
            UI_Settings_Close();
            if (s_uiIdx == 4) {
                PlayerWardrobe *pw = Wardrobe_GetGlobalPlayer();
                ModularInstance *mi = Wardrobe_GetGlobalModularInstance();
                if (pw && mi) {
                    PlayerWardrobe_UnlockItem(pw, "male_body");
                    PlayerWardrobe_UnlockItem(pw, "ao_giao_linh");
                    PlayerWardrobe_UnlockItem(pw, "quan_wuxia");
                    PlayerWardrobe_UnlockItem(pw, "non_la_hiep_khach");
                    PlayerWardrobe_Equip(pw, "male_body");
                    PlayerWardrobe_Equip(pw, "ao_giao_linh");
                    PlayerWardrobe_Equip(pw, "quan_wuxia");
                    PlayerWardrobe_Equip(pw, "non_la_hiep_khach");
                    PlayerWardrobe_ApplyToInstance(pw, mi);
                    UI_Wardrobe_Open(pw, mi);
                    UI_Wardrobe_SetPreviewYaw(0.28f);
                }
            } else if (s_uiIdx == 2) {
                UI_Hub_OpenModal(0);
            } else if (s_uiIdx == 3) {
                UI_Hub_OpenModal(2);
            } else if (s_uiIdx == 7) {
                UI_Settings_OpenTab(0);
            }
        }
        BeginDrawing();
        ClearBackground((Color){ 12, 11, 9, 255 });
        WuxiaUI_DrawBackdropWash(0.95f);
        WuxiaUI_DrawAmbientMotes((float)g_totalElapsed, 24, WUXIA_GOLD_BRIGHT);
        int tmpP = 0;
        if (s_uiIdx == 0) {
            (void)UI_DevDrawer_UpdateDrawHome(&tmpP, menuJoinInput, (int)sizeof(menuJoinInput), NULL);
        } else if (s_uiIdx == 1) {
            (void)UI_Hub_UpdateDrawMain(&tmpP, menuJoinInput, (int)sizeof(menuJoinInput), NULL);
        } else if (s_uiIdx == 2 || s_uiIdx == 3) {
            UI_Hub_UpdateDrawModal();
        } else if (s_uiIdx == 4) {
            UI_Wardrobe_UpdateDraw(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance(), 1.0f / 60.0f);
        } else if (s_uiIdx == 5) {
            (void)UI_LobbyUpdateDraw("WUX88", true);
        } else if (s_uiIdx == 6) {
            WuxiaUI_BeginFrame(false);
            UI_DrawCompassMinimap((Vector3){ 0, 0, 0 }, 0.3f, (Vector3){ 18, 0, 22 }, true, true);
            bool uH = false, uM = false;
            UI_DrawPlayerVitals(player.agentId, 5, 3, &uH, &uM);
            UI_DrawOverlay(player.agentId);
            float sw = (float)GetScreenWidth();
            float bw = 460.0f;
            WuxiaUI_DrawTextTitleCentered("HẮC DIỆN TÔN GIẢ", (Rectangle){ sw * 0.5f - bw * 0.5f, 18.0f, bw, 24.0f }, 18.0f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawSleekBar((Rectangle){ sw * 0.5f - bw * 0.5f, 44.0f, bw, 9.5f }, 0.64f, 0.78f,
                                 (Color){ 136, 36, 34, 255 }, (Color){ 198, 76, 62, 255 }, true);
            WuxiaUI_DrawSpecularRule(sw * 0.5f - bw * 0.5f + 12.0f, 58.0f, bw - 24.0f, WUXIA_GOLD, true);
            Rectangle vr = { sw * 0.5f - 250.0f, 220.0f, 500.0f, 88.0f };
            WuxiaUI_DrawRibbon(vr, WUXIA_GOLD);
            WuxiaUI_DrawTextTitleCentered("CHIẾN THẮNG", (Rectangle){ vr.x, vr.y + 8.0f, vr.width, 48.0f }, 42.0f, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawTextCentered("Nhấn ENTER để tiếp tục", (Rectangle){ vr.x, vr.y + 56.0f, vr.width, 24.0f }, 14.5f, WUXIA_PARCHMENT);
        } else if (s_uiIdx == 7) {
            UI_Settings_UpdateDraw(false);
        }
        EndDrawing();
        if (++s_uiWarm >= 3) {
            static const char *kNames[8] = {
                "01_test_hub.png", "02_main_menu.png", "03_hub_modal_skills.png",
                "04_hub_modal_story.png", "05_wardrobe.png", "06_lobby.png",
                "07_combat_hud.png", "08_graphics_settings.png"
            };
            char outPath[1024];
            snprintf(outPath, sizeof(outPath), "%s/%s", verifyUIDir, kNames[s_uiIdx]);
            Image img = LoadImageFromScreen();
            if (!ExportImage(img, outPath)) captureExportFailed = true;
            UnloadImage(img);
            s_uiWarm = 0;
            s_uiIdx++;
        }
        continue;
    }

    if (currentScreen == SCREEN_TEST_HUB) {
        // Instant-boot 4-choice Test Launchpad (never preloads LAM_KINH 3D scene!)
        if (menuOnlinePending != 0) {
            int action = menuOnlinePending;
            menuOnlinePending = 0;
            if (action == 1) {
                if (Net_StartHostOnline(roomCode, (int)sizeof(roomCode))) {
                    GameScreen_SetOnlineCode(roomCode);
                    currentScreen = SCREEN_LOBBY;
                    continue;
                }
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "TAO PHONG THAT BAI — XEM LOG TERMINAL");
            } else {
                if (Net_JoinOnline(menuJoinInput)) {
                    roomCode[0] = '\0';
                    currentScreen = SCREEN_LOBBY;
                    continue;
                }
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "KHONG VAO DUOC PHONG %s", menuJoinInput);
            }
        }

        BeginDrawing();
        ClearBackground((Color){ 12, 11, 9, 255 });
        WuxiaUI_DrawBackdropWash(0.92f);
        WuxiaUI_DrawAmbientMotes((float)g_totalElapsed, 22, WUXIA_GOLD_BRIGHT);

        int testParam = 0;
        UIDevAction testAct = UI_DevDrawer_UpdateDrawHome(&testParam, menuJoinInput,
                                                          (int)sizeof(menuJoinInput), menuOnlineMsg);
        if (menuOnlinePending != 0) {
            int sw = GetScreenWidth(), sh = GetScreenHeight();
            const char *t = (menuOnlinePending == 1) ? "DANG TAO PHONG QUA EPIC..."
                                                     : "DANG TIM PHONG QUA EPIC...";
            int tw2 = MeasureText(t, 26);
            DrawRectangle(sw/2 - tw2/2 - 20, sh/2 - 30, tw2 + 40, 44, (Color){ 15, 15, 25, 230 });
            DrawText(t, sw/2 - tw2/2, sh/2 - 20, 26, (Color){ 240, 220, 120, 255 });
        }
        EndDrawing();

        if (testAct == UI_DEV_ACT_EXPLORE_LOCATION) {
            if (testParam == UI_HUB_LOCATION_LAM_KINH)
                GameScreen_SetExploreLamKinh(true, baiDauSavePath);
            else if (testParam == UI_HUB_LOCATION_LAM_KINH_CITADEL)
                GameScreen_SetExploreLamKinhCitadel(true);
            else if (testParam == UI_HUB_LOCATION_NUI_MAT_RONG)
                GameScreen_SetExploreNuiMatRong(true);
            else if (testParam == UI_HUB_LOCATION_CO_LOA)
                GameScreen_SetExploreCoLoa(true);
            else if (testParam == UI_HUB_LOCATION_DO_BAN)
                GameScreen_SetExploreDoBan(true);
            else if (testParam == UI_HUB_LOCATION_GIA_DINH)
                GameScreen_SetExploreGiaDinh(true);
            else if (testParam == UI_HUB_LOCATION_HO_CITADEL)
                GameScreen_SetExploreHoCitadel(true);
            else
                GameScreen_SetExploreRealm(testParam);
            homeReturnScreen = SCREEN_TEST_HUB;
            GameScreen_SetMode(GAME_MODE_EXPLORE);
            GameScreen_Init(&player);
            currentScreen = SCREEN_GAME;
        } else if (testAct == UI_DEV_ACT_JUMP_EPISODE) {
            homeReturnScreen = SCREEN_TEST_HUB;
            GameScreen_SetExploreLamKinh(true, baiDauSavePath);
            GameScreen_SetMode(GAME_MODE_EXPLORE);
            GameScreen_Init(&player);
            if (testParam >= 1 && testParam <= 14) {
                BaiDauEpisode_DevJumpToEpisode(testParam);
                BaiDauEpisodeView dv = BaiDauEpisode_GetView();
                player.position = dv.player;
                Entity_SetPosition(player.agentId, player.position);
            }
            currentScreen = SCREEN_GAME;
        } else if (testAct == UI_DEV_ACT_MOBA_1V1) {
            homeReturnScreen = SCREEN_TEST_HUB;
            GameScreen_SetMode(GAME_MODE_PVP_ESCORT_1V1);
            GameScreen_Init(&player);
            currentScreen = SCREEN_GAME;
        } else if (testAct == UI_DEV_ACT_MOBA_2V2) {
            homeReturnScreen = SCREEN_TEST_HUB;
            GameScreen_SetMode(GAME_MODE_PVP_ESCORT_2V2);
            GameScreen_Init(&player);
            currentScreen = SCREEN_GAME;
        } else if (testAct == UI_DEV_ACT_BOSS_CLASSIC) {
            homeReturnScreen = SCREEN_TEST_HUB;
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                    MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            GameScreen_SetMode(GAME_MODE_BOSS);
            GameScreen_Init(&player);
            currentScreen = SCREEN_GAME;
        } else if (testAct == UI_DEV_ACT_HOST_ONLINE) {
            if (!Net_OnlineAvailable())
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "BUILD CHUA BAT EOS — cmake -DWUXING_EOS=ON");
            else if (Net_GetMode() == NET_MODE_OFF) {
                menuOnlineMsg[0] = '\0';
                menuOnlinePending = 1;
            }
        } else if (testAct == UI_DEV_ACT_JOIN_ONLINE) {
            if (!Net_OnlineAvailable())
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "BUILD CHUA BAT EOS — cmake -DWUXING_EOS=ON");
            else if (Net_GetMode() == NET_MODE_OFF) {
                menuOnlineMsg[0] = '\0';
                menuOnlinePending = 2;
            }
        } else if (testAct == UI_DEV_ACT_SANDBOX) {
            homeReturnScreen = SCREEN_TEST_HUB;
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                    MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            currentScreen = SCREEN_SKILL_SANDBOX;
            if (Entity_GetAgent(player.agentId) == NULL) {
                player.agentId = Entity_SpawnAgent(player.position, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
            }
            Entity_RestoreMana(player.agentId, 1000.0f);
        } else if (testAct == UI_DEV_ACT_VFX_TESTER) {
            homeReturnScreen = SCREEN_TEST_HUB;
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                    MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            currentScreen = SCREEN_VFX_TESTER;
        } else if (testAct == UI_DEV_ACT_OPEN_CHAR_CREATE) {
            homeReturnScreen = SCREEN_TEST_HUB;
            charCreateAllowBack = true;
            UI_CharCreate_Open(true);
            currentScreen = SCREEN_CHAR_CREATE;
        } else if (testAct == UI_DEV_ACT_OPEN_REAL_TITLE) {
            homeReturnScreen = SCREEN_MAIN_MENU;
            titleBackdropReady = false;
            UI_DevDrawer_SetDevHudEnabled(false);
            currentScreen = SCREEN_MAIN_MENU;
        } else if (testAct == UI_DEV_ACT_EXIT) {
            break;
        }
        continue;
    }

    if (currentScreen == SCREEN_MAIN_MENU) {
        Audio_PlayMusic(MUS_MENU_WUXIA);
        // Execute the online action queued LAST frame — its "DANG KET NOI"
        // overlay is already on screen, because EOS setup (login + lobby)
        // blocks the thread for a few seconds.
        if (menuOnlinePending != 0) {
            int action = menuOnlinePending;
            menuOnlinePending = 0;
            if (action == 1) { // TAO PHONG
                if (Net_StartHostOnline(roomCode, (int)sizeof(roomCode))) {
                    GameScreen_SetOnlineCode(roomCode);
                    currentScreen = SCREEN_LOBBY;
                    continue;
                }
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "TAO PHONG THAT BAI — XEM LOG TERMINAL");
            } else {           // NHAP MA -> join
                if (Net_JoinOnline(menuJoinInput)) {
                    roomCode[0] = '\0'; // khách không cần hiện mã
                    currentScreen = SCREEN_LOBBY;
                    continue;
                }
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "KHONG VAO DUOC PHONG %s", menuJoinInput);
            }
        }

        // Live 3D Bãi Dâu dawn backdrop (only when interactive, not covered by Wardrobe modal)
        if (!titleBackdropReady) {
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                const char *mn = MapManager_GetName(mi);
                if (mn && strcmp(mn, "LAM_KINH") == 0) {
                    if (MapManager_GetActiveIndex() != mi) MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            BaiDau_SetStoryLighting(0); // Golden dawn mist over Chu River & Bà Chín's cake stall
            titleBackdropReady = true;
        }
        const char *curMapName = MapManager_GetName(MapManager_GetActiveIndex());
        const bool hasLamKinhBackdrop = (curMapName && strcmp(curMapName, "LAM_KINH") == 0 && !UI_Wardrobe_IsOpen());
        Camera3D titleCam = {0};
        if (hasLamKinhBackdrop) {
            UpdateLamKinhMap(dt);
            Vector3 focal = BaiDau_GetAnchor(BAI_DAU_CAKE);
            float t = (float)g_totalElapsed;
            float orbit = 0.38f + sinf(t * 0.085f) * 0.42f;
            float dist = 20.5f + sinf(t * 0.14f) * 2.2f;
            titleCam.target = (Vector3){ focal.x + 1.5f, focal.y + 1.8f, focal.z - 2.0f };
            titleCam.position = (Vector3){
                focal.x + sinf(orbit) * dist,
                focal.y + 6.4f + sinf(t * 0.19f) * 0.5f,
                focal.z + cosf(orbit) * dist
            };
            titleCam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
            titleCam.fovy = 42.0f;
            titleCam.projection = CAMERA_PERSPECTIVE;
            LamKinh_PrepareFrame(titleCam);
        }

        BeginDrawing();
        if (hasLamKinhBackdrop) {
            ClearBackground(BaiDau_GetSkyColor());
            BeginMode3D(titleCam);
            DrawLamKinhMap();
            DrawTransparentLamKinhMap();
            EndMode3D();
            WuxiaUI_DrawAmbientMotes((float)g_totalElapsed, 32, WUXIA_GOLD_BRIGHT);
        } else {
            ClearBackground((Color){ 12, 11, 9, 255 });
            WuxiaUI_DrawBackdropWash(0.92f);
            WuxiaUI_DrawAmbientMotes((float)g_totalElapsed, 28, WUXIA_GOLD_BRIGHT);
        }

        int hubParam = 0;
        UIHubAction hubAct = UI_HUB_ACT_NONE;
        int devParam = 0;
        UIDevAction devAct = UI_DEV_ACT_NONE;
        if (UI_DevDrawer_IsOpen()) {
            devAct = UI_DevDrawer_UpdateDraw(&devParam);
        } else {
            hubAct = UI_Hub_UpdateDrawMain(&hubParam, menuJoinInput, (int)sizeof(menuJoinInput), menuOnlineMsg);
        }

        if (menuOnlinePending != 0) {
            int sw = GetScreenWidth(), sh = GetScreenHeight();
            const char *t = (menuOnlinePending == 1) ? "DANG TAO PHONG QUA EPIC..."
                                                     : "DANG TIM PHONG QUA EPIC...";
            int tw2 = MeasureText(t, 26);
            DrawRectangle(sw/2 - tw2/2 - 20, sh/2 - 30, tw2 + 40, 44, (Color){ 15, 15, 25, 230 });
            DrawText(t, sw/2 - tw2/2, sh/2 - 20, 26, (Color){ 240, 220, 120, 255 });
        }
        if (menuFadeAlpha > 0.005f) {
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                          ColorAlpha((Color){ 6, 8, 12, 255 }, menuFadeAlpha));
        }
        EndDrawing();

        if (devAct == UI_DEV_ACT_EXPLORE_LOCATION) {
            hubAct = UI_HUB_ACT_EXPLORE_REALM;
            hubParam = devParam;
        } else if (devAct == UI_DEV_ACT_JUMP_EPISODE) {
            devJumpEpPending = devParam;
            GameScreen_SetExploreLamKinh(true, baiDauSavePath);
            GameScreen_SetMode(GAME_MODE_EXPLORE);
            GameScreen_Init(&player);
            if (devJumpEpPending >= 1 && devJumpEpPending <= 14) {
                BaiDauEpisode_DevJumpToEpisode(devJumpEpPending);
                BaiDauEpisodeView dv = BaiDauEpisode_GetView();
                player.position = dv.player;
                Entity_SetPosition(player.agentId, player.position);
                devJumpEpPending = 0;
            }
            currentScreen = SCREEN_GAME;
        } else if (devAct == UI_DEV_ACT_MOBA_1V1) {
            hubAct = UI_HUB_ACT_PVP_1V1;
        } else if (devAct == UI_DEV_ACT_MOBA_2V2) {
            hubAct = UI_HUB_ACT_PVP_2V2;
        } else if (devAct == UI_DEV_ACT_BOSS_CLASSIC) {
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                    MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            GameScreen_SetMode(GAME_MODE_BOSS);
            GameScreen_Init(&player);
            currentScreen = SCREEN_GAME;
        } else if (devAct == UI_DEV_ACT_HOST_ONLINE) {
            hubAct = UI_HUB_ACT_HOST_ONLINE;
        } else if (devAct == UI_DEV_ACT_SANDBOX) {
            hubAct = UI_HUB_ACT_SANDBOX;
        } else if (devAct == UI_DEV_ACT_VFX_TESTER) {
            hubAct = UI_HUB_ACT_VFX_TESTER;
        } else if (devAct == UI_DEV_ACT_OPEN_CHAR_CREATE) {
            charCreateAllowBack = true;
            pendingTransition = 1;
            menuFadePhase = 1;
        } else if (devAct == UI_DEV_ACT_RETURN_TEST_HUB) {
            homeReturnScreen = SCREEN_TEST_HUB;
            titleBackdropReady = false;
            currentScreen = SCREEN_TEST_HUB;
            continue;
        }

        if (hubAct == UI_HUB_ACT_OPEN_DEV) {
            UI_DevDrawer_Open();
        } else if (hubAct == UI_HUB_ACT_NEW_GAME) {
            charCreateAllowBack = true;
            pendingTransition = 1;
            menuFadePhase = 1;
        } else if (hubAct == UI_HUB_ACT_CONTINUE_STORY) {
            pendingTransition = 3;
            menuFadePhase = 1;
        } else if (hubAct == UI_HUB_ACT_EXPLORE_REALM) {
            if (hubParam == UI_HUB_LOCATION_LAM_KINH) {
                GameScreen_SetExploreLamKinh(true, baiDauSavePath);
            } else if (hubParam == UI_HUB_LOCATION_LAM_KINH_CITADEL) {
                GameScreen_SetExploreLamKinhCitadel(true);
            } else if (hubParam == UI_HUB_LOCATION_NUI_MAT_RONG) {
                GameScreen_SetExploreNuiMatRong(true);
            } else if (hubParam == UI_HUB_LOCATION_CO_LOA) {
                GameScreen_SetExploreCoLoa(true);
            } else if (hubParam == UI_HUB_LOCATION_DO_BAN) {
                GameScreen_SetExploreDoBan(true);
            } else if (hubParam == UI_HUB_LOCATION_GIA_DINH) {
                GameScreen_SetExploreGiaDinh(true);
            } else if (hubParam == UI_HUB_LOCATION_HO_CITADEL) {
                GameScreen_SetExploreHoCitadel(true);
            } else {
                if (Net_OnlineAvailable() && Net_GetMode() == NET_MODE_OFF) {
                    if (Net_JoinOrHostExploreRealm(hubParam, roomCode, (int)sizeof(roomCode)))
                        GameScreen_SetOnlineCode(roomCode);
                }
                GameScreen_SetExploreRealm(hubParam);
            }
            GameScreen_SetMode(GAME_MODE_EXPLORE);
            GameScreen_Init(&player);
            currentScreen = SCREEN_GAME;
        } else if (hubAct == UI_HUB_ACT_PVP_1V1) {
            pendingTransition = 4;
            menuFadePhase = 1;
        } else if (hubAct == UI_HUB_ACT_PVP_2V2) {
            pendingTransition = 5;
            menuFadePhase = 1;
        } else if (hubAct == UI_HUB_ACT_HOST_ONLINE) {
            if (!Net_OnlineAvailable())
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "BUILD CHUA BAT EOS — cmake -DWUXING_EOS=ON");
            else if (Net_GetMode() == NET_MODE_OFF) {
                menuOnlineMsg[0] = '\0';
                menuOnlinePending = 1;
            }
        } else if (hubAct == UI_HUB_ACT_JOIN_ONLINE) {
            if (!Net_OnlineAvailable())
                snprintf(menuOnlineMsg, sizeof(menuOnlineMsg), "BUILD CHUA BAT EOS — cmake -DWUXING_EOS=ON");
            else if (Net_GetMode() == NET_MODE_OFF) {
                menuOnlineMsg[0] = '\0';
                menuOnlinePending = 2;
            }
        } else if (hubAct == UI_HUB_ACT_SANDBOX) {
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                    MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            currentScreen = SCREEN_SKILL_SANDBOX;
            if (Entity_GetAgent(player.agentId) == NULL) {
                player.agentId = Entity_SpawnAgent(player.position, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
            }
            Entity_RestoreMana(player.agentId, 1000.0f);
        } else if (hubAct == UI_HUB_ACT_VFX_TESTER) {
            for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                    MapManager_SetActiveIndex(mi);
                    break;
                }
            }
            currentScreen = SCREEN_VFX_TESTER;
        } else if (hubAct == UI_HUB_ACT_EXIT) {
            break;
        }
        continue;
    }

    if (currentScreen == SCREEN_CHAR_CREATE) {
        if (verifyHairDir) {
            static const struct {
                const char *file; bool female; const char *hair; int color; bool closeUp; float yaw;
            } kHairShots[] = {
                { "01_m_ngan_tu_nhien_ear.png",   false, "toc_mh_ngan_tu_nhien",  0, true,  1.45f },
                { "02_m_ngan_thu_sinh_ear.png",   false, "toc_mh_ngan_thu_sinh",  0, true,  1.45f },
                { "03_m_duoi_ngua_ear.png",       false, "toc_mh_duoi_ngua",      0, true,  1.50f },
                { "04_m_bui_ear.png",             false, "toc_mh_bui_co_trang",   0, true,  1.45f },
                { "05_f_ngan_tu_nhien_ear.png",   true,  "toc_mh_ngan_tu_nhien",  0, true,  1.45f },
                { "06_f_duoi_ngua_ear.png",       true,  "toc_mh_duoi_ngua",      0, true,  1.45f },
                { "07_f_dai_suon_vai_ear.png",    true,  "toc_mh_dai_suon_vai",   0, true,  1.50f },
                { "08_f_dai_suon_vai_back.png",   true,  "toc_mh_dai_suon_vai",   0, true,  2.95f },
            };
            static int s_vhIdx = 0;
            static int s_vhWarm = 0;
            if (s_vhIdx >= (int)(sizeof(kHairShots) / sizeof(kHairShots[0]))) break;
            if (s_vhWarm == 0) {
                UI_CharCreate_DebugSetView(kHairShots[s_vhIdx].female, kHairShots[s_vhIdx].hair,
                                           kHairShots[s_vhIdx].color, kHairShots[s_vhIdx].closeUp,
                                           kHairShots[s_vhIdx].yaw, 0);
            }
            BeginDrawing();
            (void)UI_CharCreate_UpdateDraw(1.0f / 60.0f);
            EndDrawing();
            if (++s_vhWarm >= 3) {
                char outPath[1024];
                snprintf(outPath, sizeof(outPath), "%s/%s", verifyHairDir, kHairShots[s_vhIdx].file);
                Image img = LoadImageFromScreen();
                if (!ExportImage(img, outPath)) captureExportFailed = true;
                UnloadImage(img);
                s_vhWarm = 0;
                s_vhIdx++;
            }
            continue;
        }
        if (verifyGroomDir) {
            static const struct {
                const char *file; bool female; const char *hair;
                const char *brow; const char *beard; int color; float yaw;
            } kGroomShots[] = {
                { "01_brow_kiem_mi_m.png",         false, "toc_mh_ngan_tu_nhien", "long_may_kiem_mi",    "",               0, 0.14f },
                { "02_brow_tuong_quan_m.png",      false, "toc_mh_bui_co_trang",  "long_may_tuong_quan", "",               0, 0.14f },
                { "03_brow_thu_sinh_m.png",        false, "toc_mh_ngan_thu_sinh", "long_may_thu_sinh",   "",               0, 0.14f },
                { "04_brow_dao_nhan_silver_m.png", false, "toc_mh_bui_co_trang",  "long_may_dao_nhan",   "rau_tien_ong",   5, 0.16f },
                { "05_brow_lieu_diep_f.png",       true,  "toc_mh_dai_suon_vai",  "long_may_lieu_diep",  "",               0, 0.14f },
                { "06_brow_phuong_vi_f.png",       true,  "toc_mh_duoi_ngua",     "long_may_phuong_vi",  "",               1, 0.14f },
                { "07_beard_lang_tu_m.png",        false, "toc_mh_ngan_tu_nhien", "long_may_kiem_mi",    "rau_lang_tu",    0, 0.24f },
                { "08_beard_kiem_khach_m.png",     false, "toc_mh_duoi_ngua",     "long_may_kiem_mi",    "rau_kiem_khach",    0, -0.58f },
                { "09_beard_tam_chom_m.png",       false, "toc_mh_bui_co_trang",  "long_may_thu_sinh",   "rau_tam_chom",      0, 0.22f },
                { "10_beard_quai_non_front.png",   false, "toc_mh_ngan_tu_nhien", "long_may_tuong_quan", "rau_quai_non",      0, -0.64f },
                { "11_beard_quai_non_side.png",    false, "toc_mh_ngan_tu_nhien", "long_may_tuong_quan", "rau_quai_non",      1, 0.72f },
                { "12_beard_quai_non_ngan_f.png",  false, "toc_mh_duoi_ngua",     "long_may_kiem_mi",    "rau_quai_non_ngan", 0, -0.66f },
                { "13_beard_quai_non_ngan_s.png",  false, "toc_mh_ngan_tu_nhien", "long_may_kiem_mi",    "rau_quai_non_ngan", 1, 0.24f },
                { "14_beard_son_duong_m.png",      false, "toc_mh_ngan_thu_sinh", "long_may_thu_sinh",   "rau_son_duong",     0, 0.20f },
                { "15_beard_tien_ong_side.png",    false, "toc_mh_bui_co_trang",  "long_may_dao_nhan",   "rau_tien_ong",      5, 0.78f },
                { "16_beard_tien_ong_ink.png",     false, "toc_mh_bui_co_trang",  "long_may_dao_nhan",   "rau_tien_ong",      0, 0.18f },
            };
            static int s_vgIdx = 0;
            static int s_vgWarm = 0;
            if (s_vgIdx >= (int)(sizeof(kGroomShots) / sizeof(kGroomShots[0]))) break;
            if (s_vgWarm == 0) {
                UI_CharCreate_DebugSetView(kGroomShots[s_vgIdx].female, kGroomShots[s_vgIdx].hair,
                                           kGroomShots[s_vgIdx].color, true, kGroomShots[s_vgIdx].yaw, 0);
                UI_CharCreate_DebugSetGroom(kGroomShots[s_vgIdx].brow, kGroomShots[s_vgIdx].beard);
            }
            BeginDrawing();
            (void)UI_CharCreate_UpdateDraw(1.0f / 60.0f);
            EndDrawing();
            if (++s_vgWarm >= 3) {
                char outPath[1024];
                snprintf(outPath, sizeof(outPath), "%s/%s", verifyGroomDir, kGroomShots[s_vgIdx].file);
                Image img = LoadImageFromScreen();
                if (!ExportImage(img, outPath)) captureExportFailed = true;
                UnloadImage(img);
                s_vgWarm = 0;
                s_vgIdx++;
            }
            continue;
        }
        Audio_PlayMusic(MUS_MENU_WUXIA);
        BeginDrawing();
        UICharCreateAction ccAct = UI_CharCreate_UpdateDraw(unscaledSimDt);
        if (menuFadeAlpha > 0.005f) {
            DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                          ColorAlpha((Color){ 6, 8, 12, 255 }, menuFadeAlpha));
        }
        EndDrawing();

        if (ccAct == UI_CHAR_CREATE_BACK) {
            UI_CharCreate_Close();
            pendingTransition = 6;
            menuFadePhase = 1;
        } else if (ccAct == UI_CHAR_CREATE_CONFIRM) {
            UI_CharCreate_Close();
            pendingTransition = 2; // Fresh Bãi Dâu Episode 1 (BEAT_CAKE)!
            menuFadePhase = 1;
        }
        continue;
    }

    if (currentScreen == SCREEN_LOBBY) {
        // Room screen (Đợt A2). Net_Tick must keep pumping here — peers
        // join/leave and the roster updates while everyone waits.
        Net_Tick(dt);

        // Dev: WUXING_LOBBY_AUTOSTART=<sec> — headless/scripted runs can't
        // click BAT DAU; the host fires it automatically after N seconds.
        static float s_lobbyElapsed = 0.0f;
        s_lobbyElapsed += dt;
        const char *autoStart = getenv("WUXING_LOBBY_AUTOSTART");
        if (autoStart != NULL && Net_GetMode() == NET_MODE_HOST &&
            s_lobbyElapsed >= (float)atoi(autoStart)) {
            // WUXING_LOBBY_BOTS=n — headless runs can't click the bot
            // slots either; drop n bots on side 1 right before starting.
            const char *botEnv = getenv("WUXING_LOBBY_BOTS");
            for (int b = 0; botEnv != NULL && b < atoi(botEnv); b++)
                Net_HostAddBot(1);
            Net_HostStartMatch();
            s_lobbyElapsed = -1e9f; // fire once
        }

        if (Net_ConsumeMatchStart()) {
            // Net rooms play Song Linh Ho Phap Escort (1v1 or 2v2); keep env overrides for dev/tests.
            GameMode netMode = (Net_GetPeerCount() <= 1) ? GAME_MODE_PVP_ESCORT_1V1 : GAME_MODE_PVP_ESCORT_2V2;
            if (getenv("WUXING_NET_BOSS") != NULL) netMode = GAME_MODE_BOSS;
            else if (getenv("WUXING_TEAM_TEST") != NULL) netMode = GAME_MODE_TEAM_BATTLE;
            GameScreen_SetMode(netMode);
            GameScreen_Init(&player); // fresh match state for everyone
            currentScreen = SCREEN_GAME;
            continue;
        }

        BeginDrawing();
        ClearBackground((Color){ 12, 12, 20, 255 });
        UILobbyAction act = UI_LobbyUpdateDraw(roomCode,
                                               Net_GetMode() == NET_MODE_HOST);
        EndDrawing();

        if (act == UI_LOBBY_START) {
            Net_HostStartMatch(); // ConsumeMatchStart picks it up next frame
        } else if (act == UI_LOBBY_LEAVE ||
                   (Net_GetMode() == NET_MODE_OFF)) { // host vanished / stopped
            Net_Stop();
            GameScreen_SetOnlineCode(NULL);
            roomCode[0] = '\0';
            if (homeReturnScreen == SCREEN_MAIN_MENU) titleBackdropReady = false;
            currentScreen = homeReturnScreen;
        }
        continue;
    }

    Vector3 mouseTarget3D = {0};

    // Edge-triggered: true only on the frame the VFX Tester screen is entered
    // (fresh launch or coming back from another screen), so the reset below
    // fires every time, not just once per process lifetime.
    static GameScreen s_prevScreenForVFXReset = SCREEN_MAIN_MENU;
    bool enteredVFXTester = (currentScreen == SCREEN_VFX_TESTER &&
                             s_prevScreenForVFXReset != SCREEN_VFX_TESTER);
    s_prevScreenForVFXReset = currentScreen;

    // VFX Tester "hoàn toàn tối" mode: N toggles ambient/sun to black and skips
    // MapManager_DrawActive() (ground + skybox), isolating whatever a fixture
    // emits on its own — the other setting is the normal lit scene, unchanged.
    static bool s_vfxDarkMode = false;
    static bool s_vfxLightingSaved = false;
    static Color s_vfxSavedAmbient, s_vfxSavedSun;

    if (currentScreen == SCREEN_SKILL_SANDBOX) {
        if (!autoTestMode) {
            if (Entity_GetAgent(player.agentId) == NULL) {
                player.agentId = Entity_SpawnAgent(player.position, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
            }
            Entity_RestoreMana(player.agentId, 1000.0f);
        }
        if (!UI_Wardrobe_IsOpen()) UpdateUIPanel(GetMousePosition(), &uiState); // wardrobe modal must not leak clicks to panel below
        if (uiState.requestedBackToMenu) {
            if (homeReturnScreen == SCREEN_MAIN_MENU) titleBackdropReady = false;
            currentScreen = homeReturnScreen;
        }

        UpdateSandbox(&player, &enemy, dt, &uiState, &mouseTarget3D);
        CameraFX_Update(&camera, unscaledSimDt);
    } else if (currentScreen == SCREEN_VFX_TESTER) {
        if (benchmarkSeconds > 0.0 && renderVFXMode && renderVFXIndex >= 0 &&
            !captureGuide && !captureNeutralSmoke && renderVFXFrame > 0 && renderVFXFrame % 240 == 0) {
            VFXTest_SetRenderTarget(renderVFXIndex, player.position);
            TraceLog(LOG_INFO, "BENCHMARK_FIXTURE_RECAST: frame=%d", renderVFXFrame);
        }
        static float vfxCameraAngle = SANDBOX_CAMERA_DEFAULT_YAW;
        static float vfxCamDist = SANDBOX_CAMERA_DEFAULT_DISTANCE / SANDBOX_CAMERA_DEFAULT_ZOOM; // Zoom 1.8x default (10.0f)
        static float vfxCamPitch = SANDBOX_CAMERA_PITCH_DEGREES;

        static float s_vfxPlayerVelY = 0.0f;
        static bool s_vfxPlayerJumping = false;
        static float s_wadingStepTimer = 0.0f;

        // Most convenient default for testing: pivot at the arena centre (root
        // CLAUDE.md), not wherever the player last stood — fixtures spawn at
        // this pivot (vfx_test.c: s_prefabStartPos = playerPos), so this is
        // also where every new fixture appears. Re-fires on R so the view can
        // be recovered after WASD/QE/scroll drift without leaving the screen.
        if (!renderVFXMode && (enteredVFXTester || IsKeyPressed(KEY_R))) {
            player.position = MapManager_GetActiveSpawnPoint();
            s_vfxPlayerVelY = 0.0f;
            s_vfxPlayerJumping = false;
            vfxCameraAngle = SANDBOX_CAMERA_DEFAULT_YAW;
            float prefDist = VFXTest_GetPreferredCameraDistance();
            vfxCamDist = (prefDist > 0.0f) ? prefDist : (SANDBOX_CAMERA_DEFAULT_DISTANCE / SANDBOX_CAMERA_DEFAULT_ZOOM);
            float prefPitch = VFXTest_GetPreferredCameraPitch();
            vfxCamPitch = (prefPitch > 0.0f) ? prefPitch : SANDBOX_CAMERA_PITCH_DEGREES;
        }

        if (!renderVFXMode && IsKeyPressed(KEY_N)) {
            s_vfxDarkMode = !s_vfxDarkMode;
            if (s_vfxDarkMode) {
                if (!s_vfxLightingSaved) {
                    s_vfxSavedAmbient = Environment_GetAmbientColor();
                    s_vfxSavedSun = Environment_GetSunColor();
                    s_vfxLightingSaved = true;
                }
                Environment_SetAmbientColor(BLACK);
                Environment_SetSunColor(BLACK);
            } else if (s_vfxLightingSaved) {
                Environment_SetAmbientColor(s_vfxSavedAmbient);
                Environment_SetSunColor(s_vfxSavedSun);
            }
        }

        if (!renderVFXMode && IsKeyPressed(KEY_F)) {
            Fog_CycleRenderMode();
        }

        float groundY = MapManager_GetGroundHeightAt(player.position.x, player.position.z);
        MapManager_ResolveCollision(&player.position, 0.35f, 0.45f, &groundY);
        float waterSurfaceY = 0.0f;
        float waterDepth = 0.0f;
        bool inWater = MapManager_GetWaterInfoAt(player.position.x, player.position.z, &waterSurfaceY, &waterDepth);

        // Nút khoảng trắng (Spacebar) để nhảy trong màn hình VFX Tester
        if (!renderVFXMode && IsKeyPressed(KEY_SPACE) && !s_vfxPlayerJumping && player.position.y <= groundY + 0.05f) {
            s_vfxPlayerVelY = 5.8f;
            s_vfxPlayerJumping = true;
            CharacterModel_Trigger(&player.anim, CHAR_ANIM_JUMP);
            if (inWater && player.position.y < waterSurfaceY + 0.15f) {
                MapManager_AddWaterRipple(player.position, 3.2f, 0.85f);
            }
        }

        static UITouchCombatInput s_vfxTouchInput = {0};
        UITouchSkillSlot vfxTouchSlots[7];
        BuildVfxTouchSlots(vfxTouchSlots);

        float inputX = 0.0f;
        float inputZ = 0.0f;
        if (!renderVFXMode && !UI_Wardrobe_IsOpen()) {
            UI_PollTouchCombat(vfxTouchSlots, &s_vfxTouchInput);
            inputX += s_vfxTouchInput.joyX;
            inputZ += s_vfxTouchInput.joyZ;

            if (s_vfxTouchInput.khinhCongPressed && !s_vfxPlayerJumping && player.position.y <= groundY + 0.05f) {
                s_vfxPlayerVelY = 5.8f;
                s_vfxPlayerJumping = true;
                Vector3 fwd = { sinf(s_vfxPlayerYaw), 0.0f, cosf(s_vfxPlayerYaw) };
                player.position.x += fwd.x * 0.85f;
                player.position.z += fwd.z * 0.85f;
                CharacterModel_Trigger(&player.anim, CHAR_ANIM_JUMP);
                if (inWater && player.position.y < waterSurfaceY + 0.15f) {
                    MapManager_AddWaterRipple(player.position, 3.2f, 0.85f);
                }
            }
            if (s_vfxTouchInput.attackPressed) {
                bool hasSword = PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD;
                if (hasSword) {
                    static int s_vfxTouchSwordBeat = 0;
                    int b = (s_vfxTouchSwordBeat++) & 3;
                    CharacterAnimSlot sSlot = (b == 2) ? CHAR_ANIM_SWORD_THRUST : CHAR_ANIM_SWORD_SLASH;
                    CharacterModel_TriggerVariantTimed(&player.anim, sSlot, b, 0.45f);
                } else {
                    int r = GetRandomValue(0, 2);
                    CharacterAnimSlot slot = (r == 0) ? CHAR_ANIM_PUNCH : (r == 1) ? CHAR_ANIM_KICK : CHAR_ANIM_PALM;
                    CharacterModel_TriggerAttackTimed(&player.anim, slot, 0.45f);
                }
                Vector3 fwd = { sinf(s_vfxPlayerYaw), 0.0f, cosf(s_vfxPlayerYaw) };
                Vector3 hitPos = Vector3Add(player.position, Vector3Scale(fwd, 0.8f));
                hitPos.y += 0.85f;
                Wind_SpawnRadialBlast(hitPos, 1.5f, 4.2f, 0.28f);
                Wind_SpawnGust(hitPos, fwd, 1.4f, 3.4f, 0.22f);
            }
            for (int k = 0; k < 5; k++) {
                if (s_vfxTouchInput.skillPressed[k] && vfxTouchSlots[k].skillIndex >= 0) {
                    Vector3 fwd = { sinf(s_vfxPlayerYaw), 0.0f, cosf(s_vfxPlayerYaw) };
                    Vector3 aim = Vector3Add(player.position, Vector3Scale(fwd, 5.0f));
                    aim.y = MapManager_GetGroundHeightAt(aim.x, aim.z);
                    SkillParams sp = { .level = 1, .quantity = 1, .sizeScale = 1.0f };
                    if (CastSkill(vfxTouchSlots[k].skillIndex, player.agentId, player.position, aim, sp)) {
                        bool hasSword = PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD;
                        CharacterModel_TriggerAttackTimed(&player.anim,
                                                          hasSword ? CHAR_ANIM_SWORD_CAST : CHAR_ANIM_CAST,
                                                          Skill_GetCastAnimSeconds(vfxTouchSlots[k].skillIndex));
                    }
                }
            }
        }
        if (!renderVFXMode && (IsKeyDown(KEY_W) || IsKeyDown(KEY_UP))) inputZ -= 1.0f;
        if (!renderVFXMode && (IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN))) inputZ += 1.0f;
        if (!renderVFXMode && (IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT))) inputX -= 1.0f;
        if (!renderVFXMode && (IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT))) inputX += 1.0f;

        bool moved = (inputX != 0.0f || inputZ != 0.0f);
        Vector3 moveDir = {0};
        float moveSpeed = 5.5f;
        if (moved) {
            Vector3 camForward = Vector3Subtract(camera.target, camera.position);
            camForward.y = 0.0f;
            camForward = Vector3Normalize(camForward);

            Vector3 camRight = Vector3CrossProduct(camForward, camera.up);
            camRight.y = 0.0f;
            camRight = Vector3Normalize(camRight);

            moveDir = (Vector3){
                camForward.x * -inputZ + camRight.x * inputX,
                0.0f,
                camForward.z * -inputZ + camRight.z * inputX
            };
            moveDir = Vector3Normalize(moveDir);

            if (inWater && player.position.y < waterSurfaceY) {
                moveSpeed = 4.2f;
            }
            player.position.x += moveDir.x * moveSpeed * dt;
            player.position.z += moveDir.z * moveSpeed * dt;

            s_vfxPlayerYaw = atan2f(moveDir.x, moveDir.z);
        }

        if (renderVFXMode) {
            static int s_simMode = -1;
            static int s_simFrame = 0;
            if (s_simMode < 0) {
                const char *vW = getenv("WUXING_CAPTURE_WADE");
                const char *vJ = getenv("WUXING_CAPTURE_JUMP");
                s_simMode = (vW && *vW && *vW != '0') ? 1 : ((vJ && *vJ && *vJ != '0') ? 2 : 0);
            }
            s_simFrame++;
            if (s_simMode == 1) {
                moved = true;
                moveDir = (Vector3){ 0.707f, 0.0f, 0.707f };
                moveSpeed = 4.2f;
                player.position.x += moveDir.x * moveSpeed * dt;
                player.position.z += moveDir.z * moveSpeed * dt;
                s_vfxPlayerYaw = atan2f(moveDir.x, moveDir.z);
            } else if (s_simMode == 2) {
                if (s_simFrame == 10 && !s_vfxPlayerJumping) {
                    s_vfxPlayerVelY = 5.8f;
                    s_vfxPlayerJumping = true;
                    if (inWater) MapManager_AddWaterImpact(player.position, 0.32f, 0.95f);
                }
            }
        }

        // Áp dụng trọng lực & va chạm tiếp đất + đá tảng
        groundY = MapManager_GetGroundHeightAt(player.position.x, player.position.z);
        MapManager_ResolveCollision(&player.position, 0.35f, 0.45f, &groundY);
        inWater = MapManager_GetWaterInfoAt(player.position.x, player.position.z, &waterSurfaceY, &waterDepth);
        if (s_vfxPlayerJumping) {
            s_vfxPlayerVelY -= 15.0f * dt;
            player.position.y += s_vfxPlayerVelY * dt;
            if (player.position.y <= groundY) {
                player.position.y = groundY;
                s_vfxPlayerVelY = 0.0f;
                s_vfxPlayerJumping = false;
            }
        } else {
            player.position.y = groundY;
        }

        // Thuy-Anh WaterContact swept-segment probe: exact surface crossing + spatially-spaced (0.24m) V-wake
        {
            static bool s_wcReady = false;
            static bool s_wcArmed = false;
            static float s_wcTravel = 0.0f;
            static Vector3 s_wcPrev = {0};
            if (!s_wcReady || dt <= 0.0f || dt > 0.18f) {
                s_wcReady = true;
                s_wcArmed = (!inWater || player.position.y > waterSurfaceY);
                s_wcTravel = 0.0f;
                s_wcPrev = player.position;
            } else {
                Vector3 a = s_wcPrev;
                Vector3 b = player.position;
                s_wcPrev = b;
                if (inWater && waterDepth > 0.02f) {
                    float ay = a.y - waterSurfaceY;
                    float by = b.y - waterSurfaceY;
                    float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
                    float vy = dy / dt;
                    float hSpd = hypotf(dx, dz) / dt;
                    if (s_wcArmed && ay > 0.0f && by <= 0.0f && vy < -0.35f) {
                        s_wcArmed = false;
                        float u = ay / fmaxf(ay - by, 1e-5f);
                        Vector3 hit = {a.x + dx * u, waterSurfaceY, a.z + dz * u};
                        float power = fmaxf(0.45f, fminf(1.25f, fabsf(vy) * 0.16f));
                        MapManager_AddWaterImpact(hit, 0.34f, power);
                        VFX_WaterSplashConfig pCfg = VFX_WaterSplash_DefaultConfig();
                        VFX_WaterSplash_ApplyPreset(&pCfg, VFX_WATER_SPLASH_PLUNGE);
                        pCfg.intensity = power;
                        pCfg.rippleOnWater = false; /* Already fired 5-pulse MapManager_AddWaterImpact */
                        VFX_ComposeWaterSplashOriented(hit, (Vector3){dx, 0.0f, dz}, (Vector3){0.0f, 1.0f, 0.0f}, &pCfg);
                    }
                    if (by > 0.024f) s_wcArmed = true;

                    /* Spatially-spaced V-wake (0.24m interval, capped at 4 steps/frame) */
                    const float bandLo = -0.95f, bandHi = 0.20f, spacing = 0.24f;
                    if (hSpd > 0.28f && fmaxf(ay, by) >= bandLo && fminf(ay, by) <= bandHi) {
                        float segLen = hypotf(dx, dz);
                        int steps = (int)floorf((s_wcTravel + segLen) / spacing);
                        if (steps > 4) steps = 4;
                        Vector3 wakeVel = {dx / dt, 0.0f, dz / dt};
                        for (int j = 0; j < steps; j++) {
                            float tSeg = ((float)(j + 1) * spacing - s_wcTravel) / fmaxf(segLen, 1e-5f);
                            tSeg = fmaxf(0.0f, fminf(1.0f, tSeg));
                            Vector3 wp = {a.x + dx * tSeg, waterSurfaceY, a.z + dz * tSeg};
                            MapManager_AddWaterWake(wp, wakeVel, 1.0f);
                            if ((j & 1) == 0) {
                                LiquidDroplets_SpawnBurst((Vector3){wp.x, waterSurfaceY + 0.04f, wp.z},
                                                          (Vector3){-wakeVel.x * 0.25f, 1.0f, -wakeVel.z * 0.25f},
                                                          10, 0.95f, 2.35f, 0.88f, 0.68f, false);
                            }
                        }
                        s_wcTravel = fmodf(s_wcTravel + segLen, spacing);
                    } else {
                        s_wcTravel = 0.0f;
                    }
                } else {
                    s_wcArmed = true;
                    s_wcTravel = 0.0f;
                }
            }
        }
        (void)s_wadingStepTimer;
        { static int dbg = 0; if (getenv("WUXING_DBG_Y") && (dbg++ % 20) == 0) TraceLog(LOG_INFO, "DBGY pos=%.2f,%.3f,%.2f ground=%.3f water=%d surf=%.3f", player.position.x, player.position.y, player.position.z, groundY, inWater, waterSurfaceY); }

        // Truyền thông tin interactor liên tục tới mặt nước để tính vệt sóng chữ V (Kelvin wake)
        Vector3 playerVel = {0};
        if (moved) {
            playerVel = (Vector3){ moveDir.x * moveSpeed, s_vfxPlayerVelY, moveDir.z * moveSpeed };
        } else {
            playerVel = (Vector3){ 0.0f, s_vfxPlayerVelY, 0.0f };
        }
        MapManager_SetWaterInteractor(player.position, playerVel, 0.45f);

        if (!renderVFXMode && IsKeyPressed(KEY_Z)) {
            bool hasSword = PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD;
            CharacterModel_TriggerAttackTimed(&player.anim, hasSword ? CHAR_ANIM_SWORD_SLASH : CHAR_ANIM_PUNCH, 0.45f);
            Vector3 forward = { sinf(s_vfxPlayerYaw), 0.0f, cosf(s_vfxPlayerYaw) };
            Vector3 fistPos = Vector3Add(player.position, Vector3Scale(forward, 0.75f));
            fistPos.y += 0.9f;
            Wind_SpawnRadialBlast(fistPos, 1.4f, 4.0f, 0.25f);
            Wind_SpawnGust(fistPos, forward, 1.2f, 3.0f, 0.20f);
        }
        if (!renderVFXMode && IsKeyPressed(KEY_C)) {
            bool hasSword = PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD;
            CharacterModel_TriggerAttackTimed(&player.anim, hasSword ? CHAR_ANIM_SWORD_THRUST : CHAR_ANIM_KICK, 0.50f);
            Vector3 forward = { sinf(s_vfxPlayerYaw), 0.0f, cosf(s_vfxPlayerYaw) };
            Vector3 footPos = Vector3Add(player.position, Vector3Scale(forward, 0.9f));
            footPos.y += 0.35f;
            Wind_SpawnRadialBlast(footPos, 1.6f, 4.5f, 0.30f);
            Wind_SpawnGust(footPos, forward, 1.5f, 3.5f, 0.25f);
        }
        if (!renderVFXMode && (IsKeyPressed(KEY_ONE) || IsKeyPressed(KEY_KP_1))) {
            int total = CharacterModel_GetTotalAnimCount();
            if (total > 0) {
                s_vfxAnimIndex = (s_vfxAnimIndex + 1) % total;
                CharacterModel_TriggerByIndex(&player.anim, s_vfxAnimIndex, 1.0f);
                s_vfxAnimBannerTimer = 3.0f;
                TraceLog(LOG_INFO, "[Anim Step] (%d/%d): %s (1.0s)",
                         s_vfxAnimIndex + 1, total,
                         CharacterModel_GetAnimName(s_vfxAnimIndex));
            }
        }

        if (s_vfxAnimBannerTimer > 0.0f) {
            s_vfxAnimBannerTimer -= dt;
        }
        if (!renderVFXMode && (IsKeyPressed(KEY_FOUR) || IsKeyPressed(KEY_KP_4))) {
            bool hasSword = PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD;
            CharacterModel_TriggerAttackTimed(&player.anim, hasSword ? CHAR_ANIM_SWORD_SLASH : CHAR_ANIM_PUNCH, 0.55f);
        }

        if (!renderVFXMode && (IsKeyPressed(KEY_SEVEN) || IsKeyPressed(KEY_KP_7))) {
            CastEnvironmentGuide(player.position, s_vfxPlayerYaw);
        }

        SkillHelper_PlayRequestedAnimation(player.agentId, &player.anim);

        {
            bool hasSword = PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD;
            CharacterAnimSlot locoSlot = hasSword ? CHAR_ANIM_SWORD_IDLE : CHAR_ANIM_IDLE;
            if (s_vfxPlayerJumping) {
                locoSlot = (s_vfxPlayerVelY > 0.25f) ? CHAR_ANIM_JUMP : CHAR_ANIM_FALL;
            } else if (moved) {
                locoSlot = hasSword ? CHAR_ANIM_SWORD_RUN : CHAR_ANIM_RUN;
            }
            CharacterModel_UpdateLocomotion(&player.anim, dt, locoSlot);
        }

        if (!renderVFXMode && !UI_Wardrobe_IsOpen()) {
            if (IsKeyDown(KEY_Q)) vfxCameraAngle -= 2.5f * dt;
            if (IsKeyDown(KEY_E)) vfxCameraAngle += 2.5f * dt;
            if (!VFXTest_IsPointerOverUI())
                vfxCamDist -= GetMouseWheelMove() * 0.5f;
            if (vfxCamDist < SANDBOX_CAMERA_MIN_DISTANCE) vfxCamDist = SANDBOX_CAMERA_MIN_DISTANCE;
            if (vfxCamDist > SANDBOX_CAMERA_MAX_DISTANCE) vfxCamDist = SANDBOX_CAMERA_MAX_DISTANCE;
        }

        int tiltStep = VFXTest_ConsumeCameraTiltStep();
        vfxCamPitch = Clamp(vfxCamPitch + tiltStep * 2.0f, 5.0f, 80.0f);
        if (renderVFXMode && !captureEyeSet) {
            float prefDist = VFXTest_GetPreferredCameraDistance();
            if (prefDist > 0.0f) vfxCamDist = prefDist;
            float prefPitch = VFXTest_GetPreferredCameraPitch();
            if (prefPitch > 0.0f) vfxCamPitch = prefPitch;
        }
        camera.target = (Vector3){player.position.x, player.position.y + SANDBOX_CAMERA_TARGET_HEIGHT, player.position.z};
        camera.position = SandboxCamera_OrbitPositionAtPitch(player.position, vfxCameraAngle, vfxCamDist, vfxCamPitch);

        // WUXING_VFX_TOPDOWN=1 — steep overhead framing so the GROUND fills the
        // frame instead of the sky. Judging anything that lives on a surface
        // (decals above all) needs the receiver to BE the destination; the
        // default orbit puts most of the frame on skybox, which is why a decal
        // there is judged against the wrong background entirely.
        {
            static bool read = false, on = false;
            if (!read) { read = true;
                const char *v = getenv("WUXING_VFX_TOPDOWN");
                on = (v != NULL && *v && *v != '0'); }
            if (on) {
                camera.position = (Vector3){ player.position.x + 0.001f,
                                             player.position.y + vfxCamDist,
                                             player.position.z + 0.001f };
                camera.target = (Vector3){ player.position.x, player.position.y,
                                           player.position.z };
            }
        }

        if (renderVFXMode && captureEyeSet) {
            camera.position = captureEye;
            camera.target = resolvedCaptureTarget;
        }
        if (renderVFXMode && renderVFXFrame == 0) {
            TraceLog(LOG_INFO, "CAPTURE_CAMERA: eye=%.3f,%.3f,%.3f target=%.3f,%.3f,%.3f fovy=%.3f",
                     camera.position.x, camera.position.y, camera.position.z,
                     camera.target.x, camera.target.y, camera.target.z, camera.fovy);
        }

        Vector3 viewOffset = Vector3Subtract(camera.position, camera.target);
        float viewRadius = Vector3Length(viewOffset);
        float viewTilt = atan2f(viewOffset.y, hypotf(viewOffset.x, viewOffset.z)) * RAD2DEG;
        Vector3 defaultEye = SandboxCamera_OrbitPosition((Vector3){0}, 0, SANDBOX_CAMERA_DEFAULT_DISTANCE);
        float defaultRadius = Vector3Distance(defaultEye, (Vector3){0, SANDBOX_CAMERA_TARGET_HEIGHT, 0});
        VFXTest_SetCameraTelemetry(viewTilt, viewRadius > 0 ? defaultRadius / viewRadius : 1, viewRadius);

        // Intersect against the flat Y=0 plane first (cheap, works for the
        // common flat-map case), then snap the result's Y to the ACTIVE
        // map's real ground height — on a heightmap map (e.g. SONG_QUAO)
        // Y=0 is only correct on the plateau interior; anywhere else (near
        // the cliff falloff) this used to leave mouseTarget3D.y wrong,
        // which broke ground-hugging/multi-point NEWFX effects that assume
        // it's the real surface (e.g. FISSURE's start point).
        Ray mouseRay = GetScreenToWorldRay(GetMousePosition(), camera);
        float mtX = 0.0f, mtZ = 0.0f, gh = 0.0f;
        if (fabsf(mouseRay.direction.y) > 0.0001f) {
            float t = -mouseRay.position.y / mouseRay.direction.y;
            mtX = mouseRay.position.x + mouseRay.direction.x * t;
            mtZ = mouseRay.position.z + mouseRay.direction.z * t;
            gh = MapManager_GetGroundHeightAt(mtX, mtZ);
            if (fabsf(gh) > 0.001f) {
                t = (gh - mouseRay.position.y) / mouseRay.direction.y;
                mtX = mouseRay.position.x + mouseRay.direction.x * t;
                mtZ = mouseRay.position.z + mouseRay.direction.z * t;
                gh = MapManager_GetGroundHeightAt(mtX, mtZ);
            }
        }
        mouseTarget3D = (Vector3){ mtX, gh, mtZ };
        if (renderVFXMode) mouseTarget3D = captureOrigin;

        VFXTest_SetPlayerYaw(s_vfxPlayerYaw);
        if (VFXTest_UpdateAndHandleInput(player.position, mouseTarget3D, testAtlasTex, globalParticleTex)) {
            if (homeReturnScreen == SCREEN_MAIN_MENU) titleBackdropReady = false;
            currentScreen = homeReturnScreen;
        }
        if (!renderVFXMode) CameraFX_Update(&camera, unscaledSimDt);
    } else if (currentScreen == SCREEN_GAME) {
        // Pump network BEFORE GameScreen_Update so arriving snapshots, hero ID
        // assignment, and 60 FPS remote interpolation are up-to-date before
        // GameScreen_Update integrates local input and locks the camera.
        Net_Tick(dt);

        // Spatial-audio ears follow the local player; night bed loops (both
        // no-ops until assets/audio/ has files — Audio_PlayMusic self-guards
        // against restarting the same track).
        Audio_SetListener(player.position);
        Audio_PlayMusic((GameScreen_GetMode() == GAME_MODE_TEAM_BATTLE &&
                         GameScreen_GetState() == GAME_FIGHTING)
                            ? MUS_COMBAT_INTENSE
                            : MUS_ARENA_NIGHT);
        if (verifyDir && GameScreen_GetState() == GAME_FIGHTING && BaiDauEpisode_IsActive()) {
            storyResult = BaiDauVerify_AdvanceOpenWorld(&camera, &player.position, baiDauSavePath);
            Entity_SetPosition(player.agentId, player.position);
        } else GameScreen_Update(&player, &camera, dt);
        if (benchmarkGameplay && exploreFrame == 0) {
            TraceLog(LOG_INFO, "GAMEPLAY_BENCHMARK: realm=%d map=%s scale=%d size=%dx%d quality=%d msaa=%d replay=%d start=%d frames=%d fps_cap=%d seconds=%.3f",
                     exploreRealmArg, MapManager_GetName(MapManager_GetActiveIndex()), MapManager_GetScaleMode(),
                     SceneTargets_GetWidth(), SceneTargets_GetHeight(), GfxQuality_Get(), SceneTargets_GetSceneSamples(),
                     benchmarkReplay, benchmarkStartFrame, exploreMaxFrames, appliedTargetFPS, benchmarkSeconds);
        }
        if (getenv("WUXING_NET_DEBUG_POS")) {
            static float s_hb = 0.0f;
            static int s_hbSeq = 0;
            s_hb += dt;
            if (s_hb >= 2.0f) {
                s_hb = 0.0f;
                const Agent *me = Entity_GetAgent(player.agentId);
                int activeAgents = 0;
                for (int ai = 0; ai < MAX_AGENTS; ai++)
                    if (Entity_GetAgent(ai) != NULL) activeAgents++;
                TraceLog(LOG_INFO, "[DBG frame] t=%d state=%d mode=%d conn=%d hid=%d aid=%d agents=%d cc=%d vState=%d pos=%.2f,%.2f,%.2f", ++s_hbSeq,
                         (int)GameScreen_GetState(), (int)Net_GetMode(), (int)Net_IsPeerConnected(),
                         Net_GetLocalHeroAgentId(), player.agentId, activeAgents,
                         Entity_IsCrowdControlled(player.agentId), me ? (int)me->vState : -1,
                         me ? me->position.x : -999.0f, me ? me->position.y : 0.0f, me ? me->position.z : 0.0f);
            }
        }
        // Dev: WUXING_TEAM_TEST=1 — scripted team-battle round on the host
        // for headless net verification (no inputs available): 10s into
        // FIGHTING wipe side 1 (elimination fires → VICTORY/DEFEAT sync),
        // 6s later run the exact ENTER-rematch path (respawn + reset).
        if (getenv("WUXING_TEAM_TEST") != NULL &&
            GameScreen_GetMode() == GAME_MODE_TEAM_BATTLE &&
            Net_GetMode() == NET_MODE_HOST) {
            static float s_ttClock = 0.0f;
            static bool s_ttWiped = false, s_ttRematched = false;
            s_ttClock += dt;
            if (!s_ttWiped && s_ttClock >= 10.0f &&
                GameScreen_GetState() == GAME_FIGHTING) {
                for (int i = 0; i < MAX_AGENTS; i++) {
                    const Agent *a = Entity_GetAgent(i);
                    if (a != NULL && a->archetype == ARCH_HERO && a->team == TEAM_ENEMY)
                        Entity_ApplyDamage(i, 1e9f, (Vector3){ 0 });
                }
                s_ttWiped = true;
                TraceLog(LOG_INFO, "[TEAMTEST] wiped side 1");
            }
            if (s_ttWiped && !s_ttRematched && s_ttClock >= 16.0f) {
                Net_HostRespawnPeerHeroes();
                GameScreen_Init(&player);
                s_ttRematched = true;
                TraceLog(LOG_INFO, "[TEAMTEST] rematch fired");
            }
        }
        if (GameScreen_RequestedBackToMenu()) {
            currentScreen = homeReturnScreen;
            if (homeReturnScreen == SCREEN_MAIN_MENU) {
                titleBackdropReady = false;
                menuFadeAlpha = 1.0f;
                menuFadePhase = 2;
            }
            // Leaving a net match tears the session down (EOS: closes P2P +
            // leaves the lobby) so TAO PHONG / NHAP MA work again from the menu.
            Net_Stop();
            GameScreen_SetOnlineCode(NULL);
            Entity_SetArenaBounds((Vector3){ 6.0f, 0.0f, 4.4f }, 18.0f);
            player.position = (Vector3){ -11.0f, 0.0f, 4.4f }; // sandbox home
            Entity_SetPosition(player.agentId, player.position);
        }
        CameraFX_Update(&camera, unscaledSimDt);
    }

    // Boss AI then Đấu Pháp resolve — boss casts submit through skills into
    // the combat registry, so Boss_Update runs first; Combat_Update last,
    // after all skill updates submitted this frame's projectile colliders
    // (immediate mode). Both tick for every screen; no boss / no
    // submissions = no-op. (Module 7 game/ will own this ordering.)
    // Net transport pump — host applies remote intents / broadcasts
    // snapshots; a connected client mirrors the host pool instead of
    // simulating (Net_ClientDrivesWorld skips the local gameplay ticks).
    if (currentScreen != SCREEN_GAME) {
        Net_Tick(dt);
    } else {
        Net_PumpSubFrame();
    }

    // Entities tick — owned HERE for every screen (it used to live inside
    // UpdateSandbox only, so in SCREEN_GAME timers never ticked: one dash
    // arm froze movement forever, jumps never landed, mana never regened,
    // knockback/ring-out physics were dead). Runs after the screen updates
    // (positions pushed) and before AI/boss/combat consume fresh state.
    if (!Net_ClientDrivesWorld()) {
        Entity_Update(dt);
        AI_Update(dt);
        Boss_Update(dt);
        Formation_Update(dt);
        Combat_Update(dt);
    } else {
        AI_ClientVisualTick(dt);
    }

    // Hero-bot & Boss casts → net mirror (Đợt A5): ai/ and boss/ are net-blind,
    // so main.c ferries their cast events to connected clients (no-op offline).
    {
        HeroBotCast botCasts[16];
        int nCasts = AI_PollHeroCasts(botCasts, 16);
        for (int ci = 0; ci < nCasts; ci++) {
            const Agent *ba = Entity_GetAgent(botCasts[ci].agentId);
            if (ba) Audio_PlaySFXAt((botCasts[ci].skillIndex >= 250) ? SFX_MARTIAL_SWING : SFX_AI_CAST, ba->position);
            GameScreen_OnBotCast(botCasts[ci].agentId, botCasts[ci].skillIndex, botCasts[ci].aim);
            Net_HostNotifyCast(botCasts[ci].agentId, botCasts[ci].skillIndex,
                               botCasts[ci].aim);
        }
        BossCastEvent bossCasts[16];
        int nBossCasts = Boss_PollCasts(bossCasts, 16);
        for (int bi = 0; bi < nBossCasts; bi++) {
            const Agent *ba = Entity_GetAgent(bossCasts[bi].agentId);
            if (ba) Audio_PlaySFXAt(SFX_AI_CAST, ba->position);
            Net_HostNotifyCast(bossCasts[bi].agentId, bossCasts[bi].skillIndex,
                               bossCasts[bi].aim);
        }
    }

    // Minion self-destructs remain gameplay/audio events.
    {
        MinionExplosion booms[8];
        int nBooms = AI_PollExplosions(booms, 8);
        for (int bi = 0; bi < nBooms; bi++) {
            Audio_PlaySFXAt(SFX_EXPLOSION, booms[bi].pos);
        }
    }

    // Thái Cực monochrome disabled in active gameplay (incomplete feature).
    PostFX_SetMonochrome(0.0f);

    static bool isDragging = false;
    static int pathCount = 0;
    static Vector3 pathPoints[32];

    if (currentScreen == SCREEN_SKILL_SANDBOX && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !uiState.clickedOnUI) {
      isDragging = true;
      pathCount = 1;
      pathPoints[0] = mouseTarget3D;
    }

    if (isDragging) {
      // Add points if distance > 5.0f
      if (pathCount < 32) {
        if (Vector3Distance(mouseTarget3D, pathPoints[pathCount - 1]) > 5.0f) {
          pathPoints[pathCount++] = mouseTarget3D;
        }
      }

      // Draw the drag path for visual feedback
      for (int i = 0; i < pathCount - 1; i++) {
        DrawLine3D(pathPoints[i], pathPoints[i + 1], GREEN);
      }

      if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        isDragging = false;
        uiState.currentParams.pathPointCount = pathCount;
        for (int i = 0; i < pathCount; i++) {
          uiState.currentParams.pathPoints[i] = pathPoints[i];
        }
        // Cast anim gated on the bool result — no flourish when the mana
        // gate (or bounds check) rejected the cast. Flourish length is the
        // skill's own registered duration, not a fixed number.
        if (CastSkill(uiState.activeSkillIndex, player.agentId, player.position,
                      mouseTarget3D, uiState.currentParams)) {
          if (!SkillHelper_PlayRequestedAnimation(player.agentId, &player.anim)) {
            CharacterModel_TriggerAttackTimed(&player.anim, CHAR_ANIM_CAST,
                                              Skill_GetCastAnimSeconds(uiState.activeSkillIndex));
          }
          Sandbox_FacePlayerToward(&player, mouseTarget3D); // quay về hướng đánh
        }
      }
    }

    /* Begin the GPU frame before simulation uploads/dispatches. Otherwise
     * Vulkan must stage each out-of-frame buffer update synchronously, draining
     * the previous graphics submission before particle compute can be queued. */
    if (benchmarkVisible) profileAcquireSeconds = GetTime();
    BeginDrawing();
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    rlvkBeginFrameCommands();
    rlvkGetViewport(&s_defaultVpX, &s_defaultVpY, &s_defaultVpW, &s_defaultVpH);
#else
    s_defaultVpX = 0;
    s_defaultVpY = 0;
    s_defaultVpW = GetRenderWidth();
    s_defaultVpH = GetRenderHeight();
#endif
    if (benchmarkVisible) profileAcquireSeconds = GetTime() - profileAcquireSeconds;

    // =========================================================================
    // SIMULATION PHASE 1 — Producers & Choreography (spawn/mutate fields & wind)
    // =========================================================================
    if (benchmarkVisible) updateTime[0] = GetTime();
    WindRefreshTerrainGrid(player.position, false);

    if (benchmarkVisible) updateTime[1] = GetTime();
    Tuning_Update();
    if (benchmarkVisible) updateTime[2] = GetTime();
    UpdateSkillManager(dt, enemy.position, 0.35f);
    DamageVolume_Update(dt);
    if (benchmarkVisible) updateTime[3] = GetTime();
    if (currentScreen == SCREEN_VFX_TESTER) VFXTest_UpdateVolumeTrail(dt);
    VFX_Compose_UpdateProducers(dt);
    EmitterSystem_Update(dt);
    StatusVFX_Update(dt);
    Afterimage_Update(dt);
    VFXModel_Update(dt);

    // =========================================================================
    // SIMULATION PHASE 2 — Field & Environment Clock Advance + Snapshot Publish
    // MotionFields advances ONCE here (after all producers, before all consumers).
    // Wind_Update runs BEFORE consumers so particles, trails, grass, fog & motes
    // observe current-frame vorticles, guiding gusts, and turbulence envelopes.
    // =========================================================================
    MotionFields_Update(dt);
    MotionFields_RefreshFrames();
    Wind_Update(dt);
    Environment_Update(dt);

    // WUXING_VFX_DAYLIGHT=1 keeps the map and floods it with light instead of
    // replacing the sky. Needed for anything that lives ON a surface: a decal is
    // a conformal stamp projected onto a receiver, so WUXING_VFX_BG — which
    // skips MapManager_DrawActive to get past the skybox — deletes the very
    // thing it is stamped on, and the "washed out decal" it shows is the
    // harness, not the effect. Bright ground, real receiver, judgeable decal.
    static bool s_vfxDayRead = false, s_vfxDayOn = false;
    if (!s_vfxDayRead) {
        s_vfxDayRead = true;
        const char *d = getenv("WUXING_VFX_DAYLIGHT");
        s_vfxDayOn = (d != NULL && *d && *d != '0');
        if (s_vfxDayOn)
            TraceLog(LOG_INFO, "VFX DAYLIGHT: map kept, sun/ambient flooded");
    }
    if (s_vfxDayOn && currentScreen == SCREEN_VFX_TESTER) {
        // Pushed every frame: the time-of-day system rewrites these, so setting
        // them once at startup would be silently undone a frame later.
        Environment_SetSunColor((Color){255, 250, 240, 255});
        Environment_SetAmbientColor((Color){205, 214, 230, 255});
    }

    // =========================================================================
    // SIMULATION PHASE 3 — Physics & VFX Consumers (consistent [t-dt, t] window)
    // =========================================================================
    if (benchmarkVisible) updateTime[4] = GetTime();
    VFX_Compose_UpdateConsumers(dt);
    LiquidImpact_Update(dt);
    ParticleManager_Update(dt);
    GranularSim_Update(dt);
    Net_PumpSubFrame();
    if (benchmarkVisible) updateTime[5] = GetTime();
    Volumetric_Update(dt);
    if (benchmarkVisible) updateTime[6] = GetTime();
    UpdateTrailSystem(dt);
    VFXLight_Update(dt);
    // Đợt E1a — decay any live radial burst and project its focal point.
    // Must use the SAME camera the scene is rendered with, and must run
    // before PostFX_Draw.
    PostFX_UpdateTransient(camera, unscaledSimDt);
    VFXLight_DebugTestLight(player.position);   // tuning.cfg → vfx_light_test = 1
    DecalSystem_Update(dt);
    ScreenDistort_Update(dt);

    if (benchmarkVisible) updateTime[7] = GetTime();
    MapManager_Update(dt);
    FogVolume_UpdateMotion(dt);
    Atmosphere_Update(dt, camera); // G3 — drift dust motes

    if (benchmarkVisible) updateTime[8] = GetTime();
    SkillDebugger_PreRender();
    const bool prepareRenderAssets = !headlessMode || benchmarkVisible;
    ModularPreparedMeshFn visitPipeline = NULL;
    void *visitData = NULL;
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    RenderPrewarmStats warmStats = {0};
    visitPipeline = PrewarmWardrobePipeline;
    visitData = &warmStats;
#endif
    if (prepareRenderAssets) {
        const RenderPrewarmTargets targets = {
            SceneTargets_GetFramebufferId(), EnvShadow_GetFramebufferId(), EnvShadow_GetDepthShader(),
            SceneTargets_GetWidth(), SceneTargets_GetHeight(), SceneTargets_GetSceneSamples()
        };
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
        warmStats.targets = targets;
#endif
        const RenderPrewarmTargets *prev = &previousPrewarmTargets;
        if (wardrobeEpoch == 0 || targets.sceneFbo != prev->sceneFbo ||
            targets.shadowFbo != prev->shadowFbo || targets.shadowShader.id != prev->shadowShader.id ||
            targets.width != prev->width || targets.height != prev->height || targets.samples != prev->samples) {
            previousPrewarmTargets = targets;
            wardrobeEpoch++;
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
            const struct { Shader shader; int extraBlend; } effects[] = {
                {VFX_Compose_GetShockwaveShader(), RL_BLEND_ALPHA_PREMULTIPLY},
                {VFX_Compose_GetSlashShader(), RL_BLEND_ALPHA_PREMULTIPLY},
                {VFX_Compose_GetGuidingWindShader(), RLVK_PREWARM_BLEND_DISABLED},
                {VFX_Compose_GetEarthFractureShader(), RLVK_PREWARM_BLEND_DISABLED},
                {VFX_Compose_GetEarthCrackFieldShader(), RL_BLEND_ADDITIVE},
                {VFX_Compose_GetEarthCrackParticleShader(), RL_BLEND_ADDITIVE},
            };
            for (size_t i = 0; targets.sceneFbo && i < sizeof(effects)/sizeof(effects[0]); ++i) {
                if (!effects[i].shader.id || effects[i].shader.id == rlGetShaderIdDefault()) continue;
                CountPipelinePrewarm(&warmStats, rlvkPrewarmBatchPipeline(effects[i].shader.id, targets.sceneFbo,
                    true, false, RL_BLEND_ALPHA, RLVK_PREWARM_CULL_DISABLED));
                if (effects[i].extraBlend != RLVK_PREWARM_BLEND_DISABLED)
                    CountPipelinePrewarm(&warmStats, rlvkPrewarmBatchPipeline(effects[i].shader.id, targets.sceneFbo,
                        true, false, effects[i].extraBlend, RLVK_PREWARM_CULL_DISABLED));
            }
            // The post-projection pass draws Guided Fire tongues and embers.
            Shader litParticle = ResourceManager_LoadShader("core/particles/shaders/particle_lit.vs",
                                                            "core/particles/shaders/particle_lit.fs");
            if (targets.sceneFbo && litParticle.id && litParticle.id != rlGetShaderIdDefault()) {
                CountPipelinePrewarm(&warmStats, rlvkPrewarmBatchPipeline(litParticle.id, targets.sceneFbo,
                    true, false, RL_BLEND_ALPHA_PREMULTIPLY, RL_CULL_FACE_BACK));
                CountPipelinePrewarm(&warmStats, rlvkPrewarmBatchPipeline(litParticle.id, targets.sceneFbo,
                    true, false, RL_BLEND_ADDITIVE, RL_CULL_FACE_BACK));
            }
            // Refraction projects the back faces of a box against sampled scene depth.
            Shader burn = VFX_Compose_GetSurfaceBurnShader();
            if (targets.sceneFbo && burn.id && burn.id != rlGetShaderIdDefault())
                CountPipelinePrewarm(&warmStats, rlvkPrewarmBatchPipeline(burn.id, targets.sceneFbo,
                    false, false, RL_BLEND_ALPHA_PREMULTIPLY, RL_CULL_FACE_FRONT));
            Shader freeze = VFX_Compose_GetSurfaceFreezeShader();
            if (targets.sceneFbo && freeze.id && freeze.id != rlGetShaderIdDefault())
                CountPipelinePrewarm(&warmStats, rlvkPrewarmBatchPipeline(freeze.id, targets.sceneFbo,
                    false, false, RL_BLEND_ALPHA, RL_CULL_FACE_FRONT));
#endif
        }
        const ModularInstance *localWardrobe = Wardrobe_GetGlobalModularInstance();
        if (localWardrobe && localWardrobe->active &&
            (localWarmEpoch != wardrobeEpoch || localWardrobe->hideBaseBody != previousWarmHideBody ||
             localWardrobe->occupiedSlotsMask != previousWarmOccupancy ||
             memcmp(localWardrobe->loadout.itemIndices, previousWarmLoadout.itemIndices,
                    sizeof(previousWarmLoadout.itemIndices)) != 0)) {
            ModularInstance_Prewarm(localWardrobe, visitPipeline, visitData);
            previousWarmLoadout = localWardrobe->loadout;
            previousWarmOccupancy = localWardrobe->occupiedSlotsMask;
            previousWarmHideBody = localWardrobe->hideBaseBody;
            localWarmEpoch = wardrobeEpoch;
        }
    }
    if (currentScreen == SCREEN_GAME)
        GameScreen_PrepareRender(&player, TimeFX_RawDelta(),
                                 prepareRenderAssets ? wardrobeEpoch : 0, visitPipeline, visitData);
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    if (benchmarkVisible && (warmStats.created || warmStats.hits || warmStats.skipped))
        TraceLog(LOG_INFO, "PIPELINE_PREWARM: created=%u cached=%u skipped=%u",
                 warmStats.created, warmStats.hits, warmStats.skipped);
#endif

    if (benchmarkVisible) profileTime[1] = GetTime();
    if (benchmarkVisible) profileTime[2] = GetTime();
    PASS_MARK("frame_start");

    // Real Shading P6 — depth-only shadow caster pre-pass, off by default.
    // Re-invokes the same (pure, no-side-effect) draw functions used for the
    // real scene below, but into the light's depth target with the depth-only
    // shader; overlay draws (HP bars, decals) get swept in too since these
    // functions aren't split into geometry-only vs. UI layers — harmless
    // (they just contribute stray depth), not visually wrong.
    // PERF NOTE (2026-07-22): half-rate capture was tried here and REVERTED the same day. It did
    // buy ~1.5 ms (the capture's second scene traversal is the bulk of the shadow cost), but it
    // cost two things that matter more:
    //   1. Visible SHIMMER on moving casters — the shadow updates at 30 Hz against 60 Hz motion,
    //      and lower wherever the frame rate is lower (on Mali it landed around 15-25 Hz). Note
    //      this is NOT shadow "swimming": ComputeLightVP's frustum is world-static, so the texel
    //      grid never moves. It is purely the update rate.
    //   2. Alternating frame cost (capture frames ~19 ms, skipped ~14 ms), which under vsync means
    //      every other frame misses the deadline — judder at a 16 ms average.
    // Both are temporal artifacts, and the ms it saved is available from resolution instead, which
    // is a purely spatial trade. Do not re-introduce it without solving the update rate.
    // Establish this frame's caster focus and finish the static pass before
    // dynamic shadows. Neither pass may interrupt the HDR scene target.
    const char *activeMapName = MapManager_GetName(MapManager_GetActiveIndex());
    if (activeMapName && strcmp(activeMapName, "LAM_KINH") == 0)
        LamKinh_PrepareFrame(camera);
    else if (activeMapName && strcmp(activeMapName, "NUI_MAT_RONG") == 0)
        NuiMatRong_PrepareFrame(camera);
    else if (activeMapName && strcmp(activeMapName, "CO_LOA") == 0)
        CoLoa_PrepareFrame(camera);
    else if (activeMapName && strcmp(activeMapName, "DO_BAN") == 0)
        DoBan_PrepareFrame(camera);
    else if (activeMapName && strcmp(activeMapName, "GIA_DINH") == 0)
        GiaDinh_PrepareFrame(camera);
    else if (activeMapName && strcmp(activeMapName, "HO_CITADEL") == 0)
        HoCitadel_PrepareFrame(camera);
    if (EnvShadow_IsEnabled() && resolvedQuality != GFX_UNLIT) {
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
        rlvkPassBegin("Shadow");
#endif
        EnvShadow_BeginCapture();
        PASS_MARK("sh_begin");
        Model charModel = CharacterModel_GetModel();
        if (CharacterModel_IsLoaded()) {
            SurfaceMaterial_BeginShadowCast(charModel, EnvShadow_GetDepthShader());
        }
        if (!g_isDebuggerCapturing && currentScreen == SCREEN_SKILL_SANDBOX) {
            DrawSandbox3D(&player, &enemy, mouseTarget3D, &uiState);
        }
        if (currentScreen == SCREEN_GAME) {
            GameScreen_Draw3D(&player);
            Boss_Draw();
            Formation_Draw();
        }
        if (currentScreen == SCREEN_VFX_TESTER) {
            if ((!renderVFXMode || captureCharacterRef) && !VFXTest_ShouldHideCharacterRef() && CharacterModel_IsLoaded()) {
                CharacterModel_Draw(&player.anim, player.position, s_vfxPlayerYaw, 1.0f, WHITE);
            }
            BeginShaderMode(EnvShadow_GetDepthShader());
            VFXTest_DrawShadowPass();
            EndShaderMode();
            VFXModel_DrawShadowPass();
        } else {
            BeginShaderMode(EnvShadow_GetDepthShader());
            VC_GuidedEarth_DrawShadowPass();
            VC_EarthSpike_DrawShadowPass();
            VC_MetalBlades_DrawShadowPass();
            LiquidFlow_DrawShadowPass();
            VC_WaterSplash_DrawShadowPass();
            VC_Tsunami_DrawShadowPass();
            VC_Crystal_DrawShadowPass();
            VC_IceCrystal_DrawShadowPass();
            VC_FrostEcho_DrawShadowPass();
            VC_IceSwordArray_DrawShadowPass();
            GranularSim_DrawShadowPass();
            VC_Talisman_DrawShadowPass();
            VFX_FoliageSystem_DrawShadowPass();
            EndShaderMode();
            VFXModel_DrawShadowPass();
        }
        if (CharacterModel_IsLoaded()) {
            SurfaceMaterial_EndShadowCast(charModel);
        }
        PASS_MARK("sh_draw");
        EnvShadow_EndCapture();
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
        rlvkPassEnd();
#endif
        PASS_MARK("sh_end");
    }
    if (benchmarkVisible) profileTime[3] = GetTime();
    PASS_MARK("shadow");
    Net_PumpSubFrame();

    // ── BRIGHT-BACKGROUND HARNESS ────────────────────────────────────────────
    //
    //   WUXING_VFX_BG=0xRRGGBBFF   (e.g. 0xC8D2E6FF for an overcast sky)
    //
    // Clears to that colour and skips the map + skybox, the mirror image of the
    // N-key dark mode above. It exists because "the VFX looks like a milky film
    // over a bright background" was, for a long time, a complaint no test could
    // reproduce: the tester's default sky is dark, and an effect that can only
    // ADD light looks fine against dark and washes out against bright. Judging
    // that class of defect needs a bright destination, and eyeballing the game
    // is not a measurement. Pair it with --render-vfx for a headless A/B.
    static bool  s_vfxBgRead = false;
    static bool  s_vfxBgOn   = false;
    static Color s_vfxBgColor;
    if (!s_vfxBgRead) {
        s_vfxBgRead = true;
        const char *bg = getenv("WUXING_VFX_BG");
        if (bg && *bg) {
            s_vfxBgOn = true;
            s_vfxBgColor = GetColor((unsigned int)strtoul(bg, NULL, 0));
            TraceLog(LOG_INFO, "VFX BG override: 0x%08X (map + skybox skipped)",
                     (unsigned)strtoul(bg, NULL, 0));
        }
    }
    const bool vfxBgActive = s_vfxBgOn && currentScreen == SCREEN_VFX_TESTER;

    // Check at the render boundary, after GameScreen/skill updates that can switch maps.
    static int lastRenderedMap = -1, lastRenderedScreen = -1;
    static Matrix s_prevViewProjNoJitter = {0};
    static bool   s_hasPrevViewProj = false;
    int renderedMap = MapManager_GetActiveIndex();
    if (lastRenderedMap != renderedMap || lastRenderedScreen != (int)currentScreen) {
      SceneTargets_InvalidateViewHistory();
      TAA_InvalidateHistory();
      s_hasPrevViewProj = false;
      lastRenderedMap = renderedMap;
      lastRenderedScreen = (int)currentScreen;
    }
    TAA_SetEnabled(GfxSettings_Get()->aaMode == GFX_AA_TAA);
    int curSceneW = SceneTargets_GetWidth() > 0 ? SceneTargets_GetWidth() : GetScreenWidth();
    int curSceneH = SceneTargets_GetHeight() > 0 ? SceneTargets_GetHeight() : GetScreenHeight();
    TAA_NextFrame(camera, curSceneW, curSceneH);
    {
        Matrix curView = MatrixLookAt(camera.position, camera.target, camera.up);
        double curAspect = (curSceneH > 0) ? ((double)curSceneW / (double)curSceneH) : (16.0 / 9.0);
        double curNear = (double)SceneTargets_GetNearPlane();
        double curFar  = (double)SceneTargets_GetFarPlane();
        Matrix curProj = (camera.projection == CAMERA_ORTHOGRAPHIC)
            ? MatrixOrtho(-(double)camera.fovy * 0.5 * curAspect, (double)camera.fovy * 0.5 * curAspect,
                          -(double)camera.fovy * 0.5, (double)camera.fovy * 0.5, 0.0001, 150.0)
            : MatrixPerspective((double)camera.fovy * DEG2RAD, curAspect, curNear, curFar);
        Matrix currVP = MatrixMultiply(curView, curProj);
        SceneTargets_PublishCameraMatrices(currVP, s_hasPrevViewProj ? s_prevViewProjNoJitter : currVP, s_hasPrevViewProj);
        s_prevViewProjNoJitter = currVP;
        s_hasPrevViewProj = true;
    }
    EnvShadow_ComputeCascades(camera, curSceneW, curSceneH, 1.0f, 240.0f);
    AtmosphereLUT_Update(camera);
    IBL_Update();
    ClusteredLights_UpdateAndCull(camera, curSceneW, curSceneH, 1.0f, 240.0f);
    FroxelFog_Update(camera, 1.0f, 180.0f);
    VolumetricClouds_Update(camera);
    PostFX_SetCamera(camera);
    if (refractionWarmFrames > 0) {
        if (refractionWarmFrames == 2) SceneTargets_RequestSceneSnapshot();
        SceneTargets_RequestDepth();
        SceneTargets_RequestFullResolutionDepth();
        --refractionWarmFrames;
    }
    MapProp_BeginVelocityFrame();
    SceneTargets_Begin();
    if (vfxBgActive) {
        ClearBackground(s_vfxBgColor);
    } else if (g_isDebuggerCapturing || (currentScreen == SCREEN_VFX_TESTER && s_vfxDarkMode)) {
        ClearBackground(BLACK);
    } else {
        ClearBackground(GetColor(0x111111FF));
    }

#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    rlvkPassBegin("Opaque+VFX");
#endif
    MyBeginMode3D(camera, true);
    // Đợt E / E2 — one place binds the VFX light pool to every registered lit
    // shader (characters, ground, path, props). Doing it per-surface inside each
    // draw function did not scale: a new ground shader meant hunting for its
    // per-frame hook, and the one that got missed stayed dark with nothing to
    // show why. A shader now opts in with #include + one call in the .fs and
    // VFXLight_RegisterShader at load — no per-frame code of its own.
    //
    // MUST be inside the 3D pass and after MyBeginMode3D: the upload converts
    // the lights into the space the surfaces actually compute in, and it reads
    // that space off rlGetMatrixTransform(), which only holds the view matrix
    // once MyBeginMode3D has pushed it. See VFXLight_ShaderSpaceMatrix.
    VFXLight_BindAll(GfxQuality_Get() >= GFX_HIGH ? 4 : (GfxQuality_Get() >= GFX_MED ? 2 : 0));
    ClusteredLights_BindGraphicsSSBOs();
    SurfaceMaterial_UpdateFrame(camera); // G2 — push sun/ambient/fog/IBL/Clustered to lit models
    VFXModel_UpdateFrame(camera);
    GroundShadow_UpdateFrame(); // Real Shading P6 — push shadow map to raw-immediate ground draws
    VolumetricFog_PreFrame();   // Ghost of Tsushima: arm depth snapshot for volumetric raymarch
    AtmosphereLUT_PreFrame();   // Unified sky-matched aerial perspective depth request
    if (!(currentScreen == SCREEN_VFX_TESTER && s_vfxDarkMode) && !vfxBgActive) {
        // Skipping the map is not optional for the bright harness: the skybox
        // paints over ClearBackground, so clearing alone leaves the same dark
        // sky and the test silently measures nothing.
        if (benchmarkVisible) profileMapDrawSeconds = GetTime();
        MapManager_DrawActive();
        if (benchmarkVisible) profileMapDrawSeconds = GetTime() - profileMapDrawSeconds;
        Net_PumpSubFrame();
    }
    if (!g_isDebuggerCapturing && currentScreen == SCREEN_SKILL_SANDBOX) {
        DrawSandbox3D(&player, &enemy, mouseTarget3D, &uiState);
    }

    // Shared composition pools (including one-shot LightningArc) must render
    // in every 3D game scene, not only the VFX tester and skill sandbox.
    // Their body/emission submissions own their target switches internally.
    // NEVER take the refraction scene snapshot in here: raylib's EndTextureMode
    // resets the projection to screen ortho, so a copy made inside this 3D pass
    // corrupts everything drawn after it (engine landmine #15 — the glass
    // shield once vanished entirely this way). The snapshot is taken at 2D
    // time after MyEndMode3D, and refractive draws run in a dedicated
    // post-pass (VFX_ShieldShell_DrawRefraction) so they see the complete
    // scene — see the block after SceneTargets_SnapshotDepth() below.
    /* BACKGROUND LUMINANCE, captured here and nowhere else: the world is drawn,
       no VFX are yet, so this is what the effects are standing in front of. One
       line later and an effect would be measuring its own light.
       Bracketed by MyEndMode3D/MyBeginMode3D because the capture must use
       BeginTextureMode (nothing else renders into a target under rlvk) and
       EndTextureMode resets the camera — see SceneTargets_CaptureBackgroundLuma. */
    if (benchmarkVisible) profileTime[4] = GetTime();
    PASS_MARK("opaque");
    if (SceneTargets_NeedsMidFrameBackgroundLuma()) {
        MyEndMode3D();
        SceneTargets_CaptureBackgroundLuma();
        MyBeginMode3D(camera, false);
    }
    if (benchmarkVisible) profileTime[5] = GetTime();
    PASS_MARK("luma");

    DrawDecalVFXLayers(camera);

    if (!g_debugHideMeshes) {
        DrawSkillManagerWorld3D();
    }

    VFX_Compose_Draw3D(camera);
    GranularSim_DrawBody(camera);

    // =========================================================================
    // MỚI: TOÀN BỘ PHẦN TRUY XUẤT VÀ VẼ KHỐI CẦU DEBUG LIGHT ĐÃ ĐƯỢC BỐC SANG ĐÂY
    // + ĐƯỢC BỔ SUNG THÊM VIỆC VẼ MESH TỪ PREFAB TESTER
    // =========================================================================
    if (currentScreen == SCREEN_VFX_TESTER) {
        VFXTest_SetCamera(camera); // để phím P chụp đúng vùng hiệu ứng
        VFXTest_Draw3D();

        if ((!renderVFXMode || captureCharacterRef) && !VFXTest_ShouldHideCharacterRef()) {
            if (CharacterModel_IsLoaded()) {
                CharacterModel_Draw(&player.anim, player.position, s_vfxPlayerYaw, 1.0f, WHITE);
            } else {
                DrawCharacter3D(player.position, 0.25f, GetColor(0xFFD39BFF), GetColor(0x3B5998FF), GetColor(0xCCCCCCFF), true, mouseTarget3D);
            }
        }

        VFXLight_DrawDebug();   // tuning.cfg → vfx_light_debug = 1
    }

    if (currentScreen == SCREEN_SKILL_SANDBOX) {
        VFXLight_DrawDebug();   // tuning.cfg → vfx_light_debug = 1
    }

    if (currentScreen == SCREEN_GAME) {
        GameScreen_Draw3D(&player);
        Boss_Draw();
        Formation_Draw();
        Net_PumpSubFrame();
    }
    if (benchmarkVisible) profileMapTransparentSeconds = GetTime();
    MapManager_DrawTransparent();
    if (benchmarkVisible) profileMapTransparentSeconds = GetTime() - profileMapTransparentSeconds;
    VFXModel_Draw();
    Afterimage_Draw();
    DrawParticleTrailVFXLayers(camera, globalParticleTex);

    Atmosphere_Draw(camera); // G3 — owns its emission layer, including debug-only frames

    MyEndMode3D();
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    rlvkPassEnd();
#endif
    SceneTargets_End();
    Net_PumpSubFrame();
    SceneTargets_CaptureBackgroundLuma(); // no-op if already captured mid-frame for VFX
    SceneTargets_SnapshotDepth(); // soft particles: snapshot this frame's depth for next frame's sampling
    {
        const GfxDebugView dbgView = GfxDebug_Get()->view;
        const bool runDynVel = TAA_IsEnabled() || dbgView == GFX_DEBUG_VELOCITY || dbgView == GFX_DEBUG_REPROJ_HISTORY;
        Matrix currVP, prevVP;
        if (runDynVel && SceneTargets_GetCameraMatrices(&currVP, &prevVP) && SceneTargets_BeginVelocityPass()) {
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
            rlvkPassBegin("VegVelocity");
#endif
            MyBeginMode3D(camera, false);
            MapProp_DrawDynamicVelocityPass(currVP, prevVP);
            MyEndMode3D();
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
            rlvkPassEnd();
#endif
            SceneTargets_EndVelocityPass();
        }
    }
    {
        Texture2D curLinearDepth = SceneTargets_GetCurrentDepthTexture();
        if (curLinearDepth.id != 0) {
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
            rlvkPassBegin("HiZ+CS+SSR+SSGI");
#endif
            Texture2D curColor = SceneTargets_GetSceneTexture();
            Texture2D gbufNrm  = SceneTargets_GetGBufferNormalRM();
            Texture2D gbufVel  = SceneTargets_GetGBufferVelocity();
            // Keep ContactShadows & SSR temporally coherent during camera motion (avoid 15Hz stutter):
            // on camera pan, alternate SSR/CS at 30Hz (2-frame cadence); when stationary, stay at 4-frame cadence.
            static unsigned int s_ssInterleave = 0;
            static Vector3 s_ssPrevCamPos = {0}, s_ssPrevCamTgt = {0};
            static bool s_ssHasPrevCam = false;
            bool ssCamMoved = !s_ssHasPrevCam ||
                              Vector3DistanceSqr(camera.position, s_ssPrevCamPos) > 1e-4f ||
                              Vector3DistanceSqr(camera.target, s_ssPrevCamTgt) > 1e-4f;
            s_ssPrevCamPos = camera.position;
            s_ssPrevCamTgt = camera.target;
            s_ssHasPrevCam = true;
            const unsigned int slot = s_ssInterleave & 3u;
            const bool ultraTier = (GfxQuality_Get() >= GFX_ULTRA);
            const bool runSsrThisFrame = !SSR_HasValidHistory() ||
                                         (ssCamMoved ? ((slot & 1u) == 0u) : (slot == 0u));
            const bool runCsThisFrame = ContactShadows_IsEnabled() &&
                                        (!ContactShadows_HasValidResult() ||
                                         ultraTier ||
                                         (ssCamMoved ? ((slot & 1u) == 1u) : (slot == 1u)));
            s_ssInterleave++;
            if (runSsrThisFrame) {
                HiZ_BuildMaxMips(curLinearDepth, 4);
                SSR_Render(curColor, curLinearDepth, gbufNrm, gbufVel, camera);
            } else {
                SSR_KeepActiveFromHistory();
            }
            if (runCsThisFrame) {
                Vector3 sunToLight = Vector3Negate(Vector3Normalize(Environment_GetSunDirection()));
                ContactShadows_Build(curLinearDepth, camera, sunToLight);
            } else if (ContactShadows_HasValidResult()) {
                ContactShadows_KeepActiveFromHistory();
            }
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
            rlvkPassEnd();
#endif
        }
    }

    /* SSF & 3D metaball fluid producers submit their streams/blobs before the
     * scene snapshot so refractive passes can capture the finished opaque scene. */
    LiquidImpact_Draw();
    VFX_Compose_SubmitScreenSpaceVFX();

    // Glass shields refract the COMPLETE scene (characters, trails, atmosphere
    // all drawn by now). Only open this extra 3D pass when a refractive
    // consumer actually requested a snapshot, has active 3D metaball blobs, or
    // prepared an offscreen half-res volumetric raymarch pass (at 2D time).
    bool hasRefractionPass = SceneTargets_HasSceneSnapshotRequest() || LiquidMetaball3D_HasBlobs();
    if (hasRefractionPass) {
        SceneTargets_SnapshotScene();
    }
    VFX_Compose_PrepareRefraction(camera);
    if (hasRefractionPass || VFX_Compose_HasPreparedRefraction()) {
        MyBeginMode3D(camera, false);
        /* Scene FBO + VIEWPORT. EndTextureMode (inside SceneTargets_End) restored the
           window viewport, so without this the whole refraction layer projects 1/scale
           too large and shifted off the cast point at any render scale < 1.0. */
        SceneTargets_BeginWorldRefraction();
        if (hasRefractionPass) {
            VFX_ShieldShell_DrawRefraction(camera);
        }
        VFX_Compose_DrawRefraction(camera);
        if (!g_debugHideParticles && VC_SurfaceBurn_GetActiveCount()) {
            VFXRender_BeginPass(VFX_RENDER_PASS_EMISSION);
            ParticleManager_DrawSurfaceOverlays(camera, globalParticleTex);
            VFXRender_EndPass();
        }
        if (hasRefractionPass) {
            VFXTest_DrawRefraction(camera);
            if (LiquidMetaball3D_HasBlobs()) {
                LiquidMetaball3D_Draw(camera, NULL, 0.0f);
            }
        }
        MyEndMode3D();
        /* Back to the window viewport: the 2D composites below draw with the window
           ortho that EndTextureMode restored and expect it to map the full screen. */
        SceneTargets_EndWorldRefraction();
    }
    if (benchmarkVisible) profileScreenVfxSeconds = GetTime();
    CompositeScreenSpaceVFX(camera);
    if (benchmarkVisible) profileScreenVfxSeconds = GetTime() - profileScreenVfxSeconds;
    if (benchmarkVisible) profileTime[6] = GetTime();
    PASS_MARK("transparent");
    AtmosphereLUT_RenderAerialPerspective(camera);
    VolumetricFog_Render(camera);
    if (benchmarkVisible) profileTime[7] = GetTime();
    PASS_MARK("fog");

    /* With no visible shockwave source, ScreenDistort_Draw is an identity copy of the scene
     * target into PostFX's own full-resolution HDR target — a read and a write
     * of ~15 MB at 720p, every frame, for no change. The composite is pointed
     * straight at the scene target instead.
     *
     * The gradient probe forces the copy back on, because it DRAWS into that
     * target: it has to sit inside the post chain to be worth anything (it
     * exists to answer "is the banding the effect or the pipeline"), and there
     * is nowhere to put it on the direct path. */
    const bool hasVisibleDistort = ScreenDistort_HasVisibleSources(camera);
    if (hasVisibleDistort) TAA_InvalidateHistory();
    const bool needsDistortCopy =
        hasVisibleDistort || GradientProbe_IsActive();
    if (needsDistortCopy)
    {
        PostFX_Begin();
        ScreenDistort_Draw(camera);
        /* Gradient probe (phím G / WUXING_GRADIENT_PROBE=1). Phải nằm TRONG đây: đích
         * là target HDR mà VFX ghi vào, nên nó ăn nguyên chuỗi bloom -> tone map ->
         * grade -> LUT -> vignette -> dither -> FXAA. Vẽ sau ScreenDistort_Draw để
         * đè hẳn lên cảnh. Xem sandbox/gradient_probe.c. */
        GradientProbe_DrawScene();
        PostFX_End();
    }
    else
    {
        /* The Begin/End pair was also doing the job EndTextureMode does for
           free: returning to the default framebuffer and its viewport. Nothing
           else in the frame guarantees that — SceneTargets_EndVFXLayer, for
           one, leaves the SCENE target bound on purpose — so the direct path
           has to say it. Without this the composite renders into whatever was
           last bound and the screen stays black. */
        rlDrawRenderBatchActive();
        rlDisableFramebuffer();
        RestoreDefaultFramebufferViewport();
        PostFX_UseDirectSource(SceneTargets_GetSceneTexture());
    }
    /* Announce on CHANGE, not once at startup: the mode flips with gameplay, and
     * "did my skip actually engage" is otherwise unanswerable without a profiler
     * (same reasoning as PostFX_ApplyQualityTier's tier line). */
    {
        static int s_lastCopyMode = -1;
        if ((int)needsDistortCopy != s_lastCopyMode)
        {
            s_lastCopyMode = (int)needsDistortCopy;
            TraceLog(LOG_INFO, "POSTFX source: %s",
                     needsDistortCopy ? "distort copy (visible source or gradient probe)"
                                      : "scene target DIRECT (copy skipped)");
        }
    }

    /* AUTO EXPOSURE (§7.5) — 2D time, so BeginTextureMode is legal, and before
       the composite that consumes it. Metered from the pre-VFX background, so a
       spell cannot drive the exposure applied to itself.
       Stray swapchain ClearBackground(BLACK) removed: PostFX_Draw overwrites
       100% of swapchain pixels with blending disabled. */
    if (ExposureHistogram_IsReady() && GfxQuality_Get() >= GFX_HIGH) {
        static unsigned long long s_lastHistLumaSerial = 0;
        static float s_histAccumDt = 0.0f;
        Texture2D bgLumaTex = SceneTargets_GetPostBackgroundLuma();
        unsigned long long lumaSerial = SceneTargets_GetBackgroundLumaSerial();
        s_histAccumDt = fminf(s_histAccumDt + dt, 0.25f);
        // Run histogram on first capture and every 2nd bgLuma capture (~8-10 Hz smooth eye adaptation).
        if (bgLumaTex.id != 0 &&
            (s_lastHistLumaSerial == 0 || (lumaSerial >= s_lastHistLumaSerial + 2))) {
            ExposureHistogram_Update(bgLumaTex, s_histAccumDt, 0.18f, 0.8f, 2.5f);
            s_lastHistLumaSerial = lumaSerial;
            s_histAccumDt = 0.0f;
        }
    } else {
        SceneTargets_UpdateExposure(dt, 0.18f, 0.10f, 2.5f, 0.8f);
    }
    if (benchmarkVisible) profileTime[8] = GetTime();
    PASS_MARK("exposure");

#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    rlvkPassBegin("PostFX");
#endif
    PostFX_Draw(&postFXConfig);
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
    rlvkPassEnd();
#endif
    Net_PumpSubFrame();
    if (benchmarkVisible) profileTime[9] = GetTime();
    PASS_MARK("post");
    /* Chứng: CÙNG dải màu đó, tính bằng CPU qua đường cong ACES per-channel, vẽ
     * SAU post nên không đi qua gì cả. Chênh lệch giữa hai dải chính là phần
     * đường ống thêm vào. */
    GradientProbe_DrawControl();

    // These are dev/debug overlays — skip them entirely on SCREEN_GAME so it
    // reads as a real production screen, not a test environment. Untouched
    // for every other screen. The VFX Tester keeps diagnostics hidden by default;
    // F3 toggles them through VFXTest_ShouldHideDebugOverlays — pure
    // clutter while judging how an effect looks.
    if (!cleanCapture && currentScreen != SCREEN_GAME &&
        !(currentScreen == SCREEN_VFX_TESTER && VFXTest_ShouldHideDebugOverlays())) {
        DrawSkillManagerOverlay();
        PoolStats_DrawOverlay(); // CORE_ISSUES.md Item 3 test — on-screen depth readback (press L)
    }

    if (!cleanCapture && !renderVFXMode && currentScreen != SCREEN_GAME && currentScreen != SCREEN_VFX_TESTER) {
        Vector2 enemyScreenHead = GetWorldToScreen(
            (Vector3){enemy.position.x, enemy.position.y + 0.55f, enemy.position.z},
            camera);
        DrawText("ENEMY", (int)enemyScreenHead.x - 22, (int)enemyScreenHead.y, 12,
                 WHITE);
    }

    if (!cleanCapture && !g_isDebuggerCapturing && (!renderVFXMode || captureVFXUI)) {
        static float s_msAvg = 0, s_msWorst = 0, s_worstWindow = 0;
        float rawFrameSeconds = GetFrameTime();
        float msNow = rawFrameSeconds * 1000;
        s_msAvg += (msNow - s_msAvg) * 0.05f;
        if (msNow > s_msWorst) s_msWorst = msNow;
        s_worstWindow += rawFrameSeconds;
        if (s_worstWindow >= 1) { s_worstWindow = 0; s_msWorst = msNow; }
        if (currentScreen == SCREEN_VFX_TESTER)
            VFXTest_SetPerformanceTelemetry(GetFPS(), s_msAvg, s_msWorst);
        else if (currentScreen == SCREEN_SKILL_SANDBOX)
            UIPanel_SetPerformanceTelemetry(GetFPS(), s_msAvg);

        if (currentScreen == SCREEN_SKILL_SANDBOX) {
            DrawUIPanel(&uiState);
            DrawSandboxTouchControls(&player);
            if (UIPanel_IsHelpOpen()) {
                DrawSandboxHUD();
            }
        } else if (currentScreen == SCREEN_VFX_TESTER && (!renderVFXMode || captureVFXUI)) {
            VFXTest_DrawHUD();
            if (!renderVFXMode) {
                UITouchSkillSlot vfxTouchSlots[7];
                BuildVfxTouchSlots(vfxTouchSlots);
                UI_DrawTouchCombat(vfxTouchSlots, NULL);
            }
            if (s_vfxAnimBannerTimer > 0.0f && s_vfxAnimIndex >= 0) {
                int total = CharacterModel_GetTotalAnimCount();
                const char *clipName = CharacterModel_GetAnimName(s_vfxAnimIndex);
                float alphaFade = fminf(1.0f, s_vfxAnimBannerTimer);
                const char *banner = TextFormat("[ANIMATION %d/%d]: %s (1.0s)  |  Phim 1: Tiep theo",
                                                s_vfxAnimIndex + 1, total,
                                                clipName ? clipName : "unknown");
                int bannerWidth = MeasureText(banner, 20);
                int posX = (GetScreenWidth() - bannerWidth) / 2;
                int posY = 20;
                DrawRectangle(posX - 14, posY - 4, bannerWidth + 28, 28, (Color){ 0, 0, 0, (unsigned char)(210 * alphaFade) });
                DrawRectangleLines(posX - 14, posY - 4, bannerWidth + 28, 28, (Color){ 255, 215, 0, (unsigned char)(255 * alphaFade) });
                DrawText(banner, posX, posY, 20, (Color){ 255, 235, 120, (unsigned char)(255 * alphaFade) });
            }
        } else if (currentScreen == SCREEN_GAME) {
            GameScreen_DrawHUD(&player);
            if (UI_DevDrawer_IsOpen()) {
                int inGameDevParam = 0;
                UIDevAction inGameDevAct = UI_DevDrawer_UpdateDraw(&inGameDevParam);
                if (inGameDevAct == UI_DEV_ACT_JUMP_EPISODE && GameScreen_IsExploreLamKinh()) {
                    BaiDauEpisode_DevJumpToEpisode(inGameDevParam);
                    BaiDauEpisodeView dv = BaiDauEpisode_GetView();
                    player.position = dv.player;
                    Entity_SetPosition(player.agentId, player.position);
                } else if (inGameDevAct == UI_DEV_ACT_MOBA_1V1) {
                    pendingTransition = 4;
                    menuFadePhase = 1;
                } else if (inGameDevAct == UI_DEV_ACT_MOBA_2V2) {
                    pendingTransition = 5;
                    menuFadePhase = 1;
                } else if (inGameDevAct == UI_DEV_ACT_BOSS_CLASSIC) {
                    for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                        if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                            MapManager_SetActiveIndex(mi);
                            break;
                        }
                    }
                    GameScreen_SetMode(GAME_MODE_BOSS);
                    GameScreen_Init(&player);
                } else if (inGameDevAct == UI_DEV_ACT_SANDBOX) {
                    for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                        if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                            MapManager_SetActiveIndex(mi);
                            break;
                        }
                    }
                    currentScreen = SCREEN_SKILL_SANDBOX;
                } else if (inGameDevAct == UI_DEV_ACT_VFX_TESTER) {
                    for (int mi = 0; mi < MapManager_GetCount(); mi++) {
                        if (strcmp(MapManager_GetName(mi), "DEFAULT_ARENA") == 0) {
                            MapManager_SetActiveIndex(mi);
                            break;
                        }
                    }
                    currentScreen = SCREEN_VFX_TESTER;
                } else if (inGameDevAct == UI_DEV_ACT_OPEN_CHAR_CREATE) {
                    charCreateAllowBack = true;
                    pendingTransition = 1;
                    menuFadePhase = 1;
                } else if (inGameDevAct == UI_DEV_ACT_RETURN_TEST_HUB) {
                    Net_Stop();
                    GameScreen_SetOnlineCode(NULL);
                    homeReturnScreen = SCREEN_TEST_HUB;
                    titleBackdropReady = false;
                    currentScreen = SCREEN_TEST_HUB;
                } else if (inGameDevAct == UI_DEV_ACT_EXPLORE_LOCATION) {
                    if (inGameDevParam == UI_HUB_LOCATION_LAM_KINH)
                        GameScreen_SetExploreLamKinh(true, baiDauSavePath);
                    else if (inGameDevParam == UI_HUB_LOCATION_LAM_KINH_CITADEL)
                        GameScreen_SetExploreLamKinhCitadel(true);
                    else if (inGameDevParam == UI_HUB_LOCATION_NUI_MAT_RONG)
                        GameScreen_SetExploreNuiMatRong(true);
                    else if (inGameDevParam == UI_HUB_LOCATION_CO_LOA)
                        GameScreen_SetExploreCoLoa(true);
                    else if (inGameDevParam == UI_HUB_LOCATION_DO_BAN)
                        GameScreen_SetExploreDoBan(true);
                    else if (inGameDevParam == UI_HUB_LOCATION_GIA_DINH)
                        GameScreen_SetExploreGiaDinh(true);
                    else if (inGameDevParam == UI_HUB_LOCATION_HO_CITADEL)
                        GameScreen_SetExploreHoCitadel(true);
                    else
                        GameScreen_SetExploreRealm(inGameDevParam);
                    GameScreen_SetMode(GAME_MODE_EXPLORE);
                    GameScreen_Init(&player);
                }
            }
            if (menuFadeAlpha > 0.005f) {
                DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(),
                              ColorAlpha((Color){ 6, 8, 12, 255 }, menuFadeAlpha));
            }
        }

        const bool showRootDiagnostics = (currentScreen != SCREEN_VFX_TESTER &&
                                          currentScreen != SCREEN_SKILL_SANDBOX) ||
                                         (currentScreen == SCREEN_VFX_TESTER && !VFXTest_ShouldHideDebugOverlays());
        // Frame-time readout. FPS alone cannot be tuned with: it is a reciprocal, so equal FPS
        // steps are unequal amounts of work (60->50 is 3.3 ms, 30->25 is 6.7 ms), and under vsync
        // it snaps to refresh divisors and hides every partial win. Milliseconds are LINEAR in the
        // work done - a 2 ms saving reads as 2 ms whether you are at 60 FPS or at 40. Budget for
        // 60 FPS is 16.6 ms; the colour is that budget (green under, yellow under 33, red over).
        if (showRootDiagnostics && currentScreen != SCREEN_VFX_TESTER) {
            Color budget = (s_msAvg < 16.6f) ? GREEN : (s_msAvg < 33.3f) ? YELLOW : RED;
            const char *line = TextFormat("%.1f ms  %d FPS   worst %.1f ms", s_msAvg, GetFPS(), s_msWorst);
            const int debugFontSize = 20;
            Rectangle r = DebugToggleRect(0, currentScreen == SCREEN_VFX_TESTER);   // screen-relative: lands correctly on a phone too
#if defined(PERFORMANCE_CAPTURE)
            DrawText(line, (int)r.x, (int)r.y, debugFontSize, budget);   // measurement build: show it in-game too
#else
            if (currentScreen != SCREEN_GAME) DrawText(line, (int)r.x, (int)r.y, debugFontSize, budget);
#endif
        }

        // Two separate lines, each its own tap target (see DebugToggleRect): on Android these ARE
        // the only way to switch tier / turn the real shadow on, since there is no keyboard.
        if (currentScreen != SCREEN_GAME && showRootDiagnostics) {
            const int debugFontSize = currentScreen == SCREEN_VFX_TESTER ? 14 : 20;
            Rectangle rg = DebugToggleRect(1, currentScreen == SCREEN_VFX_TESTER), rs = DebugToggleRect(2, currentScreen == SCREEN_VFX_TESTER);
            DrawText(TextFormat("GFX [L/tap]: %s%s", GfxQuality_IsAuto() ? "AUTO / " : "", GfxQuality_GetName(GfxQuality_Get())),
                     (int)rg.x, (int)rg.y, debugFontSize, SKYBLUE);
            DrawText(TextFormat("SHADOW [J/tap]: %s", EnvShadow_IsEnabled() ? "ON" : "OFF"),
                     (int)rs.x, (int)rs.y, debugFontSize, EnvShadow_IsEnabled() ? GREEN : SKYBLUE);
            // Thái Cực state — without it on screen, "[U] did nothing" and
            // "[U] worked and the skill is still gated" look identical, which is
            // exactly the confusion the toggle exists to remove.
            if (currentScreen != SCREEN_VFX_TESTER) {
                bool taiji = Entity_IsTaijiActive(player.agentId);
                Rectangle rt = DebugToggleRect(3, currentScreen == SCREEN_VFX_TESTER);
                DrawText(TextFormat("THAI CUC [U]: %s", taiji ? "ON" : "OFF"),
                         (int)rt.x, (int)rt.y, 20, taiji ? GOLD : SKYBLUE);
            }
        }

        // Real Shading P6 — debug preview of the raw shadow-map texture.
        // OFF by default: set WUXING_SHADOW_DEBUG=1 to show it.
        // PERF (2026-07-22): this is NOT free. It minifies the whole 2048x2048 R32F shadow map
        // (16 MB) into a 220px box with POINT filtering and no mipmaps, so every preview pixel is a
        // scattered, cache-missing texel fetch. Because it was gated on EnvShadow_IsEnabled() it ran
        // only after pressing J — i.e. it was part of the "shadow costs 30 FPS" measurement itself.
        // Keep it behind the env var; never leave it on while judging shadow performance.
        // If the box is a flat solid color the depth CAPTURE isn't producing real per-pixel data;
        // a recognizable arena/character silhouette means the capture is fine and any bug is in the
        // comparison math instead.
        if (EnvShadow_IsEnabled() && getenv("WUXING_SHADOW_DEBUG")) {
            int previewSize = 220;
            int px = GetScreenWidth() - previewSize - 10;
            int py = GetScreenHeight() - previewSize - 10;
            Texture2D shadowTex = EnvShadow_GetShadowMap();
            DrawRectangle(px - 2, py - 2, previewSize + 4, previewSize + 4, BLACK);
            DrawTexturePro(shadowTex,
                           (Rectangle){ 0, 0, (float)shadowTex.width, (float)shadowTex.height },
                           (Rectangle){ (float)px, (float)py, (float)previewSize, (float)previewSize },
                           (Vector2){ 0, 0 }, 0.0f, WHITE);
            DrawText("SHADOW MAP DEBUG", px, py - 20, 14, YELLOW);
        }
    }
             
    if (currentScreen == SCREEN_SKILL_SANDBOX) {
        SkillDebugger_PostRender(uiState.activeSkillIndex, player.position, mouseTarget3D);
    }

    GradientProbe_Readback();

    // Topmost modal overlays: Graphics Settings & Wuxia Wardrobe
    if (UI_Settings_IsOpen()) {
        UI_Settings_UpdateDraw(true);
    }
    Sandbox_DrawWardrobeUI();

    if (benchmarkVisible) profileTime[10] = GetTime();
    const float submitMs = (float)((GetTime() - frameClockStart) * 1000.0);
    PASS_MARK("frame_end");
    EndDrawing();
    if (verifyDir) {
        const char *shot = BaiDauVerify_TakeCapture();
        if (shot) {
            char path[1024];
            snprintf(path, sizeof(path), "%s/%s", verifyDir, shot);
            Image image = LoadImageFromScreen();
            captureExportFailed = !ExportImage(image, path);
            UnloadImage(image);
        }
        if (captureExportFailed || storyResult != BAI_DAU_VERIFY_RUNNING) break;
        if (++exploreFrame >= 2400) {
            TraceLog(LOG_ERROR, "BAI_DAU_VERIFY timed out at beat %d", BaiDauEpisode_GetView().beatNumber);
            break;
        }
    }
    if (renderVFXMode && recordVFXFrames > 0 && renderVFXFrame == renderVFXWarmup && !VFXRecorder_IsRecording()) {
        if (!VFXRecorder_Start(renderVFXOut, recordVFXFps)) {
            captureExportFailed = true;
            break;
        }
    }
    if (VFXRecorder_IsRecording()) {
        VFXRecorder_CaptureFrame();
    }
    /* ADAPTIVE RENDER SCALE, part 2: decide with the SUBMIT time — the wall
     * time from the top of the frame to just before present, which excludes the
     * vsync wait. A delivered interval saturates at one refresh under
     * SetTargetFPS(60), so it cannot tell a 9 ms frame from a 16.5 ms one; it is
     * passed as a confirmation signal only. Headless capture paths keep a fixed
     * scale so a capture stays reproducible — WUXING_RENDER_SCALE_ADAPTIVE
     * forces the controller on there, which is how the ladder and the resize
     * path are tested without a window. */
    if (!headlessFixedStep || RenderScale_AdaptiveForced())
        RenderScale_Frame(submitMs, GetFrameTime() * 1000.0f, GetRenderWidth(), GetRenderHeight());
    bool benchmarkDurationComplete = false;
    if (benchmarkVisible) {
        profileTime[11] = GetTime();
        const int profileFrame = renderVFXMode ? renderVFXFrame : exploreFrame;
        if (profileFrame >= benchmarkStartFrame) {
            if (benchmarkSeconds > 0.0) {
                if (benchmarkWallStart < 0.0) benchmarkWallStart = profileTime[0];
                const double elapsed = profileTime[11] - benchmarkWallStart;
                benchmarkDurationComplete = elapsed >= benchmarkSeconds;
                if (benchmarkDurationComplete)
                    TraceLog(LOG_INFO, "BENCHMARK_DURATION: first=%d last=%d seconds=%.3f",
                             benchmarkStartFrame, profileFrame, elapsed);
            }
            TraceLog(LOG_INFO, "UPDATE_PROFILE: frame=%d screen=%.3f terrain=%.3f tuning=%.3f skills=%.3f compose=%.3f particles=%.3f gas=%.3f other=%.3f map=%.3f",
                profileFrame, (updateTime[0]-profileTime[0]-profileAcquireSeconds)*1000.0,
                (updateTime[1]-updateTime[0])*1000.0, (updateTime[2]-updateTime[1])*1000.0,
                (updateTime[3]-updateTime[2])*1000.0, (updateTime[4]-updateTime[3])*1000.0,
                (updateTime[5]-updateTime[4])*1000.0, (updateTime[6]-updateTime[5])*1000.0,
                (updateTime[7]-updateTime[6])*1000.0, (updateTime[8]-updateTime[7])*1000.0);
            TraceLog(LOG_INFO, "FRAME_PROFILE: frame=%d total=%.3f update=%.3f acquire=%.3f shadow=%.3f opaque=%.3f luma=%.3f transparent=%.3f fog=%.3f exposure=%.3f post=%.3f ui=%.3f present=%.3f delivered=%.3f map_draw=%.3f map_transparent=%.3f screen_vfx=%.3f",
                profileFrame, (profileTime[11]-profileTime[0])*1000.0,
                (profileTime[1]-profileTime[0]-profileAcquireSeconds)*1000.0, profileAcquireSeconds*1000.0,
                (profileTime[3]-profileTime[2])*1000.0, (profileTime[4]-profileTime[3])*1000.0,
                (profileTime[5]-profileTime[4])*1000.0, (profileTime[6]-profileTime[5])*1000.0,
                (profileTime[7]-profileTime[6])*1000.0, (profileTime[8]-profileTime[7])*1000.0,
                (profileTime[9]-profileTime[8])*1000.0, (profileTime[10]-profileTime[9])*1000.0,
                (profileTime[11]-profileTime[10])*1000.0, GetFrameTime()*1000.0,
                profileMapDrawSeconds*1000.0, profileMapTransparentSeconds*1000.0,
                profileScreenVfxSeconds*1000.0);
        }
    }

    if (autoTestMode)     AutoTest_RunFrame();
    if (visualVerifyMode) VisualVerify_RunFrame(g_totalElapsed);
    if (benchmarkGameplay || exploreMaxFrames > 0) {
        exploreFrame++;
        if ((exploreFrame % 30) == 0) {
            TraceLog(LOG_INFO, "[EXPLORE_PROBE] frame=%d mode=%s path=%s ping=%dms snapHz=%d peers=%d hero=%d",
                     exploreFrame,
                     Net_GetMode() == NET_MODE_CLIENT ? "CLIENT" : (Net_GetMode() == NET_MODE_HOST ? "HOST" : "OFF"),
                     Net_GetConnectionPathLabel(),
                     Net_GetPingMs(),
                     Net_GetSnapshotRxHz(),
                     Net_GetPeerCount(),
                     Net_GetLocalHeroAgentId());
        }
        if (benchmarkDurationComplete || (exploreMaxFrames > 0 && exploreFrame >= exploreMaxFrames)) {
            if (benchmarkGameplay && captureOutSet) {
                Image img = LoadImageFromScreen();
                captureExportFailed = !ExportImage(img, renderVFXOut);
                UnloadImage(img);
            }
            break;
        }
    }
    if (renderVFXMode) {
        static double s_benchTimeSum = 0.0;
        static int s_benchCount = 0;
        if (renderVFXFrame > 10) {
            s_benchTimeSum += GetFrameTime();
            s_benchCount++;
        }
        renderVFXFrame++;
        if (recordVFXFrames > 0) {
            if (renderVFXFrame >= renderVFXWarmup + recordVFXFrames) {
                captureExportFailed = !VFXRecorder_Stop();
                break;
            }
        } else if (benchmarkDurationComplete || (benchmarkSeconds <= 0.0 && renderVFXFrame >= renderVFXWarmup)) {
            if (s_benchCount > 0) {
                float avgMs = (float)(s_benchTimeSum / s_benchCount * 1000.0);
                TraceLog(LOG_INFO, "BENCHMARK_FRAMETIME: frames=%d avg_ms=%.2f fps=%.1f",
                         s_benchCount, avgMs, 1000.0f / (avgMs > 0.001f ? avgMs : 1.0f));
            }
            MapNatureRenderStats stats = MapProp_GetNatureRenderStats();
            TraceLog(LOG_INFO, "NATURE_STATS: visible=%d (near=%d, mid=%d, far=%d, shadow=%d) culled_frustum=%d culled_dist=%d",
                     stats.meadowChunksVisible, stats.meadowNearDraws, stats.meadowMidDraws, stats.meadowFarDraws,
                     stats.meadowShadowDraws,
                     stats.meadowFrustumCulled, stats.meadowDistanceCulled);
            Color captureAmbient = Environment_GetAmbientColor();
            Color captureSun = Environment_GetSunColor();
            Vector3 captureLight = Environment_GetSunDirection();
            TraceLog(LOG_INFO, "CAPTURE: ambient=%d,%d,%d sun=%d,%d,%d lightTravel=%.4f,%.4f,%.4f",
                captureAmbient.r, captureAmbient.g, captureAmbient.b,
                captureSun.r, captureSun.g, captureSun.b,
                captureLight.x, captureLight.y, captureLight.z);
            TraceLog(LOG_INFO, "CAPTURE: eye=%.3f,%.3f,%.3f target=%.3f,%.3f,%.3f shadow=%d output=%s",
                camera.position.x, camera.position.y, camera.position.z,
                camera.target.x, camera.target.y, camera.target.z,
                EnvShadow_IsEnabled(), renderVFXOut);
            TraceLog(LOG_INFO, "CAPTURE: fovy=%.3f projection=%d simulation_frame=%d elapsed=%.6f",
                camera.fovy, camera.projection, renderVFXFrame, TimeFX_Elapsed());
            if (!DirectoryExists("autotest_output")) MakeDirectory("autotest_output");
            Image img = LoadImageFromScreen();
            captureExportFailed = !ExportImage(img, renderVFXOut);
            UnloadImage(img);
            break;
        }
    }
  }

  int exitCode = (captureExportFailed || (verifyDir && storyResult != BAI_DAU_VERIFY_PASSED)) ? 1 : 0;
  if (autoTestMode) {
      AutoTest_PrintSummary();
      exitCode = AutoTest_GetExitCode();
  }
  if (visualVerifyMode) {
      exitCode = VisualVerify_GetExitCode();
  }

  if (VFXRecorder_IsRecording()) {
      VFXRecorder_Stop();
  }
  Wardrobe_SaveGlobal();

  GameScreen_Shutdown();
  UI_CharCreate_Shutdown();
  // Maps release owned meshes and restore environment hooks while their dependencies live.
  MapManager_Unload();
  UnloadTexture(globalParticleTex);
  UnloadTexture(testAtlasTex);
  ParticleManager_Unload();
  GranularSim_Unload();
  UnloadTrailSystem();
  DecalSystem_Unload();
  ScreenDistort_Unload();
  Volumetric_Unload();
  VolumetricClouds_Shutdown();
  FroxelFog_Shutdown();
  AtmosphereLUT_Shutdown();
  HiZ_Shutdown();
  ContactShadows_Shutdown();
  SSR_Shutdown();
  SSGI_Shutdown();
  ExposureHistogram_Shutdown();
  DoF_Shutdown();
  MotionBlur_Shutdown();
  ComputeSkinning_Shutdown();
  GpuSceneCull_Shutdown();
  LocalShadowAtlas_Shutdown();
  ClusteredLights_Shutdown();
  IBL_Shutdown();
  PostFX_Unload();
  VFX_Compose_UnloadRefraction();
  SceneTargets_Unload();
  LiquidSurface_Unload();
  LiquidMetaball3D_Unload();
  LiquidMesh_Unload();
  LiquidDroplets_Unload();
  LiquidFlow_Unload();
  Atmosphere_Unload();
  Wind_Unload();
  MetaballFX_Unload();
  UnloadSkillManager();
  DamageVolume_Unload();
  EmitterSystem_Unload();
  Audio_StopAllAndUnloadAliases();
  VFXModel_Unload();
  ModularSystem_Shutdown();
  ResourceManager_Unload();
  Net_Shutdown();
  Voice_Shutdown();
  StoryLoc_Shutdown();
  Audio_Shutdown();
  CloseWindow();

  return exitCode;
}

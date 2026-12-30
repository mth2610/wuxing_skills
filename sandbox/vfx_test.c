#include "vfx_test.h"
#include "sandbox/vfx_recorder.h"
#include <ctype.h>
#include "core/particles/gpu/particle_gpu_legacy.h"
#include "post_process/camera_fx.h"
#include "core/motion/motion_body.h"
#include "core/time_fx.h"   // TimeFX_RawDelta — headless captures pin dt; GetFrameTime does not
#include "sandbox/auto_test.h"
#include "sandbox/colour_probe.h"
#include "sandbox/fresnel_probe.h"
#include "sandbox/gradient_probe.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "core/decals/decal_system.h"
#include "core/particles/particle_system.h"
#include "post_process/screen_distort.h"
#include "core/trails/trail_system.h"
#include "core/vfx_light.h"
#include "post_process/post_fx.h"
#include "core/presets/vfx_presets.h"
#include "core/composition/visual_composer.h"
#include "core/material/material_system.h"
#include "skills/skill_helper.h"
#include "core/path_spline.h"
#include "core/ribbon_strip.h"
#include "core/liquid/liquid_medium.h"
#include "core/liquid/liquid_flow.h"
#include "maps/map_manager.h"
#include "environment/wind/wind_system.h"
#include "environment/volumetric/volumetric_fog.h"
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "sandbox/sandbox_core.h"
#include "ui/ui_wardrobe.h"

#define TEST_PATH_POINT_COUNT 16
static Vector3 s_testPathPoints[TEST_PATH_POINT_COUNT];
static bool s_hasTestPath = false;
#include "core/geometry/procedural_mesh_utils.h"
#include "core/resource_manager.h"
#include "sandbox/sandbox_core.h" // Sandbox_GetPlayerAgentId — CHARACTER AURA attaches to the real player agent
#include "rlgl.h"
#include "raymath.h"
#include "core/geometry/sdf_capsule.h"
#include "core/surface_material.h"
#include "core/gfx_quality.h"
#include "character/character_model.h"

// Messiah Engine Feature Demos (Items 2, 3, 4)
static bool    s_demoMeshDistortActive = false;
static float   s_demoMeshDistortTimer = 0.0f;
static Vector3 s_demoMeshDistortPos = {0};
static float   s_demoMeshDistortYaw = 0.0f;
static float   s_currentPlayerYaw = 0.0f;

void VFXTest_SetPlayerYaw(float yaw) {
    s_currentPlayerYaw = yaw;
}

static bool    s_demoSSSActive = false;
static float   s_demoSSSAngle = 0.0f;

static bool    s_demoMeshEmitterActive = false;
static int     s_demoMeshEmitterHandle = -1;
static Model   s_demoMeshEmitterModel = {0};

static bool    s_demoCatmullActive = false;
static float   s_demoCatmullTimer = 0.0f;
static Vector3 s_demoCatmullPos = {0};
static float   s_demoCatmullYaw = 0.0f;

static bool    s_demoIaidoActive = false;
static float   s_demoIaidoTimer = 0.0f;
static Vector3 s_demoIaidoPos = {0};
static float   s_demoIaidoYaw = 0.0f;
static bool    s_demoGuidingWindActive = false;
static float   s_demoGuidingWindTimer = 0.0f;
static Vector3 s_demoGuidingWindStartPos = {0};
static Vector3 s_demoGuidingWindTarget   = {0};
static int     s_demoGuidingWindCycle    = -1;
static Texture2D s_demoParticleTex = {0};

// Prefab Tester UI config
#define PREFAB_UI_X 20.0f
#define PREFAB_UI_Y 20.0f
#define PREFAB_BTN_W 140.0f
#define PREFAB_BTN_H 30.0f
#define PREFAB_BTN_SPACING 10.0f

typedef enum
{
    TEST_CAT_MESH = 0,
    TEST_CAT_NEWFX,
    TEST_CAT_COUNT
} PrefabTestCategory;

typedef enum
{
    NEWFX_CAT_FIRE = 0,
    NEWFX_CAT_WATER,
    NEWFX_CAT_WOOD,
    NEWFX_CAT_METAL,
    NEWFX_CAT_EARTH,
    NEWFX_CAT_TAIJI,
    NEWFX_CAT_COMMON,
    NEWFX_CAT_COUNT
} NewFXCategory;

static int s_testCategory = TEST_CAT_MESH;
static int s_testIndex = 0;
static bool s_isPlayingMesh = false;
static float s_meshTime = 0.0f;
static Vector3 s_prefabStartPos = {0};
static bool s_surfaceBurnHasAim = false;
static Vector3 s_surfaceBurnAim = {0};
static bool s_qiTransferHasAim = false;
static Vector3 s_qiTransferAim = {0};
/* Camera của khung hình, và cờ yêu cầu chụp. Việc chụp phải xảy ra SAU khi pass
 * 3D vẽ xong — LoadImageFromScreen giữa pass 3D bắt được một khung dở dang —
 * nên phím chỉ đặt cờ, còn ảnh do VFXTest_DrawHUD chụp. */
static Camera3D s_lastCam = {0};
static bool s_shotWanted = false;
static int s_shotSerial = 0;
static float s_shotRadius = 3.2f;

/* Mặc định HIỆN nhân vật để tiện test VFX và SSS/Aura trực tiếp trên model. */
static bool s_hideCharacterRef = false;
static bool VFXTest_IsNewFxNamed(const char *name);
bool VFXTest_ShouldHideCharacterRef(void)
{
    if (s_demoIaidoActive) return true;
    if (VFXTest_IsNewFxNamed("SILHOUETTE GLOW")) return true;
    if (VFXTest_IsNewFxNamed("IAIDO STANCE")) return true;
    if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL")) return !s_hideCharacterRef;
    return s_hideCharacterRef;
}

float VFXTest_GetPreferredCameraDistance(void)
{
    if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL"))
        return 4.4f;
    return 0.0f;
}

float VFXTest_GetPreferredCameraPitch(void)
{
    if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL"))
        return 10.3f;
    return 0.0f;
}

static Vector3 s_currentPlayerPos = {0};

static bool s_hideDebugOverlays = true;
bool VFXTest_ShouldHideDebugOverlays(void) { return s_hideDebugOverlays; }

/* Master switch — tabs, mesh/newfx buttons, FF/VF TEST circles, toggle/back
 * buttons, all of it. C/TAB/N/R above still work while this is on (they're
 * handled in UpdateAndHandleInput, not gated here), only the 2D drawing stops. */
static bool s_hideAllUI = false;

void VFXTest_SetCamera(Camera3D cam) { s_lastCam = cam; }

// Shared state for generated FOLLOWER fixtures. Every `.inl` gets one bench
// entry, and follower primaries get a stable transform/handle rather than being
// respawned every frame. The generator owns the per-entry details.
#define VFXTEST_FIXTURE_SLOTS 96
static Matrix s_vfxFixtureXf[VFXTEST_FIXTURE_SLOTS];
static int s_vfxFixtureHandle[VFXTEST_FIXTURE_SLOTS];
static float s_vfxFixtureLastTime[VFXTEST_FIXTURE_SLOTS];
static bool s_vfxFixturesReady = false;
static int s_gasShockwaveFixtureHandle;
// The tester supplies its current player model as a target only. The core mesh
// APIs take arbitrary Mesh/Model + Matrix and never query this state.
static Model s_meshParticleFixtureModel = {0};
static VFX_MeshParticleVariant s_meshParticleFixtureVariant = VFX_MESH_PARTICLE_VARIANT_PLASMA_WISP_STATIC;
static VFX_SmokeStyle s_smokeVolumeFixtureStyle = VFX_SMOKE_STYLE_ROIL;
static VFX_MeshSurfaceAuraVariant s_meshSurfaceAuraFixtureVariant = VFX_MESH_SURFACE_AURA_CYAN;
static VFX_SurfaceParticleRingVariant s_surfaceParticleRingFixtureVariant = VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_DUST;
static VFX_ImpactDustVariant s_impactDustFixtureVariant = VFX_IMPACT_DUST_VARIANT_SHADER_DUST;
static VFX_RuneCircleVariant s_runeCircleFixtureVariant = VFX_RUNE_PHAN_THIEN;
static TrailPresetId s_motionRibbonFixturePreset = MOTION_RIBBON_SWORD_COMET;
static VFX_MotionRibbonConfig s_liveMotionRibbonConfig;
static bool s_liveMotionRibbonConfigInit = false;
static const char *MotionRibbonFixturePresetName(TrailPresetId preset);
static VC_MaterialId MotionRibbonFixtureMaterial(TrailPresetId preset);
static float MotionRibbonFixtureLifetime(TrailPresetId preset);
static float MotionRibbonFixtureWidth(TrailPresetId preset);
static Vector3 MotionRibbon_EvaluateTrajectory(TrailPresetId preset, float t, Vector3 origin);
static VFX_FlameStyle s_ambientFireFixtureStyle = VFX_FLAME_STYLE_NIAGARA_ROIL;
static VFX_ShockwaveDesc s_shockwaveFixtureDesc;
static bool s_shockwaveFixtureDescInit = false;
static VFX_ShockwaveDesc *VFXTest_GetShockwaveDesc(void)
{
    if (!s_shockwaveFixtureDescInit) {
        s_shockwaveFixtureDesc = VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_SWORD_QI);
        s_shockwaveFixtureDescInit = true;
    }
    return &s_shockwaveFixtureDesc;
}
static VFX_ShieldDesc s_shieldFixtureDesc;
static bool s_shieldFixtureDescInit = false;
static VFX_ShieldDesc *VFXTest_GetShieldDesc(void)
{
    if (!s_shieldFixtureDescInit) {
        s_shieldFixtureDesc = VFX_Shield_DefaultDesc(VFX_SHIELD_PRESET_CHANKHI);
        s_shieldFixtureDescInit = true;
    }
    return &s_shieldFixtureDesc;
}
static VFX_WoodVineConfig   s_liveWoodVineConfig;
static VFX_WoodLeavesConfig s_liveWoodLeavesConfig;
static VFX_WoodFlowerConfig s_liveWoodFlowerConfig;
static VFX_WoodPetalConfig  s_liveWoodPetalConfig;
static bool                 s_liveWoodConfigsInit = false;
static VFX_GuidedMotionConfig s_liveGuidedMotionConfig;
static bool s_liveGuidedMotionConfigInit = false;
static int s_vfxDraggingInspectorSlider = -1; /* Parameter index being dragged by slider */
static bool s_guidedCaptureActive = false;
static int s_guidedCaptureRemaining, s_guidedCaptureFrame, s_guidedCaptureInterval;
static Vector3 s_guidedCaptureSource, s_guidedCaptureTarget;
static float s_guidedSwirlRatio;
static float s_guidedTurbulenceRatio;
static float s_guidedRatioReferenceSpeed = 1.0f;
static int s_guidedFixturePreset = 0;
static const char *s_guidedFixturePresetNames[] = {
    "Default guided motion", "Moving swirl", "Moving turbulence",
    "Catch free leaves", "Zero drag", "Stationary attraction",
    "Particles only", "Free trails", "Particles and trails",
    "Timed particles and trails", "Timed trails only",
    "Orbit trails", "Anchored silk", "Released silk",
    "Energy silk ribbon", "Smoke wisp ribbon", "Blade slash ribbon (Kiem Khi)", "Water stream ribbon",
    "Spline ribbon", "Guided curl ribbon",
    "Converge field (implosion)", "Blast field (explosion)",
    "Sphere tangent ring (90 deg)", "Radial needle blast (0 deg)",
    "Sword comet ribbon (Phi Kiem)", "Celestial silk ribbon (Tien Doi)",
    "Wood spiral ribbon (Linh Toan)", "Lightning ribbon (Loi Dien)",
    "Fire jet ribbon (Hoa Diem)", "Dragon Qi ribbon (Long Khi)",
    "Ink brush ribbon (Mac Tich)", "Talisman runes ribbon (Phu Van)",
    "Ice shard ribbon (Han Bang)", "Wind blade ribbon (Phong Nhan)",
    "Cross beam ribbon (Thap Tu)", "Demonic smoke ribbon (Ma Khi)",
    "Taiji ribbon (Thai Cuc)", "Galaxy nebula ribbon (Tinh Ha)",
    "Wisp ribbon", "Backdrop ribbon", "Magic plume ribbon",
    "Fire Tongue (Shader) stream", "Fire Puff (Shader) orbit ring",
    "Fire Roil (8x8 Flipbook) torrent", "Fire Tongue (8x8 Flipbook) converge",
    "Fireball (8x8 Flipbook) blast", "Ember Sparks (Stretched) airflow",
    "Plasma Wisps (8x8 Flipbook) vortex", "Dense Smoke (8x8 Flipbook) plume",
    "Dust Cloud (Shader) swirl"
};
#define VFXTEST_GUIDED_PRESET_COUNT 50


static void VFXTest_SetGuidedPreset(int preset)
{
    s_guidedFixturePreset = preset;
    s_liveGuidedMotionConfig = VFX_GuidedMotion_DefaultConfig();
    s_liveGuidedMotionConfigInit = true;
    if (preset == 1) {
        s_liveGuidedMotionConfig.swirlSpeed = 3.0f;
    } else if (preset == 2) {
        s_liveGuidedMotionConfig.turbulenceSpeed = 1.0f;
    } else if (preset == 3) {
        s_liveGuidedMotionConfig.count = 0;
        s_liveGuidedMotionConfig.trailCount = 0;
        s_liveGuidedMotionConfig.speed = 3.0f;
        s_liveGuidedMotionConfig.duration = 8.0f;
        s_liveGuidedMotionConfig.guideRadius = 1.2f;
        s_liveGuidedMotionConfig.maxForceNewtons = 0.4f;
        s_liveGuidedMotionConfig.swirlSpeed = 2.0f;
    } else if (preset == 4) {
        // Zero medium drag still permits explicitly authored Newton forces.
        s_liveGuidedMotionConfig.drag = 0.0f;
    } else if (preset == 5) {
        s_liveGuidedMotionConfig.formationRadius = 0.8f;
        s_liveGuidedMotionConfig.guideRadius = 1.2f;
    } else if (preset == 6) {
        s_liveGuidedMotionConfig.output = VFX_GUIDED_PARTICLES;
    } else if (preset == 7) {
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.trailMotion = VFX_GUIDED_TRAIL_MOTION_FIELD;
    } else if (preset == 8) {
        s_liveGuidedMotionConfig.output = VFX_GUIDED_BOTH;
    } else if (preset == 9 || preset == 10) {
        s_liveGuidedMotionConfig.output = preset == 10 ? VFX_GUIDED_TRAILS : VFX_GUIDED_BOTH;
        s_liveGuidedMotionConfig.count = 192;
        s_liveGuidedMotionConfig.trailCount = 8;
        s_liveGuidedMotionConfig.emitDuration = 1.5f;
    }
    if (preset >= 11 && preset <= 13) {
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.motionPattern = preset == 11 ? VFX_GUIDED_ORBIT : VFX_GUIDED_AIRFLOW;
        s_liveGuidedMotionConfig.speed = 2.0f;
        s_liveGuidedMotionConfig.swirlSpeed = preset == 11 ? 2.0f : 0.5f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.4f;
        s_liveGuidedMotionConfig.guideRadius = 3.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.05f;
        s_liveGuidedMotionConfig.massKg = 0.004f;
        s_liveGuidedMotionConfig.trailLength = 1.5f;
        s_liveGuidedMotionConfig.trailWidth = 0.1f;
        s_liveGuidedMotionConfig.trailNodes = 24;
        s_liveGuidedMotionConfig.count = 192;
        s_liveGuidedMotionConfig.trailCount = 8;
        s_liveGuidedMotionConfig.emitDuration = 1.5f;
        if (preset >= 12) {
            s_liveGuidedMotionConfig.trailCount = 1;
            s_liveGuidedMotionConfig.emitDuration = 0.0f;
            s_liveGuidedMotionConfig.trailWidth = 0.16f;
            s_liveGuidedMotionConfig.material = VC_MAT_WATER;
        }
    }
    if (preset >= 14 && preset <= 17) {
        static const int styles[] = {VFX_GUIDED_TRAIL_ENERGY_SILK,
            VFX_GUIDED_TRAIL_SMOKE_WISP, VFX_GUIDED_TRAIL_BLADE,
            VFX_GUIDED_TRAIL_WATER_STREAM};
        static const VC_MaterialId materials[] = {VC_MAT_LIGHTNING,
            VC_MAT_METAL, VC_MAT_FIRE, VC_MAT_WATER};
        static const TrailPresetId trailPresets[] = {MOTION_RIBBON_ENERGY_SILK,
            MOTION_RIBBON_SMOKE_WISP, MOTION_RIBBON_BLADE,
            MOTION_RIBBON_WATER_STREAM};
        s_motionRibbonFixturePreset = trailPresets[preset - 14];
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_AIRFLOW;
        s_liveGuidedMotionConfig.trailStyle = styles[preset - 14];
        s_liveGuidedMotionConfig.material = materials[preset - 14];
        s_liveGuidedMotionConfig.trailCount = 1;
        s_liveGuidedMotionConfig.emitDuration = 0.0f;
        s_liveGuidedMotionConfig.duration = 4.0f;
        s_liveGuidedMotionConfig.trailLength = 1.5f;
        s_liveGuidedMotionConfig.trailWidth = 0.18f;
        s_liveGuidedMotionConfig.trailNodes = 24;
        s_liveGuidedMotionConfig.speed = 0.5f;
        s_liveGuidedMotionConfig.swirlSpeed = 0.15f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.4f;
        s_liveGuidedMotionConfig.guideRadius = 4.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.05f;
        s_liveGuidedMotionConfig.massKg = 0.004f;
    }
    if (preset == 18 || preset == 19) {
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.trailMotion = VFX_GUIDED_TRAIL_MOTION_SPLINE;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_ROUTE;
        s_liveGuidedMotionConfig.trailStyle = VFX_GUIDED_TRAIL_ENERGY_SILK;
        s_liveGuidedMotionConfig.material = VC_MAT_LIGHTNING;
        s_liveGuidedMotionConfig.trailCount = 1;
        s_liveGuidedMotionConfig.emitDuration = 0.0f;
        s_liveGuidedMotionConfig.trailLength = 0.8f;
        s_liveGuidedMotionConfig.trailWidth = 0.18f;
        s_liveGuidedMotionConfig.trailNodes = 24;
        s_liveGuidedMotionConfig.speed = 2.0f;
        s_liveGuidedMotionConfig.swirlSpeed = 0.0f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.0f;
        s_liveGuidedMotionConfig.guidancePreset = GUIDE_TIGHT;
        s_liveGuidedMotionConfig.guideRadius = 0.8f;
        s_liveGuidedMotionConfig.formationRadius = 0.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.0f;
    }
    if (preset == 19) {
        s_liveGuidedMotionConfig.trailMotion = VFX_GUIDED_TRAIL_MOTION_GUIDED;
        s_liveGuidedMotionConfig.formationRadius = 0.15f;
        s_liveGuidedMotionConfig.guideRadius = 0.45f;
        s_liveGuidedMotionConfig.swirlSpeed = 1.2f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.6f;
    }
    if (preset == 20) {
        /* Converge field (implosion towards center) */
        s_liveGuidedMotionConfig.output = VFX_GUIDED_BOTH;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_CONVERGE;
        s_liveGuidedMotionConfig.trailAlign = VFX_GUIDED_TRAIL_ALIGN_RADIAL;
        s_liveGuidedMotionConfig.material = VC_MAT_LIGHTNING;
        s_liveGuidedMotionConfig.formationRadius = 2.4f;
        s_liveGuidedMotionConfig.guideRadius = 3.0f;
        s_liveGuidedMotionConfig.speed = 4.0f;
        s_liveGuidedMotionConfig.swirlSpeed = 2.5f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.5f;
        s_liveGuidedMotionConfig.count = 256;
        s_liveGuidedMotionConfig.trailCount = 8;
        s_liveGuidedMotionConfig.emitDuration = 1.2f;
        s_liveGuidedMotionConfig.duration = 3.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.0f;
    }
    if (preset == 21) {
        /* Blast field (radial explosion outward from center) */
        s_liveGuidedMotionConfig.output = VFX_GUIDED_BOTH;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_BLAST;
        s_liveGuidedMotionConfig.material = VC_MAT_FIRE;
        s_liveGuidedMotionConfig.formationRadius = 0.2f;
        s_liveGuidedMotionConfig.guideRadius = 3.5f;
        s_liveGuidedMotionConfig.speed = 8.0f;
        s_liveGuidedMotionConfig.swirlSpeed = 1.0f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 1.5f;
        s_liveGuidedMotionConfig.count = 320;
        s_liveGuidedMotionConfig.trailCount = 12;
        s_liveGuidedMotionConfig.emitDuration = 0.15f;
        s_liveGuidedMotionConfig.duration = 2.5f;
        s_liveGuidedMotionConfig.gravityScale = 0.2f;
    }
    if (preset == 22) {
        /* Sphere tangent ring (trails tangent to sphere surface, 90 deg) */
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_BLAST;
        s_liveGuidedMotionConfig.trailAlign = VFX_GUIDED_TRAIL_ALIGN_SURFACE;
        s_liveGuidedMotionConfig.trailAlignAngleDeg = 90.0f;
        s_liveGuidedMotionConfig.trailVelocityAngleDeg = 0.0f; /* pushed radially outward */
        s_liveGuidedMotionConfig.material = VC_MAT_WATER;
        s_liveGuidedMotionConfig.formationRadius = 1.2f;
        s_liveGuidedMotionConfig.guideRadius = 3.0f;
        s_liveGuidedMotionConfig.speed = 3.5f;
        s_liveGuidedMotionConfig.swirlSpeed = 0.5f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.0f;
        s_liveGuidedMotionConfig.trailCount = 16;
        s_liveGuidedMotionConfig.trailLength = 1.2f;
        s_liveGuidedMotionConfig.trailWidth = 0.14f;
        s_liveGuidedMotionConfig.emitDuration = 0.1f;
        s_liveGuidedMotionConfig.duration = 2.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.0f;
    }
    if (preset == 23) {
        /* Radial needle blast (trails aligned along radial normal, 0 deg) */
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_BLAST;
        s_liveGuidedMotionConfig.trailAlign = VFX_GUIDED_TRAIL_ALIGN_RADIAL;
        s_liveGuidedMotionConfig.trailAlignAngleDeg = 0.0f;
        s_liveGuidedMotionConfig.trailVelocityAngleDeg = 0.0f;
        s_liveGuidedMotionConfig.material = VC_MAT_LIGHTNING;
        s_liveGuidedMotionConfig.formationRadius = 0.5f;
        s_liveGuidedMotionConfig.guideRadius = 4.0f;
        s_liveGuidedMotionConfig.speed = 10.0f;
        s_liveGuidedMotionConfig.swirlSpeed = 0.0f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.0f;
        s_liveGuidedMotionConfig.trailCount = 20;
        s_liveGuidedMotionConfig.trailLength = 0.8f;
        s_liveGuidedMotionConfig.trailWidth = 0.06f;
        s_liveGuidedMotionConfig.emitDuration = 0.05f;
        s_liveGuidedMotionConfig.duration = 2.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.0f;
    }
    if (preset >= 24 && preset <= 40) {
        static const TrailPresetId trailPresets[] = {
            MOTION_RIBBON_SWORD_COMET,
            MOTION_RIBBON_SILK,
            MOTION_RIBBON_WOOD_SPIRAL,
            MOTION_RIBBON_LIGHTNING,
            MOTION_RIBBON_FIRE_JET,
            MOTION_RIBBON_DRAGON,
            MOTION_RIBBON_INK,
            MOTION_RIBBON_TALISMAN,
            MOTION_RIBBON_ICE_SHARD,
            MOTION_RIBBON_WIND_BLADE,
            MOTION_RIBBON_CROSS_BEAM,
            MOTION_RIBBON_DEMONIC,
            MOTION_RIBBON_TAIJI,
            MOTION_RIBBON_GALAXY,
            TRAIL_PRESET_WISP,
            TRAIL_PRESET_BACKDROP,
            TRAIL_PRESET_MAGIC
        };
        static const int trailStyles[] = {
            VFX_GUIDED_TRAIL_SWORD_COMET,
            VFX_GUIDED_TRAIL_SILK,
            VFX_GUIDED_TRAIL_WOOD_SPIRAL,
            VFX_GUIDED_TRAIL_LIGHTNING,
            VFX_GUIDED_TRAIL_FIRE_JET,
            VFX_GUIDED_TRAIL_DRAGON,
            VFX_GUIDED_TRAIL_INK,
            VFX_GUIDED_TRAIL_TALISMAN,
            VFX_GUIDED_TRAIL_ICE_SHARD,
            VFX_GUIDED_TRAIL_WIND_BLADE,
            VFX_GUIDED_TRAIL_CROSS_BEAM,
            VFX_GUIDED_TRAIL_DEMONIC,
            VFX_GUIDED_TRAIL_TAIJI,
            VFX_GUIDED_TRAIL_GALAXY,
            VFX_GUIDED_TRAIL_WISP,
            VFX_GUIDED_TRAIL_BACKDROP,
            VFX_GUIDED_TRAIL_MAGIC
        };
        int idx = preset - 24;
        TrailPresetId pId = trailPresets[idx];
        s_motionRibbonFixturePreset = pId;
        s_liveGuidedMotionConfig.output = VFX_GUIDED_TRAILS;
        s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_AIRFLOW;
        s_liveGuidedMotionConfig.trailStyle = trailStyles[idx];
        s_liveGuidedMotionConfig.material = MotionRibbonFixtureMaterial(pId);
        s_liveGuidedMotionConfig.trailCount = 1;
        s_liveGuidedMotionConfig.emitDuration = 0.0f;
        s_liveGuidedMotionConfig.duration = 4.0f;
        s_liveGuidedMotionConfig.trailLength = MotionRibbonFixtureLifetime(pId);
        s_liveGuidedMotionConfig.trailWidth = MotionRibbonFixtureWidth(pId);
        s_liveGuidedMotionConfig.trailNodes = 24;
        s_liveGuidedMotionConfig.speed = 0.5f;
        s_liveGuidedMotionConfig.swirlSpeed = 0.15f;
        s_liveGuidedMotionConfig.turbulenceSpeed = 0.4f;
        s_liveGuidedMotionConfig.guideRadius = 4.0f;
        s_liveGuidedMotionConfig.gravityScale = 0.05f;
        s_liveGuidedMotionConfig.massKg = 0.004f;
    }
    if (preset >= 41 && preset <= 49) {
        int styleIdx = preset - 40; /* VFX_GUIDED_PARTICLE_FLAME_TONGUE_SHADER .. DUST_CLOUD_SHADER */
        s_liveGuidedMotionConfig.particleStyle = styleIdx;
        s_liveGuidedMotionConfig.material = (styleIdx == VFX_GUIDED_PARTICLE_PLASMA_WISP) ? VC_MAT_LIGHTNING :
                                            (styleIdx == VFX_GUIDED_PARTICLE_DUST_CLOUD_SHADER) ? VC_MAT_EARTH : VC_MAT_FIRE;
        s_liveGuidedMotionConfig.gravityScale = 0.0f;
        s_liveGuidedMotionConfig.emitDuration = 2.0f;
        s_liveGuidedMotionConfig.duration = 3.0f;
        s_liveGuidedMotionConfig.particleLifetime = 0.85f;
        if (styleIdx == VFX_GUIDED_PARTICLE_FLAME_TONGUE_SHADER) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_BOTH;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_ROUTE;
            s_liveGuidedMotionConfig.trailStyle = VFX_GUIDED_TRAIL_FIRE_JET;
            s_liveGuidedMotionConfig.count = 120;
            s_liveGuidedMotionConfig.trailCount = 8;
            s_liveGuidedMotionConfig.particleRadius = 0.34f;
            s_liveGuidedMotionConfig.speed = 9.0f;
            s_liveGuidedMotionConfig.swirlSpeed = 6.5f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 3.5f;
        } else if (styleIdx == VFX_GUIDED_PARTICLE_FLAME_PUFF_SHADER) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_BOTH;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_ORBIT;
            s_liveGuidedMotionConfig.emissionShape = VFX_GUIDED_SOURCE_RING;
            s_liveGuidedMotionConfig.trailStyle = VFX_GUIDED_TRAIL_FIRE_JET;
            s_liveGuidedMotionConfig.trailAlign = VFX_GUIDED_TRAIL_ALIGN_SURFACE;
            s_liveGuidedMotionConfig.formationRadius = 2.6f;
            s_liveGuidedMotionConfig.guideRadius = 3.0f;
            s_liveGuidedMotionConfig.count = 110;
            s_liveGuidedMotionConfig.trailCount = 10;
            s_liveGuidedMotionConfig.particleRadius = 0.32f;
            s_liveGuidedMotionConfig.speed = 0.0f;
            s_liveGuidedMotionConfig.guidancePreset = GUIDE_TIGHT;
            s_liveGuidedMotionConfig.swirlSpeed = 4.8f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 1.6f;
        } else if (styleIdx == VFX_GUIDED_PARTICLE_FIRE_ROIL_FLIPBOOK) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_PARTICLES;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_ROUTE;
            s_liveGuidedMotionConfig.count = 64;
            s_liveGuidedMotionConfig.particleRadius = 0.45f;
            s_liveGuidedMotionConfig.speed = 7.5f;
            s_liveGuidedMotionConfig.swirlSpeed = 4.8f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 2.8f;
        } else if (styleIdx == VFX_GUIDED_PARTICLE_FIRE_TONGUE_FLIPBOOK) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_BOTH;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_CONVERGE;
            s_liveGuidedMotionConfig.emissionShape = VFX_GUIDED_SOURCE_RING;
            s_liveGuidedMotionConfig.despawnAtCenter = true;
            s_liveGuidedMotionConfig.trailStyle = VFX_GUIDED_TRAIL_DRAGON;
            s_liveGuidedMotionConfig.trailAlign = VFX_GUIDED_TRAIL_ALIGN_RADIAL;
            s_liveGuidedMotionConfig.formationRadius = 2.8f;
            s_liveGuidedMotionConfig.guideRadius = 3.2f;
            s_liveGuidedMotionConfig.count = 96;
            s_liveGuidedMotionConfig.trailCount = 12;
            s_liveGuidedMotionConfig.particleRadius = 0.30f;
            s_liveGuidedMotionConfig.speed = 3.2f;
            s_liveGuidedMotionConfig.swirlSpeed = 4.6f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 1.4f;
        } else if (styleIdx == VFX_GUIDED_PARTICLE_FIREBALL_FLIPBOOK) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_PARTICLES;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_BLAST;
            s_liveGuidedMotionConfig.formationRadius = 0.25f;
            s_liveGuidedMotionConfig.guideRadius = 3.2f;
            s_liveGuidedMotionConfig.count = 48;
            s_liveGuidedMotionConfig.emitDuration = 0.25f;
            s_liveGuidedMotionConfig.particleRadius = 0.42f;
            s_liveGuidedMotionConfig.speed = 6.0f;
            s_liveGuidedMotionConfig.swirlSpeed = 2.0f;
        } else if (styleIdx == VFX_GUIDED_PARTICLE_EMBER_SPARK) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_PARTICLES;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_AIRFLOW;
            s_liveGuidedMotionConfig.emissionShape = VFX_GUIDED_SOURCE_RING;
            s_liveGuidedMotionConfig.formationRadius = 2.4f;
            s_liveGuidedMotionConfig.guideRadius = 3.0f;
            s_liveGuidedMotionConfig.count = 180;
            s_liveGuidedMotionConfig.particleRadius = 0.06f;
            s_liveGuidedMotionConfig.speed = 4.5f;
            s_liveGuidedMotionConfig.swirlSpeed = 3.5f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 2.5f;
        } else if (styleIdx == VFX_GUIDED_PARTICLE_PLASMA_WISP) {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_PARTICLES;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_ORBIT;
            s_liveGuidedMotionConfig.emissionShape = VFX_GUIDED_SOURCE_RING;
            s_liveGuidedMotionConfig.formationRadius = 2.0f;
            s_liveGuidedMotionConfig.guideRadius = 2.5f;
            s_liveGuidedMotionConfig.count = 96;
            s_liveGuidedMotionConfig.particleRadius = 0.30f;
            s_liveGuidedMotionConfig.speed = 0.0f;
            s_liveGuidedMotionConfig.guidancePreset = GUIDE_TIGHT;
            s_liveGuidedMotionConfig.swirlSpeed = 5.5f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 2.0f;
        } else {
            s_liveGuidedMotionConfig.output = VFX_GUIDED_PARTICLES;
            s_liveGuidedMotionConfig.motionPattern = VFX_GUIDED_ROUTE;
            s_liveGuidedMotionConfig.count = 64;
            s_liveGuidedMotionConfig.particleRadius = 0.48f;
            s_liveGuidedMotionConfig.speed = 5.5f;
            s_liveGuidedMotionConfig.swirlSpeed = 3.0f;
            s_liveGuidedMotionConfig.turbulenceSpeed = 2.2f;
            s_liveGuidedMotionConfig.particleLifetime = 1.2f;
        }
    }
    s_guidedRatioReferenceSpeed = s_liveGuidedMotionConfig.speed > 0.00001f
        ? s_liveGuidedMotionConfig.speed : 1.0f;
    s_guidedSwirlRatio = s_liveGuidedMotionConfig.swirlSpeed / s_guidedRatioReferenceSpeed;
    s_guidedTurbulenceRatio = s_liveGuidedMotionConfig.turbulenceSpeed / s_guidedRatioReferenceSpeed;
}

/* UI edits couple authored speeds; the public composition remains absolute m/s. */
static int VFXTest_GuidedParameterEdited(const VFX_ParamDef *param, float before,
                                       VFX_ParamDef *params, int count, int max)
{
    VFX_GuidedMotionConfig *cfg = &s_liveGuidedMotionConfig;
    if (param->valPtr == &cfg->speed) {
        if (before > 0.00001f) {
            s_guidedSwirlRatio = cfg->swirlSpeed / before;
            s_guidedTurbulenceRatio = cfg->turbulenceSpeed / before;
        }
        cfg->swirlSpeed = s_guidedSwirlRatio * cfg->speed;
        cfg->turbulenceSpeed = s_guidedTurbulenceRatio * cfg->speed;
        if (cfg->speed > 0.00001f) s_guidedRatioReferenceSpeed = cfg->speed;
        return VFX_GuidedMotion_GetParams(cfg, params, max);
    }
    float reference = cfg->speed > 0.00001f ? cfg->speed : s_guidedRatioReferenceSpeed;
    if (param->valPtr == &cfg->swirlSpeed)
        s_guidedSwirlRatio = cfg->swirlSpeed / reference;
    else if (param->valPtr == &cfg->turbulenceSpeed)
        s_guidedTurbulenceRatio = cfg->turbulenceSpeed / reference;
    else if (param->valPtr == &cfg->trailAlign)
        return VFX_GuidedMotion_GetParams(cfg, params, max);
    return count;
}

static void VFXTest_MotionRibbonParameterEdited(const VFX_ParamDef *param)
{
    static int s_lastPreset = -1;
    bool presetChanged = false;
    if (param && param->valPtr == &s_liveMotionRibbonConfig.preset) {
        s_motionRibbonFixturePreset = (TrailPresetId)s_liveMotionRibbonConfig.preset;
        if (s_liveMotionRibbonConfig.preset != s_lastPreset) {
            presetChanged = true;
            s_liveMotionRibbonConfig.material = (int)MotionRibbonFixtureMaterial(s_motionRibbonFixturePreset);
            s_liveMotionRibbonConfig.width = MotionRibbonFixtureWidth(s_motionRibbonFixturePreset);
            s_liveMotionRibbonConfig.lifetime = MotionRibbonFixtureLifetime(s_motionRibbonFixturePreset);
            const TrailRecipe *rec = VFX_TrailGetPresetRecipe(s_motionRibbonFixturePreset);
            if (rec) {
                s_liveMotionRibbonConfig.hdrGain = rec->hdrGain;
                s_liveMotionRibbonConfig.bodyOpacity = rec->bodyOpacity;
                s_liveMotionRibbonConfig.rollRate = rec->rollRate;
                s_liveMotionRibbonConfig.rollSpeed = rec->rollSpeed;
                s_liveMotionRibbonConfig.driftY = rec->drift.y;
                s_liveMotionRibbonConfig.jitterAmp = rec->jitter.x;
                s_liveMotionRibbonConfig.widthTaper = rec->widthProf.x;
            }
            s_lastPreset = s_liveMotionRibbonConfig.preset;
        }
    } else {
        s_motionRibbonFixturePreset = (TrailPresetId)s_liveMotionRibbonConfig.preset;
    }
    VFX_TrailApplyMotionConfig(&s_liveMotionRibbonConfig);
    if ((!param || param->valPtr != &s_liveMotionRibbonConfig.preset || presetChanged) &&
        VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL") && s_vfxFixtureHandle[s_testIndex] >= 0) {
        VFX_KillTrail(s_vfxFixtureHandle[s_testIndex]);
        s_vfxFixtureHandle[s_testIndex] = -1;
    }
}

static void VFXTest_InitGuidedConfig(void)
{
    if (!s_liveGuidedMotionConfigInit) {
        // Deterministic capture selection; Shift+, / Shift+. selects interactively.
        const char *capturePreset = getenv("WUXING_GUIDED_PRESET");
        int preset = capturePreset ? atoi(capturePreset) : 0;
        if (preset < 0 || preset >= VFXTEST_GUIDED_PRESET_COUNT) preset = 0;
        VFXTest_SetGuidedPreset(preset);
    }
}

static float VFXTest_GuidedCaptureFloat(const char *name, float fallback, float lo, float hi)
{
    const char *text = getenv(name);
    if (!text || !*text) return fallback;
    char *end = NULL;
    float value = strtof(text, &end);
    if (end == text || *end || !isfinite(value) || value < lo || value > hi) {
        TraceLog(LOG_WARNING, "%s: expected a finite value in [%g, %g]", name, (double)lo, (double)hi);
        return fallback;
    }
    return value;
}

#define VFXTEST_GUIDED_FRAME_COUNT 16
typedef struct {
    MotionFrameHandle frame;
    Vector3 position, velocity, origin;
    float age;
    bool active, release, kinematic;
} VFXTest_GuidedFrame;
static VFXTest_GuidedFrame s_guidedFrames[VFXTEST_GUIDED_FRAME_COUNT];

static void VFXTest_ClearGuidedFrames(void)
{
    for (int i = 0; i < VFXTEST_GUIDED_FRAME_COUNT; ++i) {
        if (s_guidedFrames[i].frame) MotionFrame_Destroy(s_guidedFrames[i].frame);
        s_guidedFrames[i] = (VFXTest_GuidedFrame){0};
    }
}

static void VFXTest_UpdateGuidedFrames(float dt)
{
    if (!isfinite(dt) || dt <= 0.0f) return;
    const MotionBodyProfile stone = {.inverseMassKg = 1.0f, .gravityScale = 1.0f};
    for (int i = 0; i < VFXTEST_GUIDED_FRAME_COUNT; ++i) {
        VFXTest_GuidedFrame *f = &s_guidedFrames[i];
        if (!f->active) continue;
        f->age += dt;
        if (f->age >= 4.0f) {
            if (f->frame) MotionFrame_Destroy(f->frame);
            *f = (VFXTest_GuidedFrame){0};
            continue;
        }
        if (f->frame && f->release && f->age >= 1.2f) {
            MotionFrame_Destroy(f->frame);
            f->frame = 0;
        }
        if (f->kinematic) {
            /* External emitter motion matches MOTION RIBBON TRAIL. Only the
             * anchor is prescribed; the ribbon nodes remain Motion receivers. */
            f->position = MotionRibbon_EvaluateTrajectory(s_motionRibbonFixturePreset, f->age * 1.35f, f->origin);
            if (f->frame)
                MotionFrame_Update(f->frame, MatrixTranslate(f->position.x,
                    f->position.y, f->position.z), dt, false);
            continue;
        }
        int steps = (int)ceilf(dt * 120.0f);
        if (steps > 120) steps = 120;
        float h = dt / (float)steps;
        for (int j = 0; j < steps; ++j) {
            f->velocity = MotionBody_AdvanceVelocity(f->velocity, &stone,
                (Vector3){0}, (Vector3){0}, (Vector3){0}, h);
            f->position = Vector3Add(f->position, Vector3Scale(f->velocity, h));
            if (f->position.y < 0.2f) {
                f->position.y = 0.2f;
                f->velocity = (Vector3){0};
            }
        }
        if (f->frame)
            MotionFrame_Update(f->frame, MatrixTranslate(f->position.x,
                f->position.y, f->position.z), dt, false);
    }
}

static void VFXTest_FireGuidedMotion(Vector3 source, Vector3 target)
{
    VFXTest_InitGuidedConfig();
    s_isPlayingMesh = true;
    VFX_GuidedMotionConfig cfg = s_liveGuidedMotionConfig;
    if (s_guidedCaptureActive) {
        float flowLimit = fmaxf(24.0f, 2.0f * cfg.speed);
        cfg.turbulenceSpeed = VFXTest_GuidedCaptureFloat("WUXING_GUIDED_TURBULENCE", cfg.turbulenceSpeed, 0.0f, flowLimit);
        cfg.swirlSpeed = VFXTest_GuidedCaptureFloat("WUXING_GUIDED_SWIRL", cfg.swirlSpeed, -flowLimit, flowLimit);
        TraceLog(LOG_INFO, "GUIDED MOTION capture: turbulence=%g m/s, swirl=%g m/s",
                 (double)cfg.turbulenceSpeed, (double)cfg.swirlSpeed);
    }
    /* Match the swept reference's origin for fixed-camera material captures. */
    if (s_guidedCaptureActive && ((s_guidedFixturePreset >= 14 && s_guidedFixturePreset <= 17) ||
                                  (s_guidedFixturePreset >= 24 && s_guidedFixturePreset <= 40)))
        source = s_prefabStartPos;
    cfg.source = source;
    cfg.target = s_guidedFixturePreset == 5 ? source : target;
    if (s_guidedCaptureActive) {
        s_guidedCaptureSource = cfg.source;
        s_guidedCaptureTarget = cfg.target;
    }
    if (s_guidedFixturePreset == 3) {
        VFX_WoodLeavesConfig leaves = VFX_WoodLeaves_DefaultConfig();
        Vector3 leafCenter = Vector3Add(Vector3Lerp(source, target, 0.40f), (Vector3){0.0f, 0.45f, 0.0f});
        VFX_Foliage_SpawnFreeLeaves(leafCenter,
                                  0.45f, 80, leaves.mass, leaves.style);
    }
    VFXTest_GuidedFrame *anchor = NULL;
    if ((s_guidedFixturePreset >= 12 && s_guidedFixturePreset <= 17) ||
        (s_guidedFixturePreset >= 24 && s_guidedFixturePreset <= 40)) {
        for (int i = 0; i < VFXTEST_GUIDED_FRAME_COUNT; ++i)
            if (!s_guidedFrames[i].active) { anchor = &s_guidedFrames[i]; break; }
        if (!anchor) {
            TraceLog(LOG_WARNING, "GUIDED MOTION: anchor pool exhausted");
            return;
        }
        bool kinematic = (s_guidedFixturePreset >= 14 && s_guidedFixturePreset <= 17) ||
                         (s_guidedFixturePreset >= 24 && s_guidedFixturePreset <= 40);
        Vector3 initial = kinematic ? Vector3Add(source, (Vector3){0.0f, 1.5f, 2.1f}) : source;
        MotionFrameHandle frame = MotionFrame_Create(MatrixTranslate(initial.x, initial.y, initial.z));
        if (!frame) return;
        *anchor = (VFXTest_GuidedFrame){.frame = frame, .position = initial, .origin = source, .kinematic = kinematic,
            .velocity = {1.2f, 4.0f, 0.0f}, .active = true,
            .release = s_guidedFixturePreset == 13};
        cfg.frame = frame;
        cfg.trailAttachment = frame;
        cfg.source = (Vector3){0};
        cfg.target = (Vector3){1.0f, 0.0f, 0.0f};
    }
    TraceLog(LOG_INFO, "GUIDED MOTION: %s", s_guidedFixturePresetNames[s_guidedFixturePreset]);
    if (VFX_ComposeGuidedMotionEx(&cfg) == MOTION_FIELD_INVALID) {
        TraceLog(LOG_WARNING, "GUIDED MOTION: cast rejected (invalid configuration or exhausted field/emitter pool)");
        if (anchor) {
            MotionFrame_Destroy(anchor->frame);
            *anchor = (VFXTest_GuidedFrame){0};
        }
    }
}

static int VFXTest_GuidedCaptureInt(const char *name, int fallback, int lo, int hi)
{
    const char *text = getenv(name);
    if (!text || !*text) return fallback;
    char *end = NULL;
    long value = strtol(text, &end, 10);
    if (end == text || *end || value < lo || value > hi) {
        TraceLog(LOG_WARNING, "%s: expected an integer in [%d, %d]", name, lo, hi);
        return fallback;
    }
    return (int)value;
}

static void VFXTest_BeginGuidedCaptureRepeats(void)
{
    s_guidedCaptureRemaining = 0;
    s_guidedCaptureFrame = 0;
    if (!VFXTest_IsNewFxNamed("GUIDED MOTION")) return;
    int casts = VFXTest_GuidedCaptureInt("WUXING_GUIDED_CASTS", 1, 1, 16);
    s_guidedCaptureInterval = VFXTest_GuidedCaptureInt("WUXING_GUIDED_CAST_INTERVAL_FRAMES", 6, 1, 120);
    s_guidedCaptureRemaining = casts - 1;
    TraceLog(LOG_INFO, "GUIDED MOTION capture: casts=%d interval_frames=%d particles_per_cast=%d trails_per_cast=%d",
             casts, s_guidedCaptureInterval,
             s_liveGuidedMotionConfig.output == VFX_GUIDED_TRAILS ? 0 : s_liveGuidedMotionConfig.count,
             s_liveGuidedMotionConfig.output == VFX_GUIDED_PARTICLES ? 0 : s_liveGuidedMotionConfig.trailCount);
}

static void VFXTest_UpdateGuidedCaptureRepeats(void)
{
    if (s_guidedCaptureRemaining <= 0) return;
    if (!VFXTest_IsNewFxNamed("GUIDED MOTION")) {
        s_guidedCaptureRemaining = 0;
        return;
    }
    if (++s_guidedCaptureFrame % s_guidedCaptureInterval != 0) return;
    --s_guidedCaptureRemaining;
    s_guidedCaptureActive = true;
    VFXTest_FireGuidedMotion(s_guidedCaptureSource, s_guidedCaptureTarget);
    s_guidedCaptureActive = false;
    TraceLog(LOG_INFO, "GUIDED MOTION capture repeat: frame=%d remaining=%d",
             s_guidedCaptureFrame, s_guidedCaptureRemaining);
}
// @gen:newfx_guided_state end


#define VFX_TEST_MAX_INSPECTOR_PARAMS 32
static VFX_ParamDef s_inspectorParams[VFX_TEST_MAX_INSPECTOR_PARAMS];
static int          s_inspectorParamCount = 0;
static int          s_inspectorSelectedParam = 0;
static int          s_lastInspectedFixtureIndex = -999;
static bool         s_vfxAnimationPaused = false;

static VFX_VolumeTrailConfig s_liveVolumeTrailConfig;
static bool s_liveVolumeTrailConfigInit = false;
static bool s_volumeTrailPreviewReleased = false;
static double s_volumeTrailPreviewTime = 0.0;

static void VFXTest_InitLiveConfigs(void)
{
    if (!s_liveVolumeTrailConfigInit) {
        s_liveVolumeTrailConfig = VFX_VolumeTrail_DefaultConfig();
        s_liveVolumeTrailConfigInit = true;
    }
    if (!s_liveMotionRibbonConfigInit) {
        s_liveMotionRibbonConfig = VFX_MotionRibbon_DefaultConfig();
        s_liveMotionRibbonConfig.preset = (int)s_motionRibbonFixturePreset;
        s_liveMotionRibbonConfig.material = (int)MotionRibbonFixtureMaterial(s_motionRibbonFixturePreset);
        s_liveMotionRibbonConfigInit = true;
    }
    if (s_liveWoodConfigsInit) return;
    s_liveWoodVineConfig = VFX_WoodVine_DefaultConfig();
    s_liveWoodLeavesConfig = VFX_WoodLeaves_DefaultConfig();
    s_liveWoodFlowerConfig = VFX_WoodFlower_DefaultConfig();
    s_liveWoodPetalConfig  = VFX_WoodPetal_DefaultConfig();
    s_liveWoodLeavesConfig.attached = true;
    s_liveWoodFlowerConfig.attached = true;
    s_liveWoodConfigsInit = true;
}

static void VFXTest_RefreshInspectorParams(bool force)
{
    VFXTest_InitLiveConfigs();

    if (!force && s_testIndex == s_lastInspectedFixtureIndex)
        return;
    s_lastInspectedFixtureIndex = s_testIndex;
    s_inspectorSelectedParam = 0;
    s_inspectorParamCount = 0;

// @gen:newfx_guided_inspector begin
    if (VFXTest_IsNewFxNamed("GUIDED MOTION")) {
        VFXTest_InitGuidedConfig();
        s_inspectorParamCount = VFX_GuidedMotion_GetParams(&s_liveGuidedMotionConfig,
                                                          s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
// @gen:newfx_guided_inspector end

    if (VFXTest_IsNewFxNamed("WOOD VINE"))
    {
        s_inspectorParamCount = VFX_WoodVine_GetParams(&s_liveWoodVineConfig, s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("WOOD LEAVES"))
    {
        s_inspectorParamCount = VFX_WoodLeaves_GetParams(&s_liveWoodLeavesConfig, s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("WOOD FLOWER"))
    {
        s_inspectorParamCount = VFX_WoodFlower_GetParams(&s_liveWoodFlowerConfig, s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("WOOD PETALS"))
    {
        s_inspectorParamCount = VFX_WoodPetals_GetParams(&s_liveWoodPetalConfig, s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL"))
    {
        if (!s_liveMotionRibbonConfigInit) {
            s_liveMotionRibbonConfig = VFX_MotionRibbon_DefaultConfig();
            s_liveMotionRibbonConfigInit = true;
        }
        s_liveMotionRibbonConfig.preset = (int)s_motionRibbonFixturePreset;
        s_inspectorParamCount = VFX_MotionRibbon_GetParams(&s_liveMotionRibbonConfig, s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SWEEP SLASH"))
    {
        s_inspectorParamCount = VFX_Slash_GetParams(VFX_Slash_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("PIERCING THRUST"))
    {
        s_inspectorParamCount = VFX_Slash_GetParams(VFX_Slash_GetThrustLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL"))
    {
        s_inspectorParamCount = VFX_VolumeTrail_GetParams(&s_liveVolumeTrailConfig,
                                                        s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("GUIDED FIRE"))
    {
        s_inspectorParamCount = VFX_Fire_GetParams(VFX_Fire_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("GAS SHOCKWAVE"))
    {
        s_inspectorParamCount = VFX_GasShockwave_GetParams(VFX_GasShockwave_GetLiveConfig(),
                                                         s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SHOCKWAVE"))
    {
        s_inspectorParamCount = VFX_Shockwave_GetParams(VFXTest_GetShockwaveDesc(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("RUNE CIRCLE"))
    {
        s_inspectorParamCount = VFX_RuneCircle_GetParams(VFX_RuneCircle_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SHIELD SHELL"))
    {
        s_inspectorParamCount = VFX_Shield_GetParams(VFXTest_GetShieldDesc(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("GUIDED EARTH"))
    {
        s_inspectorParamCount = VFX_GuidedEarth_GetParams(VFX_GuidedEarth_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("GRANULAR FLOW"))
    {
        s_inspectorParamCount = VFX_Granular_GetParams(VFX_Granular_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("TALISMAN"))
    {
        s_inspectorParamCount = VFX_Talisman_GetParams(VFX_Talisman_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("GUIDED LIQUID"))
    {
        s_inspectorParamCount = VFX_GuidedLiquid_GetParams(VFX_GuidedLiquid_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("WATER DRAGON"))
    {
        s_inspectorParamCount = VFX_WaterDragon_GetParams(VFX_WaterDragon_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("WATER SPLASH"))
    {
        s_inspectorParamCount = VFX_WaterSplash_GetParams(VFX_WaterSplash_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("WATER DROPLETS"))
    {
        s_inspectorParamCount = VFX_WaterDroplets_GetParams(VFX_WaterDroplets_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("TSUNAMI SWE"))
    {
        s_inspectorParamCount = VFX_Tsunami_GetParams(VFX_Tsunami_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("MIST VEIL"))
    {
        s_inspectorParamCount = VFX_MistVeil_GetParams(VFX_MistVeil_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("ICE CRYSTAL"))
    {
        s_inspectorParamCount = VFX_IceCrystal_GetParams(VFX_IceCrystal_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SEISMIC WAVE"))
    {
        s_inspectorParamCount = VFX_SeismicWave_GetParams(VFX_SeismicWave_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("STONE PILLAR"))
    {
        s_inspectorParamCount = VFX_EarthSpike_GetParams(VFX_EarthSpike_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("FISSURE STREAK"))
    {
        s_inspectorParamCount = VFX_EarthCrack_GetParams(VFX_EarthCrack_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("MARTIAL ENV BURST"))
    {
        s_inspectorParamCount = VFX_MartialEnvBurst_GetParams(VFX_MartialEnvBurst_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("OPTICAL FLARE"))
    {
        s_inspectorParamCount = VFX_OpticalFlare_GetParams(VFX_OpticalFlare_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("MARTIAL SHOCK CONE"))
    {
        s_inspectorParamCount = VFX_MartialShockCone_GetParams(VFX_MartialShockCone_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("INK SPREAD"))
    {
        s_inspectorParamCount = VFX_InkSpread_GetParams(VFX_InkSpread_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("QI STRAND VEIL"))
    {
        s_inspectorParamCount = VFX_QiStrands_GetParams(VFX_QiStrands_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("STRIKE BEAM"))
    {
        s_inspectorParamCount = VFX_StrikeBeam_GetParams(VFX_StrikeBeam_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("TAIJI MOTES"))
    {
        s_inspectorParamCount = VFX_TaijiMotes_GetParams(VFX_TaijiMotes_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("PALM SEAL"))
    {
        s_inspectorParamCount = VFX_PalmSeal_GetParams(VFX_PalmSeal_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VENOM MIASMA"))
    {
        s_inspectorParamCount = VFX_VenomMiasma_GetParams(VFX_VenomMiasma_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VENOM SPORE CLOUD"))
    {
        s_inspectorParamCount = VFX_VenomSpore_GetParams(VFX_VenomSpore_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VENOM SKULL"))
    {
        s_inspectorParamCount = VFX_VenomSkull_GetParams(VFX_VenomSkull_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VENOM BUBBLES"))
    {
        s_inspectorParamCount = VFX_VenomBubbles_GetParams(VFX_VenomBubbles_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("POLLEN BURST"))
    {
        s_inspectorParamCount = VFX_PollenBurst_GetParams(VFX_PollenBurst_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("METEOR DIVE CONE"))
    {
        s_inspectorParamCount = VFX_MeteorDiveCone_GetParams(VFX_MeteorDiveCone_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("FIRE RING BLADE"))
    {
        s_inspectorParamCount = VFX_FireRingBlade_GetParams(VFX_FireRingBlade_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SOLAR ORBIT FLARES"))
    {
        s_inspectorParamCount = VFX_SolarOrbitFlares_GetParams(VFX_SolarOrbitFlares_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("FROST ECHO"))
    {
        s_inspectorParamCount = VFX_FrostEcho_GetParams(VFX_FrostEcho_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("ICE SWORD ARRAY"))
    {
        s_inspectorParamCount = VFX_IceSwordArray_GetParams(VFX_IceSwordArray_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("RIBBON BURST"))
    {
        s_inspectorParamCount = VFX_RibbonBurst_GetParams(VFX_RibbonBurst_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("PARTICLE RING"))
    {
        s_inspectorParamCount = VFX_ParticleRing_GetParams(VFX_ParticleRing_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("IMPACT DUST"))
    {
        s_inspectorParamCount = VFX_ImpactDust_GetParams(VFX_ImpactDust_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("GROUND PULSE"))
    {
        s_inspectorParamCount = VFX_GroundPulse_GetParams(VFX_GroundPulse_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SWORD FAN ARC"))
    {
        s_inspectorParamCount = VFX_SwordFan_GetParams(VFX_SwordFan_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("QI SWORD ORBIT"))
    {
        s_inspectorParamCount = VFX_QiSwordOrbit_GetParams(VFX_QiSwordOrbit_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("TEN RINGS"))
    {
        s_inspectorParamCount = VFX_TenRings_GetParams(VFX_TenRings_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SURFACE FREEZE"))
    {
        s_inspectorParamCount = VFX_SurfaceFreeze_GetParams(VFX_SurfaceFreeze_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("SURFACE BURN"))
    {
        s_inspectorParamCount = VFX_SurfaceBurn_GetParams(VFX_SurfaceBurn_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("COLD AIRFLOW"))
    {
        s_inspectorParamCount = VFX_ColdAirflow_GetParams(VFX_ColdAirflow_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI CHARGE"))
    {
        s_inspectorParamCount = VFX_VolumetricQiCharge_GetParams(VFX_VolumetricQiCharge_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VOLUMETRIC ENERGY BURST"))
    {
        s_inspectorParamCount = VFX_VolumetricEnergyBurst_GetParams(VFX_VolumetricEnergyBurst_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("RAYMARCH SHOCKWAVE"))
    {
        s_inspectorParamCount = VFX_RaymarchShockwave_GetParams(VFX_RaymarchShockwave_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER"))
    {
        s_inspectorParamCount = VFX_VolumetricQiTransfer_GetParams(VFX_VolumetricQiTransfer_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE"))
    {
        s_inspectorParamCount = VFX_ArcaneNode_GetParams(VFX_ArcaneNode_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
}

static inline float VFXTest_Smoothstep(float e0, float e1, float x)
{
    float t = (x - e0) / (e1 - e0);
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    return t * t * (3.0f - 2.0f * t);
}

static VFX_WoodVineConfig VFXTest_BuildWoodVineConfig(Vector3 startPos, Vector3 playerPos, float meshTime)
{
    VFXTest_InitLiveConfigs();
    VFX_WoodVineConfig cfg = s_liveWoodVineConfig;
    cfg.startPos = startPos;

    bool nearPlayer = (Vector3Distance(startPos, playerPos) > 0.05f && Vector3Distance(startPos, playerPos) < 2.5f);
    cfg.targetPos = nearPlayer ? playerPos : Vector3Add(startPos, (Vector3){0.0f, 2.2f, 0.0f});
    cfg.targetRadius = nearPlayer ? 0.38f : 0.0f;
    cfg.targetHeight = 1.8f;
    cfg.length = 3.2f;
    cfg.baseRadius = 0.09f;
    cfg.swayAmp = 0.05f;
    cfg.coilRadius = 0.35f;
    cfg.coilTurns = 2.4f;
    cfg.castShadow = true;
    cfg.seed = 98765;

    // -------------------------------------------------------------------------
    // WUXING WOOD VINE TEST TIMELINE (Total 6.0 seconds per cycle)
    // Phase 1 (0.0s -> 1.6s): Mọc lên (Sprouting & climbing growth)
    // Phase 2 (1.6s -> 2.6s): Trưởng thành & đứng im 1s (Mature stand: inspect bark & thorns)
    // Phase 3 (2.6s -> 5.0s): Phản ứng nguyên tố (Water: lá & hoa; Metal: rụng đứt; Fire: cháy tro)
    // Phase 4 (5.0s -> 6.0s): Hòa hoãn rút lui / reset
    // -------------------------------------------------------------------------
    float cycleT = fmodf(meshTime, 6.0f);
    cfg.sapPhase = meshTime * 2.0f;
    if (cfg.variant == WOOD_VINE_VARIANT_BAMBOO)
    {
        // Expose the loaded bow and its release in profile, clear of the player.
        cfg.startPos = Vector3Add(startPos, (Vector3){0.38f, 0.85f, 0.0f});
        cfg.targetPos = Vector3Add(cfg.startPos, (Vector3){2.6f, 0.36f, 0.0f});
        cfg.targetRadius = 0.0f;
        cfg.combo = WOOD_VINE_COMBO_BARE_STEM;
        const float release = VFXTest_Smoothstep(1.9f, 2.1f, cycleT);
        cfg.bambooBend = (Vector3){0.0f, 0.65f * (1.0f - release), 0.0f};
    }

    if (cycleT < 1.6f)
    {
        // Phase 1: Mọc lên
        cfg.growth = VFXTest_Smoothstep(0.0f, 1.6f, cycleT);
        cfg.waterFactor = 0.0f;
        cfg.severArc = 1.0f;
        cfg.wither = 0.0f;
        cfg.fireFactor = 0.0f;
    }
    else if (cycleT < 2.6f)
    {
        // Phase 2: Trưởng thành & đứng im 1s (lá và hoa chưa nở để nhìn rõ thân cành!)
        cfg.growth = 1.0f;
        cfg.waterFactor = 0.0f;
        cfg.severArc = 1.0f;
        cfg.wither = 0.0f;
        cfg.fireFactor = 0.0f;
    }
    else if (cycleT < 5.0f)
    {
        // Phase 3: Phản ứng nguyên tố
        cfg.growth = 1.0f;
        float rxnSmooth = VFXTest_Smoothstep(2.6f, 5.0f, cycleT);

        switch (cfg.reaction)
        {
            case WOOD_REACTION_WATER: // Thủy sinh Mộc: Tưới nước -> nở lá -> nở hoa
                cfg.waterFactor = rxnSmooth;
                cfg.severArc = 1.0f;
                cfg.wither = 0.0f;
                cfg.fireFactor = 0.0f;
                break;
            case WOOD_REACTION_METAL: // Kim khắc Mộc: Chém đứt -> rụng rơi
                cfg.severArc = 0.55f;
                cfg.wither = rxnSmooth * 0.70f;
                cfg.waterFactor = 0.0f;
                cfg.fireFactor = 0.0f;
                break;
            case WOOD_REACTION_FIRE:  // Hỏa thiêu Mộc: Bốc cháy -> hóa tro
                cfg.fireFactor = rxnSmooth;
                cfg.wither = (rxnSmooth > 0.15f) ? ((rxnSmooth - 0.15f) / 0.85f) : 0.0f;
                cfg.severArc = 1.0f;
                cfg.waterFactor = 0.0f;
                break;
            case WOOD_REACTION_NORMAL:
            default:
                cfg.waterFactor = 0.0f;
                cfg.severArc = 1.0f;
                cfg.wither = 0.0f;
                cfg.fireFactor = 0.0f;
                break;
        }
    }
    else
    {
        // Phase 4: Hòa hoãn rút lui / reset
        float exitSmooth = 1.0f - VFXTest_Smoothstep(5.0f, 6.0f, cycleT);
        cfg.growth = exitSmooth;
        if (cfg.reaction == WOOD_REACTION_WATER) {
            cfg.waterFactor = exitSmooth;
            cfg.severArc = 1.0f;
        } else if (cfg.reaction == WOOD_REACTION_METAL) {
            cfg.severArc = 0.55f;
            cfg.wither = 0.70f;
        } else if (cfg.reaction == WOOD_REACTION_FIRE) {
            cfg.fireFactor = exitSmooth;
            cfg.wither = 1.0f;
            cfg.severArc = 1.0f;
        } else {
            cfg.severArc = 1.0f;
        }
    }

    return cfg;
}

static VFX_WoodLeavesConfig VFXTest_BuildWoodLeavesConfig(Vector3 startPos, Vector3 playerPos, float meshTime)
{
    (void)playerPos;
    VFXTest_InitLiveConfigs();
    VFX_WoodLeavesConfig cfg = s_liveWoodLeavesConfig;
    cfg.origin = Vector3Add(startPos, (Vector3){0.0f, 1.35f, 0.0f});
    cfg.radius = 1.4f;
    cfg.count = 80;
    cfg.seed = 12345;

    static VFX_BotanicalSocket s_testLeafSockets[10];
    // Elegant eye-level fan branch facing camera, dynamically rooted at startPos
    for (int i = 0; i < 10; i++) {
        float t = (float)i / 9.0f;
        float ang = (t - 0.5f) * 1.6f;
        float r = 0.28f + t * 0.18f;
        s_testLeafSockets[i].pos = Vector3Add(startPos, (Vector3){ sinf(ang) * r, 1.15f + t * 0.40f, cosf(ang) * 0.15f });
        s_testLeafSockets[i].normal = Vector3Normalize((Vector3){ sinf(ang) * 0.6f, 0.40f, 0.90f });
        s_testLeafSockets[i].tangent = (Vector3){ cosf(ang), 0.7f, -sinf(ang) * 0.3f };
        s_testLeafSockets[i].arc = t;
        s_testLeafSockets[i].stemRadius = 0.035f;
    }

    float cycleT = fmodf(meshTime, 4.0f);
    cfg.growth = (cycleT < 2.6f) ? VFXTest_Smoothstep(0.0f, 1.8f, cycleT)
               : (cycleT < 3.5f ? 1.0f : (1.0f - VFXTest_Smoothstep(3.5f, 4.0f, cycleT)));

    if (cfg.attached)
    {
        cfg.sockets = s_testLeafSockets;
        cfg.socketCount = 10;
    }
    return cfg;
}

static VFX_WoodFlowerConfig VFXTest_BuildWoodFlowerConfig(Vector3 startPos, Vector3 playerPos, float meshTime)
{
    (void)playerPos;
    VFXTest_InitLiveConfigs();
    VFX_WoodFlowerConfig cfg = s_liveWoodFlowerConfig;
    cfg.origin = Vector3Add(startPos, (Vector3){0.0f, 1.35f, 0.0f});
    cfg.radius = 1.2f;
    cfg.count = 64;
    cfg.mass = 0.002f;
    cfg.size = 0.22f;
    cfg.seed = 54321;

    static VFX_BotanicalSocket s_testFlowerSockets[5];
    // Central Hero Flower facing camera, dynamically rooted at startPos
    s_testFlowerSockets[0].pos = Vector3Add(startPos, (Vector3){0.0f, 1.35f, 0.0f});
    s_testFlowerSockets[0].normal = (Vector3){0.0f, 0.35f, 0.94f}; // Facing forward/upward to camera
    s_testFlowerSockets[0].tangent = (Vector3){0.0f, 1.0f, 0.0f};
    s_testFlowerSockets[0].arc = 0.0f;
    s_testFlowerSockets[0].stemRadius = 0.04f;

    // 4 companion flowers around it at different angles
    for (int i = 1; i < 5; i++) {
        float ang = ((float)(i - 1) / 4.0f) * 2.0f * PI + 0.35f;
        float r = 0.42f;
        s_testFlowerSockets[i].pos = Vector3Add(startPos, (Vector3){ cosf(ang) * r, 1.22f + sinf(ang * 2.0f) * 0.12f, sinf(ang) * r * 0.7f });
        s_testFlowerSockets[i].normal = Vector3Normalize((Vector3){ cosf(ang) * 0.65f, 0.55f, 0.85f });
        s_testFlowerSockets[i].tangent = (Vector3){ -sinf(ang), 0.6f, cosf(ang) };
        s_testFlowerSockets[i].arc = (float)i / 4.0f;
        s_testFlowerSockets[i].stemRadius = 0.035f;
    }

    // 4.5s Organic Bud-to-Bloom Showcase Timeline:
    // 0.0s -> 0.6s: Tight conical bud
    // 0.6s -> 2.4s: Sepals part, petals part and bloom with easeOutBack flourish
    // 2.4s -> 3.8s: Full glorious bloom with glowing stamen core
    // 3.8s -> 4.5s: Soft reset
    float cycleT = fmodf(meshTime, 4.5f);
    if (cycleT < 2.4f) {
        cfg.growth = VFXTest_Smoothstep(0.0f, 1.8f, cycleT);
    } else if (cycleT < 3.8f) {
        cfg.growth = 1.0f;
    } else {
        cfg.growth = 1.0f - VFXTest_Smoothstep(3.8f, 4.5f, cycleT);
    }

    if (cfg.attached)
    {
        cfg.sockets = s_testFlowerSockets;
        cfg.socketCount = 5;
    }
    return cfg;
}

static VFX_WoodPetalConfig VFXTest_BuildWoodPetalConfig(Vector3 startPos, Vector3 playerPos, float meshTime)
{
    (void)playerPos;
    (void)meshTime;
    VFXTest_InitLiveConfigs();
    VFX_WoodPetalConfig cfg = s_liveWoodPetalConfig;
    cfg.origin = Vector3Add(startPos, (Vector3){0.0f, 1.8f, 0.0f});
    cfg.radius = 1.4f;
    cfg.count = 64;
    cfg.seed = 67890;
    return cfg;
}

// @gen:newfx_surface_impact_selector_state begin
static VFX_ImpactSurface s_surfaceImpactFixtureSurface = VFX_IMPACT_SURFACE_EARTH;
static const char *VFXTest_SurfaceImpactReceiverName(VFX_ImpactSurface surface)
{
    static const char *const names[VFX_IMPACT_SURFACE_COUNT] = {
        "Earth", "Fire", "Wood", "Metal", "Water"};
    if (surface < VFX_IMPACT_SURFACE_EARTH || surface >= VFX_IMPACT_SURFACE_COUNT)
        return names[VFX_IMPACT_SURFACE_EARTH];
    return names[surface];
}
// @gen:newfx_surface_impact_selector_state end

static const char *MotionRibbonFixturePresetName(TrailPresetId preset)
{
    switch (preset)
    {
    case TRAIL_PRESET_BLADE: return "BLADE / KIEM KHI";
    case TRAIL_PRESET_MAIN: return "MAIN ENERGY";
    case TRAIL_PRESET_WISP: return "WISP";
    case TRAIL_PRESET_BACKDROP: return "BACKDROP";
    case MOTION_RIBBON_ENERGY_SILK: return "ENERGY SILK";
    case MOTION_RIBBON_SMOKE_WISP: return "SMOKE WISP (YEN VU)";
    case TRAIL_PRESET_MAGIC: return "MAGIC PLUME";
    case MOTION_RIBBON_WATER_STREAM: return "WATER STREAM";
    case MOTION_RIBBON_SWORD_COMET: return "SWORD COMET (PHI KIEM)";
    case MOTION_RIBBON_SILK: return "CELESTIAL SILK (TIEN DOI)";
    case MOTION_RIBBON_WOOD_SPIRAL: return "WOOD SPIRAL (LINH TOAN)";
    case MOTION_RIBBON_LIGHTNING: return "LIGHTNING (LOI DIEN)";
    case MOTION_RIBBON_FIRE_JET: return "FIRE JET (HOA DIEM)";
    case MOTION_RIBBON_DRAGON: return "DRAGON QI (LONG KHI)";
    case MOTION_RIBBON_INK: return "INK BRUSH (MAC TICH)";
    case MOTION_RIBBON_TALISMAN: return "TALISMAN RUNES (PHU VAN)";
    case MOTION_RIBBON_ICE_SHARD: return "ICE SHARD (HAN BANG)";
    case MOTION_RIBBON_WIND_BLADE: return "WIND BLADE (PHONG NHAN)";
    case MOTION_RIBBON_CROSS_BEAM: return "CROSS BEAM (THAP TU)";
    case MOTION_RIBBON_DEMONIC: return "DEMONIC SMOKE (MA KHI)";
    case MOTION_RIBBON_TAIJI: return "TAIJI (THAI CUC)";
    case MOTION_RIBBON_GALAXY: return "GALAXY NEBULA (TINH HA)";
    default: return "TRAIL RIBBON";
    }
}
static VC_MaterialId MotionRibbonFixtureMaterial(TrailPresetId preset)
{
    switch (preset)
    {
    case TRAIL_PRESET_BLADE: return VC_MAT_WATER;
    case MOTION_RIBBON_SMOKE_WISP: return VC_MAT_METAL;
    case MOTION_RIBBON_WATER_STREAM: return VC_MAT_WATER;
    case MOTION_RIBBON_ENERGY_SILK: return VC_MAT_FIRE;
    case MOTION_RIBBON_SWORD_COMET: return VC_MAT_FIRE;
    case MOTION_RIBBON_SILK: return VC_MAT_FIRE;
    case MOTION_RIBBON_WOOD_SPIRAL: return VC_MAT_WOOD;
    case MOTION_RIBBON_LIGHTNING: return VC_MAT_LIGHTNING;
    case MOTION_RIBBON_FIRE_JET: return VC_MAT_FIRE;
    case MOTION_RIBBON_DRAGON: return VC_MAT_EARTH;
    case MOTION_RIBBON_INK: return VC_MAT_METAL;
    case MOTION_RIBBON_TALISMAN: return VC_MAT_WATER;
    case MOTION_RIBBON_ICE_SHARD: return VC_MAT_WATER;
    case MOTION_RIBBON_WIND_BLADE: return VC_MAT_WOOD;
    case MOTION_RIBBON_CROSS_BEAM: return VC_MAT_LIGHTNING;
    case MOTION_RIBBON_DEMONIC: return VC_MAT_FIRE;
    case MOTION_RIBBON_TAIJI: return VC_MAT_WATER;
    case MOTION_RIBBON_GALAXY: return VC_MAT_LIGHTNING;
    case TRAIL_PRESET_MAIN: return VC_MAT_FIRE;
    case TRAIL_PRESET_WISP: return VC_MAT_FIRE;
    case TRAIL_PRESET_BACKDROP: return VC_MAT_FIRE;
    case TRAIL_PRESET_MAGIC: return VC_MAT_WATER;
    default: return VC_MAT_FIRE;
    }
}

static float MotionRibbonFixtureLifetime(TrailPresetId preset)
{
    switch (preset)
    {
    case TRAIL_PRESET_BLADE: return 1.0f;
    case MOTION_RIBBON_SWORD_COMET: return 1.9f;
    case MOTION_RIBBON_SILK: return 2.4f;
    case MOTION_RIBBON_WOOD_SPIRAL: return 2.0f;
    case MOTION_RIBBON_LIGHTNING: return 0.65f;
    case MOTION_RIBBON_FIRE_JET: return 1.3f;
    case MOTION_RIBBON_DRAGON: return 2.4f;
    case MOTION_RIBBON_INK: return 3.2f;
    case MOTION_RIBBON_TALISMAN: return 2.6f;
    case MOTION_RIBBON_ICE_SHARD: return 1.5f;
    case MOTION_RIBBON_WIND_BLADE: return 1.4f;
    case MOTION_RIBBON_CROSS_BEAM: return 1.3f;
    case MOTION_RIBBON_SMOKE_WISP: return 2.6f;
    case MOTION_RIBBON_DEMONIC: return 2.4f;
    case MOTION_RIBBON_TAIJI: return 2.0f;
    case MOTION_RIBBON_GALAXY: return 2.4f;
    case TRAIL_PRESET_MAIN: return 1.8f;
    case TRAIL_PRESET_WISP: return 1.5f;
    case TRAIL_PRESET_BACKDROP: return 2.0f;
    case TRAIL_PRESET_MAGIC: return 2.2f;
    default: return 2.0f;
    }
}

static float MotionRibbonFixtureWidth(TrailPresetId preset)
{
    switch (preset)
    {
    case TRAIL_PRESET_BLADE: return 0.80f;
    case MOTION_RIBBON_SWORD_COMET: return 0.22f;
    case MOTION_RIBBON_SILK: return 0.28f;
    case MOTION_RIBBON_WOOD_SPIRAL: return 0.16f;
    case MOTION_RIBBON_LIGHTNING: return 0.16f;
    case MOTION_RIBBON_FIRE_JET: return 0.30f;
    case MOTION_RIBBON_DRAGON: return 0.20f;
    case MOTION_RIBBON_INK: return 0.14f;
    case MOTION_RIBBON_TALISMAN: return 0.30f;
    case MOTION_RIBBON_ICE_SHARD: return 0.26f;
    case MOTION_RIBBON_WIND_BLADE: return 0.18f;
    case MOTION_RIBBON_CROSS_BEAM: return 0.26f;
    case MOTION_RIBBON_SMOKE_WISP: return 0.30f;
    case MOTION_RIBBON_DEMONIC: return 0.35f;
    case MOTION_RIBBON_TAIJI: return 0.22f;
    case MOTION_RIBBON_GALAXY: return 0.32f;
    case TRAIL_PRESET_MAIN: return 0.35f;
    case TRAIL_PRESET_WISP: return 0.15f;
    case TRAIL_PRESET_BACKDROP: return 0.50f;
    case TRAIL_PRESET_MAGIC: return 0.30f;
    default: return 0.25f;
    }
}

static Vector3 MotionRibbon_EvaluateTrajectory(TrailPresetId preset, float t, Vector3 origin)
{
    Vector3 p = (Vector3){0.0f, 0.0f, 0.0f};
    switch (preset)
    {
    case TRAIL_PRESET_BLADE:
    {
        const float T = 2.4f;
        int k = (int)floorf(t / T);
        float ph = t - (float)k * T;
        float dur = 0.5f;
        float s = (ph > dur) ? 1.0f : ph / dur;
        float e = (s < 0.5f) ? (2.0f * s * s) : (1.0f - powf(-2.0f * s + 2.0f, 2.0f) * 0.5f);
        float th = -1.35f + 2.9f * e;
        float phi = (k % 2 != 0) ? (PI - th) : th;
        float tilt = (k % 2 != 0) ? 0.55f : -0.4f;
        float vx = cosf(phi), vy = sinf(phi);
        float ct = cosf(tilt), st = sinf(tilt);
        float dx = vx, dy = vy * ct, dz = vy * st;
        p = (Vector3){dx * 0.9f, -0.3f + dy * 0.9f, dz * 0.9f};
        break;
    }
    case MOTION_RIBBON_SWORD_COMET:
    case MOTION_RIBBON_ENERGY_SILK:
        p = (Vector3){1.35f * sinf(1.7f * t + 0.3f), 0.55f * sinf(2.9f * t), 0.9f * sinf(1.1f * t + 1.0f)};
        break;
    case MOTION_RIBBON_SILK:
        p = (Vector3){1.3f * sinf(0.7f * t), 0.6f * sinf(1.3f * t) + 0.2f * sinf(2.9f * t), 0.8f * sinf(0.5f * t + 1.0f)};
        break;
    case MOTION_RIBBON_WOOD_SPIRAL:
        p = (Vector3){1.4f * sinf(0.9f * t), 0.3f * sinf(1.7f * t), 0.7f * cosf(0.6f * t)};
        break;
    case MOTION_RIBBON_LIGHTNING:
        p = (Vector3){1.4f * sinf(2.1f * t), 0.7f * sinf(3.5f * t + 0.5f), 0.5f * sinf(1.4f * t)};
        break;
    case MOTION_RIBBON_FIRE_JET:
        p = (Vector3){1.1f * cosf(1.4f * t), -0.3f + 0.2f * sinf(2.8f * t), 0.9f * sinf(1.4f * t)};
        break;
    case MOTION_RIBBON_DRAGON:
        p = (Vector3){1.4f * sinf(0.8f * t + 0.5f), 0.6f * sinf(1.3f * t), 0.9f * cosf(0.65f * t)};
        break;
    case MOTION_RIBBON_INK:
        p = (Vector3){1.3f * sinf(0.55f * t) + 0.2f * sinf(2.3f * t), 0.5f * sinf(1.1f * t + 1.0f) + 0.25f * sinf(3.1f * t), 0.0f};
        break;
    case MOTION_RIBBON_TALISMAN:
        p = (Vector3){1.3f * sinf(0.6f * t), 0.55f * sinf(1.2f * t + 0.4f), 0.5f * sinf(0.4f * t)};
        break;
    case MOTION_RIBBON_ICE_SHARD:
        p = (Vector3){1.4f * sinf(2.1f * t), 0.7f * sinf(1.4f * t + 0.7f), 0.6f * sinf(0.9f * t)};
        break;
    case MOTION_RIBBON_WIND_BLADE:
        p = (Vector3){1.3f * sinf(1.1f * t + 0.2f), 0.6f * sinf(1.9f * t), 0.8f * cosf(0.8f * t)};
        break;
    case MOTION_RIBBON_CROSS_BEAM:
        p = (Vector3){1.3f * sinf(1.9f * t), 0.65f * sinf(2.3f * t + 1.0f), 0.7f * sinf(1.3f * t + 0.5f)};
        break;
    case MOTION_RIBBON_SMOKE_WISP:
        p = (Vector3){1.2f * sinf(0.7f * t), -0.5f + 0.35f * sinf(1.3f * t), 0.6f * sinf(0.5f * t + 1.0f)};
        break;
    case MOTION_RIBBON_DEMONIC:
        p = (Vector3){1.25f * sinf(0.9f * t), 0.45f * sinf(1.8f * t) - 0.2f, 0.7f * cosf(0.7f * t)};
        break;
    case MOTION_RIBBON_TAIJI:
        p = (Vector3){1.3f * sinf(0.8f * t), 0.4f * sinf(1.5f * t + 0.6f), 0.6f * cosf(0.55f * t)};
        break;
    case MOTION_RIBBON_GALAXY:
    case MOTION_RIBBON_WATER_STREAM:
        p = (Vector3){1.4f * sinf(0.6f * t + 0.5f), 0.55f * sinf(1.1f * t), 0.9f * cosf(0.5f * t)};
        break;
    default:
    {
        float a = t * 1.35f;
        p = (Vector3){1.4f * sinf(a), 0.5f * sinf(a * 0.7f), 0.9f * cosf(a * 1.3f)};
        break;
    }
    }
    return Vector3Add(origin, p);
}

/* Sandbox-only contract fixture. It deliberately bypasses every production
 * composition so adopting the new EffectMaterial path here cannot migrate or
 * visually change an existing VFX. */
#define MATERIAL_OUTPUT_FIXTURE_INDEX 9
static EffectMaterial s_materialOutputFixture[3];
static bool s_materialOutputFixtureReady = false;

static void VFXTest_InitMaterialOutputFixture(void)
{
    if (s_materialOutputFixtureReady)
        return;

    EffectMaterialParams params = {
        .baseColor = (Color){70, 135, 255, 255},
        .rimStrength = 0.8f,
        .fresnelPower = 3.5f,
        .translucency = 0.25f,
    };
    EffectMaterialVFXOutput outputs[3] = {
        {
            .surface = VFX_SURFACE_ALPHA,
            .bodyOpacity = 0.72f,
            .emissionColor = (Color){70, 135, 255, 255},
            .emissionIntensity = 0.0f,
            .coreMask = 0.0f,
            .geometryMode = EFFECT_MATERIAL_GEOMETRY_IMMEDIATE,
        },
        {
            .surface = VFX_SURFACE_PREMULTIPLIED,
            .bodyOpacity = 0.72f,
            .emissionColor = (Color){70, 135, 255, 255},
            .emissionIntensity = 2.2f,
            .coreMask = 1.0f,
            .geometryMode = EFFECT_MATERIAL_GEOMETRY_IMMEDIATE,
        },
        {
            .surface = VFX_SURFACE_ADDITIVE,
            .bodyOpacity = 0.0f,
            .emissionColor = (Color){70, 135, 255, 255},
            .emissionIntensity = 2.2f,
            .coreMask = 1.0f,
            .geometryMode = EFFECT_MATERIAL_GEOMETRY_IMMEDIATE,
        },
    };

    for (int i = 0; i < 3; i++)
        Material_LoadCustomVFX(&s_materialOutputFixture[i], &params, &outputs[i]);
    s_materialOutputFixtureReady = true;
}

static void VFXTest_DrawMaterialOutputFixture(Vector3 center)
{
    static const float offsets[3] = {-1.25f, 0.0f, 1.25f};
    static const VFXRenderPass passes[3] = {
        VFX_RENDER_PASS_BODY,
        VFX_RENDER_PASS_BODY,
        VFX_RENDER_PASS_EMISSION,
    };
    Vector3 cameraForward = Vector3Normalize(
        Vector3Subtract(s_lastCam.target, s_lastCam.position));
    Vector3 cameraRight = Vector3CrossProduct(cameraForward, s_lastCam.up);
    if (Vector3LengthSqr(cameraRight) < 0.0001f)
        cameraRight = (Vector3){1.0f, 0.0f, 0.0f};
    else
        cameraRight = Vector3Normalize(cameraRight);

    VFXTest_InitMaterialOutputFixture();
    for (int i = 0; i < 3; i++)
    {
        VFXRenderScope scope;
        Vector3 pos = Vector3Add(center, Vector3Scale(cameraRight, offsets[i]));
        pos.y += 0.72f;
        if (!Material_BeginVFX(s_materialOutputFixture[i], passes[i], false, &scope))
            continue;
        DrawCoreSphere(pos, 0.62f, 28, 28, WHITE);
        Material_EndVFX(&scope);
    }
}

static void VFXTest_InitFixtures(void)
{
    if (s_vfxFixturesReady)
        return;
    for (int i = 0; i < VFXTEST_FIXTURE_SLOTS; i++)
    {
        s_vfxFixtureHandle[i] = -1;
        s_vfxFixtureLastTime[i] = -1.0f;
    }
    s_vfxFixturesReady = true;
}

// Release every fixture-owned handle before changing test context. Generated
// calls use each composition's public Kill API; trails then drain naturally.
static void VFXTest_StopFixtures(void)
{
    s_volumeTrailPreviewReleased = false;
    s_volumeTrailPreviewTime = 0.0;
    VFXTest_ClearGuidedFrames();
    VFX_SurfaceBurn_KillAll();
    s_surfaceBurnHasAim = false;
    VFX_VolumetricQiTransfer_KillAll();
    s_qiTransferHasAim = false;
    VFX_ArcaneNode_KillAll();
    VFX_ColdAirflow_KillAll();
    VFX_KillFire(0);
    if (s_vfxFixtureHandle[26] > 0) VFX_Slash_Kill(s_vfxFixtureHandle[26]);
    s_vfxFixtureHandle[26] = -1;
    s_vfxFixtureLastTime[26] = -1.0f;
    VFX_KillGasShockwave(s_gasShockwaveFixtureHandle);
    s_gasShockwaveFixtureHandle = 0;
    VFXTest_InitFixtures();
    // @gen:newfx_stop begin
    if (s_vfxFixtureHandle[5] >= 0)
        VFX_KillFlowShield(s_vfxFixtureHandle[5]);
    s_vfxFixtureHandle[5] = -1;
    s_vfxFixtureLastTime[5] = -1.0f;
    if (s_vfxFixtureHandle[5] >= 0)
        VFX_KillGasMaterialLab(s_vfxFixtureHandle[5]);
    s_vfxFixtureHandle[5] = -1;
    s_vfxFixtureLastTime[5] = -1.0f;
    if (s_vfxFixtureHandle[6] >= 0)
        VFX_KillGasPlume(s_vfxFixtureHandle[6]);
    s_vfxFixtureHandle[6] = -1;
    s_vfxFixtureLastTime[6] = -1.0f;
    if (s_vfxFixtureHandle[8] >= 0)
        VFX_KillGasVortex(s_vfxFixtureHandle[8]);
    s_vfxFixtureHandle[8] = -1;
    s_vfxFixtureLastTime[8] = -1.0f;
    if (s_vfxFixtureHandle[15] >= 0)
        VFX_KillMeshParticleEmitter(s_vfxFixtureHandle[15]);
    s_vfxFixtureHandle[15] = -1;
    s_vfxFixtureLastTime[15] = -1.0f;
    if (s_vfxFixtureHandle[19] >= 0)
        VFX_KillRefBands(s_vfxFixtureHandle[19]);
    s_vfxFixtureHandle[19] = -1;
    s_vfxFixtureLastTime[19] = -1.0f;
    if (s_vfxFixtureHandle[20] >= 0)
        VFX_KillRefParticles(s_vfxFixtureHandle[20]);
    s_vfxFixtureHandle[20] = -1;
    s_vfxFixtureLastTime[20] = -1.0f;
    s_vfxFixtureHandle[23] = -1;
    s_vfxFixtureLastTime[23] = -1.0f;
    if (s_vfxFixtureHandle[22] >= 0)
        VFX_KillShieldShell(s_vfxFixtureHandle[22]);
    s_vfxFixtureHandle[22] = -1;
    s_vfxFixtureLastTime[22] = -1.0f;
    if (s_vfxFixtureHandle[27] >= 0)
        VFX_KillTrail(s_vfxFixtureHandle[27]);
    s_vfxFixtureHandle[27] = -1;
    s_vfxFixtureLastTime[27] = -1.0f;
    if (s_vfxFixtureHandle[28] >= 0)
        VFX_KillVolumeTrail(s_vfxFixtureHandle[28]);
    s_vfxFixtureHandle[28] = -1;
    s_vfxFixtureLastTime[28] = -1.0f;
    if (s_vfxFixtureHandle[48] >= 0)
        VFX_KillDragonQi(s_vfxFixtureHandle[48]);
    s_vfxFixtureHandle[48] = -1;
    s_vfxFixtureLastTime[48] = -1.0f;
    if (s_vfxFixtureHandle[49] >= 0)
        VFX_KillMartialEnvBurst(s_vfxFixtureHandle[49]);
    s_vfxFixtureHandle[49] = -1;
    s_vfxFixtureLastTime[49] = -1.0f;
    if (s_vfxFixtureHandle[51] >= 0)
        VFX_KillPalmQiImpact(s_vfxFixtureHandle[51]);
    s_vfxFixtureHandle[51] = -1;
    s_vfxFixtureLastTime[51] = -1.0f;
    if (s_vfxFixtureHandle[55] >= 0)
        VFX_TaijiMotes_Kill(s_vfxFixtureHandle[55]);
    s_vfxFixtureHandle[55] = -1;
    s_vfxFixtureLastTime[55] = -1.0f;
    if (s_vfxFixtureHandle[65] >= 0)
        VFX_FrostEcho_Kill(s_vfxFixtureHandle[65]);
    s_vfxFixtureHandle[65] = -1;
    s_vfxFixtureLastTime[65] = -1.0f;
    if (s_vfxFixtureHandle[66] >= 0)
        VFX_IceSwordArray_Kill(s_vfxFixtureHandle[66]);
    s_vfxFixtureHandle[66] = -1;
    s_vfxFixtureLastTime[66] = -1.0f;
    if (s_vfxFixtureHandle[67] >= 0)
        VFX_StoneArmor_Kill(s_vfxFixtureHandle[67]);
    s_vfxFixtureHandle[67] = -1;
    s_vfxFixtureLastTime[67] = -1.0f;
    if (s_vfxFixtureHandle[68] >= 0)
        VFX_StoneFormationZone_Kill(s_vfxFixtureHandle[68]);
    s_vfxFixtureHandle[68] = -1;
    s_vfxFixtureLastTime[68] = -1.0f;
    if (s_vfxFixtureHandle[69] >= 0)
        VFX_KillSandFunnel(s_vfxFixtureHandle[69]);
    s_vfxFixtureHandle[69] = -1;
    s_vfxFixtureLastTime[69] = -1.0f;
    if (s_vfxFixtureHandle[70] > 0)
        VFX_Slash_Kill(s_vfxFixtureHandle[70]);
    s_vfxFixtureHandle[70] = -1;
    s_vfxFixtureLastTime[70] = -1.0f;
    if (s_vfxFixtureHandle[46] >= 0)
        VFX_KillGranular(s_vfxFixtureHandle[46]);
    s_vfxFixtureHandle[46] = -1;
    s_vfxFixtureLastTime[46] = -1.0f;
    VFX_SurfaceFreeze_KillAll();
    VFX_VolumetricQiCharge_KillAll();
    VFX_VolumetricEnergyBurst_KillAll();
    VFX_RaymarchShockwave_KillAll();
    VFX_VolumetricQiTransfer_KillAll();
    VFX_ArcaneNode_KillAll();
// @gen:newfx_stop end
}

static void VFXTest_FireGasShockwave(Vector3 pos)
{
    VFX_GasShockwaveConfig config = *VFX_GasShockwave_GetLiveConfig();
    // Keep the isolated preview available when a slow frame gates gameplay casts.
    config.priority = GAS_PRIORITY_ULTIMATE;
    int handle = VFX_GasShockwave_Spawn(pos, VC_MAT_VOID, &config);
    if (handle > 0) s_gasShockwaveFixtureHandle = handle;
}

static int VFXTest_FirePalmQiImpact(Vector3 impact)
{
    impact.y = MapManager_GetGroundHeightAt(impact.x, impact.z);
    Vector3 direction = {1.50f, -1.50f, -0.20f};
    return VFX_ComposePalmQiImpact(impact, direction, VC_MAT_QI, GAS_PRIORITY_ULTIMATE);
}

static int VFXTest_FireStoneArmor(Vector3 pos)
{
    const char *mode = getenv("WUXING_STONE_ARMOR_MODE");
    VFX_StoneArmorMode variant = mode && strcmp(mode, "shoulder") == 0
        ? VFX_STONE_ARMOR_SHOULDER_RAM : VFX_STONE_ARMOR_FULL_BODY;
    pos.y = MapManager_GetGroundHeightAt(pos.x, pos.z);
    return VFX_StoneArmor_Spawn(pos, (Vector3){0.0f, 0.0f, 1.0f}, variant, 1.3f, 3.0f);
}

static int VFXTest_FireSandFunnel(Vector3 pos)
{
    VFX_SandFunnelConfig config = VFX_SandFunnel_DefaultConfig();
    config.durationSec = 2.4f;
    pos.y = MapManager_GetGroundHeightAt(pos.x, pos.z);
    return VFX_ComposeSandFunnel(pos, VC_MAT_EARTH, &config);
}

static Vector3 s_coldAirflowAim = { 0 };
static bool s_coldAirflowHasAim = false;
static int s_coldAirflowFixtureHandle = -1;
static float s_coldAirflowPreviewAngle = 0.0f;

static void VFXTest_ReplayColdAirflow(void)
{
    VFX_ColdAirflowConfig ca = *VFX_ColdAirflow_GetLiveConfig();
    float gY = MapManager_GetGroundHeightAt(s_prefabStartPos.x, s_prefabStartPos.z);
    if (!isfinite(gY)) gY = s_prefabStartPos.y;
    Vector3 base = { s_prefabStartPos.x, gY, s_prefabStartPos.z };
    Vector3 aim = s_coldAirflowHasAim ? s_coldAirflowAim : Vector3Add(base, (Vector3){ 5.2f, 0.0f, 1.4f });
    float aimY = MapManager_GetGroundHeightAt(aim.x, aim.z);
    if (!isfinite(aimY)) aimY = aim.y;
    aim.y = aimY;

    if (ca.mode == VFX_COLD_AIRFLOW_MODE_PATH_STREAM) {
        if (s_coldAirflowHasAim) {
            ca.source = (Vector3){ base.x, base.y + 0.85f, base.z };
            ca.target = (Vector3){ aim.x, aim.y + 0.35f, aim.z };
        } else {
            Vector3 halfPath = { 2.55f, 0.0f, 0.85f };
            Vector3 a = Vector3Subtract(base, halfPath);
            Vector3 b = Vector3Add(base, halfPath);
            a.y = MapManager_GetGroundHeightAt(a.x, a.z) + 0.85f;
            b.y = MapManager_GetGroundHeightAt(b.x, b.z) + 0.35f;
            ca.source = a;
            ca.target = b;
        }
        ca.pathPointCount = 0;
    } else if (ca.mode == VFX_COLD_AIRFLOW_MODE_ARC_SWEEP) {
        ca.source = (Vector3){ base.x, base.y + 0.65f, base.z };
        ca.target = aim;
        Vector3 dir = Vector3Subtract(aim, base);
        dir.y = 0.0f;
        ca.forward = Vector3LengthSqr(dir) > 1e-4f ? Vector3Normalize(dir) : (Vector3){ 1.0f, 0.0f, 0.0f };
    } else if (ca.mode == VFX_COLD_AIRFLOW_MODE_VORTEX_ORBIT) {
        ca.source = (Vector3){ base.x, base.y + 0.95f, base.z };
        ca.target = ca.source;
    } else if (ca.mode == VFX_COLD_AIRFLOW_MODE_LIMB_WAKE) {
        s_coldAirflowPreviewAngle = 0.0f;
        ca.source = (Vector3){ base.x + 1.05f, base.y + 1.05f, base.z };
        ca.target = ca.source;
        ca.emitDuration = 2.4f;
    } else {
        Vector3 center = s_coldAirflowHasAim ? aim : base;
        ca.source = (Vector3){ center.x, center.y + 0.25f, center.z };
        ca.target = ca.source;
    }
    VFX_ColdAirflow_KillAll();
    s_coldAirflowFixtureHandle = VFX_ComposeColdAirflow(&ca);
    s_vfxFixtureHandle[s_testIndex] = s_coldAirflowFixtureHandle;
}

static void VFXTest_ReplaySurfaceBurn(void)
{
    VFX_SurfaceBurnConfig burn = *VFX_SurfaceBurn_GetLiveConfig();
    if (burn.mode == VFX_SURFACE_BURN_MODE_RADIAL) {
        burn.source = burn.target = s_surfaceBurnHasAim ? s_surfaceBurnAim : s_prefabStartPos;
    } else if (s_surfaceBurnHasAim) {
        burn.source = s_prefabStartPos;
        burn.target = s_surfaceBurnAim;
    } else {
        // The reference character stands midway along the default burn path.
        Vector3 halfPath = {2.65f, 0.0f, 1.05f};
        burn.source = Vector3Subtract(s_prefabStartPos, halfPath);
        burn.target = Vector3Add(s_prefabStartPos, halfPath);
    }
    burn.source.y = MapManager_GetGroundHeightAt(burn.source.x, burn.source.z);
    burn.target.y = MapManager_GetGroundHeightAt(burn.target.x, burn.target.z);
    VFX_SurfaceBurn_KillAll();
    s_vfxFixtureHandle[s_testIndex] = VFX_ComposeSurfaceBurn(&burn);
}

static int VFXTest_FireSurfaceFreeze(Vector3 originPos, Vector3 targetPos, bool explicitEndpoints)
{
    VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
    if (sf->mode == VFX_SURFACE_FREEZE_MODE_RADIAL) {
        Vector3 c = explicitEndpoints ? targetPos : originPos;
        c.y = MapManager_GetGroundHeightAt(c.x, c.z);
        sf->source = c;
        sf->target = c;
    } else {
        Vector3 a, b;
        if (explicitEndpoints) {
            a = originPos;
            b = targetPos;
        } else {
            a = Vector3Add(originPos, (Vector3){ -2.5f, 0.0f, -1.0f });
            b = Vector3Add(originPos, (Vector3){  2.7f, 0.0f,  1.1f });
        }
        a.y = MapManager_GetGroundHeightAt(a.x, a.z);
        b.y = MapManager_GetGroundHeightAt(b.x, b.z);
        sf->source = a;
        sf->target = b;
    }
    sf->seed = 0;
    return VFX_ComposeSurfaceFreeze(sf);
}

static int VFXTest_FireVolumetricQiCharge(Vector3 pos)
{
    VFX_VolumetricQiChargeConfig *vc = VFX_VolumetricQiCharge_GetLiveConfig();
    float groundY = MapManager_GetGroundHeightAt(pos.x, pos.z);
    vc->position = (Vector3){ pos.x, groundY + 1.35f * fmaxf(vc->scale, 0.35f), pos.z };
    return VFX_ComposeVolumetricQiCharge(vc);
}

static int VFXTest_FireVolumetricEnergyBurst(Vector3 pos)
{
    VFX_VolumetricEnergyBurstConfig *vb = VFX_VolumetricEnergyBurst_GetLiveConfig();
    float groundY = MapManager_GetGroundHeightAt(pos.x, pos.z);
    vb->position = (Vector3){ pos.x, groundY + 1.35f * fmaxf(vb->scale, 0.35f), pos.z };
    return VFX_ComposeVolumetricEnergyBurst(vb);
}

static int VFXTest_FireRaymarchShockwave(Vector3 pos)
{
    VFX_RaymarchShockwaveConfig *rs = VFX_RaymarchShockwave_GetLiveConfig();
    float groundY = MapManager_GetGroundHeightAt(pos.x, pos.z);
    float yOff = (rs->shape == VFX_RAYMARCH_SHOCK_GROUND_RING || rs->shape == VFX_RAYMARCH_SHOCK_DOUBLE_PULSE)
        ? 0.18f
        : (1.15f * fmaxf(rs->scale, 0.35f));
    rs->position = (Vector3){ pos.x, groundY + yOff, pos.z };
    return VFX_ComposeRaymarchShockwave(rs);
}

static void VFXTest_ReplayVolumetricQiTransfer(void)
{
    VFX_VolumetricQiTransferConfig qt = *VFX_VolumetricQiTransfer_GetLiveConfig();
    Vector3 a, b;
    if (s_qiTransferHasAim) {
        float gA = MapManager_GetGroundHeightAt(s_prefabStartPos.x, s_prefabStartPos.z);
        float gB = MapManager_GetGroundHeightAt(s_qiTransferAim.x, s_qiTransferAim.z);
        if (!isfinite(gA)) gA = s_prefabStartPos.y;
        if (!isfinite(gB)) gB = s_qiTransferAim.y;
        a = (Vector3){ s_prefabStartPos.x, gA + 1.15f, s_prefabStartPos.z };
        b = (Vector3){ s_qiTransferAim.x,  gB + 1.25f, s_qiTransferAim.z };
    } else {
        Vector3 pA = Vector3Add(s_prefabStartPos, (Vector3){ -2.80f, 0.0f, -0.85f });
        Vector3 pB = Vector3Add(s_prefabStartPos, (Vector3){  2.90f, 0.0f,  0.95f });
        float gA = MapManager_GetGroundHeightAt(pA.x, pA.z);
        float gB = MapManager_GetGroundHeightAt(pB.x, pB.z);
        if (!isfinite(gA)) gA = s_prefabStartPos.y;
        if (!isfinite(gB)) gB = s_prefabStartPos.y;
        a = (Vector3){ pA.x, gA + 1.35f, pA.z };
        b = (Vector3){ pB.x, gB + 1.55f, pB.z };
    }
    qt.startPos = a;
    qt.endPos   = b;
    VFX_VolumetricQiTransfer_KillAll();
    int h = VFX_ComposeVolumetricQiTransfer(&qt);
    if (s_testIndex >= 0 && s_testIndex < VFXTEST_FIXTURE_SLOTS) {
        s_vfxFixtureHandle[s_testIndex] = h;
    }
}

static void VFXTest_ReplayArcaneNode(Vector3 pos)
{
    VFX_ArcaneNodeConfig an = *VFX_ArcaneNode_GetLiveConfig();
    float gY = MapManager_GetGroundHeightAt(pos.x, pos.z);
    if (!isfinite(gY)) gY = pos.y;
    float heightOff = (an.orientation == VFX_ARCANE_NODE_ORIENT_GROUND) ? 0.08f : 1.35f;
    an.position = (Vector3){ pos.x, gY + heightOff, pos.z };
    VFX_ArcaneNode_KillAll();
    int h = VFX_ComposeArcaneNode(&an);
    if (s_testIndex >= 0 && s_testIndex < VFXTEST_FIXTURE_SLOTS) {
        s_vfxFixtureHandle[s_testIndex] = h;
    }
}

static int VFXTest_FireGranular(Vector3 pos)
{
    Vector3 target = Vector3Add(pos, (Vector3){5.0f, 0.0f, 1.8f});
    target.y = MapManager_GetGroundHeightAt(target.x, target.z);
    return VFX_ComposeGranularEx(pos, target, VFX_Granular_GetLiveConfig());
}

// All burst fixtures live here. UI clicks and automated render warm-up both
// call this single dispatcher, so each source .inl owns one compose call.
static bool VFXTest_FireNewFx(int newfxIndex, Vector3 pos)
{
    VFXTest_InitFixtures();
    if (VFXTest_IsNewFxNamed("SURFACE BURN")) {
        VFXTest_ReplaySurfaceBurn();
        return true;
    }
    if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
        VFXTest_ReplayColdAirflow();
        return true;
    }
    if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER")) {
        VFXTest_ReplayVolumetricQiTransfer();
        return true;
    }
    if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE")) {
        VFXTest_ReplayArcaneNode(pos);
        return true;
    }
    if (VFXTest_IsNewFxNamed("WATER SPLASH")) {
        VFX_WaterSplashConfig *wsc = VFX_WaterSplash_GetLiveConfig();
        Vector3 dir = (Vector3){1.0f, 0.0f, 0.15f};
        VFX_ComposeWaterSplashOriented(pos, dir, wsc->surfaceNormal, wsc);
        return true;
    }
    if (VFXTest_IsNewFxNamed("WATER DROPLETS")) {
        VFX_WaterDropletsConfig *wdc = VFX_WaterDroplets_GetLiveConfig();
        Vector3 spawnPos = pos;
        if (wdc->preset == VFX_WATER_DROPLETS_SLASH_WHIP ||
            wdc->preset == VFX_WATER_DROPLETS_DIRECTIONAL_SPRAY ||
            wdc->preset == VFX_WATER_DROPLETS_RICOCHET) {
            spawnPos.y += 0.95f;
        }
        VFX_ComposeWaterDropletsEx(spawnPos, wdc->direction, wdc->planeNormal, wdc);
        return true;
    }
    // @gen:newfx_fire begin
    int posSeed = (int)(pos.x * 17.0f + pos.z * 31.0f) & 0xFFFF;
    switch (newfxIndex) {
    case 0: VFX_ComposeRibbonBurstEx(Vector3Add(pos, (Vector3){0.0f, 1.05f, 0.0f}), VFX_RibbonBurst_GetLiveConfig()); return false;
    case 1: VFX_ComposeDebrisShards(pos, (Vector3){1.4f, 2.2f, 0.5f}, VC_MAT_METAL, 1.5f, 5); return true;
    case 3: VFX_ComposeEmberBurst(pos, (Vector3){0.0f, 1.0f, 0.0f}, VC_MAT_FIRE, 1.0f, 1.0f); return true;
    case 4: VFX_ComposeFlameJet(Vector3Add(pos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(pos, (Vector3){2.5f, 1.8f, 0.8f}), VC_MAT_FIRE, NULL); return true;
    case 7: VFXTest_FireGasShockwave(pos); return false;
    case 9: VFXTest_FireGuidedMotion(Vector3Add(pos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(pos, (Vector3){2.5f, 1.8f, 0.8f})); return true;
    case 11: {
        VFX_ImpactDustConfig *idCfg = VFX_ImpactDust_GetLiveConfig();
        s_impactDustFixtureVariant = idCfg->variant;
        Vector3 dustPos = (idCfg->shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) ? pos : Vector3Add(pos, (Vector3){0.0f, 1.05f, 0.0f});
        VFX_ComposeImpactDustEx(dustPos, idCfg);
        return false;
    }
    case 13: VFX_ComposeLightningArc(Vector3Add(pos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(pos, (Vector3){2.5f, 1.8f, 0.8f}), VC_MAT_LIGHTNING, 0.055f); return true;
    case 14: VFX_ComposeLightningGroundRicochet(pos, VC_MAT_LIGHTNING, 1.0f, posSeed); return true;
    case 15:
        if (s_vfxFixtureHandle[15] >= 0) VFX_KillMeshParticleEmitter(s_vfxFixtureHandle[15]);
        s_vfxFixtureHandle[15] = VFX_ComposeMeshParticleEmitter(&(VFX_MeshParticleEmitterDesc){.model=&s_meshParticleFixtureModel, .transform=MatrixMultiply(MatrixRotateY(s_currentPlayerYaw), MatrixTranslate(s_currentPlayerPos.x, s_currentPlayerPos.y, s_currentPlayerPos.z)), .variant=s_meshParticleFixtureVariant, .material=VC_MAT_LIGHTNING, .intensity=1.0f, .seed=0x4d455348u});
        return false;
    case 17: {
        Vector3 target = Vector3Add(pos, (Vector3){5.5f, 0.0f, 1.5f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        VFX_ComposeMistVeilConfig(pos, target, VFX_MistVeil_GetLiveConfig());
        return true;
    }
    case 22:
        if (s_vfxFixtureHandle[22] >= 0) VFX_KillShieldShell(s_vfxFixtureHandle[22]);
        s_vfxFixtureHandle[22] = VFX_Shield_SpawnEx(pos, VC_MAT_WATER, 1.5f, 1.0f, VFXTest_GetShieldDesc());
        return true;
    case 25: VFX_ComposeParticleRingEx(pos, VFX_ParticleRing_GetLiveConfig()); return false;
    case 29: {
        Vector3 target = Vector3Add(pos, (Vector3){5.5f, 0.0f, 2.2f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
        ccfg->source = pos;
        ccfg->target = target;
        ccfg->seed = 0; // Trigger automatic unique seed diversification
        VFX_ComposeEarthCrack(ccfg);
        return true;
    }
    case 30: {
        Vector3 target = Vector3Add(pos, (Vector3){3.5f, 0.0f, 1.5f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        VFX_ComposeEarthSpikeEx(pos, target, VFX_EarthSpike_GetLiveConfig());
        return true;
    }
    case 32: VFX_ComposeFireballBurst(pos, VC_MAT_FIRE, 1.5f, 1.0f); return true;
    case 34: {
        VFX_IceCrystalConfig *icfg = VFX_IceCrystal_GetLiveConfig();
        bool isDirectional = (icfg->preset == VFX_ICE_PRESET_FROST_SPIKE_WAVE ||
                              icfg->preset == VFX_ICE_PRESET_ICE_LANCE_VOLLEY ||
                              icfg->preset == VFX_ICE_PRESET_SNOW_AVALANCHE);
        Vector3 src = pos;
        if (isDirectional) {
            float d2 = Vector3DistanceSqr(s_currentPlayerPos, pos);
            if (d2 > 0.25f) {
                src = s_currentPlayerPos;
            } else {
                src = Vector3Add(pos, (Vector3){-5.0f, 0.0f, -1.5f});
                src.y = MapManager_GetGroundHeightAt(src.x, src.z);
            }
        }
        VFX_ComposeIceCrystalEx(src, pos, icfg);
        return true;
    }
    case 40: {
        Vector3 target = Vector3Add(pos, (Vector3){5.5f, 0.0f, 2.5f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        Vector3 castSocket = Vector3Add(pos, (Vector3){0.0f, 0.78f, 0.0f});
        VFX_ComposeGuidedEarthEx(castSocket, target, VFX_GuidedEarth_GetLiveConfig());
        return true;
    }
    case 41: {
        Vector3 target = Vector3Add(pos, (Vector3){6.5f, 0.0f, 2.8f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        Vector3 castSocket = Vector3Add(pos, (Vector3){0.0f, 0.05f, 0.0f});
        VFX_ComposeSeismicWaveEx(castSocket, target, VFX_SeismicWave_GetLiveConfig());
        return true;
    }
    case 42: {
        Vector3 target = Vector3Add(pos, (Vector3){5.5f, 0.0f, 2.0f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        Vector3 castSocket = Vector3Add(pos, (Vector3){0.0f, 0.75f, 0.0f});
        VFX_ComposeGuidedLiquidEx(castSocket, target, VFX_GuidedLiquid_GetLiveConfig());
        return true;
    }
    case 43: {
        Vector3 target = Vector3Add(pos, (Vector3){6.5f, 0.0f, 2.5f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        Vector3 castSocket = Vector3Add(pos, (Vector3){0.0f, 0.85f, 0.0f});
        VFX_ComposeWaterDragonEx(castSocket, target, VFX_WaterDragon_GetLiveConfig());
        return true;
    }
    case 44: {
        Vector3 target = Vector3Add(pos, (Vector3){8.0f, 0.0f, 2.0f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        VFX_ComposeTsunamiEx(pos, target, VFX_Tsunami_GetLiveConfig());
        return true;
    }
    case 46:
        if (s_vfxFixtureHandle[46] >= 0) VFX_KillGranular(s_vfxFixtureHandle[46]);
        s_vfxFixtureHandle[46] = VFXTest_FireGranular(pos);
        return false;
    case 51:
        if (s_vfxFixtureHandle[51] >= 0) VFX_KillPalmQiImpact(s_vfxFixtureHandle[51]);
        s_vfxFixtureHandle[51] = VFXTest_FirePalmQiImpact(pos);
        return true;
    case 55:
        if (s_vfxFixtureHandle[55] >= 0) VFX_TaijiMotes_Kill(s_vfxFixtureHandle[55]);
        s_vfxFixtureHandle[55] = VFX_TaijiMotes_SpawnEx(pos, VFX_TaijiMotes_GetLiveConfig(), 1.85f);
        return false;
    case 67:
        if (s_vfxFixtureHandle[67] >= 0) VFX_StoneArmor_Kill(s_vfxFixtureHandle[67]);
        s_vfxFixtureHandle[67] = VFXTest_FireStoneArmor(pos);
        return true;
    case 68:
        if (s_vfxFixtureHandle[68] >= 0) VFX_StoneFormationZone_Kill(s_vfxFixtureHandle[68]);
        s_vfxFixtureHandle[68] = VFX_StoneFormationZone_Spawn(pos, 3.6f, 3.0f);
        return true;
    case 69:
        if (s_vfxFixtureHandle[69] >= 0) VFX_KillSandFunnel(s_vfxFixtureHandle[69]);
        s_vfxFixtureHandle[69] = VFXTest_FireSandFunnel(pos);
        return true;
    case 75:
        VFX_SurfaceFreeze_KillAll();
        s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(pos, pos, false);
        return true;
    case 76:
        VFX_VolumetricQiCharge_KillAll();
        s_vfxFixtureHandle[76] = VFXTest_FireVolumetricQiCharge(pos);
        return true;
    case 77:
        VFX_VolumetricEnergyBurst_KillAll();
        s_vfxFixtureHandle[77] = VFXTest_FireVolumetricEnergyBurst(pos);
        return true;
    case 78:
        VFX_RaymarchShockwave_KillAll();
        s_vfxFixtureHandle[78] = VFXTest_FireRaymarchShockwave(pos);
        return true;
    default: return false;
    }
// @gen:newfx_fire end
}

static bool s_isPanelOpen = false;
static bool s_clickedOnUI = false;
static int s_newfxFilter = NEWFX_CAT_COMMON;

// MESH: 0-8=DrawEffectMesh presets; 9=sandbox-only material output contract.
static const char *s_meshNames[] = {
    "DISC", "RING", "CONE", "TORNADO", "CYLINDER", "SPHERE", "SHOCKWAVE", "PYRAMID", "TETRAHEDRON",
    "VFX OUTPUT"};

// @gen:newfx_names begin
// 80 entries
static const char* s_newFxNames[] = {
    "RIBBON BURST", "DEBRIS SHARDS", "DISSOLVE EXIT", "[PARTICLE] EMBER BURST", "FLAME JET",
    "GAS MATERIAL LAB", "[GAS] GAS PLUME", "GAS SHOCKWAVE", "GAS VORTEX", "GUIDED MOTION", "GUIDING WIND",
    "IMPACT DUST", "LIGHT SHAFT", "LIGHTNING ARC", "LIGHTNING IMPACT", "MESH PARTICLE EMITTER", "MESH SURFACE AURA",
    "MIST VEIL", "OPTICAL FLARE", "REF BANDS", "REF PARTICLES", "RUNE CIRCLE",
    "SHIELD SHELL", "SHOCKWAVE", "[PARTICLE] SMOKE VOLUME", "PARTICLE RING",
    "SWEEP SLASH", "MOTION RIBBON TRAIL", "[TRAIL/FLOW] VOLUME TRAIL", "FISSURE STREAK", "STONE PILLAR",
    "GUIDED FIRE", "FIREBALL BURST", "BLACK HOLE", "ICE CRYSTAL", "WATER STREAM", "WOOD FLOWER",
    "WOOD LEAVES", "WOOD PETALS", "WOOD VINE", "GUIDED EARTH", "SEISMIC WAVE", "GUIDED LIQUID",
    "WATER DRAGON", "TSUNAMI SWE", "METAL BLADES", "GRANULAR FLOW", "TALISMAN", "DRAGON QI", "MARTIAL ENV BURST",
    "MARTIAL SHOCK CONE", "PALM QI IMPACT", "INK SPREAD", "QI STRAND VEIL", "STRIKE BEAM",
    "TAIJI MOTES", "PALM SEAL", "VENOM MIASMA", "VENOM SPORE CLOUD", "VENOM SKULL", "VENOM BUBBLES", "POLLEN BURST",
    "METEOR DIVE CONE", "FIRE RING BLADE", "SOLAR ORBIT FLARES", "FROST ECHO", "ICE SWORD ARRAY",
    "STONE ARMOR", "STONE FORMATION ZONE", "SAND FUNNEL", "PIERCING THRUST", "GROUND PULSE", "SWORD FAN ARC", "QI SWORD ORBIT", "TEN RINGS", "SURFACE FREEZE", "VOLUMETRIC QI CHARGE", "VOLUMETRIC ENERGY BURST", "RAYMARCH SHOCKWAVE",
    "SURFACE BURN",
    "COLD AIRFLOW",
    "VOLUMETRIC QI TRANSFER",
    "VOLUMETRIC ARCANE NODE",
    "WATER SPLASH",
    "WATER DROPLETS",
};
// @gen:newfx_names end

static int VFXTest_NewFxCount(void)
{
    return (int)(sizeof(s_newFxNames) / sizeof(s_newFxNames[0]));
}

static bool VFXTest_IsNewFxNamed(const char *name)
{
    return s_testCategory == TEST_CAT_NEWFX &&
           s_testIndex >= 0 && s_testIndex < VFXTest_NewFxCount() &&
           name != NULL && s_newFxNames[s_testIndex] != NULL &&
           strcmp(s_newFxNames[s_testIndex], name) == 0;
}

static bool VFXTest_StrCaseEq(const char *a, const char *b)
{
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++; b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool VFXTest_StrCaseContains(const char *haystack, const char *needle)
{
    if (!needle[0]) return true;
    for (const char *h = haystack; *h; ++h) {
        const char *p = h, *q = needle;
        while (*p && *q && tolower((unsigned char)*p) == tolower((unsigned char)*q)) {
            p++; q++;
        }
        if (!*q) return true;
    }
    return false;
}

int VFXTest_FindNewFxByName(const char *name)
{
    if (!name || !name[0]) return -1;
    if (VFXTest_StrCaseEq(name, "SHOCK RING")) name = "SHOCKWAVE";
    int count = VFXTest_NewFxCount();
    for (int i = 0; i < count; ++i) {
        if (s_newFxNames[i] && VFXTest_StrCaseEq(s_newFxNames[i], name)) return i;
    }
    for (int i = 0; i < count; ++i) {
        if (s_newFxNames[i] && VFXTest_StrCaseContains(s_newFxNames[i], name)) return i;
    }
    return -1;
}

// @gen:newfx_categories begin
// NEWFX_CAT_FIRE=0 WATER=1 WOOD=2 METAL=3 EARTH=4 TAIJI=5 COMMON=6
static const int s_newFxCategories[] = {
    6, 3, 6, 0, 0, 6, 6, 6, 6, 6,
    6, 6, 6, 6, 6, 6, 6, 1, 6, 6,
    6, 6, 6, 6, 6, 6, 6, 6, 6, 4,
    4, 0, 0, 5, 1, 1, 2, 2, 2, 2,
    4, 4, 1, 1, 1, 3, 6, 5, 6, 6,
    6, 6, 6, 6, 6, 6, 6, 2, 2, 2,
    2, 2, 0, 0, 0, 1, 1, 4, 4, 4,
    6, 6, 6, 6, 3, 1, 6, 6, 6, 0,
    1, 6, 6, 1, 1,
};
// @gen:newfx_categories end

/* Generated lists must always index the same fixture. */
typedef char VFXTest_CategoryCountMatchesNames[
    (sizeof(s_newFxNames) / sizeof(s_newFxNames[0]) ==
     sizeof(s_newFxCategories) / sizeof(s_newFxCategories[0])) ? 1 : -1];

static int g_activeCountCache = 0;

// Touch button for GPU compute force field test
#define FF_TEST_BTN_X 70.0f
#define FF_TEST_BTN_Y 400.0f
#define FF_TEST_BTN_RADIUS 45.0f

// Touch button for FORCE_VECTOR_TEXTURE test
#define VF_TEST_BTN_X 70.0f
#define VF_TEST_BTN_Y 300.0f
#define VF_TEST_BTN_RADIUS 45.0f


// @gen:vfx_ui_helpers begin
// Canonical VFX tester UI. sync_vfx_test.py copies this into sandbox/vfx_test.c.
static bool s_vfxHelpOpen = false;
static bool s_vfxPointerCaptured = false;
static bool s_vfxButtonArmed = false;
static Rectangle s_vfxArmedButton;
static int s_vfxInspectorScroll = 0;
static int s_vfxBrowserScroll = 0;
static int s_vfxDraggingSlider = -1;
static float s_vfxTelemetryFps, s_vfxTelemetryFrameMs, s_vfxTelemetryPeakMs;
static float s_vfxTelemetryTilt = SANDBOX_CAMERA_PITCH_DEGREES, s_vfxTelemetryDistance = SANDBOX_CAMERA_DEFAULT_DISTANCE / SANDBOX_CAMERA_DEFAULT_ZOOM, s_vfxTelemetryZoom = SANDBOX_CAMERA_DEFAULT_ZOOM;
static int s_vfxPendingTiltStep;

void VFXTest_SetPerformanceTelemetry(float fps, float frameTimeMs, float peakFrameMs)
{
    s_vfxTelemetryFps = fps;
    s_vfxTelemetryFrameMs = frameTimeMs;
    s_vfxTelemetryPeakMs = peakFrameMs;
}

void VFXTest_SetCameraTelemetry(float tiltDegrees, float zoomRatio, float distanceMeters)
{
    s_vfxTelemetryTilt = tiltDegrees;
    s_vfxTelemetryDistance = distanceMeters;
    s_vfxTelemetryZoom = zoomRatio;
}

int VFXTest_ConsumeCameraTiltStep(void)
{
    int step = s_vfxPendingTiltStep;
    s_vfxPendingTiltStep = 0;
    return step;
}

static float s_vfxTimeOfDayHours = 16.5f; // Golden hour / afternoon start matching song_quao
static bool s_vfxDraggingTimeOfDay = false;

static void VFXTest_ApplyTimeOfDay(float hour)
{
    s_vfxTimeOfDayHours = fmaxf(0.0f, fminf(24.0f, hour));
    float t = s_vfxTimeOfDayHours / 24.0f;
    Environment_SetTimeOfDay(t);

    float sunAngle = (s_vfxTimeOfDayHours / 24.0f) * 2.0f * PI - PI * 0.5f;
    float sunElevation = sinf(sunAngle);
    float sunAzimuth = cosf(sunAngle);

    Vector3 sunDir = Vector3Normalize((Vector3){ -sunAzimuth * 0.85f, -sunElevation, -0.52f });

    if (sunElevation > 0.04f) {
        // Golden hour begins around ~15:30 (sunElevation ~0.60) and peaks at 16:30..17:30 (sunElevation ~0.38..0.15)
        float horizonWarmth = 1.0f - fmaxf(0.0f, fminf(1.0f, (sunElevation - 0.12f) / 0.56f));
        horizonWarmth = horizonWarmth * horizonWarmth * (3.0f - 2.0f * horizonWarmth);
        // Smooth atmospheric airmass attenuation when sun is low on the horizon (< 14 deg, e.g. 17:30-17:50)
        float horizonAtten = fmaxf(0.0f, fminf(1.0f, (sunElevation - 0.04f) / 0.22f));
        horizonAtten = 0.56f + 0.44f * (horizonAtten * horizonAtten * (3.0f - 2.0f * horizonAtten));

        Color noonSun = (Color){255, 244, 224, 255};
        Color sunsetSun = (Color){255, 198, 132, 255};
        Color sunColor = (Color){
            (unsigned char)(noonSun.r * (1.0f - horizonWarmth) + sunsetSun.r * horizonWarmth),
            (unsigned char)(noonSun.g * (1.0f - horizonWarmth) + sunsetSun.g * horizonWarmth),
            (unsigned char)(noonSun.b * (1.0f - horizonWarmth) + sunsetSun.b * horizonWarmth),
            255
        };

        Color noonSky = (Color){78, 108, 144, 255};
        Color sunsetSky = (Color){68, 96, 134, 255};
        Color ambientColor = (Color){
            (unsigned char)(noonSky.r * (1.0f - horizonWarmth) + sunsetSky.r * horizonWarmth),
            (unsigned char)(noonSky.g * (1.0f - horizonWarmth) + sunsetSky.g * horizonWarmth),
            (unsigned char)(noonSky.b * (1.0f - horizonWarmth) + sunsetSky.b * horizonWarmth),
            255
        };

        Color shadowColor = (Color){32, 46, 66, (unsigned char)(96 + 24 * horizonWarmth)};
        float baseIntensity = 1.56f + 0.48f * horizonWarmth;
        float intensity = baseIntensity * horizonAtten;

        Environment_SetSunDirection(sunDir);
        Environment_SetSunColor(sunColor);
        Environment_SetSunIntensity(intensity);
        Environment_SetAmbientColor(ambientColor);
        Environment_SetShadowColor(shadowColor);
    } else {
        float moonElev = fmaxf(-sunElevation, 0.38f);
        Vector3 moonDir = Vector3Normalize((Vector3){ sunAzimuth * 0.85f, -moonElev, 0.52f });
        Color moonColor = (Color){160, 202, 252, 255};
        Color nightAmbient = (Color){24, 38, 58, 255};
        Color nightShadow = (Color){10, 16, 26, 60};

        Environment_SetSunDirection(moonDir);
        Environment_SetSunColor(moonColor);
        Environment_SetSunIntensity(0.70f);
        Environment_SetAmbientColor(nightAmbient);
        Environment_SetShadowColor(nightShadow);
    }

    EnvShadow_InvalidateStaticCache();
}

typedef struct VFXTest_UILayout {
    Rectangle header, inspector, browser, help, metrics[3], cameraStatus;
    Rectangle timeSlider, mapButton, gfxButton, fogButton, recButton;
    int inspectorRows, browserColumns, browserRows;
    float rowHeight, browserCellWidth;
} VFXTest_UILayout;

static bool s_mapCycleRequested = false;

bool VFXTest_ConsumeMapCycleRequest(void)
{
    bool r = s_mapCycleRequested;
    s_mapCycleRequested = false;
    return r;
}

static VFXTest_UILayout VFXTest_UIGetLayout(void)
{
    float w = (float)GetScreenWidth(), h = (float)GetScreenHeight();
    float top = 16.0f;
#if defined(PLATFORM_ANDROID)
    top = 92.0f; /* ENGINE_LANDMINES: keep touch targets below the 84px inset. */
#endif
    float panelWidth = fminf(420.0f, fmaxf(300.0f, w * 0.36f));
    panelWidth = fminf(panelWidth, w - 24.0f);
    VFXTest_UILayout ui = {0};
    ui.header = (Rectangle){12.0f, top, w - 24.0f, 40.0f};
    float statusBottom = top + 40.0f;

    // Right-side buttons
    float rightCursor = ui.header.x + ui.header.width - 4.0f;
    float btnW = ui.header.width < 580.0f ? 52.0f : 62.0f;
    float wardW = ui.header.width < 580.0f ? 72.0f : 86.0f;
    rightCursor -= (3 * btnW + 8.0f + wardW + 4.0f);

    float fogW = ui.header.width < 700.0f ? 84.0f : 110.0f;
    rightCursor -= (fogW + 6.0f);
    ui.fogButton = (Rectangle){rightCursor + 6.0f, top + 5.0f, fogW, 30.0f};

    float gfxW = ui.header.width < 700.0f ? 76.0f : 96.0f;
    rightCursor -= (gfxW + 6.0f);
    ui.gfxButton = (Rectangle){rightCursor + 6.0f, top + 5.0f, gfxW, 30.0f};

    float mapW = ui.header.width < 700.0f ? 84.0f : 112.0f;
    rightCursor -= (mapW + 6.0f);
    ui.mapButton = (Rectangle){rightCursor + 6.0f, top + 5.0f, mapW, 30.0f};

    const float wideControlsWidth = 124.0f + 70.0f + 76.0f + 100.0f + 194.0f + 8.0f + 130.0f;
    if (rightCursor - ui.header.x >= wideControlsWidth) {
        float leftCursor = ui.header.x + 124.0f;
        ui.metrics[0] = (Rectangle){leftCursor, top, 66.0f, 40.0f}; leftCursor += 70.0f;
        ui.metrics[1] = (Rectangle){leftCursor, top, 72.0f, 40.0f}; leftCursor += 76.0f;
        ui.metrics[2] = (Rectangle){leftCursor, top, 96.0f, 40.0f}; leftCursor += 100.0f;

        float camW = 186.0f;
        ui.cameraStatus = (Rectangle){leftCursor, top, camW, 40.0f};
        leftCursor += camW + 8.0f;

        float sliderW = rightCursor - leftCursor - 8.0f;
        if (sliderW < 130.0f) sliderW = 130.0f;
        ui.timeSlider = (Rectangle){leftCursor, top, sliderW, 40.0f};
    } else {
        ui.header.height = 118.0f;
        float row2Y = top + 42.0f;
        float r2Left = 18.0f;
        ui.metrics[0] = (Rectangle){r2Left, row2Y, 68.0f, 34.0f}; r2Left += 72.0f;
        ui.metrics[1] = (Rectangle){r2Left, row2Y, 74.0f, 34.0f}; r2Left += 78.0f;
        ui.metrics[2] = (Rectangle){r2Left, row2Y, 98.0f, 34.0f}; r2Left += 104.0f;
        ui.cameraStatus = (Rectangle){r2Left, row2Y, w - 36.0f - r2Left, 34.0f};

        float row3Y = top + 78.0f;
        ui.timeSlider = (Rectangle){18.0f, row3Y, w - 36.0f, 34.0f};
        statusBottom = top + 118.0f;
    }

    float panelTop = fmaxf(176.0f, statusBottom + 40.0f);
    ui.rowHeight = 44.0f;
    float panelHeight = fminf(76.0f + fmaxf(1.0f, (float)s_inspectorParamCount) * ui.rowHeight, fmaxf(116.0f, h - panelTop - 48.0f));
    ui.inspector = (Rectangle){w - panelWidth - 12.0f, panelTop, panelWidth, panelHeight};
    ui.inspectorRows = (int)((ui.inspector.height - 76.0f) / ui.rowHeight);
    if (ui.inspectorRows < 1) ui.inspectorRows = 1;
    ui.browser = (Rectangle){12.0f, statusBottom + 12.0f, fminf(720.0f, w - 24.0f), fmaxf(140.0f, h - statusBottom - 60.0f)};
    ui.browserColumns = (int)((ui.browser.width - 20.0f) / 150.0f);
    if (ui.browserColumns < 1) ui.browserColumns = 1;
    ui.browserCellWidth = (ui.browser.width - 20.0f) / (float)ui.browserColumns;
    ui.browserRows = (int)((ui.browser.height - 100.0f) / 40.0f);
    if (ui.browserRows < 1) ui.browserRows = 1;
    ui.help = (Rectangle){12.0f, statusBottom + 12.0f, fminf(480.0f, w - 24.0f), fminf(320.0f, h - statusBottom - 32.0f)};
    float recW = 156.0f;
    ui.recButton = (Rectangle){w - 12.0f - recW, statusBottom + 6.0f, recW, 28.0f};
    return ui;
}

static Rectangle VFXTest_UIHeaderButton(VFXTest_UILayout ui, int index)
{
    float backW = ui.header.width < 580.0f ? 52.0f : 62.0f;
    float helpW = ui.header.width < 580.0f ? 52.0f : 62.0f;
    float fixW = ui.header.width < 580.0f ? 56.0f : 68.0f;
    float wardW = ui.header.width < 580.0f ? 72.0f : 86.0f;
    float rightEdge = ui.header.x + ui.header.width - 4.0f;
    if (index == 2) return (Rectangle){rightEdge - backW, ui.header.y + 5.0f, backW, 30.0f};
    if (index == 1) return (Rectangle){rightEdge - backW - 4.0f - helpW, ui.header.y + 5.0f, helpW, 30.0f};
    if (index == 0) return (Rectangle){rightEdge - backW - 4.0f - helpW - 4.0f - fixW, ui.header.y + 5.0f, fixW, 30.0f};
    return (Rectangle){rightEdge - backW - 4.0f - helpW - 4.0f - fixW - 4.0f - wardW, ui.header.y + 5.0f, wardW, 30.0f};
}

static Rectangle VFXTest_UIVolumeReleaseButton(VFXTest_UILayout ui)
{
    return (Rectangle){ui.inspector.x + ui.inspector.width - 86.0f,
                       ui.inspector.y + 7.0f, 76.0f, 25.0f};
}

static Rectangle VFXTest_UIInspectorRow(VFXTest_UILayout ui, int visibleRow)
{
    return (Rectangle){ui.inspector.x + 8.0f, ui.inspector.y + 42.0f + visibleRow * ui.rowHeight,
                       ui.inspector.width - 16.0f, ui.rowHeight - 4.0f};
}

static Rectangle VFXTest_UISliderTrack(Rectangle row)
{
    return (Rectangle){row.x + 8.0f, row.y + row.height - 7.0f, row.width - 84.0f, 5.0f};
}

static Rectangle VFXTest_UIParameterButton(Rectangle row, int direction)
{
    return (Rectangle){row.x + row.width - (direction < 0 ? 68.0f : 32.0f), row.y + 2.0f, 30.0f, row.height - 4.0f};
}

static Rectangle VFXTest_UITiltButton(VFXTest_UILayout ui, int direction)
{
    return (Rectangle){ui.cameraStatus.x + ui.cameraStatus.width - (direction < 0 ? 56.0f : 28.0f),
                       ui.cameraStatus.y + (ui.cameraStatus.height - 28.0f) * 0.5f, 26.0f, 28.0f};
}

static Rectangle VFXTest_UIFogButton(VFXTest_UILayout ui)
{
    return ui.fogButton;
}

static Rectangle VFXTest_UIBrowserCell(VFXTest_UILayout ui, int visibleIndex)
{
    return (Rectangle){ui.browser.x + 10.0f + (visibleIndex % ui.browserColumns) * ui.browserCellWidth,
                       ui.browser.y + 82.0f + (visibleIndex / ui.browserColumns) * 40.0f,
                       ui.browserCellWidth - 6.0f, 34.0f};
}

static Rectangle VFXTest_UIBrowserTab(VFXTest_UILayout ui, int category)
{
    return (Rectangle){ui.browser.x + 10.0f + category * 106.0f, ui.browser.y + 8.0f, 100.0f, 28.0f};
}

static Rectangle VFXTest_UIBrowserFilter(VFXTest_UILayout ui, int filter)
{
    float width = (ui.browser.width - 20.0f) / NEWFX_CAT_COUNT;
    return (Rectangle){ui.browser.x + 10.0f + filter * width, ui.browser.y + 42.0f, width - 3.0f, 26.0f};
}

static Rectangle VFXTest_UIForceButton(VFXTest_UILayout ui, bool vectorField)
{
    return (Rectangle){ui.help.x + (vectorField ? 124.0f : 12.0f), ui.help.y + ui.help.height - 42.0f, 106.0f, 30.0f};
}

bool VFXTest_IsPointerOverUI(void)
{
    if (s_hideAllUI) return false;
    if (s_vfxPointerCaptured || Sandbox_IsTouchJoystickPointerActive()) return true;
    VFXTest_UILayout ui = VFXTest_UIGetLayout();
    Vector2 mouse = GetMousePosition();
    if (CheckCollisionPointRec(mouse, ui.header)) return true;
    if (CheckCollisionPointRec(mouse, ui.cameraStatus)) return true;
    if (CheckCollisionPointRec(mouse, ui.timeSlider)) return true;
    if (CheckCollisionPointRec(mouse, ui.mapButton)) return true;
    if (CheckCollisionPointRec(mouse, ui.gfxButton)) return true;
    if (CheckCollisionPointRec(mouse, ui.fogButton)) return true;
    if (!s_isPanelOpen && !s_vfxHelpOpen && CheckCollisionPointRec(mouse, ui.recButton)) return true;
    for (int i = 0; i < 3; ++i) if (CheckCollisionPointRec(mouse, ui.metrics[i])) return true;
    if (s_isPanelOpen || s_vfxHelpOpen) return true; /* Modal panels own their backdrop. */
    if (s_inspectorParamCount > 0 && CheckCollisionPointRec(mouse, ui.inspector)) return true;
    if (!s_hideDebugOverlays && CheckCollisionPointRec(mouse, (Rectangle){12.0f, 164.0f, 298.0f, 76.0f})) return true;
    return false;
}

static bool VFXTest_UIButtonReleased(Rectangle rect)
{
    bool hover = CheckCollisionPointRec(GetMousePosition(), rect);
    if (hover && IsMouseButtonDown(MOUSE_BUTTON_LEFT) && !s_vfxButtonArmed) {
        s_vfxButtonArmed = true;
        s_vfxArmedButton = rect;
    }
    return hover && IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && s_vfxButtonArmed &&
           s_vfxArmedButton.x == rect.x && s_vfxArmedButton.y == rect.y &&
           s_vfxArmedButton.width == rect.width && s_vfxArmedButton.height == rect.height;
}

static int VFXTest_UIBrowserCount(void)
{
    if (s_testCategory == TEST_CAT_MESH) return (int)(sizeof(s_meshNames) / sizeof(s_meshNames[0]));
    int count = 0;
    for (int i = 0; i < VFXTest_NewFxCount(); ++i) if (s_newFxCategories[i] == s_newfxFilter) ++count;
    return count;
}

static int VFXTest_UIBrowserIndex(int visibleIndex)
{
    if (s_testCategory == TEST_CAT_MESH) return visibleIndex;
    for (int i = 0; i < VFXTest_NewFxCount(); ++i) {
        if (s_newFxCategories[i] != s_newfxFilter) continue;
        if (visibleIndex-- == 0) return i;
    }
    return -1;
}

static void VFXTest_UISelectFixture(int index, Vector3 playerPos)
{
    VFXTest_StopFixtures();
    s_testIndex = index;
    s_prefabStartPos = playerPos;
    s_meshTime = 0.0f;
    s_isPlayingMesh = true;
    if (s_testCategory == TEST_CAT_NEWFX) {
        VFXTest_FireNewFx(index, playerPos);
        s_isPlayingMesh = true; /* Keep event fixtures available for controls. */
    }
    s_isPanelOpen = false;
    s_vfxInspectorScroll = 0;
    VFXTest_RefreshInspectorParams(true);
}

static void VFXTest_UIRevealSelectedParameter(void)
{
    VFXTest_UILayout ui = VFXTest_UIGetLayout();
    if (s_inspectorSelectedParam < s_vfxInspectorScroll) s_vfxInspectorScroll = s_inspectorSelectedParam;
    if (s_inspectorSelectedParam >= s_vfxInspectorScroll + ui.inspectorRows)
        s_vfxInspectorScroll = s_inspectorSelectedParam - ui.inspectorRows + 1;
}

static void VFXTest_UILogParameter(int index)
{
    char value[64];
    VFX_Param_FormatValue(&s_inspectorParams[index], value, sizeof(value));
    TraceLog(LOG_INFO, "[VFXUI] %s / %s: %s", s_inspectorParams[index].group, s_inspectorParams[index].name, value);
}

static void VFXTest_SetVolumeTrailPreset(VFX_VolumeTrailPreset preset)
{
    VFX_VolumeTrail_ApplyPreset(&s_liveVolumeTrailConfig, preset);
    s_liveVolumeTrailConfigInit = true;
    s_volumeTrailPreviewReleased = false;
    s_volumeTrailPreviewTime = 0.0;
    VFX_KillVolumeTrail(s_vfxFixtureHandle[s_testIndex]);
    s_vfxFixtureHandle[s_testIndex] = -1;
    s_meshTime = 0.0f;
    s_vfxInspectorScroll = 0;
    VFXTest_RefreshInspectorParams(true);
}

static void VFXTest_VolumeTrailParameterEdited(const VFX_ParamDef *param, int previousPreset)
{
    if (!VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL")) return;
    if (param->valPtr == &s_liveVolumeTrailConfig.preset)
    {
        if (s_liveVolumeTrailConfig.preset != previousPreset)
            VFXTest_SetVolumeTrailPreset((VFX_VolumeTrailPreset)s_liveVolumeTrailConfig.preset);
    }
    else
        VFX_VolumeTrail_UpdateConfig(s_vfxFixtureHandle[s_testIndex], &s_liveVolumeTrailConfig);
}

static void VFXTest_ReplayGranular(bool presetChanged)
{
    if (presetChanged) {
        VFX_GranularConfig *cfg = VFX_Granular_GetLiveConfig();
        VFX_Granular_ApplyPreset(cfg, cfg->preset);
    }
    int selected = s_inspectorSelectedParam;
    VFXTest_RefreshInspectorParams(true);
    if (!presetChanged && selected < s_inspectorParamCount)
        s_inspectorSelectedParam = selected;
    VFXTest_UIRevealSelectedParameter();
    VFXTest_FireNewFx(s_testIndex, s_prefabStartPos);
    s_meshTime = 0.0f;
}

static void VFXTest_UIEditParameter(int index, int direction)
{
    VFX_ParamDef *param = &s_inspectorParams[index];
    if (!param->valPtr) return;
    int previousVolumePreset = s_liveVolumeTrailConfig.preset;
    if (param->type == VFX_PARAM_FLOAT) {
        float *value = (float *)param->valPtr;
        float before = *value;
        *value = fmaxf(param->minFloat, fminf(param->maxFloat, *value + direction * param->stepFloat));
        s_inspectorParamCount = VFXTest_GuidedParameterEdited(param, before,
            s_inspectorParams, s_inspectorParamCount, VFX_TEST_MAX_INSPECTOR_PARAMS);
    } else if (param->type == VFX_PARAM_INT) {
        int *value = (int *)param->valPtr;
        if (direction > 0 && *value < param->maxInt) ++*value;
        if (direction < 0 && *value > param->minInt) --*value;
        if (*value < param->minInt) *value = param->minInt;
        if (*value > param->maxInt) *value = param->maxInt;
    } else if (direction > 0) {
        VFX_Param_CycleNext(param);
    } else {
        VFX_Param_CyclePrev(param);
    }

    VFXTest_VolumeTrailParameterEdited(param, previousVolumePreset);

    if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL")) {
        VFXTest_MotionRibbonParameterEdited(param);
    }
    if (VFXTest_IsNewFxNamed("GRANULAR FLOW")) {
        VFXTest_ReplayGranular(param->valPtr == &VFX_Granular_GetLiveConfig()->preset);
        return;
    }

    if (param->type == VFX_PARAM_ENUM && strcmp(param->name, "Preset") == 0) {
        if (VFXTest_IsNewFxNamed("SEISMIC WAVE")) {
            VFX_SeismicWaveConfig *scfg = VFX_SeismicWave_GetLiveConfig();
            VFX_SeismicWave_ApplyPreset(scfg, scfg->preset);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("MARTIAL ENV BURST")) {
            s_meshTime = 0.0f;
        } else if (VFXTest_IsNewFxNamed("MARTIAL SHOCK CONE")) {
            VFX_MartialShockConeConfig *scfg = VFX_MartialShockCone_GetLiveConfig();
            VFX_MartialShockCone_ApplyPreset(scfg, scfg->preset);
            VFXTest_RefreshInspectorParams(true);
            s_meshTime = 0.0f;
        } else if (VFXTest_IsNewFxNamed("GUIDED EARTH")) {
            VFX_GuidedEarthConfig *ecfg = VFX_GuidedEarth_GetLiveConfig();
            VFX_GuidedEarth_ApplyPreset(ecfg, ecfg->preset);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("GUIDED LIQUID")) {
            VFX_GuidedLiquidConfig *lcfg = VFX_GuidedLiquid_GetLiveConfig();
            VFX_GuidedLiquid_ApplyPreset(lcfg, lcfg->preset);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("STONE PILLAR")) {
            VFX_EarthSpikeConfig *scfg = VFX_EarthSpike_GetLiveConfig();
            VFX_EarthSpike_ApplyPreset(scfg, scfg->preset);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("SWEEP SLASH") || VFXTest_IsNewFxNamed("PIERCING THRUST")) {
            VFX_SlashConfig *slcfg = VFXTest_IsNewFxNamed("PIERCING THRUST")
                ? VFX_Slash_GetThrustLiveConfig() : VFX_Slash_GetLiveConfig();
            VFX_Slash_ApplyPreset(slcfg, slcfg->preset);
            s_vfxFixtureHandle[26] = -1;
            s_vfxFixtureHandle[70] = -1;
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("FISSURE STREAK")) {
            VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
            VFX_EarthCrack_ApplyPreset(ccfg, ccfg->preset);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
            VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
            VFX_SurfaceFreeze_ApplyPreset(sf, sf->preset);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
            VFX_ColdAirflowConfig *ca = VFX_ColdAirflow_GetLiveConfig();
            VFX_ColdAirflow_ApplyPreset(ca, ca->preset);
            VFXTest_RefreshInspectorParams(true);
        }
    } else if (param->type == VFX_PARAM_ENUM && strcmp(param->name, "Style") == 0) {
        if (VFXTest_IsNewFxNamed("STONE PILLAR")) {
            VFX_EarthSpikeConfig *scfg = VFX_EarthSpike_GetLiveConfig();
            VFX_EarthSpike_ApplyStyle(scfg, scfg->style);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("FISSURE STREAK")) {
            VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
            VFX_EarthCrack_ApplyStyle(ccfg, ccfg->style);
            VFXTest_RefreshInspectorParams(true);
        } else if (VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
            VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
            VFX_SurfaceFreeze_ApplyStyle(sf, sf->style);
            VFXTest_RefreshInspectorParams(true);
        }
    }

    if (VFXTest_IsNewFxNamed("STONE PILLAR")) {
        VFX_EarthSpike_KillAll();
        Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){3.5f, 0.0f, 1.5f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        VFX_ComposeEarthSpikeEx(s_prefabStartPos, target, VFX_EarthSpike_GetLiveConfig());
    } else if (VFXTest_IsNewFxNamed("FISSURE STREAK")) {
        VFX_EarthCrack_KillAll();
        Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){5.0f, 0.0f, 2.0f});
        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
        VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
        ccfg->source = s_prefabStartPos;
        ccfg->target = target;
        ccfg->seed = 0; // Trigger automatic unique seed diversification
        VFX_ComposeEarthCrack(ccfg);
    } else if (VFXTest_IsNewFxNamed("SURFACE BURN")) {
        VFXTest_ReplaySurfaceBurn();
    } else if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
        VFXTest_ReplayColdAirflow();
    } else if (VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
        VFX_SurfaceFreeze_KillAll();
        s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(s_prefabStartPos, s_prefabStartPos, false);
    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI CHARGE")) {
        VFX_VolumetricQiCharge_KillAll();
        s_vfxFixtureHandle[76] = VFXTest_FireVolumetricQiCharge(s_prefabStartPos);
    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC ENERGY BURST")) {
        VFX_VolumetricEnergyBurst_KillAll();
        s_vfxFixtureHandle[77] = VFXTest_FireVolumetricEnergyBurst(s_prefabStartPos);
    } else if (VFXTest_IsNewFxNamed("RAYMARCH SHOCKWAVE")) {
        VFX_RaymarchShockwave_KillAll();
        s_vfxFixtureHandle[78] = VFXTest_FireRaymarchShockwave(s_prefabStartPos);
    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER")) {
        VFXTest_ReplayVolumetricQiTransfer();
    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE")) {
        VFXTest_ReplayArcaneNode(s_prefabStartPos);
    }
}

static bool VFXTest_UIHandleInput(Vector3 playerPos)
{
    if (s_hideAllUI) { s_vfxPointerCaptured = false; s_vfxButtonArmed = false; return false; }
    VFXTest_UILayout ui = VFXTest_UIGetLayout();
    s_clickedOnUI = VFXTest_IsPointerOverUI();
    if (s_clickedOnUI && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) s_vfxPointerCaptured = true;
    bool back = false;
    if (VFXTest_UIButtonReleased(VFXTest_UIFogButton(ui))) {
        FogRenderMode mode = Fog_GetRenderMode();
        Fog_SetRenderMode(mode == FOG_MODE_OFF ? FOG_MODE_HEIGHT :
                          mode == FOG_MODE_HEIGHT ? FOG_MODE_VOLUMETRIC : FOG_MODE_OFF);
    }
    if (VFXTest_UIButtonReleased(ui.mapButton)) {
        s_mapCycleRequested = true;
    }
    if (VFXTest_UIButtonReleased(ui.gfxButton)) {
        GfxQuality_Cycle();
    }
    if (!s_isPanelOpen && !s_vfxHelpOpen && VFXTest_UIButtonReleased(ui.recButton)) {
        VFXRecorder_Toggle(60);
    }
    Vector2 mouse = GetMousePosition();
    Rectangle timeHit = {ui.timeSlider.x, ui.timeSlider.y, ui.timeSlider.width, ui.timeSlider.height};
    if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, timeHit)) {
        s_vfxDraggingTimeOfDay = true;
        s_vfxPointerCaptured = true;
    }
    if (s_vfxDraggingTimeOfDay) {
        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            s_vfxPointerCaptured = true;
            float trackX = ui.timeSlider.x + 80.0f;
            float trackW = fmaxf(40.0f, ui.timeSlider.width - 90.0f);
            float norm = fmaxf(0.0f, fminf(1.0f, (mouse.x - trackX) / trackW));
            s_vfxTimeOfDayHours = norm * 24.0f;
            VFXTest_ApplyTimeOfDay(s_vfxTimeOfDayHours);
        } else {
            s_vfxDraggingTimeOfDay = false;
        }
    }
    if (VFXTest_UIButtonReleased(VFXTest_UIHeaderButton(ui, 0))) { s_isPanelOpen = !s_isPanelOpen; s_vfxHelpOpen = false; }
    if (VFXTest_UIButtonReleased(VFXTest_UIHeaderButton(ui, 1))) { s_vfxHelpOpen = !s_vfxHelpOpen; s_isPanelOpen = false; }
    if (VFXTest_UIButtonReleased(VFXTest_UIHeaderButton(ui, 2))) back = true;
    if (VFXTest_UIButtonReleased(VFXTest_UIHeaderButton(ui, 3))) {
        PlayerWardrobe *pw = Sandbox_GetPlayerWardrobe();
        ModularInstance *inst = Sandbox_GetPlayerModularInstance();
        if (pw && inst) UI_Wardrobe_Toggle(pw, inst);
    }
    if (!s_isPanelOpen && !s_vfxHelpOpen) {
        if (VFXTest_UIButtonReleased(VFXTest_UITiltButton(ui, -1))) s_vfxPendingTiltStep = -1;
        if (VFXTest_UIButtonReleased(VFXTest_UITiltButton(ui, 1))) s_vfxPendingTiltStep = 1;
    }
    if (s_isPanelOpen) {
        for (int i = 0; i < TEST_CAT_COUNT; ++i) if (VFXTest_UIButtonReleased(VFXTest_UIBrowserTab(ui, i))) {
            s_testCategory = i; s_vfxBrowserScroll = 0;
        }
        if (s_testCategory == TEST_CAT_NEWFX) for (int i = 0; i < NEWFX_CAT_COUNT; ++i)
            if (VFXTest_UIButtonReleased(VFXTest_UIBrowserFilter(ui, i))) { s_newfxFilter = i; s_vfxBrowserScroll = 0; }
        int count = VFXTest_UIBrowserCount();
        int maxScroll = (count + ui.browserColumns - 1) / ui.browserColumns - ui.browserRows;
        if (maxScroll < 0) maxScroll = 0;
        if (CheckCollisionPointRec(GetMousePosition(), ui.browser)) s_vfxBrowserScroll -= (int)GetMouseWheelMove();
        if (s_vfxBrowserScroll < 0) s_vfxBrowserScroll = 0;
        if (s_vfxBrowserScroll > maxScroll) s_vfxBrowserScroll = maxScroll;
        int first = s_vfxBrowserScroll * ui.browserColumns;
        for (int i = 0; i < ui.browserColumns * ui.browserRows && first + i < count; ++i)
            if (VFXTest_UIButtonReleased(VFXTest_UIBrowserCell(ui, i))) {
                int index = VFXTest_UIBrowserIndex(first + i);
                if (index >= 0) VFXTest_UISelectFixture(index, playerPos);
                break;
            }
    } else if (!s_vfxHelpOpen && s_inspectorParamCount > 0) {
        if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL") &&
            VFXTest_UIButtonReleased(VFXTest_UIVolumeReleaseButton(ui)))
        {
            if (s_volumeTrailPreviewReleased)
            {
                VFX_KillVolumeTrail(s_vfxFixtureHandle[s_testIndex]);
                s_vfxFixtureHandle[s_testIndex] = -1;
                s_volumeTrailPreviewTime = 0.0;
            }
            else
                VFX_VolumeTrail_Stop(s_vfxFixtureHandle[s_testIndex]);
            s_volumeTrailPreviewReleased = !s_volumeTrailPreviewReleased;
        }
        int maxScroll = s_inspectorParamCount - ui.inspectorRows;
        if (maxScroll < 0) maxScroll = 0;
        if (CheckCollisionPointRec(GetMousePosition(), ui.inspector)) s_vfxInspectorScroll -= (int)GetMouseWheelMove();
        if (s_vfxInspectorScroll < 0) s_vfxInspectorScroll = 0;
        if (s_vfxInspectorScroll > maxScroll) s_vfxInspectorScroll = maxScroll;

        Vector2 mouse = GetMousePosition();
        if (s_vfxDraggingSlider >= 0 && s_vfxDraggingSlider < s_inspectorParamCount &&
            IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            s_vfxPointerCaptured = true;
            int visRow = s_vfxDraggingSlider - s_vfxInspectorScroll;
            Rectangle rect = VFXTest_UIInspectorRow(ui, visRow);
            Rectangle track = VFXTest_UISliderTrack(rect);
            float t = fmaxf(0.0f, fminf(1.0f, (mouse.x - track.x) / track.width));
            VFX_ParamDef *param = &s_inspectorParams[s_vfxDraggingSlider];
            float before = (param->type == VFX_PARAM_FLOAT && param->valPtr) ? *(float*)param->valPtr : 0.0f;
            int previousVolumePreset = s_liveVolumeTrailConfig.preset;
            VFX_Param_SetNormalized(param, t);
            if (param->type == VFX_PARAM_FLOAT) {
                s_inspectorParamCount = VFXTest_GuidedParameterEdited(param, before,
                    s_inspectorParams, s_inspectorParamCount, VFX_TEST_MAX_INSPECTOR_PARAMS);
            }
            VFXTest_VolumeTrailParameterEdited(param, previousVolumePreset);
            VFXTest_UILogParameter(s_vfxDraggingSlider);
            if (VFXTest_IsNewFxNamed("STONE PILLAR")) {
                VFX_EarthSpikeConfig *scfg = VFX_EarthSpike_GetLiveConfig();
                if (strcmp(param->name, "Preset") == 0) {
                    VFX_EarthSpike_ApplyPreset(scfg, scfg->preset);
                } else if (strcmp(param->name, "Style") == 0) {
                    VFX_EarthSpike_ApplyStyle(scfg, scfg->style);
                }
                VFX_EarthSpike_KillAll();
                Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){3.5f, 0.0f, 1.5f});
                target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                VFX_ComposeEarthSpikeEx(s_prefabStartPos, target, scfg);
            } else if (VFXTest_IsNewFxNamed("SWEEP SLASH") || VFXTest_IsNewFxNamed("PIERCING THRUST")) {
                VFX_SlashConfig *slcfg = VFXTest_IsNewFxNamed("PIERCING THRUST")
                    ? VFX_Slash_GetThrustLiveConfig() : VFX_Slash_GetLiveConfig();
                if (strcmp(param->name, "Preset") == 0) {
                    VFX_Slash_ApplyPreset(slcfg, slcfg->preset);
                }
                s_vfxFixtureHandle[26] = -1;
                s_vfxFixtureHandle[70] = -1;
            } else if (VFXTest_IsNewFxNamed("FISSURE STREAK")) {
                VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
                if (strcmp(param->name, "Preset") == 0) {
                    VFX_EarthCrack_ApplyPreset(ccfg, ccfg->preset);
                } else if (strcmp(param->name, "Style") == 0) {
                    VFX_EarthCrack_ApplyStyle(ccfg, ccfg->style);
                }
                VFX_EarthCrack_KillAll();
                Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){5.0f, 0.0f, 2.0f});
                target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                ccfg->source = s_prefabStartPos;
                ccfg->target = target;
                ccfg->seed = 0; // Trigger automatic unique seed diversification
                VFX_ComposeEarthCrack(ccfg);
            } else if (VFXTest_IsNewFxNamed("SURFACE BURN")) {
                VFXTest_ReplaySurfaceBurn();
            } else if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
                VFX_ColdAirflowConfig *ca = VFX_ColdAirflow_GetLiveConfig();
                if (strcmp(param->name, "Preset") == 0) {
                    VFX_ColdAirflow_ApplyPreset(ca, ca->preset);
                }
                VFXTest_ReplayColdAirflow();
            } else if (VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
                VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
                if (strcmp(param->name, "Preset") == 0) {
                    VFX_SurfaceFreeze_ApplyPreset(sf, sf->preset);
                } else if (strcmp(param->name, "Style") == 0) {
                    VFX_SurfaceFreeze_ApplyStyle(sf, sf->style);
                }
                VFX_SurfaceFreeze_KillAll();
                s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(s_prefabStartPos, s_prefabStartPos, false);
            } else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI CHARGE")) {
                VFX_VolumetricQiCharge_KillAll();
                s_vfxFixtureHandle[76] = VFXTest_FireVolumetricQiCharge(s_prefabStartPos);
            } else if (VFXTest_IsNewFxNamed("VOLUMETRIC ENERGY BURST")) {
                VFX_VolumetricEnergyBurst_KillAll();
                s_vfxFixtureHandle[77] = VFXTest_FireVolumetricEnergyBurst(s_prefabStartPos);
            } else if (VFXTest_IsNewFxNamed("RAYMARCH SHOCKWAVE")) {
                VFX_RaymarchShockwave_KillAll();
                s_vfxFixtureHandle[78] = VFXTest_FireRaymarchShockwave(s_prefabStartPos);
            } else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER")) {
                VFXTest_ReplayVolumetricQiTransfer();
            } else if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE")) {
                VFXTest_ReplayArcaneNode(s_prefabStartPos);
            } else if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL")) {
                VFXTest_MotionRibbonParameterEdited(param);
            }
        } else {
            for (int row = 0; row < ui.inspectorRows && row + s_vfxInspectorScroll < s_inspectorParamCount; ++row) {
                int index = row + s_vfxInspectorScroll;
                Rectangle rect = VFXTest_UIInspectorRow(ui, row);
                Rectangle track = VFXTest_UISliderTrack(rect);
                Rectangle trackHit = {track.x, track.y - 6.0f, track.width, track.height + 12.0f};

                if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, trackHit) &&
                    !CheckCollisionPointRec(mouse, VFXTest_UIParameterButton(rect, -1)) &&
                    !CheckCollisionPointRec(mouse, VFXTest_UIParameterButton(rect, 1))) {
                    s_vfxDraggingSlider = index;
                    s_inspectorSelectedParam = index;
                    s_vfxPointerCaptured = true;
                    float t = fmaxf(0.0f, fminf(1.0f, (mouse.x - track.x) / track.width));
                    VFX_ParamDef *param = &s_inspectorParams[index];
                    float before = (param->type == VFX_PARAM_FLOAT && param->valPtr) ? *(float*)param->valPtr : 0.0f;
                    int previousVolumePreset = s_liveVolumeTrailConfig.preset;
                    VFX_Param_SetNormalized(param, t);
                    if (param->type == VFX_PARAM_FLOAT) {
                        s_inspectorParamCount = VFXTest_GuidedParameterEdited(param, before,
                            s_inspectorParams, s_inspectorParamCount, VFX_TEST_MAX_INSPECTOR_PARAMS);
                    }
                    VFXTest_VolumeTrailParameterEdited(param, previousVolumePreset);
                    VFXTest_UILogParameter(index);
                    if (VFXTest_IsNewFxNamed("STONE PILLAR")) {
                        VFX_EarthSpikeConfig *scfg = VFX_EarthSpike_GetLiveConfig();
                        if (strcmp(param->name, "Preset") == 0) {
                            VFX_EarthSpike_ApplyPreset(scfg, scfg->preset);
                        } else if (strcmp(param->name, "Style") == 0) {
                            VFX_EarthSpike_ApplyStyle(scfg, scfg->style);
                        }
                        VFX_EarthSpike_KillAll();
                        Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){3.5f, 0.0f, 1.5f});
                        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                        VFX_ComposeEarthSpikeEx(s_prefabStartPos, target, scfg);
                    } else if (VFXTest_IsNewFxNamed("SWEEP SLASH") || VFXTest_IsNewFxNamed("PIERCING THRUST")) {
                        VFX_SlashConfig *slcfg = VFXTest_IsNewFxNamed("PIERCING THRUST")
                            ? VFX_Slash_GetThrustLiveConfig() : VFX_Slash_GetLiveConfig();
                        if (strcmp(param->name, "Preset") == 0) {
                            VFX_Slash_ApplyPreset(slcfg, slcfg->preset);
                        }
                        s_vfxFixtureHandle[26] = -1;
                        s_vfxFixtureHandle[70] = -1;
                    } else if (VFXTest_IsNewFxNamed("FISSURE STREAK")) {
                        VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
                        if (strcmp(param->name, "Preset") == 0) {
                            VFX_EarthCrack_ApplyPreset(ccfg, ccfg->preset);
                        } else if (strcmp(param->name, "Style") == 0) {
                            VFX_EarthCrack_ApplyStyle(ccfg, ccfg->style);
                        }
                        VFX_EarthCrack_KillAll();
                        Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){5.0f, 0.0f, 2.0f});
                        target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                        ccfg->source = s_prefabStartPos;
                        ccfg->target = target;
                        ccfg->seed = 0; // Trigger automatic unique seed diversification
                        VFX_ComposeEarthCrack(ccfg);
                    } else if (VFXTest_IsNewFxNamed("SURFACE BURN")) {
                        VFXTest_ReplaySurfaceBurn();
                    } else if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
                        VFX_ColdAirflowConfig *ca = VFX_ColdAirflow_GetLiveConfig();
                        if (strcmp(param->name, "Preset") == 0) {
                            VFX_ColdAirflow_ApplyPreset(ca, ca->preset);
                        }
                        VFXTest_ReplayColdAirflow();
                    } else if (VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
                        VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
                        if (strcmp(param->name, "Preset") == 0) {
                            VFX_SurfaceFreeze_ApplyPreset(sf, sf->preset);
                        } else if (strcmp(param->name, "Style") == 0) {
                            VFX_SurfaceFreeze_ApplyStyle(sf, sf->style);
                        }
                        VFX_SurfaceFreeze_KillAll();
                        s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(s_prefabStartPos, s_prefabStartPos, false);
                    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI CHARGE")) {
                        VFX_VolumetricQiCharge_KillAll();
                        s_vfxFixtureHandle[76] = VFXTest_FireVolumetricQiCharge(s_prefabStartPos);
                    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC ENERGY BURST")) {
                        VFX_VolumetricEnergyBurst_KillAll();
                        s_vfxFixtureHandle[77] = VFXTest_FireVolumetricEnergyBurst(s_prefabStartPos);
                    } else if (VFXTest_IsNewFxNamed("RAYMARCH SHOCKWAVE")) {
                        VFX_RaymarchShockwave_KillAll();
                        s_vfxFixtureHandle[78] = VFXTest_FireRaymarchShockwave(s_prefabStartPos);
                    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER")) {
                        VFXTest_ReplayVolumetricQiTransfer();
                    } else if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE")) {
                        VFXTest_ReplayArcaneNode(s_prefabStartPos);
                    } else if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL")) {
                        VFXTest_MotionRibbonParameterEdited(param);
                    }
                    break;
                } else if (VFXTest_UIButtonReleased(VFXTest_UIParameterButton(rect, -1))) {
                    s_inspectorSelectedParam = index; VFXTest_UIEditParameter(index, -1); VFXTest_UILogParameter(index);
                } else if (VFXTest_UIButtonReleased(VFXTest_UIParameterButton(rect, 1))) {
                    s_inspectorSelectedParam = index; VFXTest_UIEditParameter(index, 1); VFXTest_UILogParameter(index);
                } else if (VFXTest_UIButtonReleased(rect)) s_inspectorSelectedParam = index;
            }
        }
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        s_vfxButtonArmed = false;
        s_vfxPointerCaptured = false;
        // Commit one cast on release instead of rebuilding thousands of grains per drag frame.
        if (s_vfxDraggingSlider >= 0 && s_vfxDraggingSlider < s_inspectorParamCount &&
            VFXTest_IsNewFxNamed("GRANULAR FLOW"))
            VFXTest_ReplayGranular(s_inspectorParams[s_vfxDraggingSlider].valPtr == &VFX_Granular_GetLiveConfig()->preset);
        s_vfxDraggingSlider = -1;
    }
    return back;
}

static void VFXTest_UIText(const char *text, Rectangle rect, int fontSize, Color color)
{
    if (!text || rect.width <= 0 || rect.height <= 0) return;
    int textW = MeasureText(text, fontSize);
    int xOffset = 6;
    if (rect.width >= textW + 8) {
        xOffset = (int)(rect.width - textW) / 2;
    } else {
        xOffset = 2;
    }
    // Avoid BeginScissorMode here: on letterboxed Vulkan swapchains (e.g. Android),
    // screen-space scissor rects do not match the viewport-offset UI coordinates.
    DrawText(text, (int)rect.x + xOffset, (int)rect.y + (int)(rect.height - fontSize) / 2, fontSize, color);
}

static void VFXTest_UIFittedText(const char *text, Rectangle rect, int fontSize, Color color)
{
    if (!text || rect.width <= 0.0f || rect.height <= 0.0f) return;
    if (MeasureText(text, fontSize) + 8 <= rect.width)
    {
        VFXTest_UIText(text, rect, fontSize, color);
        return;
    }
    char fitted[128];
    size_t length = strlen(text);
    if (length > sizeof(fitted) - 4) length = sizeof(fitted) - 4;
    while (length > 0)
    {
        while (length > 0 && ((unsigned char)text[length] & 0xC0u) == 0x80u)
            length--;
        memcpy(fitted, text, length);
        memcpy(fitted + length, "...", 4);
        if (MeasureText(fitted, fontSize) + 8 <= rect.width)
        {
            VFXTest_UIText(fitted, rect, fontSize, color);
            return;
        }
        if (length > 0) length--;
    }
}

static void VFXTest_UIDrawButton(Rectangle rect, const char *text, bool active)
{
    bool hover = CheckCollisionPointRec(GetMousePosition(), rect);
    Color fill = active ? (Color){48, 83, 90, 245} : (hover ? (Color){48, 57, 68, 245} : (Color){28, 35, 44, 245});
    DrawRectangleRounded(rect, 0.15f, 4, fill);
    DrawRectangleRoundedLines(rect, 0.15f, 4, active ? SKYBLUE : (Color){75, 85, 97, 255});
    VFXTest_UIFittedText(text, rect, 12, active ? SKYBLUE : RAYWHITE);
}

static int VFXTest_SpawnVolumeTrail(Vector3 origin, const Matrix *transform)
{
    Vector3 axis = {0.0f, 1.0f, 0.0f};
    if (s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_FLAME_JET ||
        s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_DRAGON_BREATH ||
        s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_WATER_TORRENT)
    {
        origin.y += 1.05f;
        axis = (Vector3){0.92f, 0.24f, 0.28f};
    }
    else if (s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_GROUND_FOG)
    {
        origin.y += 0.35f;
        axis = (Vector3){0.89f, 0.03f, 0.45f};
    }
    return VFX_VolumeTrail_SpawnEx(&s_liveVolumeTrailConfig, origin, axis, transform);
}

void VFXTest_UpdateVolumeTrail(float dt)
{
    if (!s_isPlayingMesh || s_volumeTrailPreviewReleased ||
        !VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL"))
        return;

    int index = s_testIndex;
    if (!s_vfxAnimationPaused && isfinite(dt) && dt > 0.0f)
        s_volumeTrailPreviewTime += dt;

    // Update the source before TrailSystem samples it. Fixed presets only
    // read the origin and axis at spawn.
    float speed = s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_SWORD_QI_WAKE ? 2.8f : 1.9f;
    float angle = (float)remainder(s_volumeTrailPreviewTime * speed - 2.6, 10.0 * PI);
    Vector3 pos;
    if (s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_SWORD_QI_WAKE)
    {
        // Fast sweeping martial-arts slash arc
        pos = Vector3Add(s_prefabStartPos,
            (Vector3){2.60f * sinf(angle), 1.35f + 0.55f * sinf(angle * 0.8f), 2.10f * cosf(angle)});
    }
    else if (s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_TAIJI_YIN_YANG)
    {
        // Flowing figure-8 Taiji sweep
        pos = Vector3Add(s_prefabStartPos,
            (Vector3){2.45f * sinf(angle), 1.25f + 0.35f * sinf(2.0f * angle), 1.55f * sinf(2.0f * angle)});
    }
    else
    {
        float height = s_liveVolumeTrailConfig.preset == VFX_VOLUME_TRAIL_DUST_SKID ?
            0.12f : 1.20f + 0.28f * cosf(1.2f * angle);
        pos = Vector3Add(s_prefabStartPos,
            (Vector3){2.35f * sinf(angle), height, 2.35f * cosf(angle)});
    }
    s_vfxFixtureXf[index] = MatrixTranslate(pos.x, pos.y, pos.z);
    if (!VFX_VolumeTrail_IsActive(s_vfxFixtureHandle[index]))
        s_vfxFixtureHandle[index] = VFXTest_SpawnVolumeTrail(s_prefabStartPos, &s_vfxFixtureXf[index]);
}

static bool VFXTest_UIVariantUsesShift(void)
{
    return VFXTest_IsNewFxNamed("RIBBON BURST") ||
           VFXTest_IsNewFxNamed("WOOD VINE") ||
           VFXTest_IsNewFxNamed("GUIDED MOTION") ||
           VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL") ||
           VFXTest_IsNewFxNamed("GUIDED FIRE") ||
           VFXTest_IsNewFxNamed("GUIDED EARTH") ||
           VFXTest_IsNewFxNamed("GRANULAR FLOW") ||
           VFXTest_IsNewFxNamed("SEISMIC WAVE") ||
           VFXTest_IsNewFxNamed("GUIDED LIQUID") ||
           VFXTest_IsNewFxNamed("GAS SHOCKWAVE") ||
           VFXTest_IsNewFxNamed("SHOCKWAVE");
}

static const char *VFXTest_UIActiveVariant(void)
{
    if (VFXTest_IsNewFxNamed("WOOD VINE")) return VFX_WoodVineVariant_Name(s_liveWoodVineConfig.variant);
    if (VFXTest_IsNewFxNamed("GUIDED MOTION")) return s_guidedFixturePresetNames[s_guidedFixturePreset];
    if (VFXTest_IsNewFxNamed("MESH PARTICLE EMITTER")) return VFX_MeshParticleVariant_Name(s_meshParticleFixtureVariant);
    if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL")) return VFX_VolumeTrailPreset_Name((VFX_VolumeTrailPreset)s_liveVolumeTrailConfig.preset);
    if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL")) return MotionRibbonFixturePresetName(s_motionRibbonFixturePreset);
    if (VFXTest_IsNewFxNamed("MARTIAL ENV BURST")) return VFX_MartialEnvBurstPreset_Name(VFX_MartialEnvBurst_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("MARTIAL SHOCK CONE")) return VFX_MartialShockConePreset_Name(VFX_MartialShockCone_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("SWEEP SLASH")) return VFX_SlashPreset_Name(VFX_Slash_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("PIERCING THRUST")) return VFX_SlashPreset_Name(VFX_Slash_GetThrustLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("[PARTICLE] SMOKE VOLUME")) return VFX_SmokeStyle_Name(s_smokeVolumeFixtureStyle);
    if (VFXTest_IsNewFxNamed("MESH SURFACE AURA")) return VFX_MeshSurfaceAuraVariant_Name(s_meshSurfaceAuraFixtureVariant);
    if (VFXTest_IsNewFxNamed("PARTICLE RING")) {
        const VFX_ParticleRingConfig *rc = VFX_ParticleRing_GetLiveConfig();
        return TextFormat("%s | %s", VFX_ParticleRingOrientation_Name(rc->orientation), VFX_ParticleRingVariant_Name(rc->variant));
    }
    if (VFXTest_IsNewFxNamed("IMPACT DUST")) return VFX_ImpactDustVariant_Name(s_impactDustFixtureVariant);
    if (VFXTest_IsNewFxNamed("GRANULAR FLOW")) return VFX_GranularPreset_Name(VFX_Granular_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("GUIDED FIRE")) return VFX_FirePreset_Name(VFX_Fire_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("GAS SHOCKWAVE")) return VFX_GasShockwavePreset_Name(VFX_GasShockwave_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("SHOCKWAVE")) {
        const VFX_ShockwaveDesc *sd = VFXTest_GetShockwaveDesc();
        return TextFormat("%s | %s", VFX_ShockwaveShape_Name(sd->shape), VFX_ShockwaveVariant_Name(sd->variant));
    }
    if (VFXTest_IsNewFxNamed("OPTICAL FLARE")) return VFX_OpticalFlareVariant_Name(VFX_OpticalFlare_GetLiveConfig()->variant);
    if (VFXTest_IsNewFxNamed("GROUND PULSE")) return VFX_GroundPulsePreset_Name(VFX_GroundPulse_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("SWORD FAN ARC")) return VFX_SwordFanPreset_Name(VFX_SwordFan_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("QI SWORD ORBIT")) return VFX_QiSwordOrbitPreset_Name(VFX_QiSwordOrbit_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("TEN RINGS")) return TextFormat("%s | %s", VFX_TenRingsMode_Name(VFX_TenRings_GetLiveConfig()->mode), VFX_TenRingsPreset_Name(VFX_TenRings_GetLiveConfig()->preset));
    if (VFXTest_IsNewFxNamed("SURFACE BURN")) return VFX_SurfaceBurnMode_Name(VFX_SurfaceBurn_GetLiveConfig()->mode);
    if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
        return VFX_ColdAirflowPreset_Name(VFX_ColdAirflow_GetLiveConfig()->preset);
    }
    if (VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
        const VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
        return TextFormat("%s | %s", VFX_SurfaceFreezeMode_Name(sf->mode), VFX_SurfaceFreezeStyle_Name(sf->style));
    }
    if (VFXTest_IsNewFxNamed("VOLUMETRIC QI CHARGE")) {
        return VFX_VolumetricEnergyPalette_Name(VFX_VolumetricQiCharge_GetLiveConfig()->palette);
    }
    if (VFXTest_IsNewFxNamed("VOLUMETRIC ENERGY BURST")) {
        return VFX_VolumetricEnergyPalette_Name(VFX_VolumetricEnergyBurst_GetLiveConfig()->palette);
    }
    if (VFXTest_IsNewFxNamed("RAYMARCH SHOCKWAVE")) {
        const VFX_RaymarchShockwaveConfig *rs = VFX_RaymarchShockwave_GetLiveConfig();
        return TextFormat("%s | %s", VFX_RaymarchShockwaveShape_Name(rs->shape),
                          VFX_VolumetricEnergyPalette_Name(rs->palette));
    }
    if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER")) {
        const VFX_VolumetricQiTransferConfig *qt = VFX_VolumetricQiTransfer_GetLiveConfig();
        return TextFormat("%s | %s", VFX_VolumetricQiTransferStyle_Name(qt->style),
                          VFX_VolumetricQiTransferPalette_Name(qt->palette));
    }
    if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE")) {
        const VFX_ArcaneNodeConfig *an = VFX_ArcaneNode_GetLiveConfig();
        return TextFormat("%s | %s | %s", VFX_ArcaneNodeMode_Name(an->mode),
                          VFX_ArcaneNodeOrientation_Name(an->orientation),
                          VFX_VolumetricQiTransferPalette_Name(an->palette));
    }
    if (VFXTest_IsNewFxNamed("INK SPREAD")) return VFX_InkSpreadVariant_Name(VFX_InkSpread_GetLiveConfig()->variant);
    if (VFXTest_IsNewFxNamed("QI STRAND VEIL")) return VFX_QiStrandsVariant_Name(VFX_QiStrands_GetLiveConfig()->variant);
    if (VFXTest_IsNewFxNamed("STRIKE BEAM")) return VFX_StrikeBeamVariant_Name(VFX_StrikeBeam_GetLiveConfig()->variant);
    if (VFXTest_IsNewFxNamed("TAIJI MOTES")) return VFX_TaijiMotesVariant_Name(VFX_TaijiMotes_GetLiveConfig()->variant);
    if (VFXTest_IsNewFxNamed("PALM SEAL")) return VFX_PalmSealMode_Name(VFX_PalmSeal_GetLiveConfig()->mode);
    if (VFXTest_IsNewFxNamed("VENOM MIASMA")) return VFX_VenomMiasmaMode_Name(VFX_VenomMiasma_GetLiveConfig()->mode);
    if (VFXTest_IsNewFxNamed("RUNE CIRCLE")) return VFX_RuneCircleVariant_Name(VFX_RuneCircle_GetLiveConfig()->variant);
    if (VFXTest_IsNewFxNamed("SHIELD SHELL")) return VFX_ShieldPreset_Name(VFXTest_GetShieldDesc()->preset);
    if (VFXTest_IsNewFxNamed("GUIDED EARTH")) return VFX_GuidedEarthPreset_Name(VFX_GuidedEarth_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("GUIDED LIQUID")) {
        const VFX_GuidedLiquidConfig *gl = VFX_GuidedLiquid_GetLiveConfig();
        return TextFormat("%s | %s", VFX_GuidedLiquidPreset_Name(gl->preset), VFX_LiquidBackend_Name(gl->renderBackend));
    }
    if (VFXTest_IsNewFxNamed("WATER DRAGON")) return VFX_WaterDragonPreset_Name(VFX_WaterDragon_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("WATER SPLASH")) return VFX_WaterSplashPreset_Name(VFX_WaterSplash_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("WATER DROPLETS")) return VFX_WaterDropletsPreset_Name(VFX_WaterDroplets_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("TSUNAMI SWE")) return VFX_TsunamiPreset_Name(VFX_Tsunami_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("MIST VEIL")) return VFX_MistVeilPreset_Name(VFX_MistVeil_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("ICE CRYSTAL")) return VFX_IceCrystalPreset_Name(VFX_IceCrystal_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("SEISMIC WAVE")) return VFX_SeismicWavePreset_Name(VFX_SeismicWave_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("STONE PILLAR")) return VFX_EarthSpikePreset_Name(VFX_EarthSpike_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("FISSURE STREAK")) return VFX_EarthCrackPreset_Name(VFX_EarthCrack_GetLiveConfig()->preset);
    if (VFXTest_IsNewFxNamed("SURFACE IMPACT")) return VFXTest_SurfaceImpactReceiverName(s_surfaceImpactFixtureSurface);
    if (VFXTest_IsNewFxNamed("RIBBON BURST")) {
        const VFX_RibbonBurstConfig *rb = VFX_RibbonBurst_GetLiveConfig();
        return TextFormat("%s | %s", VFX_RibbonBurstVariant_Name(rb->variant), VFX_TrailPreset_Name(rb->trailPreset));
    }
    return NULL;
}

static void VFXTest_UIDraw(void)
{
    VFXTest_UILayout ui = VFXTest_UIGetLayout();
    DrawRectangleRounded(ui.header, 0.12f, 4, (Color){15, 20, 27, 230});
    const char *name = s_testCategory == TEST_CAT_NEWFX && s_testIndex >= 0 && s_testIndex < VFXTest_NewFxCount()
                       ? s_newFxNames[s_testIndex] : "MESH PREVIEW";
    Rectangle title = {ui.header.x + 6.0f, ui.header.y, 115.0f, 40.0f};
    if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL")) name = "Volume Trail";
    title.width = fminf(title.width, ui.mapButton.x - title.x - 4.0f);
    VFXTest_UIFittedText(name, title, 13, RAYWHITE);
    VFXTest_UIDrawButton(VFXTest_UIHeaderButton(ui, 0), "Fixtures", s_isPanelOpen);
    VFXTest_UIDrawButton(VFXTest_UIHeaderButton(ui, 1), "Help", s_vfxHelpOpen);
    VFXTest_UIDrawButton(VFXTest_UIHeaderButton(ui, 2), "Back", false);
    VFXTest_UIDrawButton(VFXTest_UIHeaderButton(ui, 3), "Tu Do (B)", UI_Wardrobe_IsOpen());

    FogRenderMode fogMode = Fog_GetRenderMode();
    const char *fogLabel = fogMode == FOG_MODE_OFF ? "Fog: None" :
                           fogMode == FOG_MODE_HEIGHT ? "Fog: Height" : "Fog: Raymarch";
    VFXTest_UIDrawButton(ui.fogButton, fogLabel, fogMode != FOG_MODE_OFF);

    // Active Map switch button (touch equivalent of K)
    const char *mapName = MapManager_GetName(MapManager_GetActiveIndex());
    VFXTest_UIDrawButton(ui.mapButton, TextFormat("Map: %s", mapName ? mapName : "?"), false);

    // Active GFX quality tier indicator
    GfxQuality tier = GfxQuality_Get();
    const char *tierName = GfxQuality_GetName(tier);
    VFXTest_UIDrawButton(ui.gfxButton, TextFormat("GFX: %s", tierName), tier >= GFX_HIGH);

    // Video recorder button (below header right, clear of inspector)
    if (!s_isPanelOpen && !s_vfxHelpOpen) {
        bool rec = VFXRecorder_IsRecording();
        if (rec) {
            float pulse = 0.5f + 0.5f * sinf((float)GetTime() * 6.0f);
            Color recBg = (Color){(unsigned char)(155 + 50 * pulse), 28, 28, 245};
            DrawRectangleRounded(ui.recButton, 0.16f, 4, recBg);
            DrawRectangleRoundedLines(ui.recButton, 0.16f, 4, (Color){255, 110, 110, 255});
            const char *lbl = TextFormat("Stop %.1fs (%df)", VFXRecorder_GetElapsedSeconds(), VFXRecorder_GetFrameCount());
            VFXTest_UIText(lbl, ui.recButton, 12, RAYWHITE);
        } else {
            VFXTest_UIDrawButton(ui.recButton, "  Rec Video (X)", false);
            DrawCircle((int)(ui.recButton.x + 14.0f), (int)(ui.recButton.y + ui.recButton.height * 0.5f), 4.5f, (Color){230, 65, 65, 255});
        }
        float toastT = VFXRecorder_GetLastSavedTimer();
        if (!rec && toastT > 0.0f && VFXRecorder_GetLastSavedPath()[0]) {
            float alpha = fminf(1.0f, toastT);
            Rectangle toast = {ui.recButton.x - 180.0f, ui.recButton.y + ui.recButton.height + 4.0f, ui.recButton.width + 180.0f, 22.0f};
            DrawRectangleRounded(toast, 0.2f, 4, (Color){18, 44, 30, (unsigned char)(225 * alpha)});
            DrawRectangleRoundedLines(toast, 0.2f, 4, (Color){70, 200, 120, (unsigned char)(240 * alpha)});
            VFXTest_UIText(TextFormat("Saved: %s", VFXRecorder_GetLastSavedPath()), toast, 11, (Color){180, 255, 205, (unsigned char)(255 * alpha)});
        }
    }

    // Interactive Time of Day (Sun & Moon) Slider
    DrawRectangleRounded(ui.timeSlider, 0.15f, 4, (Color){20, 26, 35, 235});
    DrawRectangleRoundedLines(ui.timeSlider, 0.15f, 4, (Color){55, 68, 85, 255});
    int hourInt = (int)s_vfxTimeOfDayHours;
    int minInt = (int)((s_vfxTimeOfDayHours - (float)hourInt) * 60.0f);
    bool isDay = (s_vfxTimeOfDayHours >= 5.5f && s_vfxTimeOfDayHours <= 18.5f);
    const char *timeLabel = TextFormat("%s %02d:%02d", isDay ? "Sun" : "Moon", hourInt, minInt);
    Rectangle timeLabelRect = {ui.timeSlider.x + 4.0f, ui.timeSlider.y, 74.0f, ui.timeSlider.height};
    VFXTest_UIText(timeLabel, timeLabelRect, 11, isDay ? (Color){255, 218, 130, 255} : (Color){160, 205, 255, 255});

    float trackX = ui.timeSlider.x + 80.0f;
    float trackW = fmaxf(40.0f, ui.timeSlider.width - 90.0f);
    float trackY = ui.timeSlider.y + (ui.timeSlider.height - 6.0f) * 0.5f;
    Rectangle trackRect = {trackX, trackY, trackW, 6.0f};
    DrawRectangleRounded(trackRect, 0.5f, 2, (Color){38, 48, 62, 240});

    float normTime = s_vfxTimeOfDayHours / 24.0f;
    float fillW = fmaxf(4.0f, trackW * normTime);
    DrawRectangleRounded((Rectangle){trackX, trackY, fillW, 6.0f}, 0.5f, 2,
                         isDay ? (Color){245, 175, 75, 255} : (Color){100, 165, 255, 240});

    float thumbX = trackX + normTime * trackW;
    DrawCircle((int)thumbX, (int)(trackY + 3.0f), 7.0f, isDay ? (Color){255, 235, 170, 255} : (Color){210, 235, 255, 255});
    DrawCircleLines((int)thumbX, (int)(trackY + 3.0f), 7.0f, (Color){30, 40, 55, 255});

    const char *variant = VFXTest_UIActiveVariant();
    if (variant) VFXTest_UIText(TextFormat("%s   |   %s", variant,
                             VFXTest_IsNewFxNamed("SURFACE BURN") ? "< / > mode" :
                             VFXTest_UIVariantUsesShift() ? "Shift+, / Shift+. preset" : "< / > preset"),
                             (Rectangle){12.0f, ui.header.y + ui.header.height + 6.0f, fmaxf(180.0f, GetScreenWidth() - 340.0f), 24.0f}, 12, SKYBLUE);
    VFXTest_UIText(TextFormat("%.0f FPS", s_vfxTelemetryFps), ui.metrics[0], 12, RAYWHITE);
    VFXTest_UIText(TextFormat("%.1f ms", s_vfxTelemetryFrameMs), ui.metrics[1], 12, LIGHTGRAY);
    VFXTest_UIText(TextFormat("pk %.1f ms", s_vfxTelemetryPeakMs), ui.metrics[2], 11, LIGHTGRAY);
    Rectangle cameraLabel = {ui.cameraStatus.x, ui.cameraStatus.y, ui.cameraStatus.width - 58.0f, ui.cameraStatus.height};
    VFXTest_UIText(TextFormat("Tilt %.0f deg  Zoom %.2fx", s_vfxTelemetryTilt, s_vfxTelemetryZoom), cameraLabel, 11, RAYWHITE);
    VFXTest_UIDrawButton(VFXTest_UITiltButton(ui, -1), "-", false);
    VFXTest_UIDrawButton(VFXTest_UITiltButton(ui, 1), "+", false);
    if (!s_isPanelOpen && !s_vfxHelpOpen && s_inspectorParamCount > 0) {
        DrawRectangleRounded(ui.inspector, 0.035f, 4, (Color){15, 20, 27, 235});
        bool nextCast = VFXTest_IsNewFxNamed("GUIDED MOTION") || VFXTest_IsNewFxNamed("GAS SHOCKWAVE");
        VFXTest_UIText(nextCast ? "Parameters - next cast" : "Parameters", (Rectangle){ui.inspector.x + 8, ui.inspector.y + 6, ui.inspector.width - 16, 28}, 14, RAYWHITE);
        if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL"))
            VFXTest_UIDrawButton(VFXTest_UIVolumeReleaseButton(ui),
                                s_volumeTrailPreviewReleased ? "Restart" : "Release", false);
        for (int row = 0; row < ui.inspectorRows && row + s_vfxInspectorScroll < s_inspectorParamCount; ++row) {
            int index = row + s_vfxInspectorScroll;
            Rectangle rect = VFXTest_UIInspectorRow(ui, row);
            bool selected = index == s_inspectorSelectedParam;
            DrawRectangleRounded(rect, 0.08f, 3, selected ? (Color){34, 56, 66, 245} : (Color){23, 29, 37, 245});
            char value[64]; VFX_Param_FormatValue(&s_inspectorParams[index], value, sizeof(value));
            VFXTest_UIText(TextFormat("%s / %s", s_inspectorParams[index].group, s_inspectorParams[index].name),
                          (Rectangle){rect.x, rect.y, rect.width - 76, 17}, 11, selected ? SKYBLUE : LIGHTGRAY);
            VFXTest_UIText(value, (Rectangle){rect.x, rect.y + 16, rect.width - 76, 18}, 12, RAYWHITE);

            // Render interactive slider track
            Rectangle track = VFXTest_UISliderTrack(rect);
            DrawRectangleRounded(track, 0.5f, 2, (Color){38, 48, 60, 240});
            float t = VFX_Param_GetNormalized(&s_inspectorParams[index]);
            float fillW = fmaxf(4.0f, track.width * t);
            DrawRectangleRounded((Rectangle){track.x, track.y, fillW, track.height}, 0.5f, 2,
                                 selected ? (Color){90, 185, 255, 255} : (Color){60, 140, 200, 230});
            float thumbX = track.x + t * track.width;
            DrawRectangleRounded((Rectangle){thumbX - 3.0f, track.y - 2.0f, 6.0f, track.height + 4.0f},
                                 0.5f, 2, (Color){240, 250, 255, 255});

            VFXTest_UIDrawButton(VFXTest_UIParameterButton(rect, -1), "<", false);
            VFXTest_UIDrawButton(VFXTest_UIParameterButton(rect, 1), ">", false);
        }
        VFXTest_UIText(TextFormat("%d-%d / %d   |   scroll or Tab   |   / edit", s_vfxInspectorScroll + 1,
                                  (int)fminf(s_inspectorParamCount, s_vfxInspectorScroll + ui.inspectorRows), s_inspectorParamCount),
                      (Rectangle){ui.inspector.x + 8, ui.inspector.y + ui.inspector.height - 28, ui.inspector.width - 16, 22}, 11, GRAY);
    }
    if (s_isPanelOpen) {
        DrawRectangle(0, (int)(ui.header.y + ui.header.height + 2), GetScreenWidth(), GetScreenHeight(), ColorAlpha(BLACK, 0.22f));
        DrawRectangleRounded(ui.browser, 0.025f, 4, (Color){15, 20, 27, 248});
        VFXTest_UIDrawButton(VFXTest_UIBrowserTab(ui, 0), "Meshes", s_testCategory == TEST_CAT_MESH);
        VFXTest_UIDrawButton(VFXTest_UIBrowserTab(ui, 1), "Effects", s_testCategory == TEST_CAT_NEWFX);
        if (s_testCategory == TEST_CAT_NEWFX) {
            const char *filters[] = {"Fire", "Water", "Wood", "Metal", "Earth", "Taiji", "Common"};
            for (int i = 0; i < NEWFX_CAT_COUNT; ++i) VFXTest_UIDrawButton(VFXTest_UIBrowserFilter(ui, i), filters[i], s_newfxFilter == i);
        }
        int first = s_vfxBrowserScroll * ui.browserColumns, count = VFXTest_UIBrowserCount();
        for (int i = 0; i < ui.browserRows * ui.browserColumns && first + i < count; ++i) {
            int index = VFXTest_UIBrowserIndex(first + i);
            const char *label = s_testCategory == TEST_CAT_NEWFX ? s_newFxNames[index] : s_meshNames[index];
            VFXTest_UIDrawButton(VFXTest_UIBrowserCell(ui, i), label, s_testIndex == index);
        }
        VFXTest_UIText(TextFormat("%d-%d / %d   |   scroll to browse", count ? first + 1 : 0,
                                  (int)fminf(count, first + ui.browserRows * ui.browserColumns), count),
                      (Rectangle){ui.browser.x + 10, ui.browser.y + ui.browser.height - 24, ui.browser.width - 20, 20}, 11, GRAY);
    }
    if (s_vfxHelpOpen) {
        DrawRectangleRounded(ui.help, 0.035f, 4, (Color){15, 20, 27, 248});
        const char *lines[] = {"Preview controls", "Click the scene to cast. Q/E orbit, wheel zoom.",
            "Tab / CapsLock: select. /: next, Shift+/: previous.", "Comma/period edit. Shift+comma/period cycles presets.",
            "V: fixture clock. H: character. B: wardrobe. U: hide UI.", "F3: diagnostics. X: rec MP4. N: bg. R: reset view.",
            "Wood: ; burst, ' homing, backslash detach.", "Demos: 1 mesh, 2 SSS, 3 particles, 4 slash,",
            "5 Iaido, 6 wind, 7 path flow. Z/C: actions."};
        for (int i = 0; i < 9; ++i) VFXTest_UIText(lines[i], (Rectangle){ui.help.x + 8, ui.help.y + 8 + i * 26.0f, ui.help.width - 16, 24}, i == 0 ? 14 : 12, i == 0 ? RAYWHITE : LIGHTGRAY);
        VFXTest_UIDrawButton(VFXTest_UIForceButton(ui, false), "Force test", false);
        VFXTest_UIDrawButton(VFXTest_UIForceButton(ui, true), "Vector field", false);
    }
}
// @gen:vfx_ui_helpers end
bool VFXTest_UpdateAndHandleInput(Vector3 playerPos, Vector3 mouseTarget3D, Texture2D testAtlasTex,
                                  Texture2D globalParticleTex)
{
    if (UI_Wardrobe_IsOpen()) return false;

    VFXTest_UpdateGuidedFrames(TimeFX_RawDelta());
    // Reset cache count each frame
    g_activeCountCache = 0;
    s_clickedOnUI = false;
    s_currentPlayerPos = playerPos;
    s_demoParticleTex = globalParticleTex;
    if (s_demoParticleTex.id == 0) s_demoParticleTex = testAtlasTex;

    if (!s_hasTestPath)
    {
        const char *todEnv = getenv("WUXING_TIME_OF_DAY");
        if (todEnv && todEnv[0] != '\0')
        {
            VFXTest_ApplyTimeOfDay(strtof(todEnv, NULL));
        }
        s_prefabStartPos = playerPos;
        Vector3 pathStart = Vector3Add(playerPos, (Vector3){0.0f, 0.3f, 0.0f});
        Vector3 pathEnd = Vector3Add(playerPos, (Vector3){3.0f, 0.0f, 0.0f});

        for (int idx = 0; idx < TEST_PATH_POINT_COUNT; idx++)
        {
            float t = (float)idx / (float)(TEST_PATH_POINT_COUNT - 1);
            s_testPathPoints[idx] = Vector3Lerp(pathStart, pathEnd, t);
        }
        s_hasTestPath = true;
    }

    float dt = TimeFX_SimDelta();
    (void)dt;

    /* P — chụp CHỈ vùng hiệu ứng ra autotest_output/vfx_<n>_<số>.png.
     *
     * Toàn màn hình là cách phán đoán sai: một cột 1.6 m trong khung 1280 px
     * chỉ chiếm vài chục pixel, mà ở cỡ đó một dải chuyển mềm và một nét cắt
     * cứng là cùng ngần ấy pixel. Ảnh cắt sát mới đọc được biên.
     *
     * [ và ] thu/phóng vùng cắt. */
    if (IsKeyPressed(KEY_LEFT_BRACKET))
        s_shotRadius *= 0.75f;
    if (IsKeyPressed(KEY_RIGHT_BRACKET))
        s_shotRadius *= 1.33f;
    if (IsKeyPressed(KEY_P))
        s_shotWanted = true;
    /* O — thăm dò đường ống màu. Xem sandbox/colour_probe.c. */
    if (IsKeyPressed(KEY_O))
        ColourProbe_Arm();
    /* I — thăm dò quy ước fresnel |N.V|. Xem sandbox/fresnel_probe.c. */
    if (IsKeyPressed(KEY_I))
        FresnelProbe_Arm();
    /* G — thăm dò dải gradient: một hình chữ nhật đổ màu đi qua đúng đường ống
     * của VFX, để tách "hiệu ứng vẽ sai" khỏi "đường ống làm vỡ dải màu".
     * Xem sandbox/gradient_probe.c. */
    if (IsKeyPressed(KEY_G))
        GradientProbe_Arm();
    /* H — hiện/ẩn nhân vật tham chiếu tỉ lệ (Hide character reference). */
    if (IsKeyPressed(KEY_H))
        s_hideCharacterRef = !s_hideCharacterRef;
    /* B (Wardrobe) is handled centrally in main.c to avoid double-toggling. */
    /* F3 — hiện/ẩn HUD debug (pool GPU particle, skill manager, core-test). */
    if (IsKeyPressed(KEY_F3))
        s_hideDebugOverlays = !s_hideDebugOverlays;
    /* U — tắt/bật TOÀN BỘ UI của màn hình này (tabs, nút mesh/newfx, 2 hình
     * tròn FF/VF TEST, nút toggle/back). Dùng khi cần chụp/quan sát VFX hoàn
     * toàn sạch — bấm lại U để lấy control panel về chọn hiệu ứng khác. */
    if (IsKeyPressed(KEY_U))
    {
        s_hideAllUI = !s_hideAllUI;
        TraceLog(LOG_INFO, "[VFXTest] UI %s (U de doi lai)", s_hideAllUI ? "AN" : "HIEN");
    }

    // -------------------------------------------------------------------------
    // DEMO MESSIAH VFX FEATURES: [1] Anim Showcase (main.c) | [2] SSS | [3] Capsule SDF
    // -------------------------------------------------------------------------
    /* Key 1 is now dedicated to Animation Showcase sequence in main.c */

    if (IsKeyPressed(KEY_TWO) || IsKeyPressed(KEY_KP_2))
    {
        s_demoSSSActive = !s_demoSSSActive;
        if (s_demoSSSActive)
        {
            SurfaceMaterial_SetSSSExt(1.6f, 2.5f, (Color){ 255, 120, 50, 255 }, 0.35f);
            TraceLog(LOG_INFO, "[Messiah VFX Demo] 2: SSS Translucency ENABLED!");
        }
        else
        {
            SurfaceMaterial_ClearSSS();
            TraceLog(LOG_INFO, "[Messiah VFX Demo] 2: SSS Translucency DISABLED!");
        }
    }

    if (IsKeyPressed(KEY_THREE) || IsKeyPressed(KEY_KP_3))
    {
        s_demoMeshEmitterActive = !s_demoMeshEmitterActive;
        if (!s_demoMeshEmitterActive && s_demoMeshEmitterHandle >= 0) {
            VFX_KillMeshParticleEmitter(s_demoMeshEmitterHandle);
            s_demoMeshEmitterHandle = -1;
        }
        TraceLog(LOG_INFO, "[Messiah VFX Demo] 3: Skinned Mesh Emitter (O(1)) %s!", s_demoMeshEmitterActive ? "ENABLED" : "DISABLED");
    }

    if (IsKeyPressed(KEY_FOUR) || IsKeyPressed(KEY_KP_4))
    {
        s_demoCatmullActive = true;
        s_demoCatmullTimer = 0.0f;
        s_demoCatmullPos = playerPos;
        s_demoCatmullYaw = s_currentPlayerYaw;
        TraceLog(LOG_INFO, "[Messiah VFX Demo] 4: Centripetal Catmull-Rom Sword Arc Triggered!");
    }

    if (IsKeyPressed(KEY_FIVE) || IsKeyPressed(KEY_KP_5))
    {
        s_demoIaidoActive = !s_demoIaidoActive;
        s_demoIaidoTimer = 0.0f;
        TraceLog(LOG_INFO, "[Messiah VFX Demo] 5: Iaido Quick-Draw Stance %s!", s_demoIaidoActive ? "ENABLED" : "DISABLED");
    }

    if (IsKeyPressed(KEY_SIX) || IsKeyPressed(KEY_KP_6))
    {
        s_demoGuidingWindActive = !s_demoGuidingWindActive;
        s_demoGuidingWindTimer = 0.0f;
        s_demoGuidingWindCycle = -1;
        if (!s_demoGuidingWindActive) {
            Wind_StopGuidingWind();
        }
        TraceLog(LOG_INFO, "[Messiah VFX Demo] 6: Guiding Wind %s!", s_demoGuidingWindActive ? "ENABLED" : "DISABLED");
    }

    if (IsKeyPressed(KEY_T))
    {
        CameraFX_Shake(0.5f);
        ScreenDistort_Add(playerPos, 0.45f, 0.35f, 0.35f, 1.0f);

        VFXLight_Spawn(playerPos, (Color){255, 180, 50, 255}, 1.5f, 9999.0f, VFX_PRIORITY_LOW);
        DecalSystem_Add(playerPos, (float)GetRandomValue(0, 360), 0.3f,
                        globalParticleTex, 3.0f, ORANGE);

        static ColorGradient g;
        static bool gradientInit = false;
        if (!gradientInit)
        {
            ColorGradient_AddStop(&g, 0.0f, RED);
            ColorGradient_AddStop(&g, 0.25f, ORANGE);
            ColorGradient_AddStop(&g, 0.5f, YELLOW);
            ColorGradient_AddStop(&g, 0.75f, GREEN);
            ColorGradient_AddStop(&g, 1.0f, BLUE);
            gradientInit = true;
        }

        static SpriteAnim anim;
        static bool animInit = false;
        if (!animInit)
        {
            SpriteAnim_Init(&anim, 2, 2, 4, 8.0f, ANIM_LOOP);
            animInit = true;
        }

        static ParticleConfig deathChildConfig;
        deathChildConfig.velocity = (Vector3){0.0f, 0.0f, 0.0f};
        deathChildConfig.colorStart = BLUE;
        deathChildConfig.colorEnd = BLACK;
        deathChildConfig.radius = 0.025f;
        deathChildConfig.lifetime = 1.5f;
        deathChildConfig.gradient = &g;
        deathChildConfig.forceField = NULL;
        deathChildConfig.spriteAnim = NULL;
        deathChildConfig.onLiveEmit = NULL;
        deathChildConfig.onDeathEmit = NULL;

        static ParticleConfig liveChildConfig;
        liveChildConfig.velocity = (Vector3){0.0f, 0.01f, 0.0f};
        liveChildConfig.colorStart = ORANGE;
        liveChildConfig.colorEnd = RED;
        liveChildConfig.radius = 0.03f;
        liveChildConfig.lifetime = 0.8f;
        liveChildConfig.gradient = &g;
        liveChildConfig.forceField = NULL;
        liveChildConfig.spriteAnim = NULL;
        liveChildConfig.onLiveEmit = NULL;
        liveChildConfig.onDeathEmit = NULL;

        ParticleConfig motherConfig = {0};
        motherConfig.position =
            Vector3Add(playerPos, (Vector3){-0.06f, 0.015f, 0.0f});
        motherConfig.velocity = (Vector3){0.12f, 0.0f, 0.0f};
        motherConfig.radius = 0.04f;
        motherConfig.lifetime = 1.5f;
        motherConfig.colorStart = WHITE;
        motherConfig.colorEnd = YELLOW;
        motherConfig.gradient = &g;
        motherConfig.onLiveEmit = &liveChildConfig;
        motherConfig.onLiveEmitRate = 35.0f;
        motherConfig.onDeathEmit = &deathChildConfig;
        motherConfig.onDeathEmitCount = 12;

        SpawnParticle(motherConfig);

        TrailConfig tConfig = {0};
        tConfig.type = TRAIL_TYPE_PROJECTILE;
        tConfig.pos = Vector3Add(playerPos, (Vector3){0.5f, 0.3f, 0.0f});
        tConfig.vel = (Vector3){4.5f, 0.0f, 0.0f};
        tConfig.len = 0.4f;
        tConfig.thick = 0.08f;
        tConfig.trailLength = 1.5f;
        tConfig.life = 3.0f;
        tConfig.gradient = &g;
        tConfig.spriteAnim = &anim;
        tConfig.tex = testAtlasTex;
        SpawnTrailEntity(tConfig);
    }

    // -------------------------------------------------------------------------
    // Test GPU compute force field
    // -------------------------------------------------------------------------
    bool ffTestTouched = !s_hideAllUI && s_vfxHelpOpen &&
        VFXTest_UIButtonReleased(VFXTest_UIForceButton(VFXTest_UIGetLayout(), false));
    if (IsKeyPressed(KEY_F) || ffTestTouched)
    {
        static ForceField s_gpuTestField;
        // Dựng lại field MỖI lần nhấn: origin vortex bám vị trí hiện tại của nhân vật.
        // Bản cũ init một lần -> trục xoáy đóng băng ở vị trí lần nhấn ĐẦU TIÊN, đứng
        // xa trục thì lực 4/(dist+1) yếu dần -> "tỏa hẹp / đứng im" tùy chỗ đứng.
        ForceField_Clear(&s_gpuTestField);
        {
            ForceLayer vortex = {0};
            vortex.type = FORCE_VORTEX;
            vortex.origin = Vector3Add(playerPos, (Vector3){0.0f, 0.04f, 0.0f});
            vortex.direction = (Vector3){0.0f, 1.0f, 0.0f};
            vortex.strength = 4.0f;
            ForceField_AddLayer(&s_gpuTestField, vortex);
        }

        Vector3 center = Vector3Add(playerPos, (Vector3){0.0f, 0.04f, 0.0f});
        int i;
        for (i = 0; i < 40; i++)
        {
            float ang = ((float)GetRandomValue(0, 359)) * DEG2RAD;
            GpuParticleConfig cfg = {0};
            cfg.position = center;
            cfg.velocity = (Vector3){cosf(ang) * 0.15f, 0.0f, sinf(ang) * 0.15f};
            cfg.colorStart = (Color){80, 200, 255, 255};
            cfg.colorEnd = (Color){80, 200, 255, 0};
            cfg.radius = 0.25f; // 0.06f gần như dưới-pixel ở khoảng cách camera arena --
                                // GPU path chạy lần đầu (GL cũ dùng CPU) mới lộ ra
            cfg.lifetime = 2.5f;
            cfg.drag = 0.0f;
            cfg.forceField = &s_gpuTestField;
            GpuParticleSystem_Spawn(cfg);
        }
    }

    // -------------------------------------------------------------------------
    // Test FORCE_VECTOR_TEXTURE
    // -------------------------------------------------------------------------
    bool vfTestTouched = !s_hideAllUI && s_vfxHelpOpen &&
        VFXTest_UIButtonReleased(VFXTest_UIForceButton(VFXTest_UIGetLayout(), true));
    if (IsKeyPressed(KEY_Y) || vfTestTouched)
    {
        static Texture2D s_flowTex = {0};
        static ForceField s_flowField;
        if (s_flowTex.id == 0)
        {
            Image img = GenImageColor(4, 4, (Color){255, 128, 0, 255});
            s_flowTex = LoadTextureFromImage(img);
            UnloadImage(img);
            GpuParticleSystem_SetVectorFieldTexture(0, s_flowTex);
        }
        // Dựng lại field MỖI lần nhấn (origin bám nhân vật) và mở rộng hộp:
        // FORCE_VECTOR_TEXTURE là HARD BOX (direction.xz = bán kích thước, ngoài hộp
        // lực = 0 — xem gpu_particles.comp). Bản cũ: hộp 0.6x0.6m đóng băng ở lần nhấn
        // đầu, trong khi hàng hạt spawn dài ±0.8m -> đa số hạt ngoài hộp đứng im,
        // hạt trôi ra mép hộp là dừng, đi chỗ khác nhấn thì đứng im toàn bộ.
        ForceField_Clear(&s_flowField);
        {
            ForceLayer vf = {0};
            vf.type = FORCE_VECTOR_TEXTURE;
            vf.origin = Vector3Add(playerPos, (Vector3){0.0f, 0.04f, 0.0f});
            vf.direction = (Vector3){2.5f, 0.0f, 2.5f}; // hộp 5x5m phủ trọn hàng spawn + lối trôi
            vf.strength = 2.5f;
            vf.noiseScale = 0.0f;
            ForceField_AddLayer(&s_flowField, vf);
        }

        Vector3 spawnPos =
            Vector3Add(playerPos, (Vector3){-0.25f, 0.04f, 0.0f});
        int i;
        for (i = 0; i < 20; i++)
        {
            GpuParticleConfig cfg = {0};
            cfg.position = Vector3Add(
                spawnPos, (Vector3){0.0f, 0.0f, (float)GetRandomValue(-80, 80) * 0.01f});
            cfg.velocity = (Vector3){0.0f, 0.0f, 0.0f};
            cfg.colorStart = (Color){255, 220, 100, 255};
            cfg.colorEnd = (Color){255, 220, 100, 0};
            cfg.radius = 0.12f; // 0.008f (8mm) vô hình ở khoảng cách camera -- xem ghi chú FF test
            cfg.lifetime = 3.0f;
            cfg.drag = 0.0f;
            cfg.forceField = &s_flowField;
            GpuParticleSystem_Spawn(cfg);
        }
    }

    // -------------------------------------------------------------------------
    // PREFAB TESTER UI INPUT
    // -------------------------------------------------------------------------
    VFXRecorder_TickToast(TimeFX_RawDelta());
    if (IsKeyPressed(KEY_X)) {
        VFXRecorder_Toggle(60);
    }
    bool clicked = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
    if (VFXTest_UIHandleInput(playerPos)) {
        VFXTest_StopFixtures();
        s_isPlayingMesh = false;
        return true;
    }

    // Click outside UI → spawn
    if (clicked && !s_clickedOnUI)
    {
        if (VFXTest_IsNewFxNamed("SURFACE BURN")) {
            s_prefabStartPos = playerPos;
            s_surfaceBurnAim = mouseTarget3D;
            s_surfaceBurnHasAim = true;
            VFXTest_ReplaySurfaceBurn();
            return false;
        }
        if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
            s_prefabStartPos = playerPos;
            s_coldAirflowAim = mouseTarget3D;
            s_coldAirflowHasAim = true;
            VFXTest_ReplayColdAirflow();
            return false;
        }
        if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER")) {
            s_prefabStartPos = playerPos;
            s_qiTransferAim = mouseTarget3D;
            s_qiTransferHasAim = true;
            VFXTest_ReplayVolumetricQiTransfer();
            return false;
        }
        if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE")) {
            s_prefabStartPos = mouseTarget3D;
            VFXTest_ReplayArcaneNode(mouseTarget3D);
            return false;
        }
        // LIGHTNING ARC is the interaction fixture for source -> click, not a
        // static display line. Its fixed generated preview remains available
        // from the panel button, but clicking the world must originate at the
        // actual character socket and terminate exactly at this frame's raycast.
        if (VFXTest_IsNewFxNamed("LIGHTNING ARC"))
        {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.78f, 0.0f});
            VFX_ComposeLightningArc(castSocket, mouseTarget3D, VC_MAT_LIGHTNING, 0.055f);
            return false;
        }
        if (VFXTest_IsNewFxNamed("GUIDED MOTION"))
        {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.78f, 0.0f});
            VFXTest_FireGuidedMotion(castSocket, mouseTarget3D);
            s_prefabStartPos = mouseTarget3D;
            return false;
        }
        VFXTest_StopFixtures();
        s_prefabStartPos = mouseTarget3D;

        // Generate random spline path from playerPos (chest) to clicked ground
        Vector3 p0 = Vector3Add(playerPos, (Vector3){0.0f, 0.3f, 0.0f});
        Vector3 p3 = mouseTarget3D;
        float dist = Vector3Distance(p0, p3);
        float offsetScale = dist * 0.25f;
        if (offsetScale < 0.5f)
            offsetScale = 0.5f;

        if (dist > 0.01f)
        {
            Vector3 dir = Vector3Normalize(Vector3Subtract(p3, p0));
            Vector3 upVec = (Vector3){0.0f, 1.0f, 0.0f};
            if (fabsf(dir.y) > 0.9f)
                upVec = (Vector3){1.0f, 0.0f, 0.0f};
            Vector3 right = Vector3Normalize(Vector3CrossProduct(upVec, dir));
            upVec = Vector3CrossProduct(dir, right);

            Vector3 p1 = Vector3Lerp(p0, p3, 0.33f);
            float r1 = ((float)GetRandomValue(-100, 100) / 100.0f) * offsetScale;
            float u1 = ((float)GetRandomValue(-20, 100) / 100.0f) * offsetScale;
            p1 = Vector3Add(p1, Vector3Scale(right, r1));
            p1 = Vector3Add(p1, Vector3Scale(upVec, u1));

            Vector3 p2 = Vector3Lerp(p0, p3, 0.66f);
            float r2 = ((float)GetRandomValue(-100, 100) / 100.0f) * offsetScale;
            float u2 = ((float)GetRandomValue(-20, 100) / 100.0f) * offsetScale;
            p2 = Vector3Add(p2, Vector3Scale(right, r2));
            p2 = Vector3Add(p2, Vector3Scale(upVec, u2));

            for (int idx = 0; idx < TEST_PATH_POINT_COUNT; idx++)
            {
                float t = (float)idx / (float)(TEST_PATH_POINT_COUNT - 1);
                s_testPathPoints[idx] = GetBezierPoint(p0, p1, p2, p3, t);
            }
            s_hasTestPath = true;
        }
        else
        {
            for (int idx = 0; idx < TEST_PATH_POINT_COUNT; idx++)
            {
                s_testPathPoints[idx] = p0;
            }
            s_hasTestPath = true;
        }

        if (s_testCategory == TEST_CAT_MESH)
        {
            s_isPlayingMesh = true;
            s_meshTime = 0.0f;
        }
        else if (s_testCategory == TEST_CAT_NEWFX)
        {
            s_isPlayingMesh = false;
            // @gen:newfx_trigger begin
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("GUIDED MOTION")) {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.78f, 0.0f});
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){2.5f, 0.0f, 0.8f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFXTest_FireGuidedMotion(castSocket, guidedTarget);
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("GUIDED EARTH")) {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.78f, 0.0f});
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){5.0f, 0.0f, 2.0f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_ComposeGuidedEarthEx(castSocket, guidedTarget, VFX_GuidedEarth_GetLiveConfig());
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("GUIDED LIQUID")) {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.75f, 0.0f});
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){5.0f, 0.0f, 2.0f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_ComposeGuidedLiquidEx(castSocket, guidedTarget, VFX_GuidedLiquid_GetLiveConfig());
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("WATER DRAGON")) {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.85f, 0.0f});
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){6.5f, 0.0f, 2.5f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_ComposeWaterDragonEx(castSocket, guidedTarget, VFX_WaterDragon_GetLiveConfig());
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("WATER SPLASH")) {
            Vector3 splashPos = s_clickedOnUI ? s_prefabStartPos : mouseTarget3D;
            Vector3 dir = Vector3Subtract(splashPos, playerPos);
            if (Vector3LengthSqr(dir) < 0.01f) dir = (Vector3){1.0f, 0.0f, 0.15f};
            VFX_WaterSplashConfig *wsc = VFX_WaterSplash_GetLiveConfig();
            VFX_ComposeWaterSplashOriented(splashPos, dir, wsc->surfaceNormal, wsc);
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("WATER DROPLETS")) {
            Vector3 dropPos = s_clickedOnUI ? s_prefabStartPos : mouseTarget3D;
            Vector3 dir = Vector3Subtract(dropPos, playerPos);
            VFX_WaterDropletsConfig *wdc = VFX_WaterDroplets_GetLiveConfig();
            if (Vector3LengthSqr(dir) < 0.01f) dir = wdc->direction;
            if (wdc->preset == VFX_WATER_DROPLETS_SLASH_WHIP ||
                wdc->preset == VFX_WATER_DROPLETS_DIRECTIONAL_SPRAY ||
                wdc->preset == VFX_WATER_DROPLETS_RICOCHET) {
                dropPos.y += 0.95f;
            }
            VFX_ComposeWaterDropletsEx(dropPos, dir, wdc->planeNormal, wdc);
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("TSUNAMI SWE")) {
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){8.0f, 0.0f, 2.0f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_ComposeTsunamiEx(playerPos, guidedTarget, VFX_Tsunami_GetLiveConfig());
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("SEISMIC WAVE")) {
            Vector3 castSocket = Vector3Add(playerPos, (Vector3){0.0f, 0.05f, 0.0f});
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){6.0f, 0.0f, 2.0f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_ComposeSeismicWaveEx(castSocket, guidedTarget, VFX_SeismicWave_GetLiveConfig());
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("STONE PILLAR")) {
            Vector3 castSocket = playerPos;
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){3.5f, 0.0f, 1.5f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_ComposeEarthSpikeEx(castSocket, guidedTarget, VFX_EarthSpike_GetLiveConfig());
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("FISSURE STREAK")) {
            Vector3 castSocket = playerPos;
            Vector3 guidedTarget = mouseTarget3D;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){5.0f, 0.0f, 2.0f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
            ccfg->source = castSocket;
            ccfg->target = guidedTarget;
            ccfg->seed = 0; // Trigger automatic unique seed diversification
            VFX_ComposeEarthCrack(ccfg);
            return false;
        }
        if (s_testCategory == TEST_CAT_NEWFX && VFXTest_IsNewFxNamed("SURFACE FREEZE")) {
            Vector3 castSocket = playerPos;
            Vector3 guidedTarget = mouseTarget3D;
            bool explicitPts = !s_clickedOnUI;
            if (s_clickedOnUI) {
                guidedTarget = Vector3Add(playerPos, (Vector3){5.0f, 0.0f, 2.0f});
                guidedTarget.y = MapManager_GetGroundHeightAt(guidedTarget.x, guidedTarget.z);
            }
            s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(castSocket, guidedTarget, explicitPts);
            return false;
        }
          if (!VFXTest_FireNewFx(s_testIndex, s_prefabStartPos)) {
              /* continuous — handled per-frame in VFXTest_Draw3D */
              switch (s_testIndex) {
              default: break;
              }
              s_isPlayingMesh = true;
              s_meshTime = 0.0f;
          }
// @gen:newfx_trigger end
        }
    }

    return false;
}

static void VFXTest_DrawGroundCircle(Vector3 center, float radius, Color color) {
    int segments = 32;
    Vector3 prevPt = { center.x + radius, center.y, center.z };
    for (int i = 1; i <= segments; i++) {
        float angle = ((float)i / segments) * 2.0f * PI;
        Vector3 currPt = {
            center.x + cosf(angle) * radius,
            center.y,
            center.z + sinf(angle) * radius
        };
        DrawLine3D(prevPt, currPt, color);
        prevPt = currPt;
    }
}

#define MESH_DISTORT_DEMO_DURATION 1.15f

void VFXTest_DrawRefraction(Camera3D cam)
{
    (void)cam;
    if (s_demoMeshDistortActive)
    {
        float progress = s_demoMeshDistortTimer / MESH_DISTORT_DEMO_DURATION;
        if (progress <= 1.0f)
        {
            Vector3 forward = { sinf(s_demoMeshDistortYaw), 0.0f, cosf(s_demoMeshDistortYaw) };
            Vector3 right   = { cosf(s_demoMeshDistortYaw), 0.0f, -sinf(s_demoMeshDistortYaw) };

            // Bay vút về phía trước theo hướng nhân vật đối diện: 0.8m -> 8.5m
            float dist = 0.8f + progress * 7.7f;
            Vector3 slashCenter = Vector3Add(s_demoMeshDistortPos, Vector3Scale(forward, dist));
            slashCenter.y += 0.50f; // Quét sát mặt sàn 50cm để nhìn rõ sàn đấu bị bẻ cong

            float radius = 1.8f + progress * 0.85f;
            float width = 0.85f * (1.0f - progress * 0.25f);
            float arcAngle = 2.4f; // Sải cánh cung rộng 137 độ
            float tiltAngle = 0.18f;

            ScreenDistort_BeginMeshPass((Texture2D){0}, 0.12f, (Vector2){ 2.0f, 0.5f }, (Color){ 160, 225, 255, 100 });
            ProceduralMesh_DrawCrescentSlash(slashCenter, forward, right, radius, width, arcAngle, tiltAngle, WHITE);
            ScreenDistort_EndMeshPass();
        }
        else
        {
            s_demoMeshDistortActive = false;
        }
    }
}

void VFXTest_Draw3D(void)
{
    VFXTest_InitFixtures();
    // Shared-frame stone markers: rendering never advances the attachment.
    for (int i = 0; i < VFXTEST_GUIDED_FRAME_COUNT; ++i)
        if (s_guidedFrames[i].active)
            DrawCoreSphere(s_guidedFrames[i].position, 0.12f, 6, 8, ELEMENT_COLOR_EARTH);

    float dt = TimeFX_SimDelta();

    // -------------------------------------------------------------------------
    // DEMO MESSIAH VFX: [1] Mesh Distort | [2] SSS | [3] Capsule SDF
    // -------------------------------------------------------------------------
    if (s_demoMeshDistortActive)
    {
        s_demoMeshDistortTimer += dt;
        ScreenDistort_RequestMeshPass();
        float progress = s_demoMeshDistortTimer / MESH_DISTORT_DEMO_DURATION;
        if (progress <= 1.0f)
        {
            Vector3 forward = { sinf(s_demoMeshDistortYaw), 0.0f, cosf(s_demoMeshDistortYaw) };
            float dist = 0.8f + progress * 7.7f;
            Vector3 slashCenter = Vector3Add(s_demoMeshDistortPos, Vector3Scale(forward, dist));
            slashCenter.y += 0.50f;
            VFXLight_Spawn(slashCenter, (Color){ 160, 220, 255, 255 }, 2.2f, 0.03f, VFX_PRIORITY_HIGH_ULTIMATE);
            // Gió rẽ dạt cỏ tự nhiên ôm sát theo nhát kiếm khí đang lướt tới
            Wind_SpawnRadialBlast(slashCenter, 1.8f, 3.5f, 0.08f);
            Wind_SpawnGust(slashCenter, forward, 1.5f, 3.8f, 0.08f);
        }
    }

    if (s_demoSSSActive)
    {
        s_demoSSSAngle += dt * 1.8f;
        Vector3 orbitPos = Vector3Add(s_currentPlayerPos, (Vector3){ cosf(s_demoSSSAngle) * 1.5f, 1.15f, sinf(s_demoSSSAngle) * 1.5f });
        VFXLight_Spawn(orbitPos, (Color){ 255, 140, 40, 255 }, 3.8f, 0.05f, VFX_PRIORITY_HIGH_ULTIMATE);
        DrawSphere(orbitPos, 0.14f, (Color){ 255, 230, 110, 255 });
        DrawCircle3D(orbitPos, 0.40f, (Vector3){ 0.0f, 1.0f, 0.0f }, 0.0f, (Color){ 255, 160, 40, 160 });
    }

    if (s_demoMeshEmitterActive)
    {
        // Dynamic golden aura light centered at chest
        Vector3 chestPos = Vector3Add(s_currentPlayerPos, (Vector3){ 0.0f, 1.10f, 0.0f });
        VFXLight_Spawn(chestPos, (Color){ 255, 200, 75, 255 }, 2.8f, 0.05f, VFX_PRIORITY_HIGH_ULTIMATE);

        if (CharacterModel_IsLoaded()) {
            Matrix target = MatrixMultiply(MatrixRotateY(s_currentPlayerYaw),
                                            MatrixTranslate(s_currentPlayerPos.x, s_currentPlayerPos.y, s_currentPlayerPos.z));
            s_demoMeshEmitterModel = CharacterModel_GetModel();
            if (s_demoMeshEmitterHandle < 0) {
                s_demoMeshEmitterHandle = VFX_MeshParticleEmitter_Spawn(&(VFX_MeshParticleEmitterDesc){
                    .model = &s_demoMeshEmitterModel, .transform = target,
                    .variant = VFX_MESH_PARTICLE_VARIANT_EMBER_SPARK_LIFT,
                    .material = VC_MAT_FIRE, .intensity = 1.0f, .seed = 3u,
                });
            }
            VFX_MeshParticleEmitter_SetTransform(s_demoMeshEmitterHandle, target);
        }
    }

    if (s_demoCatmullActive)
    {
        s_demoCatmullTimer += dt;
        const float duration = 0.55f;
        float progress = s_demoCatmullTimer / duration;
        if (progress >= 1.0f)
        {
            s_demoCatmullActive = false;
        }
        else
        {
            Color primaryCol = WHITE;
            Color accentCol = (Color){ 65, 215, 255, 255 };

            // Core API: Compose Centripetal Catmull-Rom Slash
            VFX_ComposeCentripetalSlashEx(s_demoCatmullPos, s_demoCatmullYaw, primaryCol, accentCol, progress, duration, s_lastCam);
        }
    }

    if (s_demoIaidoActive)
    {
        s_demoIaidoTimer += dt;
        const float duration = 1.35f;
        float progress = fmodf(s_demoIaidoTimer, duration) / duration;

        // Removed VFX_ComposeIaidoStance
    }

    if (s_demoGuidingWindActive)
    {
        s_demoGuidingWindTimer += dt;
        const float duration = 2.4f;
        int curCycle = (int)(s_demoGuidingWindTimer / duration);
        if (curCycle != s_demoGuidingWindCycle)
        {
            s_demoGuidingWindCycle = curCycle;
            Vector3 forward = (Vector3){ sinf(s_currentPlayerYaw), 0.0f, cosf(s_currentPlayerYaw) };
            if (Vector3Length(forward) < 0.1f) forward = (Vector3){ 0.0f, 0.0f, 1.0f };
            s_demoGuidingWindStartPos = Vector3Subtract(s_currentPlayerPos, Vector3Scale(forward, 2.8f));
            s_demoGuidingWindTarget   = Vector3Add(s_currentPlayerPos, Vector3Scale(forward, 24.0f));
            Wind_TriggerGuidingWind(s_currentPlayerPos, s_demoGuidingWindTarget, 18.0f, duration);
        }

        float progress = fmodf(s_demoGuidingWindTimer, duration) / duration;

        // Core API: Compose Ghost of Tsushima Guiding Wind
        VFX_ComposeGuidingWind(s_demoGuidingWindStartPos, s_demoGuidingWindTarget, progress, s_lastCam);
    }

    if (s_isPlayingMesh)
    {
        /* KEY_V pause is handled centrally in main.c via TimeFX_SimDelta(). */
        if (!s_vfxAnimationPaused)
        {
            s_meshTime += dt;
        }
        if (CharacterModel_IsLoaded())
            s_meshParticleFixtureModel = CharacterModel_GetModel();

        VFXTest_RefreshInspectorParams(false);

// @gen:newfx_guided_input begin
        VFXTest_UpdateGuidedCaptureRepeats();
        if (VFXTest_IsNewFxNamed("GUIDED MOTION") &&
            (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))) {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0) {
                VFXTest_SetGuidedPreset((s_guidedFixturePreset + direction + VFXTEST_GUIDED_PRESET_COUNT) % VFXTEST_GUIDED_PRESET_COUNT);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "GUIDED MOTION preset: %s (Shift+. next; Shift+, previous; click scene to cast)",
                         s_guidedFixturePresetNames[s_guidedFixturePreset]);
            }
        }
// @gen:newfx_guided_input end

        if (s_inspectorParamCount > 0)
        {
            bool shiftHeld = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
            bool presetKey = VFXTest_IsNewFxNamed("SURFACE BURN") ||
                             VFXTest_IsNewFxNamed("COLD AIRFLOW") ||
                             VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER") ||
                             VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE") ||
                             VFXTest_IsNewFxNamed("WATER DRAGON") ||
                             VFXTest_IsNewFxNamed("WATER SPLASH") ||
                             VFXTest_IsNewFxNamed("WATER DROPLETS") ||
                             (shiftHeld && VFXTest_UIVariantUsesShift()) ||
                             VFXTest_IsNewFxNamed("MARTIAL ENV BURST") ||
                             VFXTest_IsNewFxNamed("MARTIAL SHOCK CONE");
            // CapsLock (or Tab) cycles through variables [c1 -> c2 -> ... -> a1 -> ... -> b1 ...]
            if (IsKeyPressed(KEY_CAPS_LOCK) || IsKeyPressed(KEY_TAB))
            {
                if (shiftHeld)
                    s_inspectorSelectedParam = (s_inspectorSelectedParam - 1 + s_inspectorParamCount) % s_inspectorParamCount;
                else
                    s_inspectorSelectedParam = (s_inspectorSelectedParam + 1) % s_inspectorParamCount;
                VFXTest_UIRevealSelectedParameter();

                char valBuf[64];
                VFX_Param_FormatValue(&s_inspectorParams[s_inspectorSelectedParam], valBuf, sizeof(valBuf));
                TraceLog(LOG_INFO, "[Inspector] Selected [%d/%d] %s: %s",
                         s_inspectorSelectedParam + 1, s_inspectorParamCount,
                         s_inspectorParams[s_inspectorSelectedParam].name, valBuf);
            }

            // Slash '/' (and '>' or '.') cycles the value of the selected variable
            if (IsKeyPressed(KEY_SLASH) || (!presetKey && IsKeyPressed(KEY_PERIOD)))
            {
                if (shiftHeld)
                    VFXTest_UIEditParameter(s_inspectorSelectedParam, -1);
                else
                    VFXTest_UIEditParameter(s_inspectorSelectedParam, 1);

                char valBuf[64];
                VFX_Param_FormatValue(&s_inspectorParams[s_inspectorSelectedParam], valBuf, sizeof(valBuf));
                TraceLog(LOG_INFO, "[Inspector] Param '%s' = %s",
                         s_inspectorParams[s_inspectorSelectedParam].name, valBuf);
            }
            else if (!presetKey && IsKeyPressed(KEY_COMMA))
            {
                VFXTest_UIEditParameter(s_inspectorSelectedParam, -1);
                char valBuf[64];
                VFX_Param_FormatValue(&s_inspectorParams[s_inspectorSelectedParam], valBuf, sizeof(valBuf));
                TraceLog(LOG_INFO, "[Inspector] Param '%s' = %s",
                         s_inspectorParams[s_inspectorSelectedParam].name, valBuf);
            }
        }

        if (VFXTest_IsNewFxNamed("MESH PARTICLE EMITTER"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                int variant = ((int)s_meshParticleFixtureVariant + direction + VFX_MESH_PARTICLE_VARIANT_COUNT) % VFX_MESH_PARTICLE_VARIANT_COUNT;
                s_meshParticleFixtureVariant = (VFX_MeshParticleVariant)variant;
                TraceLog(LOG_INFO, "MESH PARTICLE EMITTER variant: %s (>, next; ,, previous)", VFX_MeshParticleVariant_Name(s_meshParticleFixtureVariant));
            }
            if (s_vfxFixtureHandle[s_testIndex] >= 0)
            {
                Matrix target = MatrixMultiply(MatrixRotateY(s_currentPlayerYaw), MatrixTranslate(s_currentPlayerPos.x, s_currentPlayerPos.y, s_currentPlayerPos.z));
                VFX_MeshParticleEmitter_SetTransform(s_vfxFixtureHandle[s_testIndex], target);
                VFX_MeshParticleEmitter_SetVariant(s_vfxFixtureHandle[s_testIndex], s_meshParticleFixtureVariant);
            }
        }
        else if (VFXTest_IsNewFxNamed("MOTION RIBBON TRAIL"))
        {
            static const TrailPresetId k_presets[] = {
                TRAIL_PRESET_BLADE,
                MOTION_RIBBON_SWORD_COMET,
                MOTION_RIBBON_SILK,
                MOTION_RIBBON_WOOD_SPIRAL,
                MOTION_RIBBON_LIGHTNING,
                MOTION_RIBBON_FIRE_JET,
                MOTION_RIBBON_DRAGON,
                MOTION_RIBBON_INK,
                MOTION_RIBBON_TALISMAN,
                MOTION_RIBBON_ICE_SHARD,
                MOTION_RIBBON_WIND_BLADE,
                MOTION_RIBBON_CROSS_BEAM,
                MOTION_RIBBON_SMOKE_WISP,
                MOTION_RIBBON_DEMONIC,
                MOTION_RIBBON_TAIJI,
                MOTION_RIBBON_GALAXY
            };
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                int count = (int)(sizeof(k_presets) / sizeof(k_presets[0]));
                int p;
                for (p = 0; p < count && k_presets[p] != s_motionRibbonFixturePreset; ++p) {}
                s_motionRibbonFixturePreset = k_presets[(p + direction + count) % count];
                s_liveMotionRibbonConfig.preset = (int)s_motionRibbonFixturePreset;
                s_liveMotionRibbonConfig.material = (int)MotionRibbonFixtureMaterial(s_motionRibbonFixturePreset);
                s_liveMotionRibbonConfig.width = MotionRibbonFixtureWidth(s_motionRibbonFixturePreset);
                s_liveMotionRibbonConfig.lifetime = MotionRibbonFixtureLifetime(s_motionRibbonFixturePreset);
                const TrailRecipe *rec = VFX_TrailGetPresetRecipe(s_motionRibbonFixturePreset);
                if (rec) {
                    s_liveMotionRibbonConfig.hdrGain = rec->hdrGain;
                    s_liveMotionRibbonConfig.bodyOpacity = rec->bodyOpacity;
                    s_liveMotionRibbonConfig.rollRate = rec->rollRate;
                    s_liveMotionRibbonConfig.rollSpeed = rec->rollSpeed;
                    s_liveMotionRibbonConfig.driftY = rec->drift.y;
                    s_liveMotionRibbonConfig.jitterAmp = rec->jitter.x;
                    s_liveMotionRibbonConfig.widthTaper = rec->widthProf.x;
                }
                VFX_TrailApplyMotionConfig(&s_liveMotionRibbonConfig);
                if (s_vfxFixtureHandle[s_testIndex] >= 0)
                    VFX_KillTrail(s_vfxFixtureHandle[s_testIndex]);
                s_vfxFixtureHandle[s_testIndex] = -1;
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "MOTION RIBBON TRAIL: %s (>, next; ,, previous)",
                         MotionRibbonFixturePresetName(s_motionRibbonFixturePreset));
            }
        }
        else if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL") &&
                 (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)))
        {
            int step = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (step != 0)
            {
                int count = VFX_VOLUME_TRAIL_PRESET_COUNT;
                int next = (s_liveVolumeTrailConfig.preset + step + count) % count;
                VFXTest_SetVolumeTrailPreset((VFX_VolumeTrailPreset)next);
            }
        }
        else if (VFXTest_IsNewFxNamed("[PARTICLE] SMOKE VOLUME"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                s_smokeVolumeFixtureStyle = (VFX_SmokeStyle)(((int)s_smokeVolumeFixtureStyle + direction + VFX_SMOKE_STYLE_COUNT) % VFX_SMOKE_STYLE_COUNT);
                TraceLog(LOG_INFO, "SMOKE VOLUME variant: %s (>, next; <, previous)", VFX_SmokeStyle_Name(s_smokeVolumeFixtureStyle));
            }
        }
        else if (VFXTest_IsNewFxNamed("MESH SURFACE AURA"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                s_meshSurfaceAuraFixtureVariant = (VFX_MeshSurfaceAuraVariant)(((int)s_meshSurfaceAuraFixtureVariant + direction + VFX_MESH_SURFACE_AURA_VARIANT_COUNT) % VFX_MESH_SURFACE_AURA_VARIANT_COUNT);
                TraceLog(LOG_INFO, "MESH SURFACE AURA variant: %s (>, next; <, previous)", VFX_MeshSurfaceAuraVariant_Name(s_meshSurfaceAuraFixtureVariant));
            }
        }
        else if (VFXTest_IsNewFxNamed("PARTICLE RING"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_ParticleRingConfig *rc = VFX_ParticleRing_GetLiveConfig();
                if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
                {
                    rc->orientation = (VFX_ParticleRingOrientation)(((int)rc->orientation + direction + VFX_PARTICLE_RING_ORIENT_COUNT) % VFX_PARTICLE_RING_ORIENT_COUNT);
                    if (rc->orientation == VFX_PARTICLE_RING_ORIENT_GROUND) { rc->pitchDeg = 0.0f; rc->elevation = 0.08f; rc->gravityScale = 0.05f; }
                    else if (rc->orientation == VFX_PARTICLE_RING_ORIENT_AIR_HORIZONTAL) { rc->pitchDeg = 0.0f; rc->elevation = 1.45f; rc->gravityScale = 0.0f; }
                    else if (rc->orientation == VFX_PARTICLE_RING_ORIENT_VERTICAL) { rc->pitchDeg = 90.0f; rc->elevation = 1.55f; rc->gravityScale = 0.0f; }
                    else if (rc->orientation == VFX_PARTICLE_RING_ORIENT_TILTED_45 || rc->orientation == VFX_PARTICLE_RING_ORIENT_CROSS_PLANES) { rc->pitchDeg = 45.0f; rc->elevation = 1.50f; rc->gravityScale = 0.0f; }
                    TraceLog(LOG_INFO, "PARTICLE RING angle: %s (Shift+>/Shift+<)", VFX_ParticleRingOrientation_Name(rc->orientation));
                }
                else
                {
                    rc->variant = (VFX_ParticleRingVariant)(((int)rc->variant + direction + VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT) % VFX_SURFACE_PARTICLE_RING_VARIANT_COUNT);
                    s_surfaceParticleRingFixtureVariant = rc->variant;
                    if (rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_ENERGY_WISP ||
                        rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_PLASMA_VORTEX)
                        rc->material = VC_MAT_LIGHTNING;
                    else if (rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_ROIL ||
                             rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_FIREBALL ||
                             rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_TONGUE ||
                             rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_FIRE_VOLUME ||
                             rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_PUFF ||
                             rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_SHADER_FIRE_TONGUE)
                        rc->material = VC_MAT_FIRE;
                    else if (rc->variant == VFX_SURFACE_PARTICLE_RING_VARIANT_SPARK_RING)
                        rc->material = VC_MAT_HOLY;
                    else
                        rc->material = VC_MAT_EARTH;
                    TraceLog(LOG_INFO, "PARTICLE RING variant: %s (>, next; <, previous; Shift+>/< angle)", VFX_ParticleRingVariant_Name(rc->variant));
                }
                VFX_ComposeParticleRingEx(s_prefabStartPos, rc);
            }
        }
        else if (VFXTest_IsNewFxNamed("RIBBON BURST"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_RibbonBurstConfig *rb = VFX_RibbonBurst_GetLiveConfig();
                if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
                {
                    rb->trailPreset = (TrailPresetId)(((int)rb->trailPreset + direction + TRAIL_PRESET_COUNT) % TRAIL_PRESET_COUNT);
                    TraceLog(LOG_INFO, "RIBBON BURST trail preset: %s (Shift+>, next; Shift+<, previous)",
                             VFX_TrailPreset_Name(rb->trailPreset));
                }
                else
                {
                    rb->variant = (VFX_RibbonBurstVariant)(((int)rb->variant + direction + VFX_RIBBON_BURST_VARIANT_COUNT) %
                                                           VFX_RIBBON_BURST_VARIANT_COUNT);
                    TraceLog(LOG_INFO, "RIBBON BURST variant: %s (>, next; <, previous)",
                             VFX_RibbonBurstVariant_Name(rb->variant));
                }
                VFXTest_RefreshInspectorParams(true);
                VFX_ComposeRibbonBurstEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.05f, 0.0f}), rb);
            }
        }
        else if (VFXTest_IsNewFxNamed("PARTICLE RING"))
    {
        s_inspectorParamCount = VFX_ParticleRing_GetParams(VFX_ParticleRing_GetLiveConfig(), s_inspectorParams, VFX_TEST_MAX_INSPECTOR_PARAMS);
    }
    else if (VFXTest_IsNewFxNamed("IMPACT DUST"))
        {
            static VFX_ImpactDustPreset s_lastImpactDustPreset = VFX_IMPACT_DUST_PRESET_PALM_STRIKE;
            VFX_ImpactDustConfig *idCfg = VFX_ImpactDust_GetLiveConfig();
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                s_impactDustFixtureVariant = (VFX_ImpactDustVariant)(((int)idCfg->variant + direction + VFX_IMPACT_DUST_VARIANT_COUNT) % VFX_IMPACT_DUST_VARIANT_COUNT);
                idCfg->variant = s_impactDustFixtureVariant;
                if (s_impactDustFixtureVariant == VFX_IMPACT_DUST_VARIANT_ENERGY_WISP) {
                    idCfg->medium = VFX_IMPACT_DUST_MEDIUM_QI_MIST;
                    idCfg->material = VC_MAT_LIGHTNING;
                }
                TraceLog(LOG_INFO, "IMPACT DUST variant: %s (>, next; <, previous)", VFX_ImpactDustVariant_Name(s_impactDustFixtureVariant));
                VFXTest_RefreshInspectorParams(true);
                Vector3 dustPos = (idCfg->shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) ? s_prefabStartPos : Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.05f, 0.0f});
                VFX_ComposeImpactDustEx(dustPos, idCfg);
            }
            else if (idCfg->preset != s_lastImpactDustPreset)
            {
                s_lastImpactDustPreset = idCfg->preset;
                if (idCfg->preset != VFX_IMPACT_DUST_PRESET_CUSTOM)
                    VFX_ImpactDust_ApplyPreset(idCfg, idCfg->preset);
                VFXTest_RefreshInspectorParams(true);
                Vector3 dustPos = (idCfg->shape == VFX_IMPACT_DUST_SHAPE_GROUND_RING) ? s_prefabStartPos : Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.05f, 0.0f});
                VFX_ComposeImpactDustEx(dustPos, idCfg);
            }
        }
        else if (VFXTest_IsNewFxNamed("SHIELD SHELL"))
        {
            static VFX_ShieldPreset     s_lastShieldPreset = VFX_SHIELD_PRESET_CHANKHI;
            static VFX_ShieldGroundMode s_lastShieldGround = VFX_SHIELD_GROUND_HEMI;
            VFX_ShieldDesc *sd = VFXTest_GetShieldDesc();
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_ShieldGroundMode keepGround = sd->groundMode;
                float keepElev = sd->elevation;
                VFX_ShieldPreset next = (VFX_ShieldPreset)(((int)sd->preset + direction + VFX_SHIELD_PRESET_COUNT) % VFX_SHIELD_PRESET_COUNT);
                *sd = VFX_Shield_DefaultDesc(next);
                sd->groundMode = keepGround;
                sd->elevation  = keepElev;
                s_lastShieldPreset = next;
                VFXTest_RefreshInspectorParams(true);
                if (s_vfxFixtureHandle[22] >= 0) VFX_KillShieldShell(s_vfxFixtureHandle[22]);
                s_vfxFixtureHandle[22] = VFX_Shield_SpawnEx(s_prefabStartPos, VC_MAT_WATER, 1.5f, 1.0f, sd);
                TraceLog(LOG_INFO, "SHIELD SHELL preset: %s (>, next; <, previous)", VFX_ShieldPreset_Name(sd->preset));
            }
            else if (sd->preset != s_lastShieldPreset)
            {
                VFX_ShieldGroundMode keepGround = sd->groundMode;
                float keepElev = sd->elevation;
                *sd = VFX_Shield_DefaultDesc(sd->preset);
                sd->groundMode = keepGround;
                sd->elevation  = keepElev;
                s_lastShieldPreset = sd->preset;
                VFXTest_RefreshInspectorParams(true);
            }
            if (sd->groundMode != s_lastShieldGround)
            {
                s_lastShieldGround = sd->groundMode;
                switch (sd->groundMode) {
                case VFX_SHIELD_GROUND_HEMI:   sd->elevation =  0.00f; break;
                case VFX_SHIELD_GROUND_SUNKEN: sd->elevation =  0.50f; break;
                case VFX_SHIELD_GROUND_DOME30: sd->elevation = -0.40f; break;
                case VFX_SHIELD_GROUND_FULL:   sd->elevation =  1.02f; break;
                default:                       sd->elevation =  0.00f; break;
                }
            }
            if (s_vfxFixtureHandle[22] >= 0)
            {
                VFX_Shield_SetDesc(s_vfxFixtureHandle[22], sd);
            }
            if (IsKeyPressed(KEY_B) && s_vfxFixtureHandle[22] >= 0)
            {
                Vector3 hitPt = Vector3Add(s_prefabStartPos, (Vector3){ 0.8f, 0.9f, 1.1f });
                VFX_Shield_TriggerImpact(s_vfxFixtureHandle[22], hitPt);
            }
        }
        else if (VFXTest_IsNewFxNamed("SHOCKWAVE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_ShockwaveDesc *sd = VFXTest_GetShockwaveDesc();
                if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
                {
                    sd->shape = (VFX_ShockwaveShape)(((int)sd->shape + direction + VFX_SHOCKWAVE_SHAPE_COUNT) %
                                                    VFX_SHOCKWAVE_SHAPE_COUNT);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "SHOCKWAVE shape: %s (Shift+>, next; Shift+<, previous)",
                             VFX_ShockwaveShape_Name(sd->shape));
                }
                else
                {
                    sd->variant = (VFX_ShockwaveVariant)(((int)sd->variant + direction + VFX_SHOCKWAVE_VARIANT_COUNT) %
                                                        VFX_SHOCKWAVE_VARIANT_COUNT);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "SHOCKWAVE preset: %s (>, next; <, previous)",
                             VFX_ShockwaveVariant_Name(sd->variant));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("RUNE CIRCLE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_RuneCircleConfig *rc = VFX_RuneCircle_GetLiveConfig();
                rc->variant = (VFX_RuneCircleVariant)(((int)rc->variant + direction + VFX_RUNE_VARIANT_COUNT) % VFX_RUNE_VARIANT_COUNT);
                s_runeCircleFixtureVariant = rc->variant;
                s_meshTime = 0.0f;
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "RUNE CIRCLE variant: %s (>, next; <, previous)", VFX_RuneCircleVariant_Name(rc->variant));
            }
        }
        else if (VFXTest_IsNewFxNamed("SWEEP SLASH") || VFXTest_IsNewFxNamed("PIERCING THRUST"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_SlashConfig *slcfg = VFXTest_IsNewFxNamed("PIERCING THRUST")
                    ? VFX_Slash_GetThrustLiveConfig() : VFX_Slash_GetLiveConfig();
                VFX_SlashPreset nextPreset = (VFX_SlashPreset)(((int)slcfg->preset + direction + VFX_SLASH_PRESET_COUNT) % VFX_SLASH_PRESET_COUNT);
                VFX_Slash_ApplyPreset(slcfg, nextPreset);
                s_vfxFixtureHandle[26] = -1;
                s_vfxFixtureLastTime[26] = -1.0f;
                s_vfxFixtureHandle[70] = -1;
                s_vfxFixtureLastTime[70] = -1.0f;
                s_meshTime = 0.0f;
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "SLASH/THRUST preset: %s (>, next; <, previous)", VFX_SlashPreset_Name(slcfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("GUIDED FIRE"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_FireConfig *fcfg = VFX_Fire_GetLiveConfig();
                    VFX_FirePreset nextPreset = (VFX_FirePreset)(((int)fcfg->preset + direction + VFX_FIRE_PRESET_COUNT) % VFX_FIRE_PRESET_COUNT);
                    VFX_Fire_ApplyPreset(fcfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "GUIDED FIRE preset: %s (Shift+> next; Shift+< previous)", VFX_FirePreset_Name(fcfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("GAS SHOCKWAVE") &&
                 (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_GasShockwaveConfig *config = VFX_GasShockwave_GetLiveConfig();
                VFX_GasShockwavePreset preset = (VFX_GasShockwavePreset)(
                    ((int)config->preset + direction + VFX_GAS_SHOCKWAVE_PRESET_COUNT) % VFX_GAS_SHOCKWAVE_PRESET_COUNT);
                VFX_GasShockwave_ApplyPreset(config, preset);
                VFXTest_RefreshInspectorParams(true);
                s_vfxInspectorScroll = 0;
                VFXTest_FireGasShockwave(s_prefabStartPos);
                TraceLog(LOG_INFO, "GAS SHOCKWAVE preset: %s (Shift+. next; Shift+, previous)",
                         VFX_GasShockwavePreset_Name(preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("GUIDED EARTH"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_GuidedEarthConfig *ecfg = VFX_GuidedEarth_GetLiveConfig();
                    VFX_GuidedEarthPreset nextPreset = (VFX_GuidedEarthPreset)(((int)ecfg->preset + direction + VFX_EARTH_PRESET_COUNT) % VFX_EARTH_PRESET_COUNT);
                    VFX_GuidedEarth_ApplyPreset(ecfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "GUIDED EARTH preset: %s (Shift+> next; Shift+< previous)", VFX_GuidedEarthPreset_Name(ecfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("GRANULAR FLOW") &&
                 (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_GranularConfig *gcfg = VFX_Granular_GetLiveConfig();
                VFX_GranularPreset nextPreset = (VFX_GranularPreset)(((int)gcfg->preset + direction + VFX_GRANULAR_PRESET_COUNT) % VFX_GRANULAR_PRESET_COUNT);
                gcfg->preset = nextPreset;
                VFXTest_ReplayGranular(true);
                TraceLog(LOG_INFO, "GRANULAR FLOW preset: %s", VFX_GranularPreset_Name(gcfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("SEISMIC WAVE"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_SeismicWaveConfig *scfg = VFX_SeismicWave_GetLiveConfig();
                    VFX_SeismicWavePreset nextPreset = (VFX_SeismicWavePreset)(((int)scfg->preset + direction + VFX_SEISMIC_PRESET_COUNT) % VFX_SEISMIC_PRESET_COUNT);
                    VFX_SeismicWave_ApplyPreset(scfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "SEISMIC WAVE preset: %s (Shift+> next; Shift+< previous)", VFX_SeismicWavePreset_Name(scfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("MARTIAL ENV BURST"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_MartialEnvBurstConfig *mcfg = VFX_MartialEnvBurst_GetLiveConfig();
                VFX_MartialEnvPreset nextPreset = (VFX_MartialEnvPreset)(((int)mcfg->preset + direction + VFX_MARTIAL_ENV_PRESET_COUNT) % VFX_MARTIAL_ENV_PRESET_COUNT);
                VFX_MartialEnvBurst_ApplyPreset(mcfg, nextPreset);
                VFXTest_RefreshInspectorParams(true);
                if (s_vfxFixtureHandle[49] >= 0) {
                    VFX_KillMartialEnvBurst(s_vfxFixtureHandle[49]);
                    s_vfxFixtureHandle[49] = -1;
                }
                s_vfxFixtureHandle[49] = VFX_ComposeMartialEnvBurst(s_prefabStartPos);
                TraceLog(LOG_INFO, "MARTIAL ENV BURST preset: %s (> next; < previous)", VFX_MartialEnvBurstPreset_Name(mcfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("MARTIAL SHOCK CONE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_MartialShockConeConfig *scfg = VFX_MartialShockCone_GetLiveConfig();
                VFX_MartialShockConePreset nextPreset = (VFX_MartialShockConePreset)(((int)scfg->preset + direction + VFX_SHOCKCONE_PRESET_COUNT) % VFX_SHOCKCONE_PRESET_COUNT);
                VFX_MartialShockCone_ApplyPreset(scfg, nextPreset);
                VFXTest_RefreshInspectorParams(true);
                s_meshTime = 0.0f;
                TraceLog(LOG_INFO, "MARTIAL SHOCK CONE preset: %s (> next; < previous)", VFX_MartialShockConePreset_Name(scfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("OPTICAL FLARE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_OpticalFlareConfig *ocfg = VFX_OpticalFlare_GetLiveConfig();
                ocfg->variant = (VFX_OpticalFlareVariant)(((int)ocfg->variant + direction + VFX_OPTICAL_FLARE_VARIANT_COUNT) % VFX_OPTICAL_FLARE_VARIANT_COUNT);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "OPTICAL FLARE variant: %s (> next; < previous)", VFX_OpticalFlareVariant_Name(ocfg->variant));
            }
        }
        else if (VFXTest_IsNewFxNamed("GROUND PULSE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_GroundPulseConfig *gcfg = VFX_GroundPulse_GetLiveConfig();
                VFX_GroundPulsePreset next = (VFX_GroundPulsePreset)(((int)gcfg->preset + direction + VFX_GROUND_PULSE_PRESET_COUNT) % VFX_GROUND_PULSE_PRESET_COUNT);
                VFX_GroundPulse_ApplyPreset(gcfg, next);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "GROUND PULSE preset: %s (> next; < previous)", VFX_GroundPulsePreset_Name(gcfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("SWORD FAN ARC"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_SwordFanConfig *sfcfg = VFX_SwordFan_GetLiveConfig();
                VFX_SwordFanPreset next = (VFX_SwordFanPreset)(((int)sfcfg->preset + direction + VFX_SWORD_FAN_PRESET_COUNT) % VFX_SWORD_FAN_PRESET_COUNT);
                VFX_SwordFan_ApplyPreset(sfcfg, next);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "SWORD FAN ARC preset: %s (> next; < previous)", VFX_SwordFanPreset_Name(sfcfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("QI SWORD ORBIT"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_QiSwordOrbitConfig *qcfg = VFX_QiSwordOrbit_GetLiveConfig();
                VFX_QiSwordOrbitPreset next = (VFX_QiSwordOrbitPreset)(((int)qcfg->preset + direction + VFX_QI_SWORD_ORBIT_PRESET_COUNT) % VFX_QI_SWORD_ORBIT_PRESET_COUNT);
                VFX_QiSwordOrbit_ApplyPreset(qcfg, next);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "QI SWORD ORBIT preset: %s (> next; < previous)", VFX_QiSwordOrbitPreset_Name(qcfg->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("TEN RINGS"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_TenRingsConfig *tcfg = VFX_TenRings_GetLiveConfig();
                tcfg->mode = (VFX_TenRingsMode)(((int)tcfg->mode + direction + VFX_TEN_RINGS_MODE_COUNT) % VFX_TEN_RINGS_MODE_COUNT);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "TEN RINGS mode: %s (> next; < previous)", VFX_TenRingsMode_Name(tcfg->mode));
            }
        }
        else if (VFXTest_IsNewFxNamed("SURFACE BURN"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0) {
                VFX_SurfaceBurnConfig *burn = VFX_SurfaceBurn_GetLiveConfig();
                burn->mode = (VFX_SurfaceBurnMode)(((int)burn->mode + direction + VFX_SURFACE_BURN_MODE_COUNT) % VFX_SURFACE_BURN_MODE_COUNT);
                VFXTest_RefreshInspectorParams(true);
                VFXTest_ReplaySurfaceBurn();
            }
        }
        else if (VFXTest_IsNewFxNamed("COLD AIRFLOW"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0) {
                VFX_ColdAirflowConfig *ca = VFX_ColdAirflow_GetLiveConfig();
                VFX_ColdAirflowPreset next = (VFX_ColdAirflowPreset)(((int)ca->preset + direction + VFX_COLD_AIRFLOW_PRESET_COUNT) % VFX_COLD_AIRFLOW_PRESET_COUNT);
                VFX_ColdAirflow_ApplyPreset(ca, next);
                VFXTest_RefreshInspectorParams(true);
                VFXTest_ReplayColdAirflow();
                TraceLog(LOG_INFO, "COLD AIRFLOW preset: %s (> next; < previous)", VFX_ColdAirflowPreset_Name(ca->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("SURFACE FREEZE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_SurfaceFreezeConfig *sf = VFX_SurfaceFreeze_GetLiveConfig();
                VFX_SurfaceFreezePreset next = (VFX_SurfaceFreezePreset)(((int)sf->preset + direction + VFX_SURFACE_FREEZE_PRESET_COUNT) % VFX_SURFACE_FREEZE_PRESET_COUNT);
                VFX_SurfaceFreeze_ApplyPreset(sf, next);
                VFX_SurfaceFreeze_KillAll();
                s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(s_prefabStartPos, s_prefabStartPos, false);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "SURFACE FREEZE preset: %s (> next; < previous)", VFX_SurfaceFreezePreset_Name(sf->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI CHARGE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_VolumetricQiChargeConfig *vc = VFX_VolumetricQiCharge_GetLiveConfig();
                vc->palette = (VFX_VolumetricEnergyPalette)(((int)vc->palette + direction + VFX_VOL_ENERGY_PALETTE_COUNT) % VFX_VOL_ENERGY_PALETTE_COUNT);
                VFX_VolumetricQiCharge_KillAll();
                s_vfxFixtureHandle[76] = VFXTest_FireVolumetricQiCharge(s_prefabStartPos);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "VOLUMETRIC QI CHARGE palette: %s (> next; < previous)", VFX_VolumetricEnergyPalette_Name(vc->palette));
            }
        }
        else if (VFXTest_IsNewFxNamed("VOLUMETRIC ENERGY BURST"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_VolumetricEnergyBurstConfig *vb = VFX_VolumetricEnergyBurst_GetLiveConfig();
                vb->palette = (VFX_VolumetricEnergyPalette)(((int)vb->palette + direction + VFX_VOL_ENERGY_PALETTE_COUNT) % VFX_VOL_ENERGY_PALETTE_COUNT);
                VFX_VolumetricEnergyBurst_KillAll();
                s_vfxFixtureHandle[77] = VFXTest_FireVolumetricEnergyBurst(s_prefabStartPos);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "VOLUMETRIC ENERGY BURST palette: %s (> next; < previous)", VFX_VolumetricEnergyPalette_Name(vb->palette));
            }
        }
        else if (VFXTest_IsNewFxNamed("RAYMARCH SHOCKWAVE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_RaymarchShockwaveConfig *rs = VFX_RaymarchShockwave_GetLiveConfig();
                rs->shape = (VFX_RaymarchShockwaveShape)(((int)rs->shape + direction + VFX_RAYMARCH_SHOCK_SHAPE_COUNT) % VFX_RAYMARCH_SHOCK_SHAPE_COUNT);
                VFX_RaymarchShockwave_KillAll();
                s_vfxFixtureHandle[78] = VFXTest_FireRaymarchShockwave(s_prefabStartPos);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "RAYMARCH SHOCKWAVE shape: %s (> next; < previous)", VFX_RaymarchShockwaveShape_Name(rs->shape));
            }
        }
        else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_VolumetricQiTransferConfig *qt = VFX_VolumetricQiTransfer_GetLiveConfig();
                qt->style = (VFX_VolumetricQiTransferStyle)(((int)qt->style + direction + VFX_QI_TRANSFER_STYLE_COUNT) % VFX_QI_TRANSFER_STYLE_COUNT);
                VFXTest_ReplayVolumetricQiTransfer();
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "VOLUMETRIC QI TRANSFER style: %s (> next; < previous)", VFX_VolumetricQiTransferStyle_Name(qt->style));
            }
        }
        else if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_ArcaneNodeConfig *an = VFX_ArcaneNode_GetLiveConfig();
                an->mode = (VFX_ArcaneNodeMode)(((int)an->mode + direction + VFX_ARCANE_NODE_MODE_COUNT) % VFX_ARCANE_NODE_MODE_COUNT);
                VFXTest_ReplayArcaneNode(s_prefabStartPos);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "VOLUMETRIC ARCANE NODE mode: %s (> next; < previous)", VFX_ArcaneNodeMode_Name(an->mode));
            }
        }
        else if (VFXTest_IsNewFxNamed("INK SPREAD"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_InkSpreadConfig *icfg = VFX_InkSpread_GetLiveConfig();
                icfg->variant = (VFX_InkSpreadVariant)(((int)icfg->variant + direction + VFX_INK_VARIANT_COUNT) % VFX_INK_VARIANT_COUNT);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "INK SPREAD variant: %s (> next; < previous)", VFX_InkSpreadVariant_Name(icfg->variant));
            }
        }
        else if (VFXTest_IsNewFxNamed("QI STRAND VEIL"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_QiStrandsConfig *qcfg = VFX_QiStrands_GetLiveConfig();
                qcfg->variant = (VFX_QiStrandsVariant)(((int)qcfg->variant + direction + VFX_QI_STRANDS_VARIANT_COUNT) % VFX_QI_STRANDS_VARIANT_COUNT);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "QI STRAND VEIL variant: %s (> next; < previous)", VFX_QiStrandsVariant_Name(qcfg->variant));
            }
        }
        else if (VFXTest_IsNewFxNamed("STRIKE BEAM"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_StrikeBeamConfig *bcfg = VFX_StrikeBeam_GetLiveConfig();
                bcfg->variant = (VFX_StrikeBeamVariant)(((int)bcfg->variant + direction + VFX_STRIKE_BEAM_VARIANT_COUNT) % VFX_STRIKE_BEAM_VARIANT_COUNT);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "STRIKE BEAM variant: %s (> next; < previous)", VFX_StrikeBeamVariant_Name(bcfg->variant));
            }
        }
        else if (VFXTest_IsNewFxNamed("TAIJI MOTES"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_TaijiMotesConfig *tcfg = VFX_TaijiMotes_GetLiveConfig();
                tcfg->variant = (VFX_TaijiMotesVariant)(((int)tcfg->variant + direction + VFX_TAIJI_MOTES_VARIANT_COUNT) % VFX_TAIJI_MOTES_VARIANT_COUNT);
                if (s_vfxFixtureHandle[55] >= 0) VFX_TaijiMotes_Kill(s_vfxFixtureHandle[55]);
                s_vfxFixtureHandle[55] = VFX_TaijiMotes_SpawnEx(s_prefabStartPos, tcfg, 1.85f);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "TAIJI MOTES variant: %s (> next; < previous)", VFX_TaijiMotesVariant_Name(tcfg->variant));
            }
        }
        else if (VFXTest_IsNewFxNamed("GUIDED LIQUID"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_GuidedLiquidConfig *lcfg = VFX_GuidedLiquid_GetLiveConfig();
                    VFX_GuidedLiquidPreset nextPreset = (VFX_GuidedLiquidPreset)(((int)lcfg->preset + direction + VFX_LIQUID_PRESET_COUNT) % VFX_LIQUID_PRESET_COUNT);
                    VFX_GuidedLiquid_ApplyPreset(lcfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "GUIDED LIQUID preset: %s (Shift+> next; Shift+< previous)", VFX_GuidedLiquidPreset_Name(lcfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("WATER DRAGON"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_WaterDragonConfig *wdc = VFX_WaterDragon_GetLiveConfig();
                VFX_WaterDragonPreset nextPreset = (VFX_WaterDragonPreset)(((int)wdc->preset + direction + VFX_WATER_DRAGON_PRESET_COUNT) % VFX_WATER_DRAGON_PRESET_COUNT);
                VFX_WaterDragon_ApplyPreset(wdc, nextPreset);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "WATER DRAGON preset: %s (> next; < previous)", VFX_WaterDragonPreset_Name(wdc->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("WATER SPLASH"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_WaterSplashConfig *wsc = VFX_WaterSplash_GetLiveConfig();
                VFX_WaterSplashPreset nextPreset = (VFX_WaterSplashPreset)(((int)wsc->preset + direction + VFX_WATER_SPLASH_PRESET_COUNT) % VFX_WATER_SPLASH_PRESET_COUNT);
                VFX_WaterSplash_ApplyPreset(wsc, nextPreset);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "WATER SPLASH preset: %s (> next; < previous)", VFX_WaterSplashPreset_Name(wsc->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("WATER DROPLETS"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                VFX_WaterDropletsConfig *wdc = VFX_WaterDroplets_GetLiveConfig();
                VFX_WaterDropletsPreset nextPreset = (VFX_WaterDropletsPreset)(((int)wdc->preset + direction + VFX_WATER_DROPLETS_PRESET_COUNT) % VFX_WATER_DROPLETS_PRESET_COUNT);
                VFX_WaterDroplets_ApplyPreset(wdc, nextPreset);
                VFXTest_RefreshInspectorParams(true);
                TraceLog(LOG_INFO, "WATER DROPLETS preset: %s (> next; < previous)", VFX_WaterDropletsPreset_Name(wdc->preset));
            }
        }
        else if (VFXTest_IsNewFxNamed("TSUNAMI SWE"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_TsunamiConfig *tcfg = VFX_Tsunami_GetLiveConfig();
                    VFX_TsunamiPreset nextPreset = (VFX_TsunamiPreset)(((int)tcfg->preset + direction + VFX_TSUNAMI_PRESET_COUNT) % VFX_TSUNAMI_PRESET_COUNT);
                    VFX_Tsunami_ApplyPreset(tcfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "TSUNAMI SWE preset: %s (Shift+> next; Shift+< previous)", VFX_TsunamiPreset_Name(tcfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("MIST VEIL"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_MistVeilConfig *mcfg = VFX_MistVeil_GetLiveConfig();
                    VFX_MistVeilPreset nextPreset = (VFX_MistVeilPreset)(((int)mcfg->preset + direction + VFX_MIST_PRESET_COUNT) % VFX_MIST_PRESET_COUNT);
                    VFX_MistVeil_ApplyPreset(mcfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "MIST VEIL preset: %s (Shift+> next; Shift+< previous)", VFX_MistVeilPreset_Name(mcfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("ICE CRYSTAL"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_IceCrystalConfig *icfg = VFX_IceCrystal_GetLiveConfig();
                    VFX_IceCrystalPreset nextPreset = (VFX_IceCrystalPreset)(((int)icfg->preset + direction + VFX_ICE_PRESET_COUNT) % VFX_ICE_PRESET_COUNT);
                    VFX_IceCrystal_ApplyPreset(icfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "ICE CRYSTAL preset: %s (Shift+> next; Shift+< previous)", VFX_IceCrystalPreset_Name(icfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("STONE PILLAR"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_EarthSpikeConfig *scfg = VFX_EarthSpike_GetLiveConfig();
                    VFX_EarthSpikePreset nextPreset = (VFX_EarthSpikePreset)(((int)scfg->preset + direction + VFX_EARTH_SPIKE_PRESET_COUNT) % VFX_EARTH_SPIKE_PRESET_COUNT);
                    VFX_EarthSpike_ApplyPreset(scfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "STONE PILLAR preset: %s (Shift+> next; Shift+< previous)", VFX_EarthSpikePreset_Name(scfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("FISSURE STREAK"))
        {
            if (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT))
            {
                int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (direction != 0)
                {
                    VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
                    VFX_EarthCrackPreset nextPreset = (VFX_EarthCrackPreset)(((int)ccfg->preset + direction + VFX_EARTH_CRACK_PRESET_COUNT) % VFX_EARTH_CRACK_PRESET_COUNT);
                    VFX_EarthCrack_ApplyPreset(ccfg, nextPreset);
                    VFXTest_RefreshInspectorParams(true);
                    TraceLog(LOG_INFO, "EARTH CRACK preset: %s (Shift+> next; Shift+< previous)", VFX_EarthCrackPreset_Name(ccfg->preset));
                }
            }
        }
        else if (VFXTest_IsNewFxNamed("WOOD VINE") || VFXTest_IsNewFxNamed("WOOD LEAVES") || VFXTest_IsNewFxNamed("WOOD FLOWER") || VFXTest_IsNewFxNamed("WOOD PETALS"))
        {
            if (VFXTest_IsNewFxNamed("WOOD VINE") && (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)))
            {
                int step = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
                if (step)
                {
                    int variant = (int)s_liveWoodVineConfig.variant + step + WOOD_VINE_VARIANT_COUNT;
                    s_liveWoodVineConfig.variant = (VFX_WoodVineVariant)(variant % WOOD_VINE_VARIANT_COUNT);
                    s_meshTime = 0.0f;
                    VFXTest_RefreshInspectorParams(true);
                }
            }
            if (IsKeyPressed(KEY_SEMICOLON))
            {
                Vector3 spawnOrigin = Vector3Add(s_prefabStartPos, (Vector3){0, 3.2f, 0});
                if (VFXTest_IsNewFxNamed("WOOD FLOWER") || VFXTest_IsNewFxNamed("WOOD PETALS"))
                {
                    VFX_WoodFlowerType flType = VFXTest_IsNewFxNamed("WOOD PETALS") ? s_liveWoodPetalConfig.type : s_liveWoodFlowerConfig.type;
                    VFX_WoodVineStyle flStyle = VFXTest_IsNewFxNamed("WOOD PETALS") ? s_liveWoodPetalConfig.style : s_liveWoodFlowerConfig.style;
                    int count = VFX_Foliage_SpawnFreePetals(spawnOrigin, 1.4f, 80, 0.002f, flType, flStyle);
                    TraceLog(LOG_INFO, "[Foliage] Spawned %d physical petals", count);
                }
                else
                {
                    VFX_WoodVineStyle st = VFXTest_IsNewFxNamed("WOOD VINE") ? s_liveWoodVineConfig.style : s_liveWoodLeavesConfig.style;
                    int count = VFX_Foliage_SpawnFreeLeaves(spawnOrigin, 1.8f, 120, 0.004f, st);
                    TraceLog(LOG_INFO, "[Foliage] Spawned %d physical leaves", count);
                }
            }
            if (IsKeyPressed(KEY_APOSTROPHE))
            {
                if (VFX_FoliageSystem_IsHomingActive())
                {
                    VFX_FoliageSystem_ClearHomingTarget();
                    TraceLog(LOG_INFO, "[Foliage] Homing vortex CLEARED");
                }
                else
                {
                    VFX_FoliageSystem_SetHomingTarget(s_currentPlayerPos, 14.0f, 22.0f);
                    TraceLog(LOG_INFO, "[Foliage] Homing vortex ACTIVATED toward player");
                }
            }
            if (IsKeyPressed(KEY_BACKSLASH))
            {
                int detached = VFX_Foliage_DetachInRadius(s_prefabStartPos, 3.5f, (Vector3){0, 2.5f, 0});
                TraceLog(LOG_INFO, "[Foliage] Detached %d foliage particles in radius 3.5m", detached);
            }
        }


// @gen:newfx_surface_impact_selector_input begin
        else if (VFXTest_IsNewFxNamed("SURFACE IMPACT"))
        {
            int direction = IsKeyPressed(KEY_PERIOD) ? 1 : (IsKeyPressed(KEY_COMMA) ? -1 : 0);
            if (direction != 0)
            {
                s_surfaceImpactFixtureSurface = (VFX_ImpactSurface)(((int)s_surfaceImpactFixtureSurface + direction + VFX_IMPACT_SURFACE_COUNT) % VFX_IMPACT_SURFACE_COUNT);
                TraceLog(LOG_INFO, "SURFACE IMPACT receiver: %s (>, next; ,, previous)",
                         VFXTest_SurfaceImpactReceiverName(s_surfaceImpactFixtureSurface));
            }
        }
        // @gen:newfx_surface_impact_selector_input end
        if (s_testCategory == TEST_CAT_MESH)
        {
            if (s_testIndex == MATERIAL_OUTPUT_FIXTURE_INDEX)
            {
                VFXTest_DrawMaterialOutputFixture(s_prefabStartPos);
            }
            else
            {
                // DrawEffectMesh preset (0-8)
                Color color = WHITE;
                if (s_testIndex == 0)
                    color = (Color){200, 200, 255, 180}; // Disc
                else if (s_testIndex == 1)
                    color = (Color){255, 200, 100, 180}; // Ring
                DrawEffectMesh((MeshPresetType)s_testIndex, s_prefabStartPos,
                               (Vector3){2.0f, 2.0f, 2.0f}, color);
            }
        }
        else if (VFXTest_IsNewFxNamed("SURFACE BURN"))
        {
            if (VC_SurfaceBurn_GetActiveCount() <= 0) VFXTest_ReplaySurfaceBurn();
        }
        else if (VFXTest_IsNewFxNamed("VOLUMETRIC QI TRANSFER"))
        {
            if (VC_VolumetricQiTransfer_GetActiveCount() <= 0) VFXTest_ReplayVolumetricQiTransfer();
        }
        else if (VFXTest_IsNewFxNamed("VOLUMETRIC ARCANE NODE"))
        {
            if (VC_ArcaneNode_GetActiveCount() <= 0) VFXTest_ReplayArcaneNode(s_prefabStartPos);
        }
        else if (VFXTest_IsNewFxNamed("WATER SPLASH"))
        {
            static float s_waterSplashAutoTimer = 0.0f;
            if (!VFX_WaterSplash_IsAnyActive()) {
                s_waterSplashAutoTimer += dt;
                if (s_waterSplashAutoTimer >= 0.40f) {
                    s_waterSplashAutoTimer = 0.0f;
                    VFX_WaterSplashConfig *wsc = VFX_WaterSplash_GetLiveConfig();
                    VFX_ComposeWaterSplashOriented(s_prefabStartPos, (Vector3){1.0f, 0.0f, 0.15f}, wsc->surfaceNormal, wsc);
                }
            } else {
                s_waterSplashAutoTimer = 0.0f;
            }
        }
        else if (VFXTest_IsNewFxNamed("WATER DROPLETS"))
        {
            static float s_waterDropletsAutoTimer = 0.0f;
            if (!VFX_WaterDroplets_IsAnyActive()) {
                s_waterDropletsAutoTimer += dt;
                if (s_waterDropletsAutoTimer >= 0.40f) {
                    s_waterDropletsAutoTimer = 0.0f;
                    VFX_WaterDropletsConfig *wdc = VFX_WaterDroplets_GetLiveConfig();
                    Vector3 spawnPos = s_prefabStartPos;
                    if (wdc->preset == VFX_WATER_DROPLETS_SLASH_WHIP ||
                        wdc->preset == VFX_WATER_DROPLETS_DIRECTIONAL_SPRAY ||
                        wdc->preset == VFX_WATER_DROPLETS_RICOCHET) {
                        spawnPos.y += 0.95f;
                    }
                    VFX_ComposeWaterDropletsEx(spawnPos, wdc->direction, wdc->planeNormal, wdc);
                }
            } else {
                s_waterDropletsAutoTimer = 0.0f;
            }
        }
        else if (VFXTest_IsNewFxNamed("COLD AIRFLOW"))
        {
            if (VC_ColdAirflow_GetActiveCount() <= 0) {
                VFXTest_ReplayColdAirflow();
            } else if (VFX_ColdAirflow_GetLiveConfig()->mode == VFX_COLD_AIRFLOW_MODE_LIMB_WAKE &&
                       s_coldAirflowFixtureHandle > 0) {
                float stepDt = fminf(TimeFX_RawDelta(), 0.05f);
                s_coldAirflowPreviewAngle += stepDt * 4.2f;
                float r = 1.15f;
                float gY = MapManager_GetGroundHeightAt(s_prefabStartPos.x, s_prefabStartPos.z);
                if (!isfinite(gY)) gY = s_prefabStartPos.y;
                Vector3 sock = {
                    s_prefabStartPos.x + cosf(s_coldAirflowPreviewAngle) * r,
                    gY + 1.05f + 0.35f * sinf(s_coldAirflowPreviewAngle * 2.0f),
                    s_prefabStartPos.z + sinf(s_coldAirflowPreviewAngle) * r
                };
                Vector3 vel = {
                    -sinf(s_coldAirflowPreviewAngle) * r * 4.2f,
                    0.35f * 2.0f * 4.2f * cosf(s_coldAirflowPreviewAngle * 2.0f),
                    cosf(s_coldAirflowPreviewAngle) * r * 4.2f
                };
                VFX_ColdAirflow_UpdateSocket(s_coldAirflowFixtureHandle, sock, vel);
            }
        }
        else if (s_testCategory == TEST_CAT_NEWFX)
        {
            // @gen:newfx_draw begin
          float progress = fmodf(s_meshTime, 2.0f) * 0.5f;
          switch (s_testIndex) {
              case 2: VFX_ComposeDissolveExit(s_prefabStartPos, VC_MAT_FIRE, 1.5f, progress); break;
              case 5:
              {
                  if (s_meshTime < s_vfxFixtureLastTime[5] && s_vfxFixtureHandle[5] >= 0)
                      VFX_KillGasMaterialLab(s_vfxFixtureHandle[5]);
                  if (s_meshTime < s_vfxFixtureLastTime[5]) s_vfxFixtureHandle[5] = -1;
                  s_vfxFixtureLastTime[5] = s_meshTime;
                  if (s_vfxFixtureHandle[5] < 0)
                      s_vfxFixtureHandle[5] = VFX_ComposeGasMaterialLab(s_prefabStartPos, VC_MAT_FIRE);
                  break;
              }
              case 6:
              {
                  if (s_meshTime < s_vfxFixtureLastTime[6] && s_vfxFixtureHandle[6] >= 0)
                      VFX_KillGasPlume(s_vfxFixtureHandle[6]);
                  if (s_meshTime < s_vfxFixtureLastTime[6]) s_vfxFixtureHandle[6] = -1;
                  s_vfxFixtureLastTime[6] = s_meshTime;
                  if (s_vfxFixtureHandle[6] < 0)
                      s_vfxFixtureHandle[6] = VFX_ComposeGasPlume(s_prefabStartPos, VC_MAT_FIRE, NULL);
                  break;
              }
              case 8:
              {
                  if (s_meshTime < s_vfxFixtureLastTime[8] && s_vfxFixtureHandle[8] >= 0)
                      VFX_KillGasVortex(s_vfxFixtureHandle[8]);
                  if (s_meshTime < s_vfxFixtureLastTime[8]) s_vfxFixtureHandle[8] = -1;
                  s_vfxFixtureLastTime[8] = s_meshTime;
                  if (s_vfxFixtureHandle[8] < 0)
                      s_vfxFixtureHandle[8] = VFX_ComposeGasVortex(s_prefabStartPos, VC_MAT_LIGHTNING, NULL);
                  break;
              }
              case 10: VFX_ComposeGuidingWind(s_currentPlayerPos, Vector3Add(s_currentPlayerPos, Vector3Scale((Vector3){sinf(s_currentPlayerYaw), 0.0f, cosf(s_currentPlayerYaw)}, 24.0f)), progress, s_lastCam); break;
              case 12: VFX_ComposeLightShaft(Vector3Add(s_prefabStartPos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(s_prefabStartPos, (Vector3){2.5f, 1.8f, 0.8f}), VC_MAT_FIRE, 0.8f, 1.35f); break;
              case 16: VFX_DrawModelSurfaceAura(s_meshParticleFixtureModel, MatrixMultiply(MatrixRotateY(s_currentPlayerYaw), MatrixTranslate(s_currentPlayerPos.x, s_currentPlayerPos.y, s_currentPlayerPos.z)), &(VFX_MeshSurfaceAuraParams){.materialColor=VFX_MeshSurfaceAuraParams_MakeVariant(s_meshSurfaceAuraFixtureVariant).materialColor, .rimWidth=VFX_MeshSurfaceAuraParams_MakeVariant(s_meshSurfaceAuraFixtureVariant).rimWidth, .rimIntensity=VFX_MeshSurfaceAuraParams_MakeVariant(s_meshSurfaceAuraFixtureVariant).rimIntensity, .opacity=VFX_MeshSurfaceAuraParams_MakeVariant(s_meshSurfaceAuraFixtureVariant).opacity}); break;
              case 18: {
                  VFX_OpticalFlareConfig *ocfg = VFX_OpticalFlare_GetLiveConfig();
                  VFX_OpticalFlareConfig drawCfg = *ocfg;
                  Vector3 flarePos = (ocfg->variant == VFX_OPTICAL_FLARE_CINE_STREAK)
                      ? Vector3Add(s_currentPlayerPos, (Vector3){0.0f, 1.05f, 0.0f})
                      : (ocfg->variant == VFX_OPTICAL_FLARE_TAIJI_FLASH)
                          ? Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.52f, 0.0f})
                          : Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.05f, 0.0f});
                  if (drawCfg.variant >= VFX_OPTICAL_FLARE_FLASH_ORIGINAL && drawCfg.ageSeconds < 0.0f) {
                      float dur = drawCfg.variant == VFX_OPTICAL_FLARE_FLASH_ORIGINAL ? 0.678f
                                : drawCfg.variant == VFX_OPTICAL_FLARE_FLASH_CLASH ? 0.285f : 0.376f;
                      drawCfg.ageSeconds = progress * dur;
                  }
                  VFX_ComposeOpticalFlareEx(flarePos, &drawCfg, s_lastCam);
                  break;
              }
              case 19:
              {
                  if (s_meshTime < s_vfxFixtureLastTime[19] && s_vfxFixtureHandle[19] >= 0)
                      VFX_KillRefBands(s_vfxFixtureHandle[19]);
                  if (s_meshTime < s_vfxFixtureLastTime[19]) s_vfxFixtureHandle[19] = -1;
                  s_vfxFixtureLastTime[19] = s_meshTime;
                  if (s_vfxFixtureHandle[19] < 0)
                      s_vfxFixtureHandle[19] = VFX_ComposeRefBands(s_prefabStartPos, 1.5f);
                  break;
              }
              case 20:
              {
                  if (s_meshTime < s_vfxFixtureLastTime[20] && s_vfxFixtureHandle[20] >= 0)
                      VFX_KillRefParticles(s_vfxFixtureHandle[20]);
                  if (s_meshTime < s_vfxFixtureLastTime[20]) s_vfxFixtureHandle[20] = -1;
                  s_vfxFixtureLastTime[20] = s_meshTime;
                  if (s_vfxFixtureHandle[20] < 0)
                      s_vfxFixtureHandle[20] = VFX_ComposeRefParticles(s_prefabStartPos, 1.5f);
                  break;
              }
              case 21: {
                  const VFX_RuneCircleConfig *rc = VFX_RuneCircle_GetLiveConfig();
                  bool portal = (rc->posture == VFX_RUNE_POSTURE_PORTAL);
                  Vector3 pos = portal ? Vector3Add(s_prefabStartPos, (Vector3){0.0f, rc->radius * 1.15f, 0.0f}) : s_prefabStartPos;
                  Vector3 nrm = portal ? (Vector3){0.0f, 0.0f, 1.0f} : (Vector3){0.0f, 1.0f, 0.0f};
                  VFX_ComposeRuneCircleVariant(pos, nrm, rc->variant, rc->radius, progress, 4);
                  break;
              }
              case 23: {
                  const VFX_ShockwaveDesc *sd = VFXTest_GetShockwaveDesc();
                  Vector3 swPos = s_prefabStartPos;
                  if (sd->shape == VFX_SHOCKWAVE_SHAPE_SPHERE && (sd->polarDeg <= 0.0f || sd->polarDeg > 100.0f))
                      swPos = Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.5f, 0.0f});
                  else if (sd->shape == VFX_SHOCKWAVE_SHAPE_CYLINDER)
                      swPos = Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.65f, 0.0f});
                  else if (sd->shape == VFX_SHOCKWAVE_SHAPE_CONE)
                      swPos = Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.95f, -1.2f});
                  VFX_ComposeShockwaveEx(swPos, (Vector3){0.0f, 1.0f, 0.0f}, VC_MAT_COUNT, 1.5f, progress, sd);
                  break;
              }
              case 24: VFX_ComposeSmokeVolume(s_prefabStartPos, 1.5f, 1.0f, s_smokeVolumeFixtureStyle); break;
              case 26:
              {
                  VFX_SlashConfig *slcfg = VFX_Slash_GetLiveConfig();
                  float cycle = fmaxf(0.85f, slcfg->duration + 0.45f);
                  if (s_vfxFixtureHandle[26] < 0 || s_vfxFixtureLastTime[26] < 0.0f ||
                      s_meshTime < s_vfxFixtureLastTime[26] ||
                      (s_meshTime - s_vfxFixtureLastTime[26]) >= cycle) {
                      VFX_SlashConfig instCfg = *slcfg;
                      instCfg.origin = Vector3Add(s_prefabStartPos, (Vector3){ 0.0f, 1.05f, 0.0f });
                      instCfg.dir = (Vector3){ 1.0f, 0.0f, 0.0f };
                      instCfg.planeNormal = (Vector3){ 0.0f, 0.0f, 0.0f }; // derive from preset tiltDeg
                      instCfg.endPos = Vector3Add(instCfg.origin, (Vector3){ 4.5f, 0.15f, 0.0f });
                      s_vfxFixtureHandle[26] = VFX_Slash_Spawn(&instCfg);
                      s_vfxFixtureLastTime[26] = s_meshTime;
                  }
                  break;
              }
              case 27:
              {
                  float a = s_meshTime * 1.35f;
                  Vector3 fixturePos = Vector3Add(s_prefabStartPos,
                      (Vector3){3.0f * sinf(a), 1.5f + 0.45f * sinf(a * 0.7f), 2.1f * cosf(a * 1.3f)});
                  if (s_meshTime < s_vfxFixtureLastTime[27] && s_vfxFixtureHandle[27] >= 0)
                      VFX_KillTrail(s_vfxFixtureHandle[27]);
                  if (s_meshTime < s_vfxFixtureLastTime[27]) s_vfxFixtureHandle[27] = -1;
                  s_vfxFixtureLastTime[27] = s_meshTime;
                  s_vfxFixtureXf[27] = MatrixTranslate(fixturePos.x, fixturePos.y, fixturePos.z);
                  if (s_vfxFixtureHandle[27] < 0) {
                      VFXTest_InitLiveConfigs();
                      s_vfxFixtureHandle[27] = VFX_ComposeTrail(
                          &s_vfxFixtureXf[27],
                          (VC_MaterialId)s_liveMotionRibbonConfig.material,
                          s_liveMotionRibbonConfig.width,
                          s_liveMotionRibbonConfig.lifetime,
                          s_motionRibbonFixturePreset);
                  }
                  break;
              }
              case 29: {
                  static float s_earthCrackAutoTimer = 0.0f;
                  s_earthCrackAutoTimer += dt;
                  if (s_earthCrackAutoTimer >= 3.2f) {
                      s_earthCrackAutoTimer = 0.0f;
                      Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){5.5f, 0.0f, 2.2f});
                      target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                      VFX_EarthCrackConfig *ccfg = VFX_EarthCrack_GetLiveConfig();
                      ccfg->source = s_prefabStartPos;
                      ccfg->target = target;
                      ccfg->seed = 0; // Trigger automatic unique seed diversification
                      VFX_ComposeEarthCrack(ccfg);
                  }
                  break;
              }
              case 30: {
                  static float s_earthSpikeAutoTimer = 0.0f;
                  s_earthSpikeAutoTimer += dt;
                  if (s_earthSpikeAutoTimer >= 3.2f) {
                      s_earthSpikeAutoTimer = 0.0f;
                      Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){3.5f, 0.0f, 1.5f});
                      target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                      VFX_ComposeEarthSpikeEx(s_prefabStartPos, target, VFX_EarthSpike_GetLiveConfig());
                  }
                  break;
              }
              case 31: VFX_ComposeFireEx(s_prefabStartPos, VFX_Fire_GetLiveConfig()); break;
              case 33: VFX_ComposeBlackHole(VC_MAT_FIRE, s_prefabStartPos, 1.5f, s_meshTime); break;
              case 35: VFX_ComposeWaterStream(Vector3Add(s_prefabStartPos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(Vector3Lerp(Vector3Add(s_prefabStartPos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(s_prefabStartPos, (Vector3){2.5f, 1.8f, 0.8f}), 0.33f), (Vector3){0.0f, 0.9f, 0.7f}), Vector3Add(Vector3Lerp(Vector3Add(s_prefabStartPos, (Vector3){-2.0f, 1.2f, 0.0f}), Vector3Add(s_prefabStartPos, (Vector3){2.5f, 1.8f, 0.8f}), 0.66f), (Vector3){0.0f, 0.5f, -0.7f}), Vector3Add(s_prefabStartPos, (Vector3){2.5f, 1.8f, 0.8f}), 1.5f, progress, s_meshTime); break;
              case 36: do { VFX_WoodFlowerConfig _cfg = VFXTest_BuildWoodFlowerConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime); VFX_ComposeWoodFlower(&_cfg); } while(0); break;
              case 37: do { VFX_WoodLeavesConfig _cfg = VFXTest_BuildWoodLeavesConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime); VFX_ComposeWoodLeaves(&_cfg); } while(0); break;
              case 38: do { VFX_WoodPetalConfig _cfg = VFXTest_BuildWoodPetalConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime); VFX_ComposeWoodPetals(&_cfg); } while(0); break;
              case 39: do { VFX_WoodVineConfig _cfg = VFXTest_BuildWoodVineConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime); VFX_ComposeWoodVine(&_cfg); } while(0); break;
              case 40: {
                  static float s_guidedEarthAutoTimer = 0.0f;
                  s_guidedEarthAutoTimer += dt;
                  if (s_guidedEarthAutoTimer >= 2.4f) {
                      s_guidedEarthAutoTimer = 0.0f;
                      Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){5.5f, 0.0f, 2.5f});
                      target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                      VFX_ComposeGuidedEarthEx(s_prefabStartPos, target, VFX_GuidedEarth_GetLiveConfig());
                  }
                  break;
              }
              case 41: {
                  static float s_seismicWaveAutoTimer = 0.0f;
                  s_seismicWaveAutoTimer += dt;
                  if (s_seismicWaveAutoTimer >= 2.4f) {
                      s_seismicWaveAutoTimer = 0.0f;
                      Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){6.5f, 0.0f, 2.8f});
                      target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                      VFX_ComposeSeismicWaveEx(s_prefabStartPos, target, VFX_SeismicWave_GetLiveConfig());
                  }
                  break;
              }
              case 42: {
                  static float s_guidedLiquidAutoTimer = 0.0f;
                  if (!VFX_GuidedLiquid_IsAnyActive()) {
                      s_guidedLiquidAutoTimer += dt;
                      if (s_guidedLiquidAutoTimer >= 0.8f) {
                          s_guidedLiquidAutoTimer = 0.0f;
                          Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){5.5f, 0.0f, 2.0f});
                          target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                          Vector3 castSocket = Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.75f, 0.0f});
                          VFX_ComposeGuidedLiquidEx(castSocket, target, VFX_GuidedLiquid_GetLiveConfig());
                      }
                  } else {
                      s_guidedLiquidAutoTimer = 0.0f;
                  }
                  break;
              }
              case 43: {
                  static float s_waterDragonAutoTimer = 0.0f;
                  if (!VFX_WaterDragon_IsAnyActive()) {
                      s_waterDragonAutoTimer += dt;
                      if (s_waterDragonAutoTimer >= 1.2f) {
                          s_waterDragonAutoTimer = 0.0f;
                          Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){6.5f, 0.0f, 2.5f});
                          target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                          Vector3 castSocket = Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.85f, 0.0f});
                          VFX_ComposeWaterDragonEx(castSocket, target, VFX_WaterDragon_GetLiveConfig());
                      }
                  } else {
                      s_waterDragonAutoTimer = 0.0f;
                  }
                  break;
              }
              case 44: {
                  static float s_tsunamiAutoTimer = 0.0f;
                  if (!VFX_Tsunami_IsAnyActive()) {
                      s_tsunamiAutoTimer += dt;
                      if (s_tsunamiAutoTimer >= 0.8f) {
                          s_tsunamiAutoTimer = 0.0f;
                          Vector3 target = Vector3Add(s_prefabStartPos, (Vector3){8.0f, 0.0f, 2.0f});
                          target.y = MapManager_GetGroundHeightAt(target.x, target.z);
                          VFX_ComposeTsunamiEx(s_prefabStartPos, target, VFX_Tsunami_GetLiveConfig());
                      }
                  } else {
                      s_tsunamiAutoTimer = 0.0f;
                  }
                  break;
              }
              case 45: {
                  static float s_metalBladesAutoTimer = 0.0f;
                  static int s_metalBladesHandle = -1;
                  s_metalBladesAutoTimer += dt;
                  if (s_metalBladesHandle < 0 || s_metalBladesAutoTimer >= 2.2f) {
                      s_metalBladesAutoTimer = 0.0f;
                      VFX_MetalBladesConfig mcfg = VFX_MetalBlades_DefaultConfig();
                      mcfg.autoLaunchDelay = 0.45f;
                      mcfg.autoLaunchGap = 0.12f;
                      mcfg.autoTargetOffset = (Vector3){ 5.5f, 0.85f, 1.5f };
                      s_metalBladesHandle = VFX_ComposeMetalBlades(s_prefabStartPos, (Vector3){ 1.0f, 0.0f, 0.25f }, &mcfg);
                  }
                  break;
              }
              case 47: {
                  VFX_TalismanConfig *tcfg = VFX_Talisman_GetLiveConfig();
                  tcfg->origin = s_prefabStartPos;
                  VFX_ComposeTalisman(tcfg);
                  break;
              }
              case 48: {
                  if (s_meshTime < s_vfxFixtureLastTime[48] && s_vfxFixtureHandle[48] >= 0)
                      VFX_KillDragonQi(s_vfxFixtureHandle[48]);
                  if (s_meshTime < s_vfxFixtureLastTime[48]) s_vfxFixtureHandle[48] = -1;
                  s_vfxFixtureLastTime[48] = s_meshTime;
                  if (s_vfxFixtureHandle[48] < 0)
                      s_vfxFixtureHandle[48] = VFX_ComposeDragonQi(s_prefabStartPos, VC_MAT_FIRE);
                  break;
              }
              case 49: {
                  if (s_meshTime < s_vfxFixtureLastTime[49] && s_vfxFixtureHandle[49] >= 0)
                      VFX_KillMartialEnvBurst(s_vfxFixtureHandle[49]);
                  if (s_meshTime < s_vfxFixtureLastTime[49]) s_vfxFixtureHandle[49] = -1;
                  s_vfxFixtureLastTime[49] = s_meshTime;
                  if (s_vfxFixtureHandle[49] < 0)
                      s_vfxFixtureHandle[49] = VFX_ComposeMartialEnvBurst(s_prefabStartPos);
                  break;
              }
              case 50: {
                  const VFX_MartialShockConeConfig *cfg = VFX_MartialShockCone_GetLiveConfig();
                  float height = cfg->preset == VFX_SHOCKCONE_GROUND_BREAKER ? 0.13f : 0.95f;
                  Vector3 coneOrigin = { s_prefabStartPos.x - 1.1f, s_prefabStartPos.y + height, s_prefabStartPos.z - 0.35f };
                  Vector3 coneDir = Vector3Normalize((Vector3){ 1.0f, 0.0f, 0.32f });
                  VFX_ComposeMartialShockConeEx(coneOrigin, coneDir, progress, cfg, 0x53484F43u);
                  break;
              }
              case 52: VFX_ComposeInkSpreadEx(s_prefabStartPos, progress, VFX_InkSpread_GetLiveConfig()); break;
              case 53: VFX_ComposeQiStrandsEx(s_prefabStartPos, progress, VFX_QiStrands_GetLiveConfig()); break;
              case 54: VFX_ComposeStrikeBeamEx(s_prefabStartPos, progress, VFX_StrikeBeam_GetLiveConfig()); break;
              case 55: {
                  if (s_meshTime < s_vfxFixtureLastTime[55] && s_vfxFixtureHandle[55] >= 0)
                      VFX_TaijiMotes_Kill(s_vfxFixtureHandle[55]);
                  if (s_meshTime < s_vfxFixtureLastTime[55]) s_vfxFixtureHandle[55] = -1;
                  s_vfxFixtureLastTime[55] = s_meshTime;
                  if (s_vfxFixtureHandle[55] < 0)
                      s_vfxFixtureHandle[55] = VFX_TaijiMotes_SpawnEx(s_prefabStartPos, VFX_TaijiMotes_GetLiveConfig(), 1.85f);
                  break;
              }
              case 56: VFX_ComposePalmSealEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.15f, 0.0f}), (Vector3){0.0f, 0.0f, 1.0f}, progress, VFX_PalmSeal_GetLiveConfig()); break;
              case 57: VFX_ComposeVenomMiasmaEx(s_prefabStartPos, progress, VFX_VenomMiasma_GetLiveConfig()); break;
              case 58: VFX_ComposeVenomSporeCloudEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.65f, 0.0f}), (Vector3){0.0f, 1.0f, 0.0f}, progress, VFX_VenomSpore_GetLiveConfig()); break;
              case 59: VFX_ComposeVenomSkullEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.90f, 0.0f}), (Vector3){0.62f, 0.0f, 0.78f}, progress, VFX_VenomSkull_GetLiveConfig()); break;
              case 60: VFX_ComposeVenomBubblesEx(s_prefabStartPos, (Vector3){0.0f, 0.0f, 1.0f}, progress, VFX_VenomBubbles_GetLiveConfig()); break;
              case 61: VFX_ComposePollenBurstEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.85f, 0.0f}), (Vector3){1.0f, 0.0f, 0.0f}, progress, VFX_PollenBurst_GetLiveConfig()); break;
              case 62: VFX_ComposeMeteorDiveConeEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.45f, 0.0f}), (Vector3){0.22f, -0.95f, 0.22f}, progress, VFX_MeteorDiveCone_GetLiveConfig()); break;
              case 63: VFX_ComposeFireRingBladeEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.05f, 0.0f}), (Vector3){0.0f, 0.0f, 1.0f}, progress, VFX_FireRingBlade_GetLiveConfig()); break;
              case 64: VFX_ComposeSolarOrbitFlaresEx(Vector3Add(s_prefabStartPos, (Vector3){0.0f, 1.05f, 0.0f}), progress, VFX_SolarOrbitFlares_GetLiveConfig()); break;
              case 65: {
                  if (s_meshTime < s_vfxFixtureLastTime[65] && s_vfxFixtureHandle[65] >= 0)
                      VFX_FrostEcho_Kill(s_vfxFixtureHandle[65]);
                  if (s_meshTime < s_vfxFixtureLastTime[65]) s_vfxFixtureHandle[65] = -1;
                  s_vfxFixtureLastTime[65] = s_meshTime;
                  if (s_vfxFixtureHandle[65] < 0) {
                      VFX_FrostEchoConfig *fcfg = VFX_FrostEcho_GetLiveConfig();
                      if (CharacterModel_IsLoaded()) {
                          fcfg->model = CharacterModel_GetModel();
                          if (CharacterModel_IsGpuSkinningEnabled()) {
                              CharacterModel_EnsureGpuSkinAttribs(&fcfg->model);
                          }
                          /* Evaluate a dynamic sword-slash pose into s_model.boneMatrices so
                           * isolated matrix fixtures never freeze in T-pose (sub-mm invisible draw). */
                          CharacterAnimState poseState;
                          CharacterModel_ResetState(&poseState);
                          if (!CharacterModel_TriggerByName(&poseState, "ual2_sword_dash", 0.70f)) {
                              CharacterModel_Trigger(&poseState, CHAR_ANIM_SWORD_SLASH);
                          }
                          if (poseState.activeAnimIndex < 0) {
                              CharacterModel_Trigger(&poseState, CHAR_ANIM_SWORD_IDLE);
                          }
                          CharacterModel_Update(&poseState, 0.34f, false);
                          CharacterModel_PoseBoneMatrices(fcfg->model, &poseState);
                          Matrix hm;
                          if (CharacterModel_GetBoneTransform("RightHand", &poseState, &hm) ||
                              CharacterModel_GetBoneTransform("mixamorig:RightHand", &poseState, &hm)) {
                              fcfg->hasBladeHandPos = true;
                              fcfg->bladeHandLocal = (Vector3){ hm.m12, hm.m13, hm.m14 };
                          }
                      } else {
                          fcfg->model = s_meshParticleFixtureModel;
                      }
                      fcfg->hasYaw   = true;
                      fcfg->yawRad   = 0.55f;
                      fcfg->scale    = 1.0f;
                      fcfg->holdSecs = 0.85f;
                      s_vfxFixtureHandle[65] = VFX_FrostEcho_Spawn(s_prefabStartPos, (Vector3){ 0.52f, 0.0f, 0.85f }, fcfg);
                  }
                  break;
              }
              case 66: {
                  if (s_meshTime < s_vfxFixtureLastTime[66] && s_vfxFixtureHandle[66] >= 0)
                      VFX_IceSwordArray_Kill(s_vfxFixtureHandle[66]);
                  if (s_meshTime < s_vfxFixtureLastTime[66]) s_vfxFixtureHandle[66] = -1;
                  s_vfxFixtureLastTime[66] = s_meshTime;
                  if (s_vfxFixtureHandle[66] < 0) {
                      VFX_IceSwordArrayConfig *icfg = VFX_IceSwordArray_GetLiveConfig();
                      icfg->autoPlungeDelay   = 0.30f;
                      icfg->autoDetonateDelay = 1.35f;
                      s_vfxFixtureHandle[66] = VFX_IceSwordArray_Spawn(s_prefabStartPos, s_prefabStartPos, icfg);
                  }
                  break;
              }
              case 70: {
                  VFX_SlashConfig *slcfg = VFX_Slash_GetThrustLiveConfig();
                  float cycle = fmaxf(0.75f, slcfg->duration + 0.35f);
                  if (s_vfxFixtureHandle[70] < 0 || s_vfxFixtureLastTime[70] < 0.0f ||
                      s_meshTime < s_vfxFixtureLastTime[70] ||
                      (s_meshTime - s_vfxFixtureLastTime[70]) >= cycle) {
                      VFX_SlashConfig instCfg = *slcfg;
                      instCfg.shape  = VFX_SLASH_SHAPE_THRUST;
                      instCfg.origin = Vector3Add(s_prefabStartPos, (Vector3){ -1.2f, 1.05f, 0.0f });
                      instCfg.dir    = (Vector3){ 1.0f, 0.0f, 0.0f };
                      instCfg.range  = 3.4f;
                      s_vfxFixtureHandle[70] = VFX_Slash_Spawn(&instCfg);
                      s_vfxFixtureLastTime[70] = s_meshTime;
                  }
                  break;
              }
              case 71: {
                  VFX_ComposeGroundPulseEx(s_prefabStartPos, progress, VFX_GroundPulse_GetLiveConfig());
                  break;
              }
              case 72: {
                  Vector3 fanPos = Vector3Add(s_prefabStartPos, (Vector3){0.0f, 0.35f, 0.0f});
                  VFX_ComposeSwordFanEx(fanPos, (Vector3){0.0f, 0.0f, 1.0f}, (Vector3){0.0f, 1.0f, 0.0f},
                                        progress, VFX_SwordFan_GetLiveConfig());
                  break;
              }
              case 73: {
                  VFX_ComposeQiSwordOrbitEx(s_prefabStartPos, progress, VFX_QiSwordOrbit_GetLiveConfig(), s_lastCam);
                  break;
              }
              case 74: {
                  VFX_ComposeTenRingsEx(s_prefabStartPos, (Vector3){0.0f, 0.0f, 1.0f}, progress,
                                        VFX_TenRings_GetLiveConfig(), s_lastCam);
                  break;
              }
              case 75: {
                  if (VC_SurfaceFreeze_GetActiveCount() <= 0) {
                      s_vfxFixtureHandle[75] = VFXTest_FireSurfaceFreeze(s_prefabStartPos, s_prefabStartPos, false);
                  }
                  break;
              }
              case 76: {
                  if (VC_VolumetricQiCharge_GetActiveCount() <= 0) {
                      s_vfxFixtureHandle[76] = VFXTest_FireVolumetricQiCharge(s_prefabStartPos);
                  }
                  break;
              }
              case 77: {
                  if (VC_VolumetricEnergyBurst_GetActiveCount() <= 0) {
                      s_vfxFixtureHandle[77] = VFXTest_FireVolumetricEnergyBurst(s_prefabStartPos);
                  }
                  break;
              }
              case 78: {
                  if (VC_RaymarchShockwave_GetActiveCount() <= 0) {
                      s_vfxFixtureHandle[78] = VFXTest_FireRaymarchShockwave(s_prefabStartPos);
                  }
                  break;
              }
          }
// @gen:newfx_draw end
        }
    }

    if (VFXTest_IsNewFxNamed("GUIDED MOTION") &&
        (s_prefabStartPos.x != 0.0f || s_prefabStartPos.z != 0.0f)) {
        VFXTest_DrawGroundCircle((Vector3){s_prefabStartPos.x, s_prefabStartPos.y + 0.015f, s_prefabStartPos.z}, 0.25f, ColorAlpha(SKYBLUE, 0.6f));
        VFXTest_DrawGroundCircle((Vector3){s_prefabStartPos.x, s_prefabStartPos.y + 0.015f, s_prefabStartPos.z}, 0.06f, ColorAlpha(WHITE, 0.8f));
    }

    FresnelProbe_Draw3D(s_lastCam);
}

void VFXTest_DrawShadowPass(void)
{
    if (s_isPlayingMesh && s_testIndex >= 0)
    {
        float progress = fmodf(s_meshTime, 2.0f) * 0.5f;

        if (VFXTest_IsNewFxNamed("WOOD VINE"))
        {
            VFX_WoodVineConfig cfg = VFXTest_BuildWoodVineConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime);
            VFX_ComposeWoodVine(&cfg);
        }
        else if (VFXTest_IsNewFxNamed("WOOD LEAVES"))
        {
            VFX_WoodLeavesConfig cfg = VFXTest_BuildWoodLeavesConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime);
            VFX_ComposeWoodLeaves(&cfg);
        }
        else if (VFXTest_IsNewFxNamed("WOOD FLOWER"))
        {
            VFX_WoodFlowerConfig cfg = VFXTest_BuildWoodFlowerConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime);
            VFX_ComposeWoodFlower(&cfg);
        }
        else if (VFXTest_IsNewFxNamed("WOOD PETALS"))
        {
            VFX_WoodPetalConfig cfg = VFXTest_BuildWoodPetalConfig(s_prefabStartPos, s_currentPlayerPos, s_meshTime);
            VFX_ComposeWoodPetals(&cfg);
        }
    }
    VFX_FoliageSystem_DrawShadowPass();
    VC_GuidedLiquid_DrawShadowPass();
    VC_WaterSplash_DrawShadowPass();
    VC_Tsunami_DrawShadowPass();
    VC_Crystal_DrawShadowPass();
    VC_IceCrystal_DrawShadowPass();
    VC_FrostEcho_DrawShadowPass();
    VC_IceSwordArray_DrawShadowPass();
    LiquidFlow_DrawShadowPass();
    VC_GuidedEarth_DrawShadowPass();
    VC_SeismicWave_DrawShadowPass();
    VC_EarthSpike_DrawShadowPass();
    VC_Talisman_DrawShadowPass();
}

void VFXTest_DrawHUD(void)
{
    /* Vẽ trước, đọc sau — cả hai trong pass 2D, trên khung hình đã có pass 3D. */
    ColourProbe_Draw2D();
    ColourProbe_Readback();
    FresnelProbe_Readback();

    /* ĐẦU hàm, trước khi HUD được vẽ — nếu không thì chữ HUD lọt vào ảnh và
     * lại thành một thứ nữa để phán đoán nhầm. */
    if (s_shotWanted)
    {
        s_shotWanted = false;
        char nm[96];
        snprintf(nm, sizeof(nm), "vfx_%d_%02d", s_testIndex, ++s_shotSerial);
        AutoTest_SaveScreenshotWorld(nm, s_lastCam, s_prefabStartPos, s_shotRadius);
    }

    if (s_hideAllUI)
        return; // U — see UpdateAndHandleInput. Nothing below draws.

    // @gen:vfx_ui_draw begin
    VFXTest_UIDraw();
    // @gen:vfx_ui_draw end
}

static int VFXTest_ShockwaveCapturePreset(const char *value, int count)
{
    if (!value || !*value) return -1;
    char *end = NULL;
    long preset = strtol(value, &end, 10);
    if (end == value || *end) return -1;
    return (int)((preset % count + count) % count);
}

static void VFXTest_ApplyShockwaveCaptureOptions(void)
{
    if (!VFXTest_IsNewFxNamed("SHOCKWAVE")) return;

    VFX_ShockwaveDesc *desc = VFXTest_GetShockwaveDesc();
    int shape = VFXTest_ShockwaveCapturePreset(getenv("WUXING_SHOCKWAVE_SHAPE"),
                                               VFX_SHOCKWAVE_SHAPE_COUNT);
    if (shape >= 0) desc->shape = (VFX_ShockwaveShape)shape;

    const char *value = getenv("WUXING_SHOCKWAVE_PRESET");
    if (value && *value) {
        int preset = VFXTest_ShockwaveCapturePreset(value, VFX_SHOCKWAVE_VARIANT_COUNT);
        if (preset >= 0) desc->variant = (VFX_ShockwaveVariant)preset;
    } else {
        static const VFX_ShockwaveVariant legacyPresets[] = {
            VFX_SHOCKWAVE_GOLD, VFX_SHOCKWAVE_SWORD_QI, VFX_SHOCKWAVE_FROST,
            VFX_SHOCKWAVE_EIGHT_WINDS, VFX_SHOCKWAVE_BLOOD
        };
        int preset = VFXTest_ShockwaveCapturePreset(getenv("WUXING_SHOCK_RING_PRESET"),
                                                   (int)(sizeof(legacyPresets) / sizeof(legacyPresets[0])));
        if (preset >= 0) desc->variant = legacyPresets[preset];
    }

    value = getenv("WUXING_SHOCKWAVE_ARC");
    if (!value || !*value) value = getenv("WUXING_SHOCK_RING_ARC");
    if (value && *value) {
        char *end = NULL;
        float span = strtof(value, &end);
        if (end != value && !*end && isfinite(span)) desc->arcSpan = span;
    }

    value = getenv("WUXING_SHOCKWAVE_INWARD");
    if (!value || !*value) value = getenv("WUXING_SHOCK_RING_INWARD");
    if (value && *value) {
        char *end = NULL;
        long inward = strtol(value, &end, 10);
        if (end != value && !*end) desc->inward = inward != 0;
    }

    value = getenv("WUXING_SHOCKWAVE_POLAR");
    if (value && *value) {
        char *end = NULL;
        float polar = strtof(value, &end);
        if (end != value && !*end && isfinite(polar)) desc->polarDeg = polar;
    }

    value = getenv("WUXING_SHOCKWAVE_WIRE");
    if (value && *value) {
        char *end = NULL;
        long wire = strtol(value, &end, 10);
        if (end != value && !*end) desc->wireframe = wire != 0;
    }

    value = getenv("WUXING_SHOCKWAVE_CRUISE");
    if (value && *value) {
        char *end = NULL;
        long cruise = strtol(value, &end, 10);
        if (end != value && !*end) desc->cruise = cruise != 0;
    }
}

void VFXTest_SetRenderTarget(int newfxIndex, Vector3 spawnPos)
{
    VFXTest_StopFixtures();
    s_testCategory = TEST_CAT_NEWFX;
    s_testIndex = newfxIndex;
    s_prefabStartPos = spawnPos;
    s_isPlayingMesh = true;
    s_meshTime = 0.0f;

    if (VFXTest_IsNewFxNamed("MARTIAL SHOCK CONE")) {
        VFX_MartialShockConePreset preset = VFX_SHOCKCONE_PRESSURE_FRONT;
        const char *value = getenv("WUXING_MARTIAL_SHOCK_CONE_PRESET");
        if (value && *value) {
            for (int i = 0; i < VFX_SHOCKCONE_PRESET_COUNT; ++i) {
                if (VFXTest_StrCaseEq(value, VFX_MartialShockConePreset_Name((VFX_MartialShockConePreset)i))) {
                    preset = (VFX_MartialShockConePreset)i;
                    break;
                }
            }
        }
        VFX_MartialShockCone_ApplyPreset(VFX_MartialShockCone_GetLiveConfig(), preset);
        TraceLog(LOG_INFO, "MARTIAL SHOCK CONE capture: %s", VFX_MartialShockConePreset_Name(preset));
    }

    if (VFXTest_IsNewFxNamed("[TRAIL/FLOW] VOLUME TRAIL"))
    {
        VFX_VolumeTrailPreset selected = VFX_VOLUME_TRAIL_SMOKE_PLUME;
        const char *value = getenv("WUXING_VOLUME_TRAIL_PRESET");
        if (value && *value)
        {
            char *end = NULL;
            long index = strtol(value, &end, 10);
            if (end != value && !*end && index >= 0 && index < VFX_VOLUME_TRAIL_PRESET_COUNT)
                selected = (VFX_VolumeTrailPreset)index;
            else
                for (int i = 0; i < VFX_VOLUME_TRAIL_PRESET_COUNT; i++)
                    if (VFXTest_StrCaseEq(value, VFX_VolumeTrailPreset_Name((VFX_VolumeTrailPreset)i)))
                    {
                        selected = (VFX_VolumeTrailPreset)i;
                        break;
                    }
        }
        VFXTest_SetVolumeTrailPreset(selected);
        TraceLog(LOG_INFO, "VOLUME TRAIL capture: %s", VFX_VolumeTrailPreset_Name(selected));
    }

    if (VFXTest_IsNewFxNamed("GRANULAR FLOW")) {
        VFX_GranularConfig *cfg = VFX_Granular_GetLiveConfig();
        int preset = VFXTest_GuidedCaptureInt("WUXING_GRANULAR_PRESET", cfg->preset,
                                               0, VFX_GRANULAR_PRESET_COUNT - 1);
        VFX_Granular_ApplyPreset(cfg, (VFX_GranularPreset)preset);
        TraceLog(LOG_INFO, "GRANULAR FLOW capture: %s", VFX_GranularPreset_Name(cfg->preset));
    }

    const char *gasShockwavePreset = getenv("WUXING_GAS_SHOCKWAVE_PRESET");
    if (VFXTest_IsNewFxNamed("GAS SHOCKWAVE") && gasShockwavePreset && *gasShockwavePreset) {
        char *end = NULL;
        long selected = strtol(gasShockwavePreset, &end, 10);
        if (end != gasShockwavePreset && !*end && selected >= 0 && selected < VFX_GAS_SHOCKWAVE_PRESET_COUNT)
            VFX_GasShockwave_ApplyPreset(VFX_GasShockwave_GetLiveConfig(), (VFX_GasShockwavePreset)selected);
    }

    const char *ribbonPreset = getenv("WUXING_MOTION_RIBBON_PRESET");
    if (ribbonPreset && *ribbonPreset) {
        static const TrailPresetId presets[] = {
            TRAIL_PRESET_BLADE,
            MOTION_RIBBON_SWORD_COMET,
            MOTION_RIBBON_SILK,
            MOTION_RIBBON_WOOD_SPIRAL,
            MOTION_RIBBON_LIGHTNING,
            MOTION_RIBBON_FIRE_JET,
            MOTION_RIBBON_DRAGON,
            MOTION_RIBBON_INK,
            MOTION_RIBBON_TALISMAN,
            MOTION_RIBBON_ICE_SHARD,
            MOTION_RIBBON_WIND_BLADE,
            MOTION_RIBBON_CROSS_BEAM,
            MOTION_RIBBON_SMOKE_WISP,
            MOTION_RIBBON_DEMONIC,
            MOTION_RIBBON_TAIJI,
            MOTION_RIBBON_GALAXY
        };
        char *end = NULL;
        long selected = strtol(ribbonPreset, &end, 10);
        int presetCount = (int)(sizeof(presets) / sizeof(presets[0]));
        if (end != ribbonPreset && !*end && selected >= 0 && selected < presetCount) {
            s_motionRibbonFixturePreset = presets[selected];
            s_liveMotionRibbonConfig.preset = (int)s_motionRibbonFixturePreset;
            s_liveMotionRibbonConfig.material = (int)MotionRibbonFixtureMaterial(s_motionRibbonFixturePreset);
            s_liveMotionRibbonConfig.width = MotionRibbonFixtureWidth(s_motionRibbonFixturePreset);
            s_liveMotionRibbonConfig.lifetime = MotionRibbonFixtureLifetime(s_motionRibbonFixturePreset);
        }
    }

    if (VFXTest_IsNewFxNamed("WOOD VINE")) {
        VFXTest_InitLiveConfigs();
        const char *value = getenv("WUXING_WOOD_VINE_VARIANT");
        if (value && *value) {
            for (int i = 0; i < WOOD_VINE_VARIANT_COUNT; ++i) {
                VFX_WoodVineVariant variant = (VFX_WoodVineVariant)i;
                if (VFXTest_StrCaseEq(value, VFX_WoodVineVariant_Name(variant)) ||
                    (variant == WOOD_VINE_VARIANT_BAMBOO && VFXTest_StrCaseEq(value, "bamboo"))) {
                    s_liveWoodVineConfig.variant = variant;
                    break;
                }
            }
        }
        TraceLog(LOG_INFO, "WOOD VINE capture: %s", VFX_WoodVineVariant_Name(s_liveWoodVineConfig.variant));
    }

    const char *envR = getenv("WUXING_WOOD_REACTION");
    if (envR && *envR) {
        VFXTest_InitLiveConfigs();
        s_liveWoodVineConfig.reaction = (VFX_WoodReactionState)(atoi(envR) % WOOD_REACTION_COUNT);
    }

    const char *envEarthP = getenv("WUXING_GUIDED_EARTH_PRESET");
    if (envEarthP && *envEarthP) {
        int ep = (atoi(envEarthP) % VFX_EARTH_PRESET_COUNT + VFX_EARTH_PRESET_COUNT) % VFX_EARTH_PRESET_COUNT;
        VFX_GuidedEarth_ApplyPreset(VFX_GuidedEarth_GetLiveConfig(), (VFX_GuidedEarthPreset)ep);
    }

    const char *envEarthSpawn = getenv("WUXING_GUIDED_EARTH_SPAWN");
    if (envEarthSpawn && *envEarthSpawn) {
        int sm = (atoi(envEarthSpawn) % VFX_EARTH_SPAWN_COUNT + VFX_EARTH_SPAWN_COUNT) % VFX_EARTH_SPAWN_COUNT;
        VFX_GuidedEarth_GetLiveConfig()->spawnMode = (VFX_EarthSpawnMode)sm;
    }

    const char *envSeismicP = getenv("WUXING_SEISMIC_WAVE_PRESET");
    if (envSeismicP && *envSeismicP) {
        int sp = (atoi(envSeismicP) % VFX_SEISMIC_PRESET_COUNT + VFX_SEISMIC_PRESET_COUNT) % VFX_SEISMIC_PRESET_COUNT;
        VFX_SeismicWave_ApplyPreset(VFX_SeismicWave_GetLiveConfig(), (VFX_SeismicWavePreset)sp);
    }

    const char *envSpikeP = getenv("WUXING_STONE_PILLAR_PRESET");
    if (envSpikeP && *envSpikeP) {
        int ep = (atoi(envSpikeP) % VFX_EARTH_SPIKE_PRESET_COUNT + VFX_EARTH_SPIKE_PRESET_COUNT) % VFX_EARTH_SPIKE_PRESET_COUNT;
        VFX_EarthSpike_ApplyPreset(VFX_EarthSpike_GetLiveConfig(), (VFX_EarthSpikePreset)ep);
    }

    VFXTest_ApplyShockwaveCaptureOptions();

    const char *envRuneV = getenv("WUXING_RUNE_CIRCLE_VARIANT");
    if (envRuneV && *envRuneV) {
        int rv = (atoi(envRuneV) % VFX_RUNE_VARIANT_COUNT + VFX_RUNE_VARIANT_COUNT) % VFX_RUNE_VARIANT_COUNT;
        s_runeCircleFixtureVariant = (VFX_RuneCircleVariant)rv;
        VFX_RuneCircle_GetLiveConfig()->variant = s_runeCircleFixtureVariant;
    }

    const char *envOptV = getenv("WUXING_OPTICAL_FLARE_VARIANT");
    if (envOptV && *envOptV) {
        int ov = (atoi(envOptV) % VFX_OPTICAL_FLARE_VARIANT_COUNT + VFX_OPTICAL_FLARE_VARIANT_COUNT) % VFX_OPTICAL_FLARE_VARIANT_COUNT;
        VFX_OpticalFlare_GetLiveConfig()->variant = (VFX_OpticalFlareVariant)ov;
    }
    const char *envOptAge = getenv("WUXING_OPTICAL_FLARE_AGE");
    if (envOptAge && *envOptAge) {
        char *end = NULL;
        float age = strtof(envOptAge, &end);
        if (end != envOptAge && !*end && isfinite(age))
            VFX_OpticalFlare_GetLiveConfig()->ageSeconds = age;
    }
    const char *envGp = getenv("WUXING_GROUND_PULSE_PRESET");
    if (envGp && *envGp) {
        int gp = (atoi(envGp) % VFX_GROUND_PULSE_PRESET_COUNT + VFX_GROUND_PULSE_PRESET_COUNT) % VFX_GROUND_PULSE_PRESET_COUNT;
        VFX_GroundPulse_ApplyPreset(VFX_GroundPulse_GetLiveConfig(), (VFX_GroundPulsePreset)gp);
    }
    const char *envSf = getenv("WUXING_SWORD_FAN_PRESET");
    if (envSf && *envSf) {
        int sf = (atoi(envSf) % VFX_SWORD_FAN_PRESET_COUNT + VFX_SWORD_FAN_PRESET_COUNT) % VFX_SWORD_FAN_PRESET_COUNT;
        VFX_SwordFan_ApplyPreset(VFX_SwordFan_GetLiveConfig(), (VFX_SwordFanPreset)sf);
    }
    const char *envQso = getenv("WUXING_QI_SWORD_ORBIT_PRESET");
    if (envQso && *envQso) {
        int qso = (atoi(envQso) % VFX_QI_SWORD_ORBIT_PRESET_COUNT + VFX_QI_SWORD_ORBIT_PRESET_COUNT) % VFX_QI_SWORD_ORBIT_PRESET_COUNT;
        VFX_QiSwordOrbit_ApplyPreset(VFX_QiSwordOrbit_GetLiveConfig(), (VFX_QiSwordOrbitPreset)qso);
    }
    const char *envTrMode = getenv("WUXING_TEN_RINGS_MODE");
    if (envTrMode && *envTrMode) {
        int tm = (atoi(envTrMode) % VFX_TEN_RINGS_MODE_COUNT + VFX_TEN_RINGS_MODE_COUNT) % VFX_TEN_RINGS_MODE_COUNT;
        VFX_TenRings_GetLiveConfig()->mode = (VFX_TenRingsMode)tm;
    }
    const char *envTrPreset = getenv("WUXING_TEN_RINGS_PRESET");
    if (envTrPreset && *envTrPreset) {
        int tp = (atoi(envTrPreset) % VFX_TEN_RINGS_PRESET_COUNT + VFX_TEN_RINGS_PRESET_COUNT) % VFX_TEN_RINGS_PRESET_COUNT;
        VFX_TenRings_GetLiveConfig()->preset = (VFX_TenRingsPreset)tp;
    }
    const char *envFeStyle = getenv("WUXING_FROST_ECHO_STYLE");
    if (envFeStyle && *envFeStyle) {
        VFX_FrostEchoConfig *fcfg = VFX_FrostEcho_GetLiveConfig();
        if (atoi(envFeStyle) == 1) {
            fcfg->style = VFX_FROST_ECHO_STYLE_SPECTRAL_SWORD;
            fcfg->skipGroundInk = true;
            fcfg->shatterOnEnd = false;
            fcfg->showSpectralBlade = true;
            fcfg->bladePitchDeg = 10.0f;
            fcfg->bladeLength = 1.95f;
            fcfg->bodyColor = (Color){ 18, 92, 210, 240 };
            fcfg->rimColor = (Color){ 210, 248, 255, 255 };
        }
    }
    const char *envInkV = getenv("WUXING_INK_SPREAD_VARIANT");
    if (envInkV && *envInkV) {
        int iv = (atoi(envInkV) % VFX_INK_VARIANT_COUNT + VFX_INK_VARIANT_COUNT) % VFX_INK_VARIANT_COUNT;
        VFX_InkSpread_GetLiveConfig()->variant = (VFX_InkSpreadVariant)iv;
    }
    const char *envQiV = getenv("WUXING_QI_STRANDS_VARIANT");
    if (envQiV && *envQiV) {
        int qv = (atoi(envQiV) % VFX_QI_STRANDS_VARIANT_COUNT + VFX_QI_STRANDS_VARIANT_COUNT) % VFX_QI_STRANDS_VARIANT_COUNT;
        VFX_QiStrands_GetLiveConfig()->variant = (VFX_QiStrandsVariant)qv;
    }
    const char *envSbV = getenv("WUXING_STRIKE_BEAM_VARIANT");
    if (envSbV && *envSbV) {
        int bv = (atoi(envSbV) % VFX_STRIKE_BEAM_VARIANT_COUNT + VFX_STRIKE_BEAM_VARIANT_COUNT) % VFX_STRIKE_BEAM_VARIANT_COUNT;
        VFX_StrikeBeam_GetLiveConfig()->variant = (VFX_StrikeBeamVariant)bv;
    }
    const char *envTmV = getenv("WUXING_TAIJI_MOTES_VARIANT");
    if (envTmV && *envTmV) {
        int tv = (atoi(envTmV) % VFX_TAIJI_MOTES_VARIANT_COUNT + VFX_TAIJI_MOTES_VARIANT_COUNT) % VFX_TAIJI_MOTES_VARIANT_COUNT;
        VFX_TaijiMotes_GetLiveConfig()->variant = (VFX_TaijiMotesVariant)tv;
    }
    const char *envRbV = getenv("WUXING_RIBBON_BURST_VARIANT");
    if (envRbV && *envRbV) {
        int rv = (atoi(envRbV) % VFX_RIBBON_BURST_VARIANT_COUNT + VFX_RIBBON_BURST_VARIANT_COUNT) % VFX_RIBBON_BURST_VARIANT_COUNT;
        VFX_RibbonBurst_GetLiveConfig()->variant = (VFX_RibbonBurstVariant)rv;
    }
    const char *envRbP = getenv("WUXING_RIBBON_BURST_PRESET");
    if (envRbP && *envRbP) {
        int rp = (atoi(envRbP) % TRAIL_PRESET_COUNT + TRAIL_PRESET_COUNT) % TRAIL_PRESET_COUNT;
        VFX_RibbonBurst_GetLiveConfig()->trailPreset = (TrailPresetId)rp;
    }

    const char *envShieldP = getenv("WUXING_SHIELD_PRESET");
    if (envShieldP && *envShieldP) {
        int shp = (atoi(envShieldP) % VFX_SHIELD_PRESET_COUNT + VFX_SHIELD_PRESET_COUNT) % VFX_SHIELD_PRESET_COUNT;
        *VFXTest_GetShieldDesc() = VFX_Shield_DefaultDesc((VFX_ShieldPreset)shp);
    }
    const char *envShieldG = getenv("WUXING_SHIELD_GROUND");
    if (envShieldG && *envShieldG) {
        int gm = (atoi(envShieldG) % VFX_SHIELD_GROUND_COUNT + VFX_SHIELD_GROUND_COUNT) % VFX_SHIELD_GROUND_COUNT;
        VFX_ShieldDesc *sd = VFXTest_GetShieldDesc();
        sd->groundMode = (VFX_ShieldGroundMode)gm;
        sd->elevation  = (gm == VFX_SHIELD_GROUND_SUNKEN) ?  0.50f
                       : (gm == VFX_SHIELD_GROUND_DOME30) ? -0.40f
                       : (gm == VFX_SHIELD_GROUND_FULL)   ?  1.02f : 0.00f;
    }

    const char *envCrackP = getenv("WUXING_EARTH_CRACK_PRESET");
    if (envCrackP && *envCrackP) {
        int cp = (atoi(envCrackP) % VFX_EARTH_CRACK_PRESET_COUNT + VFX_EARTH_CRACK_PRESET_COUNT) % VFX_EARTH_CRACK_PRESET_COUNT;
        VFX_EarthCrack_ApplyPreset(VFX_EarthCrack_GetLiveConfig(), (VFX_EarthCrackPreset)cp);
    }
    if (VFXTest_IsNewFxNamed("SURFACE BURN")) {
        VFX_SurfaceBurnConfig *burn = VFX_SurfaceBurn_GetLiveConfig();
        burn->mode = (VFX_SurfaceBurnMode)VFXTest_GuidedCaptureInt(
            "WUXING_SURFACE_BURN_MODE", burn->mode, 0, VFX_SURFACE_BURN_MODE_COUNT - 1);
        burn->climbHeight = VFXTest_GuidedCaptureFloat(
            "WUXING_SURFACE_BURN_CLIMB", burn->climbHeight, 0.0f, 12.0f);
        TraceLog(LOG_INFO, "SURFACE BURN capture: %s, climb %.2f m", VFX_SurfaceBurnMode_Name(burn->mode), burn->climbHeight);
    }
    if (VFXTest_IsNewFxNamed("COLD AIRFLOW")) {
        VFX_ColdAirflowConfig *ca = VFX_ColdAirflow_GetLiveConfig();
        int preset = VFXTest_GuidedCaptureInt("WUXING_COLD_AIRFLOW_PRESET", ca->preset, 0, VFX_COLD_AIRFLOW_PRESET_COUNT - 1);
        if (preset != (int)ca->preset) VFX_ColdAirflow_ApplyPreset(ca, (VFX_ColdAirflowPreset)preset);
        TraceLog(LOG_INFO, "COLD AIRFLOW capture: %s", VFX_ColdAirflowPreset_Name(ca->preset));
    }
    const char *envSfPreset = getenv("WUXING_SURFACE_FREEZE_PRESET");
    if (envSfPreset && *envSfPreset) {
        int sp = (atoi(envSfPreset) % VFX_SURFACE_FREEZE_PRESET_COUNT + VFX_SURFACE_FREEZE_PRESET_COUNT) % VFX_SURFACE_FREEZE_PRESET_COUNT;
        VFX_SurfaceFreeze_ApplyPreset(VFX_SurfaceFreeze_GetLiveConfig(), (VFX_SurfaceFreezePreset)sp);
        TraceLog(LOG_WARNING, "SURFACE FREEZE: WUXING_SURFACE_FREEZE_PRESET forced preset -> %s", VFX_SurfaceFreezePreset_Name((VFX_SurfaceFreezePreset)sp));
    }
    const char *envSfMode = getenv("WUXING_SURFACE_FREEZE_MODE");
    if (envSfMode && *envSfMode) {
        int sm = (atoi(envSfMode) % VFX_SURFACE_FREEZE_MODE_COUNT + VFX_SURFACE_FREEZE_MODE_COUNT) % VFX_SURFACE_FREEZE_MODE_COUNT;
        VFX_SurfaceFreeze_GetLiveConfig()->mode = (VFX_SurfaceFreezeMode)sm;
        TraceLog(LOG_WARNING, "SURFACE FREEZE: WUXING_SURFACE_FREEZE_MODE forced mode -> %s", VFX_SurfaceFreezeMode_Name((VFX_SurfaceFreezeMode)sm));
    }
    const char *envSfStyle = getenv("WUXING_SURFACE_FREEZE_STYLE");
    if (envSfStyle && *envSfStyle) {
        int ss = (atoi(envSfStyle) % VFX_SURFACE_FREEZE_STYLE_COUNT + VFX_SURFACE_FREEZE_STYLE_COUNT) % VFX_SURFACE_FREEZE_STYLE_COUNT;
        VFX_SurfaceFreeze_ApplyStyle(VFX_SurfaceFreeze_GetLiveConfig(), (VFX_SurfaceFreezeStyle)ss);
        TraceLog(LOG_WARNING, "SURFACE FREEZE: WUXING_SURFACE_FREEZE_STYLE forced style -> %s", VFX_SurfaceFreezeStyle_Name((VFX_SurfaceFreezeStyle)ss));
    }
    const char *envVolChargePal = getenv("WUXING_VOL_CHARGE_PALETTE");
    if (envVolChargePal && *envVolChargePal) {
        int vp = (atoi(envVolChargePal) % VFX_VOL_ENERGY_PALETTE_COUNT + VFX_VOL_ENERGY_PALETTE_COUNT) % VFX_VOL_ENERGY_PALETTE_COUNT;
        VFX_VolumetricQiCharge_GetLiveConfig()->palette = (VFX_VolumetricEnergyPalette)vp;
        TraceLog(LOG_WARNING, "VOLUMETRIC QI CHARGE: WUXING_VOL_CHARGE_PALETTE forced palette -> %s", VFX_VolumetricEnergyPalette_Name((VFX_VolumetricEnergyPalette)vp));
    }
    const char *envVolBurstPal = getenv("WUXING_VOL_BURST_PALETTE");
    if (envVolBurstPal && *envVolBurstPal) {
        int vp = (atoi(envVolBurstPal) % VFX_VOL_ENERGY_PALETTE_COUNT + VFX_VOL_ENERGY_PALETTE_COUNT) % VFX_VOL_ENERGY_PALETTE_COUNT;
        VFX_VolumetricEnergyBurst_GetLiveConfig()->palette = (VFX_VolumetricEnergyPalette)vp;
        TraceLog(LOG_WARNING, "VOLUMETRIC ENERGY BURST: WUXING_VOL_BURST_PALETTE forced palette -> %s", VFX_VolumetricEnergyPalette_Name((VFX_VolumetricEnergyPalette)vp));
    }
    const char *envRswShape = getenv("WUXING_RAYMARCH_SHOCK_SHAPE");
    if (envRswShape && *envRswShape) {
        int rs = (atoi(envRswShape) % VFX_RAYMARCH_SHOCK_SHAPE_COUNT + VFX_RAYMARCH_SHOCK_SHAPE_COUNT) % VFX_RAYMARCH_SHOCK_SHAPE_COUNT;
        VFX_RaymarchShockwave_GetLiveConfig()->shape = (VFX_RaymarchShockwaveShape)rs;
        TraceLog(LOG_WARNING, "RAYMARCH SHOCKWAVE: WUXING_RAYMARCH_SHOCK_SHAPE forced shape -> %s", VFX_RaymarchShockwaveShape_Name((VFX_RaymarchShockwaveShape)rs));
    }
    const char *envRswPal = getenv("WUXING_RAYMARCH_SHOCK_PALETTE");
    if (envRswPal && *envRswPal) {
        int rp = (atoi(envRswPal) % VFX_VOL_ENERGY_PALETTE_COUNT + VFX_VOL_ENERGY_PALETTE_COUNT) % VFX_VOL_ENERGY_PALETTE_COUNT;
        VFX_RaymarchShockwave_GetLiveConfig()->palette = (VFX_VolumetricEnergyPalette)rp;
        TraceLog(LOG_WARNING, "RAYMARCH SHOCKWAVE: WUXING_RAYMARCH_SHOCK_PALETTE forced palette -> %s", VFX_VolumetricEnergyPalette_Name((VFX_VolumetricEnergyPalette)rp));
    }
    const char *envQtStyle = getenv("WUXING_QI_TRANSFER_STYLE");
    if (envQtStyle && *envQtStyle) {
        int qs = (atoi(envQtStyle) % VFX_QI_TRANSFER_STYLE_COUNT + VFX_QI_TRANSFER_STYLE_COUNT) % VFX_QI_TRANSFER_STYLE_COUNT;
        VFX_VolumetricQiTransfer_GetLiveConfig()->style = (VFX_VolumetricQiTransferStyle)qs;
        TraceLog(LOG_WARNING, "VOLUMETRIC QI TRANSFER: WUXING_QI_TRANSFER_STYLE forced style -> %s", VFX_VolumetricQiTransferStyle_Name((VFX_VolumetricQiTransferStyle)qs));
    }
    const char *envQtPal = getenv("WUXING_QI_TRANSFER_PALETTE");
    if (envQtPal && *envQtPal) {
        int qp = (atoi(envQtPal) % VFX_QI_TRANSFER_PALETTE_COUNT + VFX_QI_TRANSFER_PALETTE_COUNT) % VFX_QI_TRANSFER_PALETTE_COUNT;
        VFX_VolumetricQiTransfer_GetLiveConfig()->palette = (VFX_VolumetricQiTransferPalette)qp;
        TraceLog(LOG_WARNING, "VOLUMETRIC QI TRANSFER: WUXING_QI_TRANSFER_PALETTE forced palette -> %s", VFX_VolumetricQiTransferPalette_Name((VFX_VolumetricQiTransferPalette)qp));
    }
    const char *envAnMode = getenv("WUXING_ARCANE_NODE_MODE");
    if (envAnMode && *envAnMode) {
        int am = (atoi(envAnMode) % VFX_ARCANE_NODE_MODE_COUNT + VFX_ARCANE_NODE_MODE_COUNT) % VFX_ARCANE_NODE_MODE_COUNT;
        VFX_ArcaneNode_GetLiveConfig()->mode = (VFX_ArcaneNodeMode)am;
        TraceLog(LOG_WARNING, "VOLUMETRIC ARCANE NODE: WUXING_ARCANE_NODE_MODE forced mode -> %s", VFX_ArcaneNodeMode_Name((VFX_ArcaneNodeMode)am));
    }
    const char *envAnOrient = getenv("WUXING_ARCANE_NODE_ORIENT");
    if (envAnOrient && *envAnOrient) {
        int ao = (atoi(envAnOrient) % VFX_ARCANE_NODE_ORIENT_COUNT + VFX_ARCANE_NODE_ORIENT_COUNT) % VFX_ARCANE_NODE_ORIENT_COUNT;
        VFX_ArcaneNode_GetLiveConfig()->orientation = (VFX_ArcaneNodeOrientation)ao;
        TraceLog(LOG_WARNING, "VOLUMETRIC ARCANE NODE: WUXING_ARCANE_NODE_ORIENT forced orientation -> %s", VFX_ArcaneNodeOrientation_Name((VFX_ArcaneNodeOrientation)ao));
    }
    const char *envAnPal = getenv("WUXING_ARCANE_NODE_PALETTE");
    if (envAnPal && *envAnPal) {
        int ap = (atoi(envAnPal) % VFX_QI_TRANSFER_PALETTE_COUNT + VFX_QI_TRANSFER_PALETTE_COUNT) % VFX_QI_TRANSFER_PALETTE_COUNT;
        VFX_ArcaneNode_GetLiveConfig()->palette = (VFX_VolumetricQiTransferPalette)ap;
        TraceLog(LOG_WARNING, "VOLUMETRIC ARCANE NODE: WUXING_ARCANE_NODE_PALETTE forced palette -> %s", VFX_VolumetricQiTransferPalette_Name((VFX_VolumetricQiTransferPalette)ap));
    }
    const char *envAnEnd = getenv("WUXING_ARCANE_NODE_END");
    if (envAnEnd && *envAnEnd) {
        int ae = (atoi(envAnEnd) % 3 + 3) % 3;
        VFX_ArcaneNode_GetLiveConfig()->paletteEnd = ae;
        TraceLog(LOG_WARNING, "VOLUMETRIC ARCANE NODE: WUXING_ARCANE_NODE_END forced paletteEnd -> %d", ae);
    }
    VFXTest_RefreshInspectorParams(true);

    // Fire oneshots immediately for warmup rendering.
    // @gen:newfx_render_trigger begin
    s_guidedCaptureActive = true;
    (void)VFXTest_FireNewFx(newfxIndex, spawnPos);
    s_guidedCaptureActive = false;
    VFXTest_BeginGuidedCaptureRepeats();
// @gen:newfx_render_trigger end
}

void VFXTest_SetNeutralSmokeRenderTarget(Vector3 spawnPos)
{
    // -1 selects no generated fixture. The ordinary tester still updates and
    // draws the particle systems, but cannot retrigger an elemental preset.
    VFXTest_SetRenderTarget(-1, spawnPos);
    VFX_ComposeSmokeVolume(spawnPos, 1.5f, 1.0f, VFX_SMOKE_STYLE_PUFF_DARK);
}

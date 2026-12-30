#include "visual_composer.h"
#include "core/presets/vfx_presets.h"
#include "core/particles/particle_system.h"
#include "core/decals/decal_system.h"
#include "core/liquid/liquid_impact.h"
#include "core/particles/particle_manager.h"
#include "core/liquid/liquid_surface.h"
#include "core/liquid/liquid_metaball3d.h"
#include "core/liquid/liquid_mesh.h"
#include "core/liquid/liquid_droplets.h"
#include "core/motion/analytic_flow.h"
#include "environment/env_shadow.h"
#include "core/vfx_light.h"
#include "core/trails/trail_system.h"
#include "core/camera_fx.h"
#include "core/camera_context.h"
#include "environment/environment_system.h"
#include "core/ribbon_strip.h"
#include "core/lightning/lightning_stroke.h"
#include "core/path_spline.h"
#include "core/scene_targets.h"
#include "core/screen_distort.h"
#include "core/vfx_render.h"
#include "core/time_fx.h"
#include "core/geometry/procedural_mesh_utils.h"
#include "core/geometry/mesh_cache.h"
#include "core/material/material_system.h"
#include "core/resource_manager.h"
#include "core/vfx_surface_registry.h"
#include "core/skill_manager.h"
#include "core/map_manager.h"   // H2 ground wave: VFX_GroundHeightFromMap
#include "core/gfx_quality.h"
#include "core/wind/wind_system.h"
#include "core/emitter_system.h"
#include "core/composition/vfx_sequence.h"
#include "core/color_gradient.h"
#include "core/utils_math.h"
#include "core/mesh_adjacency.h"
#include "core/vfx_model/vfx_model.h"
#include "rlgl.h"
#include "raymath.h"
#include <stdlib.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>

#ifndef PI
#define PI 3.1415926535f
#endif

// The surviving compositions. F0 (28/07/2026) deleted the rest; see
// visual_composer.h for what remains and why.
#include "common/common.inl"
#include "common/vc_slash.inl"
#include "common/vc_talisman.inl"
#include "common/vc_dragon_qi.inl"
#include "common/vc_martial_env_burst.inl"
#include "common/vc_combat_readability.inl"
#include "common/vc_martial_shockcone.inl"
#include "common/vc_ground_pulse.inl"
#include "common/vc_sword_fan.inl"
#include "common/vc_qi_sword_orbit.inl"
#include "common/vc_volumetric_raymarch_shared.inl"
#include "common/vc_volumetric_qi_charge.inl"
#include "common/vc_volumetric_energy_burst.inl"
#include "common/vc_raymarch_shockwave.inl"
#include "common/vc_volumetric_qi_transfer.inl"
#include "common/vc_arcane_node.inl"
#include "fire/flame_volume.inl"   // F3 — owns its fallback smoke sprites
#include "common/vc_guided_particle_presets.inl" // GuidedMotion particle styles (reuses FVol noise/LUT)
#include "fire/vc_fireball_burst.inl" // one-shot primary; shares FVol's owned packed-sheet assets

// ── Restored after F0 (owner, 28/07/2026) ───────────────────────────────────
// Brought back to rebuild the two water skills. These are pre-Đợt-E effects and
// are NOT part of the survivor set: they are here to be rewritten against, not
// kept. A `.inl` that exists but is not included compiles into nothing and fails
// at LINK time with an undefined symbol — which is exactly how this batch
// arrived, so restoring a file means restoring its include too.
#include "water/water.inl"         // -> ice_crystal.inl, water_stream.inl
#include "earth/earth.inl"         // -> stone_pillar.inl, fissure_streak.inl
#include "earth/vc_stone_armor.inl"
#include "earth/vc_stone_formation_zone.inl"
#include "metal/metal.inl"
#include "fire/vc_surface_burn.inl"
#include "fire/vc_meteor_dive_cone.inl"
#include "fire/vc_fire_ring_blade.inl"
#include "fire/vc_solar_orbit_flares.inl"
#include "wood/wood.inl"
#include "taiji/vc_black_hole.inl"

// The only POOLED component left. Unlike a fire-and-forget composition it owns
// state and is driven by the two entry points below; both live in this one file,
// adjacent and in matching order, so a deletion cannot be half-done.
// @gen:archetype_includes begin
#include "common/vc_mesh_particle_emitter.inl"
#include "common/vc_trail.inl"
#include "common/vc_volume_trail.inl"
#include "common/vc_debris_shards.inl"
#include "common/vc_granular.inl"
#include "common/vc_shield_shell.inl"
#include "common/vc_gas_plume.inl"
#include "common/vc_gas_vortex.inl"
#include "common/vc_gas_shockwave.inl"
#include "common/vc_palm_qi_impact.inl"
#include "common/vc_flame_jet.inl"
#include "common/vc_gas_material_lab.inl"
// @gen:archetype_includes end

/* Five-body liquid stress lab.
 *
 * liquid_bench.inl exists for exactly this — water, poison, mud, lava and metal
 * sharing one frame — and was left unreachable, so the only liquid fixture the
 * harness could measure was WATER ORB: one body, respawning periodically, with
 * most frames containing nothing. "Can five liquids coexist at frame rate" was
 * therefore never actually measurable. Env-gated so normal play is unchanged. */
static bool LiquidBench_EnvEnabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *env = getenv("WUXING_LIQUID_BENCH");
        enabled = (env && atoi(env) != 0) ? 1 : 0;
    }
    return enabled != 0;
}

void VFX_Compose_PrewarmCombat(void)
{
    // Keep the known first-hit resources ready before the first combat update.
    (void)VFX_SurfaceRegistry_Get(VFX_SURFACE_SMOKE_PUFF_LIGHT_NIAGARA);
    Shockwave_InitShader();
    VFXSlash_EnsureShader();
    GuidingWind_InitResources();
    EarthFracture_Shader();
    EarthCrack_EnsureGpuResources();
    // A normal recast overlaps the previous field's hold/fade.
    if (s_ecFieldSh.shader.id && s_earthCrackNoiseTex.id) {
        EarthCrack_EnsureFieldTex(0);
        EarthCrack_EnsureFieldTex(1);
    }
    SurfaceBurn_EnsureResources();
    SurfaceFreeze_EnsureGpuResources();
    ColdAirflow_EnsureResources();
    if (s_sfrzSh.shader.id && s_sfrzIceTex.id) {
        SurfaceFreeze_EnsureFieldTex(0);
        SurfaceFreeze_EnsureFieldTex(1);
    }
}

Shader VFX_Compose_GetSurfaceFreezeShader(void) { return s_sfrzSh.shader; }
Shader VFX_Compose_GetEarthCrackFieldShader(void) { return s_ecFieldSh.shader; }
Shader VFX_Compose_GetEarthCrackParticleShader(void) { return s_ecPartSh.shader; }
Shader VFX_Compose_GetEarthFractureShader(void) { return s_earthFractureShader; }
Shader VFX_Compose_GetShockwaveShader(void) { return s_shockwaveDisc.shader; }
Shader VFX_Compose_GetShockRingShader(void) { return VFX_Compose_GetShockwaveShader(); }
Shader VFX_Compose_GetSlashShader(void) { return s_slashShader; }
Shader VFX_Compose_GetGuidingWindShader(void) { return s_gwindShader; }

static const VFX_ShockwaveVariant k_legacyShockwaveStyles[VFX_SHOCK_RING_VARIANT_COUNT] = {
    VFX_SHOCKWAVE_GOLD, VFX_SHOCKWAVE_SWORD_QI, VFX_SHOCKWAVE_FROST,
    VFX_SHOCKWAVE_EIGHT_WINDS, VFX_SHOCKWAVE_BLOOD
};

static VFX_ShockwaveDesc Shockwave_FromLegacy(const VFX_ShockRingDesc *desc)
{
    if (!desc) return VFX_Shockwave_DefaultDesc(VFX_SHOCKWAVE_GOLD);
    unsigned int variant = (unsigned int)desc->variant;
    return (VFX_ShockwaveDesc){
        .shape = (variant == VFX_SHOCK_RING_PARRY)
            ? VFX_SHOCKWAVE_SHAPE_DISC : VFX_SHOCKWAVE_SHAPE_VOLUMETRIC,
        .variant = variant < VFX_SHOCK_RING_VARIANT_COUNT
            ? k_legacyShockwaveStyles[variant] : VFX_SHOCKWAVE_GOLD,
        .intensity = desc->intensity, .thickness = desc->thickness,
        .arcSpan = desc->arcSpan, .arcForward = desc->arcForward,
        .bloomBoost = 1.0f,
        .inward = desc->inward, .seed = desc->seed,
    };
}

static const char *k_shockVariantNames[VFX_SHOCK_RING_VARIANT_COUNT] = {
    "IMPACT", "PARRY", "SONIC", "PULSE", "CONCUSSIVE"
};

void VFX_ComposeShockRingEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                            float radius, float t01, const VFX_ShockRingDesc *desc)
{
    VFX_ShockwaveDesc d = Shockwave_FromLegacy(desc);
    VFX_ComposeShockwaveEx(center, normal, mat, radius, t01, &d);
}

void VFX_ComposeShockRing(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float t01)
{
    VFX_ComposeShockwave(center, normal, mat, radius, t01);
}

int VFX_SpawnShockRingEx(Vector3 center, Vector3 normal, VC_MaterialId mat,
                          float radius, float duration, const VFX_ShockRingDesc *desc)
{
    VFX_ShockwaveDesc d = Shockwave_FromLegacy(desc);
    return VFX_SpawnShockwaveEx(center, normal, mat, radius, duration, &d);
}

int VFX_SpawnShockRing(Vector3 center, Vector3 normal, VC_MaterialId mat,
                        float radius, float duration)
{
    return VFX_SpawnShockwave(center, normal, mat, radius, duration);
}

VFX_ShockRingDesc VFX_ShockRing_DefaultDesc(VFX_ShockRingVariant variant)
{
    if (variant < 0 || variant >= VFX_SHOCK_RING_VARIANT_COUNT)
        variant = VFX_SHOCK_RING_IMPACT;
    VFX_ShockRingDesc d = {0};
    d.variant = variant;
    d.intensity = 1.0f;
    d.thickness = 1.0f;
    d.arcSpan = 2.0f * PI;
    d.arcForward = (Vector3){ 0.0f, 0.0f, 1.0f };
    d.inward = false;
    d.seed = 0;
    return d;
}

const char *VFX_ShockRingVariant_Name(VFX_ShockRingVariant variant)
{
    if (variant < 0 || variant >= VFX_SHOCK_RING_VARIANT_COUNT)
        return "IMPACT";
    return k_shockVariantNames[variant];
}

int VFX_ShockRing_GetParams(VFX_ShockRingDesc *cfg, VFX_ParamDef *out, int max)
{
    if (!cfg || !out || max <= 0) return 0;
    int n = 0;

    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Preset", .group = "Shock Ring", .type = VFX_PARAM_ENUM,
        .valPtr = (void *)&cfg->variant,
        .enumNames = k_shockVariantNames,
        .enumCount = VFX_SHOCK_RING_VARIANT_COUNT,
        .minInt = 0, .maxInt = VFX_SHOCK_RING_VARIANT_COUNT - 1, .stepFloat = 1.0f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Intensity", .group = "Shock Ring", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->intensity, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Thickness", .group = "Shock Ring", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->thickness, .minFloat = 0.25f, .maxFloat = 2.5f, .stepFloat = 0.1f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Arc Span", .group = "Shock Ring", .type = VFX_PARAM_FLOAT,
        .valPtr = (void *)&cfg->arcSpan, .minFloat = 0.5f, .maxFloat = 2.0f * PI, .stepFloat = 0.25f
    };
    if (n < max) out[n++] = (VFX_ParamDef){
        .name = "Inward", .group = "Shock Ring", .type = VFX_PARAM_BOOL,
        .valPtr = (void *)&cfg->inward
    };

    return n;
}

void VFX_Compose_UpdateProducers(float dt)
{
    (void)dt;
// @gen:archetype_update begin
    VC_MeshParticleEmitter_Update(dt);
    VC_SweptTrail_Update(dt);
    VC_VolumeTrail_Update(dt);
    VC_DebrisShards_Update(dt);
    VC_ShieldShell_Update(dt);
    VC_GasPlume_Update(dt);
    VC_GasVortex_Update(dt);
    VC_GasShockwave_Update(dt);
    VC_PalmQiImpact_Update(dt);
    VC_FlameJet_Update(dt);
    VC_GasMaterialLab_Update(dt);
    VC_MartialEnvBurst_Update(dt);
    VC_FlameEmitter_Update(dt);
// @gen:archetype_update end
    LightningArc_Update(dt);
    LightningRicochet_Update(dt);
    VC_SmokeVolumeEmitter_Update(dt);
    // E3 — the choreography layer rides the same single main.c wiring. Kept
    // OUTSIDE the generated block on purpose: sync_vfx_test.py rewrites what is
    // between the markers from the archetype scan, so a hand-written call in
    // there is deleted by the next sync.
    // `dt` is already post-TimeFX_Apply, the scaled clock sequences run on;
    // VFX_Sequence_Update takes the unscaled sim clock itself for `unscaled` beats.
    VFX_Sequence_Update(dt);
    VC_RefParticles_Update(dt);   /* calibration target — vc_ref_particle.inl */
    VC_GuidedMotion_Update(dt);
    VC_GuidedEarth_Update(dt);
    VC_SeismicWave_Update(dt);
    VC_EarthSpike_Update(dt);
    VC_StoneArmor_Update(dt);
    VC_StoneFormationZone_Update(dt);
    VC_EarthCrack_Update(dt);
    VC_Granular_Update(dt);
    VC_SandFunnel_Update(dt);
    VC_GuidedLiquid_Update(dt);
    VC_WaterDragon_Update(dt);
    VC_WaterSplash_Update(dt);
    VC_WaterDroplets_Update(dt);
    LiquidDroplets_Update(dt);
    VC_Tsunami_Update(dt);
    VC_FreezePatch_Update(dt);
    VC_SurfaceFreeze_Update(dt);
    VC_ColdAirflow_Update(dt);
    VC_SurfaceBurn_Update(dt);
    VC_VolumetricQiCharge_Update(dt);
    VC_VolumetricEnergyBurst_Update(dt);
    VC_RaymarchShockwave_Update(dt);
    VC_VolumetricQiTransfer_Update(dt);
    VC_ArcaneNode_Update(dt);
    VC_Crystal_Update(dt);
    VC_IceCrystal_Update(dt);
    VC_FrostEcho_Update(dt);
    VC_IceSwordArray_Update(dt);
    VC_MetalBlades_Update(dt);
    VC_MetalSlash_Update(dt);
    VC_MetalResonanceArray_Update(dt);
    VC_MetalParryGuard_Update(dt);
    VC_MetalMagneticZone_Update(dt);
    VC_TenRings_Update(dt);
    Shockwave_Update(dt);
    VC_GroundPulse_Update(dt);
    VC_SwordFan_Update(dt);
    VC_QiSwordOrbit_Update(dt);
    VC_OpticalFlare_Update(dt);
    VC_Slash_Update(dt);
    VC_MartialShockCone_Update(dt);
    VC_MeteorDiveCone_Update(dt);
    VC_FireRingBlade_Update(dt);
    VC_SolarOrbitFlares_Update(dt);
    VC_Talisman_Update(dt);
    VC_InkSpread_Update(dt);
    VC_QiStrands_Update(dt);
    VC_StrikeBeam_Update(dt);
    VC_TaijiMotes_Update(dt);
    VC_PalmSeal_Update(dt);
    VC_VenomMiasma_Update(dt);
    VC_VenomSporeCloud_Update(dt);
    VC_VenomSkull_Update(dt);
    VC_VenomBubbles_Update(dt);
    VC_PollenBurst_Update(dt);
    /* Five-body liquid stress lab (WUXING_LIQUID_BENCH=1). The heartbeat keeps
     * the fixture alive; simulation and surface submission stay in the engine's
     * normal update/composite phases. */
    if (LiquidBench_EnvEnabled()) {
        static Vector3 benchOrigin;
        static bool benchOriginSet = false;
        if (!benchOriginSet) {
            benchOrigin = (Vector3){6.0f, MapManager_GetGroundHeightAt(6.0f, 4.4f), 4.4f};
            benchOriginSet = true;
        }
        VFX_ComposeLiquidBench(benchOrigin, 1.6f, 1.0f);
        LiquidBench_Update(dt);
    }
}

void VFX_Compose_UpdateConsumers(float dt)
{
    VFX_FoliageSystem_Update(dt, NULL);
}

void VFX_Compose_Update(float dt)
{
    VFX_Compose_UpdateProducers(dt);
    MotionFields_Update(dt);
    MotionFields_RefreshFrames();
    VFX_Compose_UpdateConsumers(dt);
}

void VFX_Compose_Draw3D(Camera3D cam)
{
    (void)cam;
// @gen:archetype_draw begin
    VC_MeshParticleEmitter_Draw3D(cam);
    VC_SweptTrail_Draw3D(cam);
    VC_VolumeTrail_Draw3D(cam);
    VC_DebrisShards_Draw3D(cam);
    VC_ShieldShell_Draw3D(cam);
    VC_GasPlume_Draw3D(cam);
    VC_GasVortex_Draw3D(cam);
    VC_GasShockwave_Draw3D(cam);
    VC_PalmQiImpact_Draw3D(cam);
    VC_FlameJet_Draw3D(cam);
    VC_GasMaterialLab_Draw3D(cam);
    VC_MartialEnvBurst_Draw3D(cam);
    VC_FlameEmitter_Draw3D(cam);
// @gen:archetype_draw end
    LightningArc_Draw3D(cam);
    VC_RefBands_Draw3D(cam);   /* calibration target — see vc_ref_bands.inl */
    VFX_FoliageSystem_Draw();
    VC_GuidedEarth_Draw3D(cam);
    VC_SeismicWave_Draw3D(cam);
    VC_EarthSpike_Draw3D(cam);
    VC_StoneArmor_Draw3D(cam);
    VC_StoneFormationZone_Draw3D(cam);
    VC_EarthCrack_Draw3D(cam);
    VC_SandFunnel_Draw3D(cam);
    VC_GuidedLiquid_Draw3D(cam);
    VC_WaterDragon_Draw3D(cam);
    VC_WaterSplash_Draw3D(cam);
    VC_WaterDroplets_Draw3D(cam);
    if (VFXModel_HasLiquidInstances()) {
        SceneTargets_RequestSceneSnapshot();
    }
    if (VFX_Tsunami_IsAnyActive()) {
        SceneTargets_RequestDepth();
        SceneTargets_RequestSceneSnapshot();
    }
    VC_FreezePatch_Draw3D(cam);
    VC_SurfaceFreeze_Draw3D(cam);
    VC_VolumetricQiCharge_Draw3D(cam);
    VC_VolumetricEnergyBurst_Draw3D(cam);
    VC_RaymarchShockwave_Draw3D(cam);
    VC_VolumetricQiTransfer_Draw3D(cam);
    VC_ArcaneNode_Draw3D(cam);
    VC_Crystal_Draw3D(cam);
    VC_IceCrystal_Draw3D(cam);
    VC_FrostEcho_Draw3D(cam);
    VC_IceSwordArray_Draw3D(cam);
    VC_MetalBlades_Draw3D(cam);
    VC_MetalSlash_Draw3D(cam);
    VC_MetalResonanceArray_Draw3D(cam);
    VC_MetalParryGuard_Draw3D(cam);
    VC_MetalMagneticZone_Draw3D(cam);
    VC_TenRings_Draw3D(cam);
    Shockwave_DrawPool();
    VC_GroundPulse_Draw3D(cam);
    VC_SwordFan_Draw3D(cam);
    VC_QiSwordOrbit_Draw3D(cam);
    VC_OpticalFlare_Draw3D(cam);
    VC_Slash_Draw3D(cam);
    VC_MartialShockCone_Draw3D(cam);
    VC_MeteorDiveCone_Draw3D(cam);
    VC_FireRingBlade_Draw3D(cam);
    VC_SolarOrbitFlares_Draw3D(cam);
    VC_Talisman_Draw3D(cam);
    VC_InkSpread_Draw3D(cam);
    VC_QiStrands_Draw3D(cam);
    VC_StrikeBeam_Draw3D(cam);
    VC_TaijiMotes_Draw3D(cam);
    VC_PalmSeal_Draw3D(cam);
    VC_VenomMiasma_Draw3D(cam);
    VC_VenomSporeCloud_Draw3D(cam);
    VC_VenomSkull_Draw3D(cam);
    VC_VenomBubbles_Draw3D(cam);
    VC_PollenBurst_Draw3D(cam);
}

void VFX_Compose_PrepareRefraction(Camera3D cam)
{
    VC_VolumetricEnergyBurst_Prepare(cam);
    VC_RaymarchShockwave_Prepare(cam);
    VC_VolumetricQiTransfer_Prepare(cam);
    VC_ArcaneNode_Prepare(cam);
}

bool VFX_Compose_HasPreparedRefraction(void)
{
    return VC_VolumetricEnergyBurst_HasPrepared() ||
           VC_RaymarchShockwave_HasPrepared() ||
           VC_VolumetricQiTransfer_HasPrepared() ||
           VC_ArcaneNode_HasPrepared() ||
           LiquidDroplets_HasActive();
}

void VFX_Compose_DrawRefraction(Camera3D cam)
{
    VFXModel_DrawRefraction();
    VC_GuidedLiquid_DrawRefraction(cam);
    VC_WaterDragon_DrawRefraction(cam);
    VC_WaterSplash_DrawRefraction(cam);
    if (VFX_Tsunami_IsAnyActive()) VC_Tsunami_Draw3D(cam);
    VC_SurfaceFreeze_DrawRefraction(cam);
    VC_SurfaceBurn_DrawRefraction(cam);
    VC_VolumetricQiCharge_DrawRefraction(cam);
    VC_VolumetricEnergyBurst_DrawRefraction(cam);
    VC_RaymarchShockwave_DrawRefraction(cam);
    VC_VolumetricQiTransfer_DrawRefraction(cam);
    VC_ArcaneNode_DrawRefraction(cam);
    VC_Crystal_DrawRefraction(cam);
    VC_FrostEcho_DrawRefraction(cam);
    VC_IceSwordArray_DrawRefraction(cam);
    VC_Slash_DrawRefraction(cam);
    LiquidDroplets_Draw(cam);
}

void VFX_Compose_UnloadRefraction(void)
{
    VC_VolumetricEnergyBurst_Unload();
    VC_RaymarchShockwave_Unload();
    VC_VolumetricQiTransfer_Unload();
    VC_ArcaneNode_Unload();
    // ResourceManager owns the immutable noise textures and programs.
    VFX_SurfaceBurn_KillAll();
    VFX_SurfaceFreeze_KillAll();
    VFX_ColdAirflow_KillAll();
    for (int i = 0; i < VC_SF_FIELD_SLOTS; ++i) {
        SurfaceFreezeFieldSlot *slot = &s_sfrzFields[i];
        if (slot->tex.id) UnloadTexture(slot->tex);
        slot->tex = (Texture2D){0};
        slot->texReady = false;
    }
    for (int i = 0; i < VC_EARTH_CRACK_FIELD_SLOTS; ++i) {
        EarthCrackFieldSlot *slot = &s_earthCrackFields[i];
        if (slot->tex.id) UnloadTexture(slot->tex);
        slot->tex = (Texture2D){0};
        slot->texReady = false;
    }
}

/* Screen-space VFX producers that must submit their particle streams before the
 * pending-fluids check. Called from main.c's CompositeScreenSpaceVFX alongside
 * LiquidImpact_Draw(). Not an archetype and never fixture-scanned: static workers
 * inside the .inl it drives are out of reach of main.c, so this is the bridge. */
void VFX_Compose_SubmitScreenSpaceVFX(void)
{
    VC_GuidedLiquid_SubmitSurface();
    VC_Tsunami_SubmitSurface();
    if (LiquidBench_EnvEnabled()) LiquidBench_SubmitSurface();
}

float VFX_GroundHeightFromMap(float worldX, float worldZ, void *unused)
{
    (void)unused;
    return MapManager_GetGroundHeightAt(worldX, worldZ);
}

bool VFX_GroundSurfaceFromMap(float worldX, float worldZ, Vector3 *outPosition,
                              Vector3 *outNormal, void *unused)
{
    (void)unused;
    Vector3 pos = { worldX, MapManager_GetGroundHeightAt(worldX, worldZ), worldZ };
    if (outPosition) *outPosition = pos;
    if (outNormal) {
        const float eps = 0.25f;
        float hL = MapManager_GetGroundHeightAt(worldX - eps, worldZ);
        float hR = MapManager_GetGroundHeightAt(worldX + eps, worldZ);
        float hD = MapManager_GetGroundHeightAt(worldX, worldZ - eps);
        float hU = MapManager_GetGroundHeightAt(worldX, worldZ + eps);
        *outNormal = Vector3Normalize((Vector3){ hL - hR, 2.0f * eps, hD - hU });
    }
    return true;
}

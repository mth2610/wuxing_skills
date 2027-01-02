#include "core/surface_material.h"
#include "core/resource_manager.h"
#include "core/gfx_quality.h"
#include "core/gfx_debug.h"
#include "core/vfx_light.h"
#include "core/ibl_system.h"
#include "core/clustered_lights.h"
#include "post_process/gtao.h"
#include "post_process/contact_shadows.h"
#include "post_process/ssr.h"
#include "post_process/ssgi.h"
#include "post_process/scene_targets.h"
#include "environment/environment_system.h"
#include "environment/volumetric/volumetric_fog.h"
#include "environment/env_shadow.h"
#include "raymath.h"
#include "rlgl.h"
#include <stddef.h> // NULL
#include <string.h>

static Shader s_shader;
static bool   s_ready = false;
static Shader s_skinnedShader;
static bool   s_skinnedReady = false;
static int    s_locSkinnedBoneRows = -1;

typedef struct {
    int qualityTier;
    int worldFromShaderSpace;
    int sunToLight, sunColor, sky, ground, viewPos;
    int fogColor, fogStart, fogEnd, fogEnabled;
    int fogHeightFalloff, fogBaseAltitude, fogSigmoidEnabled, fogSigmoidParams;
    int rayleighLMS, mieAnisotropy, multipleScattAmp;
    int matcapTex, hasMatcap, matcapAmount;
    int normalMap, hasNormalMap;
    int aniso, anisoShininess, sssStrength, sssPower;
    int sssColor, sssDistortion, alphaCutoff;
    int rimColor, rimPower, rimStrength, specStrength, shininess;
    int lightVP, shadowMap, shadowEnabled, shadowTexel;
    int staticLightVP, staticShadowMap;
    int staticShadowEnabled, staticShadowTexel;
    int pbrRoughness, pbrMetallic, pbrClearcoat, pbrSheen, pbrWrap, pbrWetness;
    int mrTex, hasMrTex;
    int gtaoTex, gtaoAmbientOnly, gtaoScreenInv;
    int contactShadowTex, contactShadowEnabled, contactShadowScreenInv;
    int ssrTex, ssrEnabled, ssgiTex, ssgiEnabled;
    int gfxDebugView;
} SurfaceShaderLocs;

static SurfaceShaderLocs s_skinnedLocs;

// Per-frame uniform locations
static int s_locQualityTier;
static int s_locWorldFromShaderSpace;
static int s_locSunToLight, s_locSunColor, s_locSky, s_locGround, s_locViewPos;
static int s_locFogColor   = -1;
static int s_locFogStart   = -1;
static int s_locFogEnd     = -1;
static int s_locFogEnabled = -1;
static int s_locFogHeightFalloff  = -1;
static int s_locFogBaseAltitude   = -1;
static int s_locFogSigmoidEnabled = -1;
static int s_locFogSigmoidParams  = -1;
static int s_locRayleighLMS       = -1;
static int s_locMieAnisotropy     = -1;
static int s_locMultipleScattAmp  = -1;
static int s_locMatcapTex, s_locHasMatcap, s_locMatcapAmount;
static int s_locNormalMap, s_locHasNormalMap;
static int s_locAniso, s_locAnisoShininess, s_locSssStrength, s_locSssPower;
static int s_locSssColor, s_locSssDistortion, s_locAlphaCutoff;
static int s_locRimColor, s_locRimPower, s_locRimStrength, s_locSpecStrength, s_locShininess;
static int s_locLightVP, s_locShadowMap, s_locShadowEnabled, s_locShadowTexel;
static int s_locStaticLightVP, s_locStaticShadowMap;
static int s_locStaticShadowEnabled, s_locStaticShadowTexel;
static int s_locPbrRoughness = -1, s_locPbrMetallic = -1, s_locPbrClearcoat = -1;
static int s_locPbrSheen = -1, s_locPbrWrap = -1, s_locPbrWetness = -1;
static int s_locMrTex = -1, s_locHasMrTex = -1;
static int s_locGtaoTex = -1, s_locGtaoAmbientOnly = -1, s_locGtaoScreenInv = -1;
static int s_locCsTex = -1, s_locCsEnabled = -1, s_locCsScreenInv = -1;
static int s_locSsrTex = -1, s_locSsrEnabled = -1, s_locSsgiTex = -1, s_locSsgiEnabled = -1;
static int s_locGfxDebugView = -1;

static inline Vector3 ColorToVec3(Color c) {
    return (Vector3){ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f };
}

void SurfaceMaterial_Init(void) {
    s_shader = ResourceManager_LoadShader("core/shaders/surface_lit.vs",
                                          "core/shaders/surface_lit.fs");
    // Standard raylib attribute/uniform names auto-resolve; wire the ones
    // raylib needs to auto-update every DrawMesh (model/normal matrices, tint).
    s_shader.locs[SHADER_LOC_MATRIX_MODEL]  = GetShaderLocation(s_shader, "matModel");
    s_shader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s_shader, "matNormal");
    s_shader.locs[SHADER_LOC_MATRIX_VIEW]   = GetShaderLocation(s_shader, "matView"); // P3c matcap
    s_shader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s_shader, "colDiffuse");
    s_shader.locs[SHADER_LOC_VERTEX_TANGENT] = GetShaderLocationAttrib(s_shader, "vertexTangent"); // P5a

    s_locQualityTier = GetShaderLocation(s_shader, "u_qualityTier");
    s_locWorldFromShaderSpace = GetShaderLocation(s_shader, "u_worldFromShaderSpace");
    VFXLight_RegisterShader(s_shader);   // Đợt E / E2 — main.c binds each frame
    s_locSunToLight = GetShaderLocation(s_shader, "u_sunToLight");
    s_locSunColor   = GetShaderLocation(s_shader, "u_sunColor");
    s_locSky        = GetShaderLocation(s_shader, "u_skyColor");
    s_locGround     = GetShaderLocation(s_shader, "u_groundColor");
    s_locViewPos    = GetShaderLocation(s_shader, "u_viewPos");
    s_locFogColor   = GetShaderLocation(s_shader, "u_fogColor");
    s_locFogStart   = GetShaderLocation(s_shader, "u_fogStart");
    s_locFogEnd     = GetShaderLocation(s_shader, "u_fogEnd");
    s_locFogEnabled = GetShaderLocation(s_shader, "u_fogEnabled");
    s_locFogHeightFalloff  = GetShaderLocation(s_shader, "u_fogHeightFalloff");
    s_locFogBaseAltitude   = GetShaderLocation(s_shader, "u_fogBaseAltitude");
    s_locFogSigmoidEnabled = GetShaderLocation(s_shader, "u_fogSigmoidEnabled");
    s_locFogSigmoidParams  = GetShaderLocation(s_shader, "u_fogSigmoidParams");
    s_locRayleighLMS       = GetShaderLocation(s_shader, "u_rayleighLMS");
    s_locMieAnisotropy     = GetShaderLocation(s_shader, "u_mieAnisotropy");
    s_locMultipleScattAmp  = GetShaderLocation(s_shader, "u_multipleScattAmp");
    s_locMatcapTex     = GetShaderLocation(s_shader, "matcapTex");
    s_locHasMatcap     = GetShaderLocation(s_shader, "u_hasMatcap");
    s_locMatcapAmount  = GetShaderLocation(s_shader, "u_matcapAmount");
    s_locNormalMap      = GetShaderLocation(s_shader, "normalMap");
    s_locHasNormalMap   = GetShaderLocation(s_shader, "u_hasNormalMap");
    s_locAniso          = GetShaderLocation(s_shader, "u_aniso");
    s_locAnisoShininess = GetShaderLocation(s_shader, "u_anisoShininess");
    s_locSssStrength    = GetShaderLocation(s_shader, "u_sssStrength");
    s_locSssPower       = GetShaderLocation(s_shader, "u_sssPower");
    s_locSssColor       = GetShaderLocation(s_shader, "u_sssColor");
    s_locSssDistortion  = GetShaderLocation(s_shader, "u_sssDistortion");
    s_locAlphaCutoff    = GetShaderLocation(s_shader, "u_alphaCutoff");
    s_locRimColor       = GetShaderLocation(s_shader, "u_rimColor");
    s_locRimPower       = GetShaderLocation(s_shader, "u_rimPower");
    s_locRimStrength    = GetShaderLocation(s_shader, "u_rimStrength");
    s_locSpecStrength   = GetShaderLocation(s_shader, "u_specStrength");
    s_locShininess      = GetShaderLocation(s_shader, "u_shininess");
    s_locLightVP        = GetShaderLocation(s_shader, "u_lightVP");
    s_locShadowMap      = GetShaderLocation(s_shader, "shadowMap");
    s_locShadowEnabled  = GetShaderLocation(s_shader, "u_shadowEnabled");
    s_locShadowTexel    = GetShaderLocation(s_shader, "u_shadowTexel");
    s_locStaticLightVP = GetShaderLocation(s_shader, "u_staticLightVP");
    s_locStaticShadowMap = GetShaderLocation(s_shader, "staticShadowMap");
    s_locStaticShadowEnabled = GetShaderLocation(s_shader, "u_staticShadowEnabled");
    s_locStaticShadowTexel = GetShaderLocation(s_shader, "u_staticShadowTexel");
    s_locPbrRoughness    = GetShaderLocation(s_shader, "u_pbrRoughness");
    s_locPbrMetallic     = GetShaderLocation(s_shader, "u_pbrMetallic");
    s_locPbrClearcoat    = GetShaderLocation(s_shader, "u_pbrClearcoat");
    s_locPbrSheen        = GetShaderLocation(s_shader, "u_pbrSheen");
    s_locPbrWrap         = GetShaderLocation(s_shader, "u_pbrWrap");
    s_locPbrWetness      = GetShaderLocation(s_shader, "u_pbrWetness");
    s_locMrTex           = GetShaderLocation(s_shader, "u_mrTex");
    s_locHasMrTex        = GetShaderLocation(s_shader, "u_hasMrTex");
    s_locGtaoTex         = GetShaderLocation(s_shader, "u_gtaoTex");
    s_locGtaoAmbientOnly = GetShaderLocation(s_shader, "u_gtaoAmbientOnly");
    s_locGtaoScreenInv   = GetShaderLocation(s_shader, "u_gtaoScreenInv");
    s_locCsTex           = GetShaderLocation(s_shader, "u_contactShadowTex");
    s_locCsEnabled       = GetShaderLocation(s_shader, "u_contactShadowEnabled");
    s_locCsScreenInv     = GetShaderLocation(s_shader, "u_contactShadowScreenInv");
    s_locSsrTex          = GetShaderLocation(s_shader, "u_ssrTex");
    s_locSsrEnabled      = GetShaderLocation(s_shader, "u_ssrEnabled");
    s_locSsgiTex         = GetShaderLocation(s_shader, "u_ssgiTex");
    s_locSsgiEnabled     = GetShaderLocation(s_shader, "u_ssgiEnabled");
    s_locGfxDebugView    = GetShaderLocation(s_shader, "u_gfxDebugView");

    // Material constants — the stylized "moonlight" identity. Cool blue-white
    // rim traces the silhouette; a tight Blinn sheen adds a wet/silk highlight.
    // Kept below 1.0 so the rim reads as a moonlight edge, NOT a bloom halo
    // (values > 1 cross the HDR bloom threshold and glow the whole silhouette).
    Vector3 rimColor    = { 0.34f, 0.46f, 0.72f }; // cool moonlight
    float   rimPower    = 4.0f;                     // thin edge
    float   rimStrength = 0.35f;
    float   specStrength = 0.30f;
    float   shininess    = 48.0f;
    SetShaderValue(s_shader, GetShaderLocation(s_shader, "u_rimColor"),   &rimColor,    SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, GetShaderLocation(s_shader, "u_rimPower"),   &rimPower,    SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, GetShaderLocation(s_shader, "u_rimStrength"),&rimStrength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, GetShaderLocation(s_shader, "u_specStrength"),&specStrength,SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, GetShaderLocation(s_shader, "u_shininess"),  &shininess,   SHADER_UNIFORM_FLOAT);

    // Real Shading P1d — default emissive off; no visual change until a
    // future per-model setter opts a material into a glow tint.
    Vector3 emissiveColor = { 0.0f, 0.0f, 0.0f };
    SetShaderValue(s_shader, GetShaderLocation(s_shader, "u_emissiveColor"), &emissiveColor, SHADER_UNIFORM_VEC3);

    // Real Shading P3c — matcap off by default; SetMatcapActive turns it on
    // around specific draw calls.
    float hasMatcap = 0.0f;
    SetShaderValue(s_shader, s_locHasMatcap, &hasMatcap, SHADER_UNIFORM_FLOAT);

    // Real Shading P5 — HIGH-tier extras off by default (normal map/aniso/SSS
    // setters opt a specific draw call in; zero visual/perf change otherwise).
    float zero = 0.0f;
    SetShaderValue(s_shader, s_locHasNormalMap, &zero, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locAniso,        &zero, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locSssStrength,  &zero, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locAlphaCutoff,  &zero, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locShadowEnabled,&zero, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locStaticShadowEnabled, &zero, SHADER_UNIFORM_FLOAT);
    {
        float defRough = 0.62f, defMetal = 0.0f, defCoat = 0.0f, defSheen = 0.18f, defWrap = 0.32f;
        if (s_locPbrRoughness >= 0) SetShaderValue(s_shader, s_locPbrRoughness, &defRough, SHADER_UNIFORM_FLOAT);
        if (s_locPbrMetallic  >= 0) SetShaderValue(s_shader, s_locPbrMetallic,  &defMetal, SHADER_UNIFORM_FLOAT);
        if (s_locPbrClearcoat >= 0) SetShaderValue(s_shader, s_locPbrClearcoat, &defCoat,  SHADER_UNIFORM_FLOAT);
        if (s_locPbrSheen     >= 0) SetShaderValue(s_shader, s_locPbrSheen,     &defSheen, SHADER_UNIFORM_FLOAT);
        if (s_locPbrWrap      >= 0) SetShaderValue(s_shader, s_locPbrWrap,      &defWrap,  SHADER_UNIFORM_FLOAT);
        if (s_locPbrWetness   >= 0) SetShaderValue(s_shader, s_locPbrWetness,   &zero,     SHADER_UNIFORM_FLOAT);
        if (s_locHasMrTex     >= 0) SetShaderValue(s_shader, s_locHasMrTex,     &zero,     SHADER_UNIFORM_FLOAT);
        if (s_locGtaoAmbientOnly >= 0) SetShaderValue(s_shader, s_locGtaoAmbientOnly, &zero, SHADER_UNIFORM_FLOAT);
        if (s_locCsEnabled       >= 0) SetShaderValue(s_shader, s_locCsEnabled,       &zero, SHADER_UNIFORM_FLOAT);
        if (s_locSsrEnabled      >= 0) SetShaderValue(s_shader, s_locSsrEnabled,      &zero, SHADER_UNIFORM_FLOAT);
        if (s_locSsgiEnabled     >= 0) SetShaderValue(s_shader, s_locSsgiEnabled,     &zero, SHADER_UNIFORM_FLOAT);
    }

    // GPU-skinned variant (4-bone LBS in surface_lit_skinned.vs + shared surface_lit.fs)
    s_skinnedReady = false;
    s_locSkinnedBoneRows = -1;
    s_skinnedShader = ResourceManager_LoadShader("core/shaders/surface_lit_skinned.vs",
                                                 "core/shaders/surface_lit.fs");
    if (s_skinnedShader.id != 0) {
        s_skinnedShader.locs[SHADER_LOC_MATRIX_MODEL]  = GetShaderLocation(s_skinnedShader, "matModel");
        s_skinnedShader.locs[SHADER_LOC_MATRIX_NORMAL] = GetShaderLocation(s_skinnedShader, "matNormal");
        s_skinnedShader.locs[SHADER_LOC_MATRIX_VIEW]   = GetShaderLocation(s_skinnedShader, "matView");
        s_skinnedShader.locs[SHADER_LOC_COLOR_DIFFUSE] = GetShaderLocation(s_skinnedShader, "colDiffuse");
        s_skinnedShader.locs[SHADER_LOC_VERTEX_TANGENT] = GetShaderLocationAttrib(s_skinnedShader, "vertexTangent");

        s_locSkinnedBoneRows = GetShaderLocation(s_skinnedShader, "u_boneRows[0]");
        if (s_locSkinnedBoneRows < 0)
            s_locSkinnedBoneRows = GetShaderLocation(s_skinnedShader, "u_boneRows");

        s_skinnedLocs.qualityTier          = GetShaderLocation(s_skinnedShader, "u_qualityTier");
        s_skinnedLocs.worldFromShaderSpace = GetShaderLocation(s_skinnedShader, "u_worldFromShaderSpace");
        VFXLight_RegisterShader(s_skinnedShader);
        s_skinnedLocs.sunToLight        = GetShaderLocation(s_skinnedShader, "u_sunToLight");
        s_skinnedLocs.sunColor          = GetShaderLocation(s_skinnedShader, "u_sunColor");
        s_skinnedLocs.sky               = GetShaderLocation(s_skinnedShader, "u_skyColor");
        s_skinnedLocs.ground            = GetShaderLocation(s_skinnedShader, "u_groundColor");
        s_skinnedLocs.viewPos           = GetShaderLocation(s_skinnedShader, "u_viewPos");
        s_skinnedLocs.fogColor          = GetShaderLocation(s_skinnedShader, "u_fogColor");
        s_skinnedLocs.fogStart          = GetShaderLocation(s_skinnedShader, "u_fogStart");
        s_skinnedLocs.fogEnd            = GetShaderLocation(s_skinnedShader, "u_fogEnd");
        s_skinnedLocs.fogEnabled        = GetShaderLocation(s_skinnedShader, "u_fogEnabled");
        s_skinnedLocs.fogHeightFalloff  = GetShaderLocation(s_skinnedShader, "u_fogHeightFalloff");
        s_skinnedLocs.fogBaseAltitude   = GetShaderLocation(s_skinnedShader, "u_fogBaseAltitude");
        s_skinnedLocs.fogSigmoidEnabled = GetShaderLocation(s_skinnedShader, "u_fogSigmoidEnabled");
        s_skinnedLocs.fogSigmoidParams  = GetShaderLocation(s_skinnedShader, "u_fogSigmoidParams");
        s_skinnedLocs.rayleighLMS       = GetShaderLocation(s_skinnedShader, "u_rayleighLMS");
        s_skinnedLocs.mieAnisotropy     = GetShaderLocation(s_skinnedShader, "u_mieAnisotropy");
        s_skinnedLocs.multipleScattAmp  = GetShaderLocation(s_skinnedShader, "u_multipleScattAmp");
        s_skinnedLocs.matcapTex         = GetShaderLocation(s_skinnedShader, "matcapTex");
        s_skinnedLocs.hasMatcap         = GetShaderLocation(s_skinnedShader, "u_hasMatcap");
        s_skinnedLocs.matcapAmount      = GetShaderLocation(s_skinnedShader, "u_matcapAmount");
        s_skinnedLocs.normalMap         = GetShaderLocation(s_skinnedShader, "normalMap");
        s_skinnedLocs.hasNormalMap      = GetShaderLocation(s_skinnedShader, "u_hasNormalMap");
        s_skinnedLocs.aniso             = GetShaderLocation(s_skinnedShader, "u_aniso");
        s_skinnedLocs.anisoShininess    = GetShaderLocation(s_skinnedShader, "u_anisoShininess");
        s_skinnedLocs.sssStrength       = GetShaderLocation(s_skinnedShader, "u_sssStrength");
        s_skinnedLocs.sssPower          = GetShaderLocation(s_skinnedShader, "u_sssPower");
        s_skinnedLocs.sssColor          = GetShaderLocation(s_skinnedShader, "u_sssColor");
        s_skinnedLocs.sssDistortion     = GetShaderLocation(s_skinnedShader, "u_sssDistortion");
        s_skinnedLocs.alphaCutoff       = GetShaderLocation(s_skinnedShader, "u_alphaCutoff");
        s_skinnedLocs.rimColor          = GetShaderLocation(s_skinnedShader, "u_rimColor");
        s_skinnedLocs.rimPower          = GetShaderLocation(s_skinnedShader, "u_rimPower");
        s_skinnedLocs.rimStrength       = GetShaderLocation(s_skinnedShader, "u_rimStrength");
        s_skinnedLocs.specStrength      = GetShaderLocation(s_skinnedShader, "u_specStrength");
        s_skinnedLocs.shininess         = GetShaderLocation(s_skinnedShader, "u_shininess");
        s_skinnedLocs.lightVP           = GetShaderLocation(s_skinnedShader, "u_lightVP");
        s_skinnedLocs.shadowMap         = GetShaderLocation(s_skinnedShader, "shadowMap");
        s_skinnedLocs.shadowEnabled     = GetShaderLocation(s_skinnedShader, "u_shadowEnabled");
        s_skinnedLocs.shadowTexel       = GetShaderLocation(s_skinnedShader, "u_shadowTexel");
        s_skinnedLocs.staticLightVP       = GetShaderLocation(s_skinnedShader, "u_staticLightVP");
        s_skinnedLocs.staticShadowMap     = GetShaderLocation(s_skinnedShader, "staticShadowMap");
        s_skinnedLocs.staticShadowEnabled = GetShaderLocation(s_skinnedShader, "u_staticShadowEnabled");
        s_skinnedLocs.staticShadowTexel   = GetShaderLocation(s_skinnedShader, "u_staticShadowTexel");
        s_skinnedLocs.pbrRoughness        = GetShaderLocation(s_skinnedShader, "u_pbrRoughness");
        s_skinnedLocs.pbrMetallic         = GetShaderLocation(s_skinnedShader, "u_pbrMetallic");
        s_skinnedLocs.pbrClearcoat        = GetShaderLocation(s_skinnedShader, "u_pbrClearcoat");
        s_skinnedLocs.pbrSheen            = GetShaderLocation(s_skinnedShader, "u_pbrSheen");
        s_skinnedLocs.pbrWrap             = GetShaderLocation(s_skinnedShader, "u_pbrWrap");
        s_skinnedLocs.pbrWetness          = GetShaderLocation(s_skinnedShader, "u_pbrWetness");
        s_skinnedLocs.mrTex               = GetShaderLocation(s_skinnedShader, "u_mrTex");
        s_skinnedLocs.hasMrTex            = GetShaderLocation(s_skinnedShader, "u_hasMrTex");
        s_skinnedLocs.gtaoTex             = GetShaderLocation(s_skinnedShader, "u_gtaoTex");
        s_skinnedLocs.gtaoAmbientOnly     = GetShaderLocation(s_skinnedShader, "u_gtaoAmbientOnly");
        s_skinnedLocs.gtaoScreenInv       = GetShaderLocation(s_skinnedShader, "u_gtaoScreenInv");
        s_skinnedLocs.contactShadowTex       = GetShaderLocation(s_skinnedShader, "u_contactShadowTex");
        s_skinnedLocs.contactShadowEnabled   = GetShaderLocation(s_skinnedShader, "u_contactShadowEnabled");
        s_skinnedLocs.contactShadowScreenInv = GetShaderLocation(s_skinnedShader, "u_contactShadowScreenInv");
        s_skinnedLocs.ssrTex                 = GetShaderLocation(s_skinnedShader, "u_ssrTex");
        s_skinnedLocs.ssrEnabled             = GetShaderLocation(s_skinnedShader, "u_ssrEnabled");
        s_skinnedLocs.ssgiTex                = GetShaderLocation(s_skinnedShader, "u_ssgiTex");
        s_skinnedLocs.ssgiEnabled            = GetShaderLocation(s_skinnedShader, "u_ssgiEnabled");
        s_skinnedLocs.gfxDebugView           = GetShaderLocation(s_skinnedShader, "u_gfxDebugView");

        SetShaderValue(s_skinnedShader, GetShaderLocation(s_skinnedShader, "u_rimColor"),    &rimColor,      SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, GetShaderLocation(s_skinnedShader, "u_rimPower"),    &rimPower,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, GetShaderLocation(s_skinnedShader, "u_rimStrength"), &rimStrength,   SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, GetShaderLocation(s_skinnedShader, "u_specStrength"),&specStrength,  SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, GetShaderLocation(s_skinnedShader, "u_shininess"),   &shininess,     SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, GetShaderLocation(s_skinnedShader, "u_emissiveColor"), &emissiveColor, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.hasMatcap,           &hasMatcap, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.hasNormalMap,        &zero,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.aniso,               &zero,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sssStrength,         &zero,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.alphaCutoff,         &zero,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.shadowEnabled,       &zero,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.staticShadowEnabled, &zero,      SHADER_UNIFORM_FLOAT);
        {
            float defRough = 0.62f, defMetal = 0.0f, defCoat = 0.0f, defSheen = 0.18f, defWrap = 0.32f;
            if (s_skinnedLocs.pbrRoughness >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrRoughness, &defRough, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.pbrMetallic  >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrMetallic,  &defMetal, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.pbrClearcoat >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrClearcoat, &defCoat,  SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.pbrSheen     >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrSheen,     &defSheen, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.pbrWrap      >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrWrap,      &defWrap,  SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.pbrWetness   >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrWetness,   &zero,     SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.hasMrTex     >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.hasMrTex,     &zero,     SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.gtaoAmbientOnly >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.gtaoAmbientOnly, &zero, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.contactShadowEnabled >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.contactShadowEnabled, &zero, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.ssrEnabled           >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.ssrEnabled,           &zero, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.ssgiEnabled          >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.ssgiEnabled,          &zero, SHADER_UNIFORM_FLOAT);
        }

        s_skinnedReady = (s_locSkinnedBoneRows >= 0);
    }

    s_ready = true;
}

Shader SurfaceMaterial_GetShader(void) { return s_shader; }
Shader SurfaceMaterial_GetSkinnedShader(void) { return s_skinnedReady ? s_skinnedShader : s_shader; }
bool   SurfaceMaterial_HasSkinnedShader(void) { return s_skinnedReady; }

static Vector4 s_lastBoneRows[64 * 3];
static int     s_lastBoneCount = 0;

void SurfaceMaterial_SetSkinnedBoneRows(const Vector4 *rows, int boneCount) {
    if (!s_skinnedReady || !rows || boneCount <= 0) return;
    if (boneCount > 64) boneCount = 64;
    const size_t bytes = (size_t)(boneCount * 3) * sizeof(Vector4);
    if (boneCount == s_lastBoneCount && memcmp(s_lastBoneRows, rows, bytes) == 0)
        return;
    memcpy(s_lastBoneRows, rows, bytes);
    s_lastBoneCount = boneCount;
    SetShaderValueV(s_skinnedShader, s_locSkinnedBoneRows, rows, SHADER_UNIFORM_VEC4, boneCount * 3);
}

void SurfaceMaterial_Apply(Model *model) {
    if (!s_ready || model == NULL) return;
    for (int i = 0; i < model->materialCount; i++) {
        model->materials[i].shader = s_shader;
    }
    // Real Shading P5a — ensure tangents exist for HIGH-tier normal mapping
    // even on models whose export didn't author them (no-op cost if the mesh
    // lacks texcoords/normals; GenMeshTangents warns and returns in that case).
    for (int i = 0; i < model->meshCount; i++) {
        GenMeshTangents(&model->meshes[i]);
    }
}

void SurfaceMaterial_UpdateFrame(Camera3D camera) {
    if (!s_ready) return;
    s_lastBoneCount = 0;

    Matrix worldFromShaderSpace = MatrixInvert(rlGetMatrixTransform());
    if (s_locWorldFromShaderSpace >= 0)
        SetShaderValueMatrix(s_shader, s_locWorldFromShaderSpace, worldFromShaderSpace);

    int tier = (int)GfxQuality_Get();
    SetShaderValue(s_shader, s_locQualityTier, &tier, SHADER_UNIFORM_INT);

    // environment sun direction points the way light TRAVELS (downward); the
    // shader wants the direction from the surface toward the sun.
    Vector3 sunToLight = Vector3Normalize(Vector3Negate(Environment_GetSunDirection()));
    Vector3 sunColor   = Vector3Scale(ColorToVec3(Environment_GetSunColor()),
                                    Environment_GetSunIntensity());
    Vector3 sky        = ColorToVec3(Environment_GetSkyAmbient());
    Vector3 ground     = ColorToVec3(Environment_GetGroundAmbient());
    Vector3 viewPos    = camera.position;

    SetShaderValue(s_shader, s_locSunToLight, &sunToLight, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locSunColor,   &sunColor,   SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locSky,        &sky,        SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locGround,     &ground,     SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locViewPos,    &viewPos,    SHADER_UNIFORM_VEC3);

    EnvFogConfig fog = Environment_GetFogConfig();
    Vector3 fogColor = ColorToVec3(fog.color);
    /* Suppress per-surface fog when post-process volumetric/height fog is active to prevent double-fogging. */
    bool postFogActive = VolumetricFog_IsEnabled() && Fog_GetRenderMode() != FOG_MODE_OFF;
    float fogEnabled = (fog.enabled && !postFogActive) ? 1.0f : 0.0f;
    SetShaderValue(s_shader, s_locFogColor,   &fogColor,    SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locFogStart,   &fog.start,   SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locFogEnd,     &fog.end,     SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locFogEnabled, &fogEnabled,  SHADER_UNIFORM_FLOAT);

    // Advanced atmosphere & height fog (Ghost of Tsushima style)
    AtmosphereProfile atmos = Environment_GetAtmosphereProfile();
    float fogHeightFalloff  = atmos.density.heightFalloff;
    float fogBaseAltitude   = atmos.density.baseAltitude;
    float fogSigmoidEnabled = atmos.density.enableSigmoidLayer ? 1.0f : 0.0f;
    Vector3 fogSigmoidParams = { atmos.density.layerAltitude, atmos.density.layerThickness, atmos.density.layerDensity };
    Vector3 rayleighLMS     = atmos.optics.rayleighLMS;
    float mieAnisotropy     = atmos.optics.mieAnisotropy;
    float multScattAmp      = atmos.optics.multipleScatteringAmp;

    SetShaderValue(s_shader, s_locFogHeightFalloff,  &fogHeightFalloff,  SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locFogBaseAltitude,   &fogBaseAltitude,   SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locFogSigmoidEnabled, &fogSigmoidEnabled, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locFogSigmoidParams,  &fogSigmoidParams,  SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locRayleighLMS,       &rayleighLMS,       SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locMieAnisotropy,     &mieAnisotropy,     SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locMultipleScattAmp,  &multScattAmp,      SHADER_UNIFORM_FLOAT);

    // Real shadow map at every lit tier (harmless to
    // push always, EnvShadow_GetLightVP/GetShadowMap return stale-but-valid
    // data when disabled since the uniform is gated by u_shadowEnabled).
    float shadowEnabled = EnvShadow_IsEnabled() ? 1.0f : 0.0f;
    SetShaderValue(s_shader, s_locShadowEnabled, &shadowEnabled, SHADER_UNIFORM_FLOAT);
    if (EnvShadow_IsEnabled()) {
        Matrix lightVP = EnvShadow_GetLightVP();
        SetShaderValueMatrix(s_shader, s_locLightVP, lightVP);
        Texture2D shadowMap = EnvShadow_GetShadowMap();
        SetShaderValueTexture(s_shader, s_locShadowMap, shadowMap);
        // PCF tap spacing must track the real map size (2048 desktop / 512
        // Mali), not a hardcoded 1/1024 — see ground_shadow.c's texel push.
        float texel = (shadowMap.width > 0) ? (1.0f / (float)shadowMap.width) : (1.0f / 1024.0f);
        SetShaderValue(s_shader, s_locShadowTexel, &texel, SHADER_UNIFORM_FLOAT);

        float staticEnabled = EnvShadow_HasStaticCache() ? 1.0f : 0.0f;
        SetShaderValue(s_shader, s_locStaticShadowEnabled, &staticEnabled,
                       SHADER_UNIFORM_FLOAT);
        if (staticEnabled > 0.5f) {
            Matrix staticLightVP = EnvShadow_GetStaticLightVP();
            SetShaderValueMatrix(s_shader, s_locStaticLightVP, staticLightVP);
            Texture2D staticShadowMap = EnvShadow_GetStaticShadowMap();
            SetShaderValueTexture(s_shader, s_locStaticShadowMap, staticShadowMap);
            float staticTexel = staticShadowMap.width > 0
                ? 1.0f / (float)staticShadowMap.width : 1.0f / 512.0f;
            SetShaderValue(s_shader, s_locStaticShadowTexel, &staticTexel,
                           SHADER_UNIFORM_FLOAT);
        }
    }

    // AAA Phase 3 — Bind Dynamic Sky IBL, Clustered Forward+ uniforms, and Ambient-Only GTAO
    IBL_BindToShader(s_shader, 0, 0);
    ClusteredLights_BindUniforms(s_shader);
    {
        Texture2D gtaoTex = GTAO_GetCurrentTexture();
        float gtaoOn = (GTAO_IsAmbientOnlyMode() && gtaoTex.id != 0) ? 1.0f : 0.0f;
        int sw = SceneTargets_GetWidth();
        int sh = SceneTargets_GetHeight();
        Vector2 screenInv = { (sw > 0) ? (1.0f / (float)sw) : 0.0f, (sh > 0) ? (1.0f / (float)sh) : 0.0f };
        if (s_locGtaoAmbientOnly >= 0) SetShaderValue(s_shader, s_locGtaoAmbientOnly, &gtaoOn, SHADER_UNIFORM_FLOAT);
        if (s_locGtaoScreenInv   >= 0) SetShaderValue(s_shader, s_locGtaoScreenInv,   &screenInv, SHADER_UNIFORM_VEC2);
        if (gtaoOn > 0.5f && s_locGtaoTex >= 0) SetShaderValueTexture(s_shader, s_locGtaoTex, gtaoTex);
        Texture2D csTex = ContactShadows_GetTexture();
        float csOn = (ContactShadows_IsActive() && csTex.id != 0) ? 1.0f : 0.0f;
        if (s_locCsEnabled   >= 0) SetShaderValue(s_shader, s_locCsEnabled,   &csOn, SHADER_UNIFORM_FLOAT);
        if (s_locCsScreenInv >= 0) SetShaderValue(s_shader, s_locCsScreenInv, &screenInv, SHADER_UNIFORM_VEC2);
        if (csOn > 0.5f && s_locCsTex >= 0) SetShaderValueTexture(s_shader, s_locCsTex, csTex);
        Texture2D ssrTex = SSR_GetTexture();
        float ssrOn = (SSR_IsActive() && ssrTex.id != 0) ? 1.0f : 0.0f;
        if (s_locSsrEnabled >= 0) SetShaderValue(s_shader, s_locSsrEnabled, &ssrOn, SHADER_UNIFORM_FLOAT);
        if (ssrOn > 0.5f && s_locSsrTex >= 0) SetShaderValueTexture(s_shader, s_locSsrTex, ssrTex);
        Texture2D ssgiTex = SSGI_GetTexture();
        float ssgiOn = (SSGI_IsActive() && ssgiTex.id != 0) ? 1.0f : 0.0f;
        if (s_locSsgiEnabled >= 0) SetShaderValue(s_shader, s_locSsgiEnabled, &ssgiOn, SHADER_UNIFORM_FLOAT);
        if (ssgiOn > 0.5f && s_locSsgiTex >= 0) SetShaderValueTexture(s_shader, s_locSsgiTex, ssgiTex);
        if (s_locGfxDebugView >= 0) {
            int dbgView = (int)GfxDebug_GetView();
            SetShaderValue(s_shader, s_locGfxDebugView, &dbgView, SHADER_UNIFORM_INT);
        }
    }

    if (s_skinnedReady) {
        IBL_BindToShader(s_skinnedShader, 0, 0);
        ClusteredLights_BindUniforms(s_skinnedShader);
        {
            Texture2D gtaoTex = GTAO_GetCurrentTexture();
            float gtaoOn = (GTAO_IsAmbientOnlyMode() && gtaoTex.id != 0) ? 1.0f : 0.0f;
            int sw = SceneTargets_GetWidth();
            int sh = SceneTargets_GetHeight();
            Vector2 screenInv = { (sw > 0) ? (1.0f / (float)sw) : 0.0f, (sh > 0) ? (1.0f / (float)sh) : 0.0f };
            if (s_skinnedLocs.gtaoAmbientOnly >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.gtaoAmbientOnly, &gtaoOn, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.gtaoScreenInv   >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.gtaoScreenInv,   &screenInv, SHADER_UNIFORM_VEC2);
            if (gtaoOn > 0.5f && s_skinnedLocs.gtaoTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.gtaoTex, gtaoTex);
            Texture2D csTex = ContactShadows_GetTexture();
            float csOn = (ContactShadows_IsActive() && csTex.id != 0) ? 1.0f : 0.0f;
            if (s_skinnedLocs.contactShadowEnabled   >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.contactShadowEnabled,   &csOn, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.contactShadowScreenInv >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.contactShadowScreenInv, &screenInv, SHADER_UNIFORM_VEC2);
            if (csOn > 0.5f && s_skinnedLocs.contactShadowTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.contactShadowTex, csTex);
            Texture2D ssrTex = SSR_GetTexture();
            float ssrOn = (SSR_IsActive() && ssrTex.id != 0) ? 1.0f : 0.0f;
            if (s_skinnedLocs.ssrEnabled >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.ssrEnabled, &ssrOn, SHADER_UNIFORM_FLOAT);
            if (ssrOn > 0.5f && s_skinnedLocs.ssrTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.ssrTex, ssrTex);
            Texture2D ssgiTex = SSGI_GetTexture();
            float ssgiOn = (SSGI_IsActive() && ssgiTex.id != 0) ? 1.0f : 0.0f;
            if (s_skinnedLocs.ssgiEnabled >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.ssgiEnabled, &ssgiOn, SHADER_UNIFORM_FLOAT);
            if (ssgiOn > 0.5f && s_skinnedLocs.ssgiTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.ssgiTex, ssgiTex);
            if (s_skinnedLocs.gfxDebugView >= 0) {
                int dbgView = (int)GfxDebug_GetView();
                SetShaderValue(s_skinnedShader, s_skinnedLocs.gfxDebugView, &dbgView, SHADER_UNIFORM_INT);
            }
        }
        if (s_skinnedLocs.worldFromShaderSpace >= 0)
            SetShaderValueMatrix(s_skinnedShader, s_skinnedLocs.worldFromShaderSpace, worldFromShaderSpace);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.qualityTier, &tier, SHADER_UNIFORM_INT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sunToLight,  &sunToLight, SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sunColor,    &sunColor,   SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sky,         &sky,        SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.ground,      &ground,     SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.viewPos,     &viewPos,    SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogColor,    &fogColor,   SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogStart,    &fog.start,  SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogEnd,      &fog.end,    SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogEnabled,  &fogEnabled, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogHeightFalloff,  &fogHeightFalloff,  SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogBaseAltitude,   &fogBaseAltitude,   SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogSigmoidEnabled, &fogSigmoidEnabled, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogSigmoidParams,  &fogSigmoidParams,  SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rayleighLMS,       &rayleighLMS,       SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.mieAnisotropy,     &mieAnisotropy,     SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.multipleScattAmp,  &multScattAmp,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.shadowEnabled, &shadowEnabled, SHADER_UNIFORM_FLOAT);
        if (EnvShadow_IsEnabled()) {
            Matrix lightVP = EnvShadow_GetLightVP();
            SetShaderValueMatrix(s_skinnedShader, s_skinnedLocs.lightVP, lightVP);
            Texture2D shadowMap = EnvShadow_GetShadowMap();
            SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.shadowMap, shadowMap);
            float texel = (shadowMap.width > 0) ? (1.0f / (float)shadowMap.width) : (1.0f / 1024.0f);
            SetShaderValue(s_skinnedShader, s_skinnedLocs.shadowTexel, &texel, SHADER_UNIFORM_FLOAT);

            float staticEnabled = EnvShadow_HasStaticCache() ? 1.0f : 0.0f;
            SetShaderValue(s_skinnedShader, s_skinnedLocs.staticShadowEnabled, &staticEnabled, SHADER_UNIFORM_FLOAT);
            if (staticEnabled > 0.5f) {
                Matrix staticLightVP = EnvShadow_GetStaticLightVP();
                SetShaderValueMatrix(s_skinnedShader, s_skinnedLocs.staticLightVP, staticLightVP);
                Texture2D staticShadowMap = EnvShadow_GetStaticShadowMap();
                SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.staticShadowMap, staticShadowMap);
                float staticTexel = staticShadowMap.width > 0
                    ? 1.0f / (float)staticShadowMap.width : 1.0f / 512.0f;
                SetShaderValue(s_skinnedShader, s_skinnedLocs.staticShadowTexel, &staticTexel, SHADER_UNIFORM_FLOAT);
            }
        }
    }
}

void SurfaceMaterial_SetMatcapActive(Texture2D matcap, float amount) {
    if (!s_ready) return;
    float hasMatcap = 1.0f;
    SetShaderValueTexture(s_shader, s_locMatcapTex, matcap);
    SetShaderValue(s_shader, s_locHasMatcap,    &hasMatcap, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locMatcapAmount, &amount,    SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.matcapTex, matcap);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.hasMatcap,    &hasMatcap, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.matcapAmount, &amount,    SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_ClearMatcap(void) {
    if (!s_ready) return;
    float hasMatcap = 0.0f;
    SetShaderValue(s_shader, s_locHasMatcap, &hasMatcap, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady)
        SetShaderValue(s_skinnedShader, s_skinnedLocs.hasMatcap, &hasMatcap, SHADER_UNIFORM_FLOAT);
}

void SurfaceMaterial_SetNormalMapActive(Texture2D normalMap) {
    if (!s_ready) return;
    float has = 1.0f;
    SetShaderValueTexture(s_shader, s_locNormalMap, normalMap);
    SetShaderValue(s_shader, s_locHasNormalMap, &has, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.normalMap, normalMap);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.hasNormalMap, &has, SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_ClearNormalMap(void) {
    if (!s_ready) return;
    float has = 0.0f;
    SetShaderValue(s_shader, s_locHasNormalMap, &has, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady)
        SetShaderValue(s_skinnedShader, s_skinnedLocs.hasNormalMap, &has, SHADER_UNIFORM_FLOAT);
}

void SurfaceMaterial_SetAniso(float anisoShininess) {
    if (!s_ready) return;
    float on = 1.0f;
    SetShaderValue(s_shader, s_locAniso,          &on,             SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locAnisoShininess, &anisoShininess, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        SetShaderValue(s_skinnedShader, s_skinnedLocs.aniso,          &on,             SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.anisoShininess, &anisoShininess, SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_ClearAniso(void) {
    if (!s_ready) return;
    float off = 0.0f;
    SetShaderValue(s_shader, s_locAniso, &off, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady)
        SetShaderValue(s_skinnedShader, s_skinnedLocs.aniso, &off, SHADER_UNIFORM_FLOAT);
}

void SurfaceMaterial_SetSSS(float strength, float power) {
    SurfaceMaterial_SetSSSExt(strength, power, (Color){ 255, 122, 64, 255 }, 0.35f);
}

void SurfaceMaterial_SetSSSExt(float strength, float power, Color sssColor, float distortion) {
    if (!s_ready) return;
    Vector3 col = ColorToVec3(sssColor);
    SetShaderValue(s_shader, s_locSssStrength,   &strength,   SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locSssPower,      &power,      SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locSssColor,      &col,        SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locSssDistortion, &distortion, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sssStrength,   &strength,   SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sssPower,      &power,      SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sssColor,      &col,        SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sssDistortion, &distortion, SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_ClearSSS(void) {
    if (!s_ready) return;
    float zero = 0.0f;
    SetShaderValue(s_shader, s_locSssStrength, &zero, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady)
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sssStrength, &zero, SHADER_UNIFORM_FLOAT);
}

void SurfaceMaterial_SetAlphaCutoff(float cutoff) {
    if (!s_ready) return;
    if (s_locAlphaCutoff >= 0) SetShaderValue(s_shader, s_locAlphaCutoff, &cutoff, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady && s_skinnedLocs.alphaCutoff >= 0)
        SetShaderValue(s_skinnedShader, s_skinnedLocs.alphaCutoff, &cutoff, SHADER_UNIFORM_FLOAT);
}

void SurfaceMaterial_ClearAlphaCutoff(void) {
    SurfaceMaterial_SetAlphaCutoff(0.0f);
}

void SurfaceMaterial_SetSpecParams(float specStrength, float shininess) {
    if (!s_ready) return;
    if (s_locSpecStrength >= 0) SetShaderValue(s_shader, s_locSpecStrength, &specStrength, SHADER_UNIFORM_FLOAT);
    if (s_locShininess >= 0)    SetShaderValue(s_shader, s_locShininess,    &shininess,    SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        if (s_skinnedLocs.specStrength >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.specStrength, &specStrength, SHADER_UNIFORM_FLOAT);
        if (s_skinnedLocs.shininess >= 0)    SetShaderValue(s_skinnedShader, s_skinnedLocs.shininess,    &shininess,    SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_RestoreSpecDefaults(void) {
    SurfaceMaterial_SetSpecParams(0.30f, 48.0f);
}

void SurfaceMaterial_SetPBRParams(float roughness, float metallic, float clearcoat, float sheen, float stylizedWrap) {
    if (!s_ready) return;
    if (s_locPbrRoughness >= 0) SetShaderValue(s_shader, s_locPbrRoughness, &roughness,    SHADER_UNIFORM_FLOAT);
    if (s_locPbrMetallic  >= 0) SetShaderValue(s_shader, s_locPbrMetallic,  &metallic,     SHADER_UNIFORM_FLOAT);
    if (s_locPbrClearcoat >= 0) SetShaderValue(s_shader, s_locPbrClearcoat, &clearcoat,    SHADER_UNIFORM_FLOAT);
    if (s_locPbrSheen     >= 0) SetShaderValue(s_shader, s_locPbrSheen,     &sheen,        SHADER_UNIFORM_FLOAT);
    if (s_locPbrWrap      >= 0) SetShaderValue(s_shader, s_locPbrWrap,      &stylizedWrap, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        if (s_skinnedLocs.pbrRoughness >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrRoughness, &roughness,    SHADER_UNIFORM_FLOAT);
        if (s_skinnedLocs.pbrMetallic  >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrMetallic,  &metallic,     SHADER_UNIFORM_FLOAT);
        if (s_skinnedLocs.pbrClearcoat >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrClearcoat, &clearcoat,    SHADER_UNIFORM_FLOAT);
        if (s_skinnedLocs.pbrSheen     >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrSheen,     &sheen,        SHADER_UNIFORM_FLOAT);
        if (s_skinnedLocs.pbrWrap      >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrWrap,      &stylizedWrap, SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_RestorePBRDefaults(void) {
    SurfaceMaterial_SetPBRParams(0.62f, 0.0f, 0.0f, 0.18f, 0.32f);
}

void SurfaceMaterial_SetMetallicRoughnessMap(Texture2D mrTex) {
    if (!s_ready) return;
    float has = (mrTex.id != 0) ? 1.0f : 0.0f;
    if (mrTex.id != 0 && s_locMrTex >= 0) SetShaderValueTexture(s_shader, s_locMrTex, mrTex);
    if (s_locHasMrTex >= 0) SetShaderValue(s_shader, s_locHasMrTex, &has, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        if (mrTex.id != 0 && s_skinnedLocs.mrTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.mrTex, mrTex);
        if (s_skinnedLocs.hasMrTex >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.hasMrTex, &has, SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_ClearMetallicRoughnessMap(void) {
    SurfaceMaterial_SetMetallicRoughnessMap((Texture2D){0});
}

void SurfaceMaterial_SetWetness(float wetness) {
    if (!s_ready) return;
    if (s_locPbrWetness >= 0) SetShaderValue(s_shader, s_locPbrWetness, &wetness, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady && s_skinnedLocs.pbrWetness >= 0)
        SetShaderValue(s_skinnedShader, s_skinnedLocs.pbrWetness, &wetness, SHADER_UNIFORM_FLOAT);
}

void SurfaceMaterial_SetStudioLightRig(Camera3D camera, Vector3 keyToLight,
                                       Color keyColor, float keyIntensity,
                                       Color skyColor, Color groundColor,
                                       Color rimColor, float rimStrength, float rimPower) {
    if (!s_ready) return;
    Matrix worldFromShaderSpace = MatrixInvert(rlGetMatrixTransform());
    int tier = (int)GfxQuality_Get();
    if (tier < 2) tier = 2; // Ensure portrait spec/sheen always reads cleanly
    Vector3 L = Vector3Normalize(keyToLight);
    Vector3 key = Vector3Scale(ColorToVec3(keyColor), keyIntensity);
    Vector3 sky = ColorToVec3(skyColor);
    Vector3 gnd = ColorToVec3(groundColor);
    Vector3 rim = ColorToVec3(rimColor);
    Vector3 vp  = camera.position;
    float zero = 0.0f;

    if (s_locWorldFromShaderSpace >= 0) SetShaderValueMatrix(s_shader, s_locWorldFromShaderSpace, worldFromShaderSpace);
    SetShaderValue(s_shader, s_locQualityTier,     &tier, SHADER_UNIFORM_INT);
    SetShaderValue(s_shader, s_locSunToLight,      &L,    SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locSunColor,        &key,  SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locSky,             &sky,  SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locGround,          &gnd,  SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locViewPos,         &vp,   SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locRimColor,        &rim,  SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locRimStrength,     &rimStrength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locRimPower,        &rimPower,    SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locFogEnabled,      &zero, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locShadowEnabled,   &zero, SHADER_UNIFORM_FLOAT);

    // AAA Phase 3 — Bind Dynamic Sky IBL, Clustered Forward+ uniforms, and Ambient-Only GTAO
    IBL_BindToShader(s_shader, 0, 0);
    ClusteredLights_BindUniforms(s_shader);
    {
        Texture2D gtaoTex = GTAO_GetCurrentTexture();
        float gtaoOn = (GTAO_IsAmbientOnlyMode() && gtaoTex.id != 0) ? 1.0f : 0.0f;
        int sw = SceneTargets_GetWidth();
        int sh = SceneTargets_GetHeight();
        Vector2 screenInv = { (sw > 0) ? (1.0f / (float)sw) : 0.0f, (sh > 0) ? (1.0f / (float)sh) : 0.0f };
        if (s_locGtaoAmbientOnly >= 0) SetShaderValue(s_shader, s_locGtaoAmbientOnly, &gtaoOn, SHADER_UNIFORM_FLOAT);
        if (s_locGtaoScreenInv   >= 0) SetShaderValue(s_shader, s_locGtaoScreenInv,   &screenInv, SHADER_UNIFORM_VEC2);
        if (gtaoOn > 0.5f && s_locGtaoTex >= 0) SetShaderValueTexture(s_shader, s_locGtaoTex, gtaoTex);
        Texture2D csTex = ContactShadows_GetTexture();
        float csOn = (ContactShadows_IsActive() && csTex.id != 0) ? 1.0f : 0.0f;
        if (s_locCsEnabled   >= 0) SetShaderValue(s_shader, s_locCsEnabled,   &csOn, SHADER_UNIFORM_FLOAT);
        if (s_locCsScreenInv >= 0) SetShaderValue(s_shader, s_locCsScreenInv, &screenInv, SHADER_UNIFORM_VEC2);
        if (csOn > 0.5f && s_locCsTex >= 0) SetShaderValueTexture(s_shader, s_locCsTex, csTex);
        Texture2D ssrTex = SSR_GetTexture();
        float ssrOn = (SSR_IsActive() && ssrTex.id != 0) ? 1.0f : 0.0f;
        if (s_locSsrEnabled >= 0) SetShaderValue(s_shader, s_locSsrEnabled, &ssrOn, SHADER_UNIFORM_FLOAT);
        if (ssrOn > 0.5f && s_locSsrTex >= 0) SetShaderValueTexture(s_shader, s_locSsrTex, ssrTex);
        Texture2D ssgiTex = SSGI_GetTexture();
        float ssgiOn = (SSGI_IsActive() && ssgiTex.id != 0) ? 1.0f : 0.0f;
        if (s_locSsgiEnabled >= 0) SetShaderValue(s_shader, s_locSsgiEnabled, &ssgiOn, SHADER_UNIFORM_FLOAT);
        if (ssgiOn > 0.5f && s_locSsgiTex >= 0) SetShaderValueTexture(s_shader, s_locSsgiTex, ssgiTex);
        if (s_locGfxDebugView >= 0) {
            int dbgView = (int)GfxDebug_GetView();
            SetShaderValue(s_shader, s_locGfxDebugView, &dbgView, SHADER_UNIFORM_INT);
        }
    }

    if (s_skinnedReady) {
        IBL_BindToShader(s_skinnedShader, 0, 0);
        ClusteredLights_BindUniforms(s_skinnedShader);
        {
            Texture2D gtaoTex = GTAO_GetCurrentTexture();
            float gtaoOn = (GTAO_IsAmbientOnlyMode() && gtaoTex.id != 0) ? 1.0f : 0.0f;
            int sw = SceneTargets_GetWidth();
            int sh = SceneTargets_GetHeight();
            Vector2 screenInv = { (sw > 0) ? (1.0f / (float)sw) : 0.0f, (sh > 0) ? (1.0f / (float)sh) : 0.0f };
            if (s_skinnedLocs.gtaoAmbientOnly >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.gtaoAmbientOnly, &gtaoOn, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.gtaoScreenInv   >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.gtaoScreenInv,   &screenInv, SHADER_UNIFORM_VEC2);
            if (gtaoOn > 0.5f && s_skinnedLocs.gtaoTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.gtaoTex, gtaoTex);
            Texture2D csTex = ContactShadows_GetTexture();
            float csOn = (ContactShadows_IsActive() && csTex.id != 0) ? 1.0f : 0.0f;
            if (s_skinnedLocs.contactShadowEnabled   >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.contactShadowEnabled,   &csOn, SHADER_UNIFORM_FLOAT);
            if (s_skinnedLocs.contactShadowScreenInv >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.contactShadowScreenInv, &screenInv, SHADER_UNIFORM_VEC2);
            if (csOn > 0.5f && s_skinnedLocs.contactShadowTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.contactShadowTex, csTex);
            Texture2D ssrTex = SSR_GetTexture();
            float ssrOn = (SSR_IsActive() && ssrTex.id != 0) ? 1.0f : 0.0f;
            if (s_skinnedLocs.ssrEnabled >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.ssrEnabled, &ssrOn, SHADER_UNIFORM_FLOAT);
            if (ssrOn > 0.5f && s_skinnedLocs.ssrTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.ssrTex, ssrTex);
            Texture2D ssgiTex = SSGI_GetTexture();
            float ssgiOn = (SSGI_IsActive() && ssgiTex.id != 0) ? 1.0f : 0.0f;
            if (s_skinnedLocs.ssgiEnabled >= 0) SetShaderValue(s_skinnedShader, s_skinnedLocs.ssgiEnabled, &ssgiOn, SHADER_UNIFORM_FLOAT);
            if (ssgiOn > 0.5f && s_skinnedLocs.ssgiTex >= 0) SetShaderValueTexture(s_skinnedShader, s_skinnedLocs.ssgiTex, ssgiTex);
            if (s_skinnedLocs.gfxDebugView >= 0) {
                int dbgView = (int)GfxDebug_GetView();
                SetShaderValue(s_skinnedShader, s_skinnedLocs.gfxDebugView, &dbgView, SHADER_UNIFORM_INT);
            }
        }
        if (s_skinnedLocs.worldFromShaderSpace >= 0)
            SetShaderValueMatrix(s_skinnedShader, s_skinnedLocs.worldFromShaderSpace, worldFromShaderSpace);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.qualityTier,    &tier, SHADER_UNIFORM_INT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sunToLight,     &L,    SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sunColor,       &key,  SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.sky,            &sky,  SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.ground,         &gnd,  SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.viewPos,        &vp,   SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rimColor,       &rim,  SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rimStrength,    &rimStrength, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rimPower,       &rimPower,    SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.fogEnabled,     &zero, SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.shadowEnabled,  &zero, SHADER_UNIFORM_FLOAT);
    }
}

void SurfaceMaterial_RestoreStudioDefaults(void) {
    if (!s_ready) return;
    Vector3 rimColor = { 0.34f, 0.46f, 0.72f };
    float rimPower = 4.0f, rimStrength = 0.35f;
    SetShaderValue(s_shader, s_locRimColor,    &rimColor,    SHADER_UNIFORM_VEC3);
    SetShaderValue(s_shader, s_locRimPower,    &rimPower,    SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_shader, s_locRimStrength, &rimStrength, SHADER_UNIFORM_FLOAT);
    if (s_skinnedReady) {
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rimColor,    &rimColor,    SHADER_UNIFORM_VEC3);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rimPower,    &rimPower,    SHADER_UNIFORM_FLOAT);
        SetShaderValue(s_skinnedShader, s_skinnedLocs.rimStrength, &rimStrength, SHADER_UNIFORM_FLOAT);
    }
    SurfaceMaterial_RestoreSpecDefaults();
    SurfaceMaterial_RestorePBRDefaults();
    SurfaceMaterial_ClearAlphaCutoff();
    SurfaceMaterial_ClearAniso();
    SurfaceMaterial_ClearSSS();
}

void SurfaceMaterial_BeginShadowCast(Model model, Shader depthShader) {
    for (int i = 0; i < model.materialCount; i++) model.materials[i].shader = depthShader;
}

void SurfaceMaterial_EndShadowCast(Model model) {
    if (!s_ready) return;
    for (int i = 0; i < model.materialCount; i++) model.materials[i].shader = s_shader;
}

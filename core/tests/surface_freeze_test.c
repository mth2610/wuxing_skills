/* Headless Tier-2 test — Realistic Surface Freezing VFX (Radial & Path A -> B)
 * Verifies:
 *   1. surface_freeze.vs/.fs contract: VS_FinalOutput, VFX_ResolveBody,
 *      u_sceneTex refraction, u_iceNoise, sf_frostPatterns, zero GLSL 'f' suffixes,
 *      and zero commented-out include directives.
 *   2. Radial circular freeze: terrain & water conformity (waterMask), baked
 *      arrival field grows outward from center to perimeter, macro fractures
 *      carve crack SDF channel, clean lifecycle expiration.
 *   3. Path A -> B freeze: oriented OBB frame aligned to A -> B, monotonic
 *      longitudinal arrival (A < mid < B), curved waypoint pathPoints[] support.
 *   4. Preset, style, and universal inspector GetParams contract.
 */
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"

/* Extra raylib/raymath plain types & helpers for standalone headless Tier-2 test */
typedef struct {
    void *data;
    int width;
    int height;
    int mipmaps;
    int format;
} Image;
typedef struct { Vector3 position, target, up; float fovy; int projection; } Camera3D;

#define RAYMATH_H
#define SHADER_UNIFORM_FLOAT 0
#define SHADER_UNIFORM_VEC3  2
#define SHADER_UNIFORM_VEC4  3
#define SHADER_UNIFORM_INT   4
#define PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 7
#define TEXTURE_WRAP_REPEAT   0
#define TEXTURE_WRAP_CLAMP    1
#define TEXTURE_FILTER_BILINEAR  1
#define TEXTURE_FILTER_TRILINEAR 2

static inline float Clamp(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}
static inline float Vector3LengthSqr(Vector3 v) { return v.x*v.x + v.y*v.y + v.z*v.z; }
static inline Vector3 Vector3Subtract(Vector3 a, Vector3 b) {
    return (Vector3){ a.x - b.x, a.y - b.y, a.z - b.z };
}
static inline Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){ a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x };
}
static inline Vector3 Vector3Normalize(Vector3 v) {
    float l = sqrtf(Vector3LengthSqr(v));
    return (l > 1e-6f) ? (Vector3){ v.x / l, v.y / l, v.z / l } : (Vector3){ 0, 0, 0 };
}

/* Headless stubs for raylib / engine APIs used by vc_surface_freeze.inl */
static int g_snapshotRequests = 0;
static int g_updateTexCalls = 0;
static int g_noiseLoads = 0;
static int g_fieldLoads = 0;

static Shader ResourceManager_LoadShader(const char *vs, const char *fs) {
    (void)vs; (void)fs; return (Shader){ 0 };
}
static int GetShaderLocation(Shader s, const char *n) { (void)s; (void)n; return -1; }
static void SetShaderValue(Shader s, int l, const void *v, int t) { (void)s; (void)l; (void)v; (void)t; }
static void SetShaderValueTexture(Shader s, int l, Texture2D tex) { (void)s; (void)l; (void)tex; }
static void BeginShaderMode(Shader s) { (void)s; }
static void EndShaderMode(void) {}
static unsigned int rlGetShaderIdDefault(void) { return 1; }
static Texture2D LoadTextureFromImage(Image img) {
    g_fieldLoads++;
    Texture2D t = { 0 };
    t.id = 42;
    t.width = img.width;
    t.height = img.height;
    t.mipmaps = img.mipmaps;
    t.format = img.format;
    return t;
}
static Texture2D ResourceManager_LoadTextureVariant(const char *path, bool mip, int filter, int wrap) {
    g_noiseLoads++;
    if (!mip || filter != TEXTURE_FILTER_TRILINEAR || wrap != TEXTURE_WRAP_REPEAT) return (Texture2D){0};
    FILE *tile = fopen(path, "rb");
    if (!tile) return (Texture2D){0};
    fclose(tile);
    return (Texture2D){ .id = 43 };
}
static void SetTextureWrap(Texture2D t, int w) { (void)t; (void)w; }
static void SetTextureFilter(Texture2D t, int f) { (void)t; (void)f; }
static void UpdateTexture(Texture2D t, const void *pixels) { (void)t; (void)pixels; g_updateTexCalls++; }
static double GetTime(void) { return 1.0; }
static int GetScreenWidth(void) { return 1280; }
static int GetScreenHeight(void) { return 720; }

static void SceneTargets_RequestSceneSnapshot(void) { g_snapshotRequests++; }
static void SceneTargets_RequestDepth(void) {}
static void SceneTargets_RequestFullResolutionDepth(void) {}
static Texture2D SceneTargets_GetSceneSnapshotTexture(void) { return (Texture2D){ 0 }; }
static Texture2D SceneTargets_GetCurrentDepthTexture(void) { return (Texture2D){ 0 }; }
static Texture2D SceneTargets_GetDepthTexture(void) { return (Texture2D){ 0 }; }
static int SceneTargets_GetWidth(void) { return 1280; }
static int SceneTargets_GetHeight(void) { return 720; }

static Vector3 Environment_GetSunDirection(void) { return (Vector3){ -0.45f, -0.82f, -0.35f }; }
static Color Environment_GetSunColor(void) { return (Color){ 245, 248, 255, 255 }; }

static float g_stubGroundY = 0.0f;
static bool  g_stubHasWater = false;
static float g_stubWaterY = 0.0f;
static float g_stubWaterDepth = 0.0f;

static float MapManager_GetGroundHeightAt(float x, float z) {
    (void)x; (void)z;
    return g_stubGroundY;
}
static bool MapManager_GetWaterInfoAt(float x, float z, float *outY, float *outDepth) {
    (void)x; (void)z;
    if (outY) *outY = g_stubWaterY;
    if (outDepth) *outDepth = g_stubWaterDepth;
    return g_stubHasWater;
}

typedef int VFXRenderPass;
typedef int VFXSurfaceMode;
typedef struct { bool active; } VFXRenderScope;
#define VFX_RENDER_PASS_BODY 0
#define VFX_SURFACE_ALPHA 0
static VFXRenderScope VFXRender_BeginDraw(VFXRenderPass p, VFXSurfaceMode s, bool dw) {
    (void)p; (void)s; (void)dw; return (VFXRenderScope){ true };
}
static void VFXRender_EndDraw(VFXRenderScope *sc) { (void)sc; }

static void rlDisableBackfaceCulling(void) {}
static void rlEnableBackfaceCulling(void) {}
#define RL_CULL_FACE_FRONT 0
#define RL_CULL_FACE_BACK  1
static void rlSetCullFace(int mode) { (void)mode; }
static void rlDisableDepthTest(void) {}
static void rlEnableDepthTest(void) {}
static void rlDisableDepthMask(void) {}
static void rlEnableDepthMask(void) {}
static void rlSetTexture(unsigned int id) { (void)id; }
static void rlCheckRenderBatchLimit(int c) { (void)c; }
static void rlBegin(int m) { (void)m; }
static void rlEnd(void) {}
static void rlDrawRenderBatchActive(void) {}
static void rlColor4ub(unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    (void)r; (void)g; (void)b; (void)a;
}
static void rlNormal3f(float x, float y, float z) { (void)x; (void)y; (void)z; }
static void rlTexCoord2f(float u, float v) { (void)u; (void)v; }
static void rlVertex3f(float x, float y, float z) { (void)x; (void)y; (void)z; }
#define RL_QUADS 7

#define VC_SURFACE_FREEZE_TEST_STUBS 1
#include "core/composition/common/vc_params.h"

/* Pull minimal public declarations from visual_composer.h without dragging unrelated headers */
typedef enum VFX_SurfaceFreezeMode {
    VFX_SURFACE_FREEZE_MODE_RADIAL = 0,
    VFX_SURFACE_FREEZE_MODE_PATH_AB,
    VFX_SURFACE_FREEZE_MODE_COUNT
} VFX_SurfaceFreezeMode;

typedef enum VFX_SurfaceFreezeStyle {
    VFX_SURFACE_FREEZE_STYLE_NATURAL_GLAZE = 0,
    VFX_SURFACE_FREEZE_STYLE_BLACK_ICE,
    VFX_SURFACE_FREEZE_STYLE_HOARFROST_RIME,
    VFX_SURFACE_FREEZE_STYLE_PERMAFROST_CRUST,
    VFX_SURFACE_FREEZE_STYLE_SNOW_ICE,
    VFX_SURFACE_FREEZE_STYLE_COUNT
} VFX_SurfaceFreezeStyle;

typedef enum VFX_SurfaceFreezePreset {
    VFX_SURFACE_FREEZE_PRESET_RADIAL_GLAZE = 0,
    VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL,
    VFX_SURFACE_FREEZE_PRESET_RADIAL_BLACK_ICE,
    VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST,
    VFX_SURFACE_FREEZE_PRESET_PERMAFROST_FIELD,
    VFX_SURFACE_FREEZE_PRESET_SNOW_ICE,
    VFX_SURFACE_FREEZE_PRESET_COUNT
} VFX_SurfaceFreezePreset;

typedef struct VFX_SurfaceFreezeConfig {
    VFX_SurfaceFreezePreset preset;
    VFX_SurfaceFreezeMode   mode;
    VFX_SurfaceFreezeStyle  style;
    Vector3 source;
    Vector3 target;
    Vector3 pathPoints[16];
    int     pathPointCount;
    float   radius;
    float   pathWidth;
    float   iceThickness;
    float   frostDensity;
    float   crackDensity;
    float   dendriteJaggedness;
    float   refractionStrength;
    int     seed;
    float   spreadDuration;
    float   holdDuration;
    float   thawDuration;
    bool    linearSpread;
    Color   deepIceColor;
    Color   glazeTintColor;
    Color   rimeFrostColor;
    float   roughness;
    float   specularGain;
} VFX_SurfaceFreezeConfig;

/* Suppress duplicate includes inside vc_surface_freeze.inl */
#define VISUAL_COMPOSER_H
#define CORE_VFX_RENDER_H
#define VFX_RENDER_H
#define CORE_SCENE_TARGETS_H
#define SCENE_TARGETS_H
#define RESOURCE_MANAGER_H
#define MAP_MANAGER_H
#define ENVIRONMENT_SYSTEM_H
#define RLGL_H

#include "core/composition/water/vc_surface_freeze.inl"

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        printf("FAIL: %s\n", msg); \
        g_failures++; \
    } \
} while (0)

static bool ReadWholeFile(const char *path, char *buf, size_t maxBytes) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t n = fread(buf, 1, maxBytes - 1, f);
    buf[n] = '\0';
    fclose(f);
    return true;
}

static bool HasGlslFloatSuffix(const char *src) {
    for (size_t i = 1; src[i] != '\0'; ++i) {
        if (src[i] == 'f' && src[i - 1] >= '0' && src[i - 1] <= '9') {
            char next = src[i + 1];
            if (!(next >= 'a' && next <= 'z') && !(next >= 'A' && next <= 'Z') &&
                !(next >= '0' && next <= '9') && next != '_') {
                return true;
            }
        }
    }
    return false;
}

static bool HasCommentedInclude(const char *src) {
    const char *p = src;
    while ((p = strstr(p, "//")) != NULL) {
        const char *eol = strchr(p, '\n');
        const char *inc = strstr(p, "#include");
        if (inc && (!eol || inc < eol)) return true;
        p += 2;
    }
    return false;
}

static unsigned char SampleBakedChannel(float lu, float lv, float halfU, float halfV, int ch) {
    float u = (lu / (halfU * 2.0f)) + 0.5f;
    float v = (lv / (halfV * 2.0f)) + 0.5f;
    int ix = (int)Clamp(floorf(u * (float)VC_SF_FIELD_RES), 0.0f, (float)(VC_SF_FIELD_RES - 1));
    int iz = (int)Clamp(floorf(v * (float)VC_SF_FIELD_RES), 0.0f, (float)(VC_SF_FIELD_RES - 1));
    return s_sfrzBakeRgba[(iz * VC_SF_FIELD_RES + ix) * 4 + ch];
}

int main(void) {
    static char buf[65536];

    /* 1. Shader contracts */
    CHECK(ReadWholeFile("core/shaders/surface_freeze.vs", buf, sizeof(buf)),
          "surface_freeze.vs readable");
    CHECK(strstr(buf, "VS_FinalOutput") != NULL,
          "surface_freeze.vs calls VS_FinalOutput");
    CHECK(!HasGlslFloatSuffix(buf), "surface_freeze.vs has no GLSL 'f' float suffixes");
    CHECK(!HasCommentedInclude(buf), "surface_freeze.vs has no commented #include");

    CHECK(ReadWholeFile("core/shaders/surface_freeze.fs", buf, sizeof(buf)),
          "surface_freeze.fs readable");
    CHECK(strstr(buf, "VFX_ResolveBody") != NULL, "surface_freeze.fs uses VFX_ResolveBody");
    CHECK(strstr(buf, "u_sceneTex") != NULL && strstr(buf, "u_depthTex") != NULL &&
          strstr(buf, "u_iceNoise") != NULL,
          "surface_freeze.fs declares scene refraction, linear depth, and ice microstructure samplers");
    CHECK(strstr(buf, "sf_frostPatterns") != NULL && strstr(buf, "refract(") != NULL &&
          strstr(buf, "v_viewPos") != NULL,
          "surface_freeze.fs implements multi-scale frost patterns, Snell refraction, and 3D depth projection");
    CHECK(!HasGlslFloatSuffix(buf), "surface_freeze.fs has no GLSL 'f' float suffixes");
    CHECK(!HasCommentedInclude(buf), "surface_freeze.fs has no commented #include");
    SurfaceFreeze_EnsureGpuResources();
    SurfaceFreeze_EnsureGpuResources();
    CHECK(s_sfrzIceTex.id && g_noiseLoads == 1, "Prebaked repeating rime tile loads once");

    /* 2. Radial circular freeze: ground & water conformity + baked field invariants */
    VFX_SurfaceFreeze_KillAll();
    g_stubGroundY = 0.25f;
    g_stubHasWater = false;
    g_snapshotRequests = 0;

    int hRad = VFX_ComposeSurfaceFreezeRadial((Vector3){ 6.0f, 0.25f, 4.4f }, 3.0f, 0.80f, 2.0f);
    CHECK(hRad > 0, "VFX_ComposeSurfaceFreezeRadial returns valid handle");
    CHECK(VC_SurfaceFreeze_GetActiveCount() == 1, "Active count is 1 after radial spawn");
    CHECK(g_snapshotRequests > 0, "Spawn requests scene snapshot immediately");

    VC_SurfaceFreezeInstance *radInst = &s_sfrzInstances[0];
    CHECK(radInst->waterMask < 0.01f, "Ground radial freeze has waterMask ~ 0");
    CHECK(fabsf(radInst->centerY - 0.25f) < 0.002f, "Radial grid conforms to ground height");

    SurfaceFreeze_EnsureFieldTex(radInst->fieldSlot);
    SurfaceFreeze_UploadFieldSlot(radInst);
    SurfaceFreeze_UploadFieldSlot(radInst);
    CHECK(g_fieldLoads == 1 && g_updateTexCalls == 1, "Prewarmed field uploads only once across repeated draws");
    CHECK(!radInst->fieldDirty, "Radial field upload clears dirty flag");
    unsigned char arrCenter = SampleBakedChannel(0.0f, 0.0f, radInst->halfU, radInst->halfV, 0);
    unsigned char arrMid    = SampleBakedChannel(1.5f, 0.0f, radInst->halfU, radInst->halfV, 0);
    unsigned char arrCorner = SampleBakedChannel(radInst->halfU * 0.96f, radInst->halfV * 0.96f,
                                                 radInst->halfU, radInst->halfV, 0);
    unsigned char thkCenter = SampleBakedChannel(0.0f, 0.0f, radInst->halfU, radInst->halfV, 1);
    CHECK(arrCenter < arrMid, "Radial arrival increases outward (center < mid)");
    CHECK(arrCorner >= 250, "Outside radial perimeter stays unfrozen");
    CHECK(thkCenter > 180, "Radial frozen core has thick ice sheet");

    int carvedCracks = 0;
    for (int i = 0; i < VC_SF_FIELD_RES * VC_SF_FIELD_RES; i++) {
        if (s_sfrzBakeRgba[i * 4 + 2] > 60) carvedCracks++;
    }
    CHECK(carvedCracks > 400, "Radial bake carves tapered brittle glass fractures into crack channel");
    static unsigned char firstField[sizeof(s_sfrzBakeRgba)];
    memcpy(firstField, s_sfrzBakeRgba, sizeof(firstField));
    memset(s_sfrzBakeRgba, 0xff, sizeof(s_sfrzBakeRgba));
    radInst->fieldDirty = true;
    SurfaceFreeze_UploadFieldSlot(radInst);
    CHECK(memcmp(firstField, s_sfrzBakeRgba, sizeof(firstField)) == 0,
          "Every worker row and crack texel is deterministic after scratch reuse");

    /* Water surface conformity */
    g_stubHasWater = true;
    g_stubWaterY = 1.10f;
    g_stubWaterDepth = 0.85f;
    int hWater = VFX_ComposeSurfaceFreezeRadial((Vector3){ 2.0f, 0.0f, 2.0f }, 2.2f, 0.6f, 1.0f);
    CHECK(hWater > 0, "Water radial freeze spawns");
    CHECK(s_sfrzInstances[1].waterMask > 0.99f, "Water freeze detects waterMask ~ 1.0");
    CHECK(fabsf(s_sfrzInstances[1].centerY - 1.10f) < 0.002f,
          "Water freeze conforms to water surface Y");

    /* 3. Path A -> B freeze: oriented OBB, monotonic A -> B arrival, curved waypoints */
    VFX_SurfaceFreeze_KillAll();
    g_stubHasWater = false;
    g_stubGroundY = 0.0f;

    Vector3 ptA = { 2.0f, 0.0f, 1.0f };
    Vector3 ptB = { 8.0f, 0.0f, 4.0f };
    int hPath = VFX_ComposeSurfaceFreezePath(ptA, ptB, 1.1f, 1.0f, 2.5f);
    CHECK(hPath > 0, "VFX_ComposeSurfaceFreezePath returns valid handle");
    VC_SurfaceFreezeInstance *pathInst = &s_sfrzInstances[0];
    CHECK(pathInst->config.mode == VFX_SURFACE_FREEZE_MODE_PATH_AB, "Path freeze uses PATH_AB mode");
    CHECK(pathInst->halfU > pathInst->halfV, "Path OBB is elongated along A -> B axis");
    CHECK(pathInst->spineCount >= 2, "Path freeze builds polyline spine");

    SurfaceFreeze_UploadFieldSlot(pathInst);
    Vector2 uvA   = pathInst->spineUV[0];
    Vector2 uvMid = pathInst->spineUV[pathInst->spineCount / 2];
    Vector2 uvB   = pathInst->spineUV[pathInst->spineCount - 1];
    unsigned char arrA = SampleBakedChannel(uvA.x, uvA.y, pathInst->halfU, pathInst->halfV, 0);
    unsigned char arrM = SampleBakedChannel(uvMid.x, uvMid.y, pathInst->halfU, pathInst->halfV, 0);
    unsigned char arrB = SampleBakedChannel(uvB.x, uvB.y, pathInst->halfU, pathInst->halfV, 0);
    CHECK(arrA < arrM && arrM < arrB, "Path A -> B arrival progresses monotonically (A < mid < B)");
    CHECK(arrA < 40 && arrB < 245, "Point A starts early and Point B freezes before spread end");

    /* Curved multi-waypoint pathPoints[] */
    VFX_SurfaceFreezeConfig curveCfg = VFX_SurfaceFreeze_DefaultConfig();
    VFX_SurfaceFreeze_ApplyPreset(&curveCfg, VFX_SURFACE_FREEZE_PRESET_PATH_HOARFROST);
    curveCfg.pathPoints[0] = (Vector3){ 0.0f, 0.0f, 0.0f };
    curveCfg.pathPoints[1] = (Vector3){ 2.5f, 0.0f, 1.8f };
    curveCfg.pathPoints[2] = (Vector3){ 5.5f, 0.0f, 0.4f };
    curveCfg.pathPointCount = 3;
    int hCurve = VFX_ComposeSurfaceFreeze(&curveCfg);
    CHECK(hCurve > 0 && s_sfrzInstances[1].spineCount == 3, "Curved pathPoints[] waypoints preserved");

    curveCfg.pathPointCount = 20;
    for (int i = 0; i < 16; ++i) curveCfg.pathPoints[i] = (Vector3){(float)i,0,0};
    VFX_ComposeSurfaceFreeze(&curveCfg);
    CHECK(s_sfrzInstances[2].spineCount == 16, "Oversized paths stop at the public array capacity");
    int uploads = g_updateTexCalls, loads = g_fieldLoads;
    SurfaceFreeze_UploadFieldSlot(&s_sfrzInstances[2]);
    CHECK(s_sfrzFields[2].tex.id && g_updateTexCalls == uploads && g_fieldLoads == loads + 1,
          "Cold slot receives a single initial upload");
    for (int i = 0; i < VC_SF_FIELD_SLOTS; ++i) VFX_ComposeSurfaceFreeze(&curveCfg);
    CHECK(VC_SurfaceFreeze_GetActiveCount() == VC_SF_FIELD_SLOTS, "Evicted fields no longer remain active");
    for (int i = 0; i < VC_SF_MAX_INSTANCES; ++i) {
        const VC_SurfaceFreezeInstance *inst = &s_sfrzInstances[i];
        if (inst->active) {
            CHECK(inst->fieldSlot >= 0 && inst->fieldSlot < VC_SF_FIELD_SLOTS &&
                  s_sfrzFields[inst->fieldSlot].ownerId == inst->id, "Overlapping casts keep distinct fields");
        }
    }

    /* 4. Lifecycle expiration */
    for (int step = 0; step < 400; step++) {
        VC_SurfaceFreeze_Update(0.02f); /* 8.0s > max totalLife */
    }
    CHECK(VC_SurfaceFreeze_GetActiveCount() == 0, "All surface freeze instances expire cleanly");

    /* 5. Presets, styles, and inspector GetParams */
    VFX_SurfaceFreezeConfig pCfg = VFX_SurfaceFreeze_DefaultConfig();
    VFX_ParamDef params[32];
    int nParams = VFX_SurfaceFreeze_GetParams(&pCfg, params, 32);
    CHECK(nParams >= 12, "VFX_SurfaceFreeze_GetParams exposes full inspector suite");
    CHECK(params[0].enumCount == VFX_SURFACE_FREEZE_PRESET_COUNT &&
          !strcmp(params[0].enumNames[VFX_SURFACE_FREEZE_PRESET_SNOW_ICE], "SNOW ICE") &&
          params[2].enumCount == VFX_SURFACE_FREEZE_STYLE_COUNT &&
          !strcmp(params[2].enumNames[VFX_SURFACE_FREEZE_STYLE_SNOW_ICE], "SNOW ICE"),
          "Snow Ice appears in both inspector selectors");
    VFX_SurfaceFreeze_ApplyPreset(&pCfg, VFX_SURFACE_FREEZE_PRESET_SNOW_ICE);
    CHECK(pCfg.mode == VFX_SURFACE_FREEZE_MODE_RADIAL &&
          pCfg.style == VFX_SURFACE_FREEZE_STYLE_SNOW_ICE &&
          pCfg.rimeFrostColor.r >= 245 && pCfg.glazeTintColor.r >= 200 &&
          pCfg.glazeTintColor.b > pCfg.glazeTintColor.r, "White powder covers pale blue radial ice");
    VFX_SurfaceFreeze_ApplyPreset(&pCfg, VFX_SURFACE_FREEZE_PRESET_PATH_FROST_TRAIL);
    pCfg.pathPointCount = 3;
    pCfg.pathPoints[1] = (Vector3){2.5f, 0.0f, 1.8f};
    pCfg.linearSpread = true;
    pCfg.spreadDuration = 0.32f;
    VFX_SurfaceFreeze_ApplyStyle(&pCfg, VFX_SURFACE_FREEZE_STYLE_SNOW_ICE);
    CHECK(pCfg.mode == VFX_SURFACE_FREEZE_MODE_PATH_AB && pCfg.pathPointCount == 3 &&
          pCfg.pathPoints[1].z == 1.8f && pCfg.linearSpread && pCfg.spreadDuration == 0.32f &&
          pCfg.style == VFX_SURFACE_FREEZE_STYLE_SNOW_ICE, "Snow Ice preserves curved skill paths and timing");
    for (int p = 0; p < VFX_SURFACE_FREEZE_PRESET_COUNT; p++) {
        VFX_SurfaceFreeze_ApplyPreset(&pCfg, (VFX_SurfaceFreezePreset)p);
        CHECK(VFX_SurfaceFreezePreset_Name((VFX_SurfaceFreezePreset)p) != NULL, "Preset name valid");
    }
    for (int s = 0; s < VFX_SURFACE_FREEZE_STYLE_COUNT; s++) {
        VFX_SurfaceFreeze_ApplyStyle(&pCfg, (VFX_SurfaceFreezeStyle)s);
        CHECK(VFX_SurfaceFreezeStyle_Name((VFX_SurfaceFreezeStyle)s) != NULL, "Style name valid");
    }

    printf("surface_freeze_test: %d/%d checks passed\n", g_checks - g_failures, g_checks);
    return g_failures ? 1 : 0;
}

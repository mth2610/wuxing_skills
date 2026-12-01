/* Headless regression test for P2 Volumetric Fog upgrades:
 * - P2.0: Mali textureLod, ShaderPreprocessor_Load, !atmos.enabled local volume visibility,
 *         FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE
 * - P2.1: FogCarver static pool, envelopes, CPU path-tube tessellation, MotionFields carver merge
 * - P2.2: FogVolume_SetAdvection sidecar & dual-phase warp contract
 * - P2.3: FogVolume_SetOptics sidecar & small-tau Beer-Lambert Phi(tau) Taylor limit (pure emission)
 * - Uniform budget guard (< 160 RLVK_MAX_SHADER_UNIFORMS)
 */
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "raylib.h"
#ifndef LOG_INFO
#define LOG_INFO 3
#define LOG_WARNING 4
#endif
#ifndef CAMERA_PERSPECTIVE
#define CAMERA_PERSPECTIVE 0
#define CAMERA_ORTHOGRAPHIC 1
#endif
#ifndef WHITE
#define WHITE ((Color){255,255,255,255})
#endif
#ifndef TEXTURE_FILTER_BILINEAR
#define TEXTURE_FILTER_BILINEAR 1
#define TEXTURE_WRAP_REPEAT 0
#define SHADER_UNIFORM_FLOAT 0
#define SHADER_UNIFORM_VEC2 1
#define SHADER_UNIFORM_VEC3 2
#define SHADER_UNIFORM_VEC4 3
#define SHADER_UNIFORM_INT 4
#endif
typedef struct Sound { int dummy; } Sound;
typedef struct Font { int dummy; } Font;
typedef struct Model { int dummy; } Model;
typedef struct ModelAnimation { int boneCount; int frameCount; } ModelAnimation;
typedef struct Camera3D { Vector3 position; Vector3 target; Vector3 up; float fovy; int projection; } Camera3D;
static inline void SetTextureFilter(Texture2D t, int f) { (void)t;(void)f; }
static inline void SetTextureWrap(Texture2D t, int w) { (void)t;(void)w; }
static inline int GetShaderLocation(Shader s, const char *n) { (void)s;(void)n; return -1; }
static inline void SetShaderValue(Shader s, int l, const void *v, int t) { (void)s;(void)l;(void)v;(void)t; }
static inline void rlActiveTextureSlot(int slot) { (void)slot; }
static inline void rlEnableTexture(unsigned int id) { (void)id; }
static inline float Vector3DotProduct(Vector3 a, Vector3 b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static inline float Vector3LengthSqr(Vector3 v) { return Vector3DotProduct(v, v); }
static inline float Vector3Length(Vector3 v) { return sqrtf(Vector3LengthSqr(v)); }
static inline Vector3 Vector3Scale(Vector3 v, float s) { return (Vector3){v.x*s, v.y*s, v.z*s}; }
static inline Vector3 Vector3Add(Vector3 a, Vector3 b) { return (Vector3){a.x+b.x, a.y+b.y, a.z+b.z}; }
static inline Vector3 Vector3Subtract(Vector3 a, Vector3 b) { return (Vector3){a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vector3 Vector3Lerp(Vector3 a, Vector3 b, float t) { return (Vector3){a.x+(b.x-a.x)*t, a.y+(b.y-a.y)*t, a.z+(b.z-a.z)*t}; }
static inline Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) { return (Vector3){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
static inline Vector3 Vector3Normalize(Vector3 v) { float l = Vector3Length(v); return l > 1e-6f ? Vector3Scale(v, 1.0f/l) : (Vector3){0,0,0}; }
static inline float Vector3DistanceSqr(Vector3 a, Vector3 b) { return Vector3LengthSqr(Vector3Subtract(a, b)); }
static inline float Vector3Distance(Vector3 a, Vector3 b) { return sqrtf(Vector3DistanceSqr(a, b)); }
static inline Vector3 Vector3Negate(Vector3 v) { return (Vector3){-v.x, -v.y, -v.z}; }

#include "core/motion/motion_fields.h"
#include "environment/wind/wind_system.h"
#include "environment/environment_system.h"

/* Minimal stubs for standalone compilation of environment_system.c + motion_fields.c */
void TraceLog(int level, const char *text, ...) { (void)level; (void)text; }
int GetRandomValue(int lo, int hi) { (void)hi; return lo; }
bool IsKeyPressed(int key) { (void)key; return false; }
bool IsKeyDown(int key) { (void)key; return false; }
void Wind_SetMotionAirflow(const VorticleData *a, int count) { (void)a; (void)count; }
const ForceField *WindZone_GetField(void) { return NULL; }
Vector3 Wind_EvaluateVelocity(Vector3 p, float t) { (void)p; (void)t; return (Vector3){0}; }
Vector3 Wind_EvaluateBackgroundVelocity(Vector3 p, float t) { (void)p; (void)t; return (Vector3){0}; }
void Wind_AddVorticle(Vector3 p, float r, float s, float l) { (void)p;(void)r;(void)s;(void)l; }
void Wind_Update(float dt) { (void)dt; }
void Weather_Init(void) {}
void Weather_Update(float dt) { (void)dt; }
void Weather_ResetImmediate(void) {}
Vector3 ForceField_Evaluate(const ForceField *f, Vector3 p, Vector3 v, float t, Vector3 ao, Vector3 ad) { (void)f;(void)p;(void)v;(void)t;(void)ao;(void)ad; return (Vector3){0}; }
Vector3 Noise_Curl3DWeightedDifferences(Vector3 q, float step, Vector3 pw, Vector3 nw) { (void)q;(void)step;(void)pw;(void)nw; return (Vector3){0}; }
Vector3 Wind_EvaluateVorticleVelocity(const VorticleData *v, Vector3 p, float t) { (void)v;(void)p;(void)t; return (Vector3){0}; }
WindMacroConfig Wind_GetMacro(void) { return (WindMacroConfig){0}; }
float Weather_GetRainIntensity(void) { return 0.0f; }
float Weather_GetSnowIntensity(void) { return 0.0f; }
float Weather_GetStormIntensity(void) { return 0.0f; }
bool EnvShadow_IsEnabled(void) { return false; }
void EnvShadow_SetSunDirection(Vector3 d) { (void)d; }
void EnvShadow_InvalidateStaticCache(void) {}
void PostFX_SetMapProfile(const void *p) { (void)p; }
Shader ResourceManager_LoadShader(const char *v, const char *f) { (void)v;(void)f; return (Shader){0}; }
Texture2D ResourceManager_LoadTexture(const char *p) { (void)p; return (Texture2D){0}; }
void Tuning_RegisterFloat(const char *n, float *p, float d) { (void)n; if (p) *p = d; }
void MapProp_SetSnow(float s) { (void)s; }
void MapProp_SetWetness(float w) { (void)w; }

#include "core/motion/motion_fields.c"
#include "environment/environment_system.c"

static int s_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) printf("[PASS] %s\n", msg); \
    else { fprintf(stderr, "[FAIL] %s\n", msg); s_fail++; } \
} while (0)

static float CpuPhiTau(float tau) {
    float t = tau > 0.0f ? tau : 0.0f;
    return (t < 0.001f) ? (1.0f - 0.5f * t + (t * t) / 6.0f) : ((1.0f - expf(-t)) / t);
}

static int CountUniformDecls(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char line[512];
    int count = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, "uniform ") != NULL) ++count;
    }
    fclose(f);
    return count;
}

static bool FileContains(const char *path, const char *needle) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = (char *)malloc((size_t)n + 1);
    if (!buf) { fclose(f); return false; }
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    buf[got] = '\0';
    bool found = strstr(buf, needle) != NULL;
    free(buf);
    return found;
}

int main(void) {
    MotionFields_Reset();
    FogVolume_ClearAll();

    /* 1. Transient fog volume automatically opts out of player focus hole */
    int vid = FogVolume_SpawnTransient((Vector3){5.0f, 1.0f, 5.0f}, 3.0f, WHITE, 0.25f, 2.0f);
    CHECK(vid > 0, "FogVolume_SpawnTransient creates valid handle");
    CHECK((FogVolume_GetFlags(vid) & FOG_VOL_FLAG_IGNORE_FOCUS_CLEARANCE) != 0,
          "Transient skill fog volume sets IGNORE_FOCUS_CLEARANCE");

    /* 2. Advection & Optics sidecars */
    FogVolumeAdvection adv = { .mode = FOG_ADVECT_THERMAL_PLUME, .speed = 2.5f, .noiseScale = 0.4f, .strength = 0.75f, .axis = {0, 1, 0} };
    CHECK(FogVolume_SetAdvection(vid, &adv), "FogVolume_SetAdvection succeeds");
    FogVolumeAdvection advOut = {0};
    CHECK(FogVolume_GetAdvection(vid, &advOut) && advOut.mode == FOG_ADVECT_THERMAL_PLUME && fabsf(advOut.strength - 0.75f) < 1e-4f,
          "FogVolume_GetAdvection round-trips");

    FogVolumeOptics opt = {
        .scatteringAlbedo = 0.4f,
        .absorptionScale = 0.6f,
        .emissionColor = { 3.5f, 1.2f, 0.2f },
        .emissionIntensity = 2.0f,
        .phaseG = 0.7f,
        .emissionProfile = FOG_EMIT_TEMPERATURE,
        .lifetimeFadeEmission = true
    };
    CHECK(FogVolume_SetOptics(vid, &opt), "FogVolume_SetOptics succeeds");
    FogVolumeOptics optOut = {0};
    CHECK(FogVolume_GetOptics(vid, &optOut) && optOut.emissionProfile == FOG_EMIT_TEMPERATURE && fabsf(optOut.emissionColor.x - 3.5f) < 1e-4f,
          "FogVolume_GetOptics preserves HDR emission > 1.0");

    /* 3. Small-tau Beer-Lambert Phi(tau) accuracy & pure emission at sigma_t == 0 */
    CHECK(fabsf(CpuPhiTau(0.0f) - 1.0f) < 1e-6f && isfinite(CpuPhiTau(0.0f)),
          "Phi(0) == 1.0 without 0/0 NaN (pure emissive media)");
    CHECK(fabs((double)CpuPhiTau(0.0005f) - (1.0 - exp(-0.0005)) / 0.0005) < 1e-6,
          "Phi(tau) Taylor limit matches double-precision analytic formula within 1e-6");
    CHECK(fabsf(CpuPhiTau(0.001f) - CpuPhiTau(0.0009999f)) < 1e-4f,
          "Phi(tau) is continuous across Taylor cutoff");

    /* 4. FogCarver pool, path-tube tessellation, and MotionFields carver merge */
    Vector3 path[4] = { {0, 1, 0}, {2, 1, 0}, {4, 1, 1}, {6, 1, 2} };
    FogCarverDesc cdesc = {
        .shape = FOG_CARVER_PATH_TUBE,
        .start = path[0],
        .radius = 0.9f,
        .strength = 0.85f,
        .softness = 0.3f,
        .rimCompression = 0.5f,
        .rimWidth = 0.5f,
        .duration = 1.0f,
        .attackSec = 0.1f,
        .fadeSec = 0.2f,
        .pathPoints = path,
        .pathPointCount = 4
    };
    int cid = FogCarver_Create(&cdesc);
    CHECK(cid > 0 && FogCarver_GetActiveCount() == 1, "FogCarver_Create registers path-tube carver");

    /* Also spawn a spherical pressure wave in MotionFields and tick */
    MotionFieldHandle mh = MotionFields_SpawnPressureWave((Vector3){3, 1, 3}, 12.0f, 0.5f, 100.0f, 10.0f, 1.0f, 0.05f, 0.2f, MOTION_RECEIVER_ALL);
    CHECK(mh != MOTION_FIELD_INVALID, "MotionFields pressure wave created");
    MotionFields_Update(0.2f);
    Environment_Update(0.2f);

    Vector4 ca[8], cb[8], cc[8], cd[8];
    int packed = FogCarver_CollectGpu((Vector3){0, 2, -5}, (Vector3){0, 0, 1}, 80.0f, ca, cb, cc, cd, 8);
    CHECK(packed >= 4, "FogCarver_CollectGpu merges 3 tessellated path capsules + 1 MotionField pressure-wave carver");

    /* Expire carver */
    Environment_Update(1.0f);
    CHECK(FogCarver_GetActiveCount() == 0, "Transient FogCarver expires cleanly");

    /* 5. Shader uniform budget & Mali textureLod guards */
    int volUniforms = CountUniformDecls("environment/volumetric/shaders/volumetric_fog.fs");
    int hfUniforms  = CountUniformDecls("environment/volumetric/shaders/height_fog.fs");
    CHECK(volUniforms > 0 && volUniforms < 120, "volumetric_fog.fs uniform count well within RLVK_MAX_SHADER_UNIFORMS (160)");
    CHECK(hfUniforms > 0 && hfUniforms < 120, "height_fog.fs uniform count well within RLVK_MAX_SHADER_UNIFORMS (160)");
    CHECK(FileContains("environment/volumetric/shaders/volumetric_fog.fs", "textureLod(shadowMap"),
          "volumetric_fog.fs uses Mali-safe textureLod for divergent shadow reads");
    CHECK(FileContains("environment/volumetric/shaders/volumetric_composite.fs", "textureLod(u_fullResDepthTex"),
          "volumetric_composite.fs uses Mali-safe textureLod for bilateral depth reads");
    CHECK(FileContains("environment/volumetric/volumetric_fog.c", "ShaderPreprocessor_Load"),
          "volumetric_fog.c loads shaders through ShaderPreprocessor_Load");

    FogVolume_ClearAll();
    MotionFields_Reset();
    printf("volumetric_fog_upgrade_test: %s\n", s_fail == 0 ? "PASS" : "FAIL");
    return s_fail ? 1 : 0;
}

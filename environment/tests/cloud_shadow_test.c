/* Standalone arithmetic/lifecycle test using production environment code.
 * cc -std=c99 -I. -Icore/tests/stubs environment/tests/cloud_shadow_test.c
 *    -lm -o /tmp/wuxing_cloud_test && /tmp/wuxing_cloud_test
 */
#include <stdbool.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "raylib.h"
typedef struct Camera3D { Vector3 position, target, up; float fovy; int projection; } Camera3D;
#define LOG_INFO 3
#define LOG_WARNING 4
#define TraceLog(...) ((void)0)
#include "environment/wind/wind_system.h"

static WindMacroConfig testWind;
static unsigned int textureLoads;
static bool failTexture;
WindMacroConfig Wind_GetMacro(void) { return testWind; }
#define RESOURCE_MANAGER_H
Texture2D ResourceManager_LoadTexture(const char *path) {
    (void)path;
    textureLoads++;
    return (Texture2D){ .id = failTexture ? 0 : 1, .width = 64, .height = 64 };
}
#define TEXTURE_FILTER_BILINEAR 1
#define TEXTURE_WRAP_REPEAT 0
static void SetTextureFilter(Texture2D texture, int filter) { (void)texture; (void)filter; }
static void SetTextureWrap(Texture2D texture, int wrap) { (void)texture; (void)wrap; }
#define SHADER_UNIFORM_VEC4 0
#define SHADER_UNIFORM_VEC2 1
#define SHADER_UNIFORM_INT 2
static unsigned int locationQueries;
static int GetShaderLocation(Shader shader, const char *name) { (void)shader; (void)name; locationQueries++; return 0; }
static void SetShaderValue(Shader shader, int location, const void *value, int type) { (void)shader; (void)location; (void)value; (void)type; }
static Vector3 Vector3Add(Vector3 a, Vector3 b) { return (Vector3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static Vector3 Vector3Scale(Vector3 a, float s) { return (Vector3){a.x*s,a.y*s,a.z*s}; }
static float Vector3DotProduct(Vector3 a, Vector3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static Vector3 Vector3CrossProduct(Vector3 a, Vector3 b) {
    return (Vector3){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static Vector3 Vector3Normalize(Vector3 v) {
    float length = sqrtf(v.x*v.x + v.y*v.y + v.z*v.z);
    if (length > 0) { v.x /= length; v.y /= length; v.z /= length; }
    return v;
}
static Vector3 Vector3Lerp(Vector3 a, Vector3 b, float t) {
    return (Vector3){ a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t };
}
static float Vector3Length(Vector3 v) {
    return sqrtf(v.x*v.x + v.y*v.y + v.z*v.z);
}
static float Vector3DistanceSqr(Vector3 a, Vector3 b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx*dx + dy*dy + dz*dz;
}
void Weather_Init(void) {}
void Weather_Update(float dt) { (void)dt; }
Vector3 Wind_EvaluateBackgroundVelocity(Vector3 pos, float time) {
    (void)pos; (void)time; return (Vector3){0};
}
#include "core/motion/motion_fields.h"
void MotionFields_SampleSpatialBodyAtOffset(Vector3 p, Vector3 v, const BodyPhysicalProperties *b,
    const MediumProperties *m, const ReceiverConstraints *c, float dt, float offset,
    unsigned int mask, MotionReceiver *r, FieldSample *out) {
    (void)p;(void)v;(void)b;(void)m;(void)c;(void)dt;(void)offset;(void)mask;(void)r;
    if (out) *out = (FieldSample){0};
}
int MotionFields_CollectFogCarvers(MotionFogCarverDesc *outCarvers, int maxCount) {
    (void)outCarvers; (void)maxCount; return 0;
}
float MapManager_GetGroundHeightAt(float x, float z) { (void)x; (void)z; return 0; }
bool MapManager_GetWaterInfoAt(float x, float z, float *surface, float *depth) {
    (void)x; (void)z; (void)surface; (void)depth;
    return false;
}
#define RL_TRIANGLES 0
#define RL_QUADS 1
#define rlBegin(...) ((void)0)
#define rlEnd(...) ((void)0)
#define rlSetTexture(...) ((void)0)
#define rlDrawRenderBatchActive(...) ((void)0)
#define rlDisableDepthTest(...) ((void)0)
#define rlDisableDepthMask(...) ((void)0)
#define rlDisableBackfaceCulling(...) ((void)0)
#define rlEnableDepthTest(...) ((void)0)
#define rlEnableDepthMask(...) ((void)0)
#define rlEnableBackfaceCulling(...) ((void)0)
#define rlColor4ub(...) ((void)0)
#define rlVertex3f(...) ((void)0)
#define rlActiveTextureSlot(...) ((void)0)
#define rlEnableTexture(...) ((void)0)
#include "environment/environment_system.c"

static bool near(float a, float b) { return fabsf(a-b) < 0.00001f; }

static void testRiverLayer(void) {
    const AtmosphereProfile previous = Environment_GetAtmosphereProfile();
    const EnvFogConfig fog = {
        .start = 24.0f, .end = 1400.0f, .enabled = true,
        .density = 0.00235f, .color = {161, 186, 201, 255}
    };
    AtmosphereProfile river = Environment_DeriveRiverAtmosphere(fog, 1.58f, 1.15f);
    assert(near(river.density.baseAltitude, 1.15f));
    assert(near(river.density.layerAltitude, 2.10f));
    assert(near(river.density.baseDensity, fog.density));
    assert(river.density.enableSigmoidLayer && river.density.layerVariation > 0.0f);
    Environment_SetAtmosphereProfile(&river);
    unsigned int version = Environment_GetFrameLighting().version;
    Environment_SetAtmosphereProfile(&river);
    assert(Environment_GetFrameLighting().version == version);

    // No local volume is needed for bank drift. Removing a temporary
    // volume must leave the persistent layer in place.
    testWind.baseDirection = (Vector3){2.0f, 0.0f, -1.0f};
    Environment_Update(0.25f);
    assert(near(FogVolume_GetWindTravel().x, 0.5f));
    int local = FogVolume_Create(&(LocalFogVolume){
        .shape = FOG_SHAPE_SPHERE, .extents = {1,1,1}, .density = 0.01f
    });
    assert(local > 0);
    FogVolume_Destroy(local);
    assert(near(FogVolume_GetWindTravel().x, 0.5f));
    FogVolume_ClearAll();
    testWind.baseDirection = (Vector3){-1.0f, 0.0f, 0.0f};
    Environment_Update(0.25f);
    assert(near(FogVolume_GetWindTravel().x, 0.25f));
    assert(near(FogVolume_GetWindTravel().y, -0.25f));
    assert(Environment_DeriveAtmosphere(fog, 1.58f).density.layerVariation == 0.0f);

    river.density.layerVariation = NAN;
    Environment_SetAtmosphereProfile(&river);
    assert(Environment_GetFrameLighting().version == version + 1);
    assert(Environment_GetAtmosphereProfile().density.layerVariation == 0.0f);
    Environment_Update(0.25f);
    assert(FogVolume_GetWindTravel().x == 0.0f);
    river.density.layerVariation = 2.0f;
    Environment_SetAtmosphereProfile(&river);
    assert(Environment_GetAtmosphereProfile().density.layerVariation == 1.0f);

    EnvLightingPreset presets[2] = {
        {.fog = fog, .atmosphere = river}, {.fog = fog, .atmosphere = river}
    };
    presets[0].atmosphere.density.layerVariation = 0.0f;
    Environment_SetTimeOfDayPresets(presets, (float[]){0.0f, 0.5f}, 2);
    Environment_SetTimeOfDay(0.25f);
    assert(near(Environment_GetAtmosphereProfile().density.layerVariation, 0.5f));
    Environment_SetTimeOfDayPresets(NULL, NULL, 0);
    Environment_SetAtmosphereProfile(&previous);
}

int main(void) {
    Environment_Init();
    assert(near(Environment_GetSunIntensity(), 1.0f));
    Color sunTint = Environment_GetSunColor();
    Color originalAmbient = Environment_GetAmbientColor();
    unsigned int sunVersion = Environment_GetFrameLighting().version;
    Environment_SetSunIntensity(3.2f);
    assert(near(Environment_GetFrameLighting().sunIntensity, 3.2f));
    assert(Environment_GetFrameLighting().version == sunVersion + 1);
    assert(Environment_GetSunColor().r == sunTint.r);
    assert(Environment_GetAmbientColor().r == originalAmbient.r);
    Environment_SetSunIntensity(3.2f);
    assert(Environment_GetFrameLighting().version == sunVersion + 1);
    Environment_SetSunIntensity(-2.0f);
    assert(Environment_GetSunIntensity() == 0.0f);
    Environment_SetSunIntensity(100.0f);
    assert(Environment_GetSunIntensity() == 64.0f);
    Environment_SetSunIntensity(NAN);
    assert(Environment_GetSunIntensity() == 1.0f);
    Environment_SetSunIntensity(INFINITY);
    assert(Environment_GetSunIntensity() == 1.0f);
    // Hemisphere lighting must preserve night darkness and configured color,
    // including a bright sky clamp without lifting the ground hemisphere.
    Environment_SetAmbientColor((Color){ 0, 0, 0, 255 });
    Color sky = Environment_GetSkyAmbient();
    Color ground = Environment_GetGroundAmbient();
    assert(sky.r == 0 && sky.g == 0 && sky.b == 0);
    assert(ground.r == 0 && ground.g == 0 && ground.b == 0);
    Environment_SetAmbientColor((Color){ 80, 100, 120, 255 });
    sky = Environment_GetSkyAmbient();
    ground = Environment_GetGroundAmbient();
    assert(sky.r == 100 && sky.g == 125 && sky.b == 162);
    assert(ground.r == 44 && ground.g == 45 && ground.b == 48);
    Environment_SetAmbientColor((Color){ 240, 240, 240, 255 });
    sky = Environment_GetSkyAmbient();
    ground = Environment_GetGroundAmbient();
    assert(sky.r == 255 && sky.g == 255 && sky.b == 255);
    assert(ground.r < 140 && ground.g < 120 && ground.b < 110);
    assert(Environment_GetCloudShadowFrame().uvTransform.w == 0);
    assert(textureLoads == 0);
    EnvCloudShadowConfig config = {
        .enabled = true, .strength = .12f, .worldSize = 96,
        .planeHeight = 80, .coverage = .48f, .softness = .16f, .windSpeedScale = .55f
    };
    Environment_SetCloudShadowConfig(&config);
    Environment_SetSunDirection((Vector3){ -.6f, -.7f, .6f });
    assert(near(Environment_GetCloudShadowFrame().uvTransform.w, .12f));
    testWind.baseDirection = (Vector3){ 2, 0, -1 };
    unsigned int lightVersion = Environment_GetFrameLighting().version;
    unsigned int cloudVersion = Environment_GetCloudShadowFrame().version;
    Environment_Update(1);
    EnvCloudShadowFrame frame = Environment_GetCloudShadowFrame();
    assert(near(frame.uvTransform.y, 1.1f / 96));
    assert(near(frame.uvTransform.z, 1 - .55f / 96));
    assert(frame.version == cloudVersion);
    assert(Environment_GetFrameLighting().version == lightVersion);
    assert(frame.shape.w == 0.0f);
    config.detailStrength = 0.85f;
    Environment_SetCloudShadowConfig(&config);
    assert(Environment_GetCloudShadowFrame().version != cloudVersion);
    assert(near(Environment_GetCloudShadowFrame().shape.w, 0.85f));
    assert(near(Environment_GetCloudShadowFrame().uvTransform.y, frame.uvTransform.y));
    assert(Environment_GetFrameLighting().version == lightVersion);
    config.detailStrength = NAN;
    Environment_SetCloudShadowConfig(&config);
    assert(Environment_GetCloudShadowFrame().shape.w == 0.0f);
    config.detailStrength = 2.0f;
    Environment_SetCloudShadowConfig(&config);
    assert(Environment_GetCloudShadowFrame().shape.w == 1.0f);
    Environment_Update(NAN);
    assert(near(Environment_GetCloudShadowFrame().uvTransform.y, frame.uvTransform.y));
    Environment_SetCloudShadowConfig(NULL);
    Environment_SetCloudShadowConfig(&config);
    for (int i=0; i<120; i++) Environment_Update(1.0f / 120);
    assert(near(Environment_GetCloudShadowFrame().uvTransform.y, frame.uvTransform.y));
    assert(near(Environment_GetCloudShadowFrame().uvTransform.z, frame.uvTransform.z));
    assert(textureLoads == 1);
    Environment_BindCloudShadowShader((Shader){ .id = 7 });
    Environment_BindCloudShadowShader((Shader){ .id = 7 });
    assert(locationQueries == 4);
    Environment_SetSunDirection((Vector3){ 1, .1f, 0 });
    assert(Environment_GetCloudShadowFrame().uvTransform.w == 0);
    config.worldSize = NAN; config.softness = -1; config.strength = 3;
    Environment_SetCloudShadowConfig(&config);
    config = Environment_GetCloudShadowConfig();
    assert(config.worldSize == 96 && config.softness == .01f && config.strength == 1);
    Environment_SetCloudShadowConfig(NULL);
    assert(Environment_GetCloudShadowFrame().uvTransform.w == 0);
    assert(Environment_GetCloudShadowFrame().uvTransform.y == 0);
    assert(Environment_GetCloudShadowFrame().shape.w == 0.0f);
    // Adjacent bank volumes share one noise field. Wind changes move its
    // details continuously while both banks remain anchored.
    LocalFogVolume bank = {.shape = FOG_SHAPE_SPHERE, .position = {-65, 1, -20},
        .extents = {13, 1, 20}, .density = .026f, .edgeSoftness = .68f};
    int first = FogVolume_Create(&bank);
    bank.position.z += 24;
    int second = FogVolume_Create(&bank);
    const FogVolumeAdvection transport = {.mode = FOG_ADVECT_WIND, .speed = .14f};
    assert(FogVolume_SetAdvection(first, &transport));
    assert(FogVolume_SetAdvection(second, &transport));
    Environment_Update(.5f);
    assert(near(FogVolume_GetWindTravel().x, 1));
    assert(near(FogVolume_GetWindTravel().y, -.5f));
    testWind.baseDirection = (Vector3){-1, 0, 0};
    Environment_Update(.25f);
    assert(near(FogVolume_GetWindTravel().x, .75f));
    assert(near(FogVolume_GetById(first)->position.x, -65));
    assert(near(FogVolume_GetById(second)->position.z, 4));
    FogVolume_Destroy(first);
    FogVolume_Destroy(second);
    Environment_Update(.25f);
    assert(near(FogVolume_GetWindTravel().x, 0));
    assert(near(FogVolume_GetWindTravel().y, 0));
    testRiverLayer();
    Environment_Init();
    failTexture = true;
    config.enabled = true;
    Environment_SetCloudShadowConfig(&config);
    Environment_SetSunDirection((Vector3){ 0, -1, 0 });
    assert(Environment_GetCloudShadowFrame().uvTransform.w == 0);
    puts("cloud_shadow_test: passed sun radiance, hemispheres, cloud detail, river mist, transport, timestep, versions, lifecycle, invalid input, horizon, load failure");
    return 0;
}

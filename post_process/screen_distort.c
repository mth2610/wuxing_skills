/* Screen-space shockwaves and mesh refraction. Render-thread only. */
#include "post_process/screen_distort.h"
#include "post_process/scene_targets.h"
#include "core/time_fx.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <stdio.h>

static Shader distortShader, meshDistortShader;
static bool s_initialized, s_distortReady, s_meshReady, s_meshActive;
static DistortionSource sources[MAX_DISTORTION_SOURCES];
static int activeSourcesCount;
static bool s_projectionCached;
static int centersLoc, radiiLoc, strengthsLoc, progressLoc, countLoc, aspectLoc;
static int meshLocSceneTex, meshLocHasScene, meshLocStrength, meshLocFlowSpeed;
static int meshLocTintColor, meshLocEdgeFade, meshLocTime, meshLocResolution;
static int meshLocFlowMap, meshLocHasFlow;

static bool ShaderValid(Shader s) {
    return s.id != 0 && s.id != rlGetShaderIdDefault() && s.locs != NULL;
}
static bool TextureValid(Texture2D t) {
    return t.id != 0 && t.width > 0 && t.height > 0;
}
static bool Finite3(Vector3 v) {
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}
static float DistortClamp(float x, float lo, float hi) {
    return fminf(hi, fmaxf(lo, x));
}
static void UnloadOwnedShader(Shader *s) {
    if (s->id != 0 && s->id != rlGetShaderIdDefault()) UnloadShader(*s);
    *s = (Shader){0};
}

static int GetArrayLoc(Shader s, const char *base) {
    int loc = GetShaderLocation(s, base);
    if (loc >= 0) return loc;
    char indexed[64];
    snprintf(indexed, sizeof(indexed), "%s[0]", base);
    return GetShaderLocation(s, indexed);
}

void ScreenDistort_Init(void) {
    if (s_initialized) return;
    s_initialized = true;
    // Both shaders are owned here, not borrowed from a resource cache.
    distortShader = LoadShader(0, "post_process/shaders/distortion.fs");
    if (ShaderValid(distortShader)) {
        centersLoc = GetArrayLoc(distortShader, "u_centers");
        radiiLoc = GetArrayLoc(distortShader, "u_radii");
        strengthsLoc = GetArrayLoc(distortShader, "u_strengths");
        progressLoc = GetArrayLoc(distortShader, "u_progress");
        countLoc = GetShaderLocation(distortShader, "u_count");
        aspectLoc = GetShaderLocation(distortShader, "u_aspectRatio");
        s_distortReady = centersLoc >= 0 && radiiLoc >= 0 && strengthsLoc >= 0 &&
                         progressLoc >= 0 && countLoc >= 0 && aspectLoc >= 0;
    }
    if (!s_distortReady) {
        UnloadOwnedShader(&distortShader);
        TraceLog(LOG_WARNING, "ScreenDistort: shockwave shader unavailable; using direct scene");
    }
    meshDistortShader = LoadShader("post_process/shaders/distortion_mesh.vs", "post_process/shaders/distortion_mesh.fs");
    if (ShaderValid(meshDistortShader)) {
        meshDistortShader.locs[SHADER_LOC_MATRIX_MVP] = GetShaderLocation(meshDistortShader, "mvp");
        meshDistortShader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocation(meshDistortShader, "matModel");
        meshLocSceneTex = GetShaderLocation(meshDistortShader, "u_sceneTex");
        meshLocHasScene = GetShaderLocation(meshDistortShader, "u_hasScene");
        meshLocStrength = GetShaderLocation(meshDistortShader, "u_distortionStrength");
        meshLocFlowSpeed = GetShaderLocation(meshDistortShader, "u_flowSpeed");
        meshLocTintColor = GetShaderLocation(meshDistortShader, "u_tintColor");
        meshLocEdgeFade = GetShaderLocation(meshDistortShader, "u_edgeFade");
        meshLocTime = GetShaderLocation(meshDistortShader, "u_time");
        meshLocResolution = GetShaderLocation(meshDistortShader, "u_resolution");
        meshLocFlowMap = GetShaderLocation(meshDistortShader, "u_flowTex");
        meshLocHasFlow = GetShaderLocation(meshDistortShader, "u_hasFlowMap");
        s_meshReady = meshDistortShader.locs[SHADER_LOC_MATRIX_MVP] >= 0 &&
                      meshLocSceneTex >= 0 && meshLocHasScene >= 0 && meshLocStrength >= 0 &&
                      meshLocFlowSpeed >= 0 && meshLocTintColor >= 0 && meshLocEdgeFade >= 0 &&
                      meshLocTime >= 0 && meshLocResolution >= 0 && meshLocFlowMap >= 0 && meshLocHasFlow >= 0;
    }
    if (!s_meshReady) {
        UnloadOwnedShader(&meshDistortShader);
        TraceLog(LOG_WARNING, "ScreenDistort: mesh refraction shader unavailable");
    }
    activeSourcesCount = 0;
    s_projectionCached = false;
}

void ScreenDistort_Unload(void) {
    if (!s_initialized) return;
    if (s_meshActive) ScreenDistort_EndMeshPass();
    rlDrawRenderBatchActive();
    UnloadOwnedShader(&distortShader);
    UnloadOwnedShader(&meshDistortShader);
    s_distortReady = s_meshReady = s_initialized = false;
    activeSourcesCount = 0;
    s_projectionCached = false;
}

void ScreenDistort_Add(Vector3 worldPos, float radius, float strength, float lifetime, float speed) {
    if (!s_distortReady || !Finite3(worldPos) || !isfinite(radius) || !isfinite(strength) ||
        !isfinite(lifetime) || radius <= 0.0f || strength <= 0.0f || lifetime <= 0.0001f) return;
    // Existing radius is in logical screen pixels. Speed remains reserved for ABI compatibility.
    s_projectionCached = false;
    DistortionSource src = {worldPos, fminf(radius, 1000000.0f), fminf(strength, 16.0f), lifetime, lifetime,
                            isfinite(speed) ? speed : 0.0f};
    if (activeSourcesCount < MAX_DISTORTION_SOURCES) {
        sources[activeSourcesCount++] = src;
        return;
    }
    // Prefer retaining strong, long-lived waves rather than replacing a boss wave with a weak hit.
    int weakest = 0;
    float score = sources[0].strength * (sources[0].lifetime / sources[0].maxLifetime);
    for (int i = 1; i < activeSourcesCount; ++i) {
        float candidate = sources[i].strength * (sources[i].lifetime / sources[i].maxLifetime);
        if (candidate < score) { score = candidate; weakest = i; }
    }
    if (src.strength >= score) sources[weakest] = src;
}

bool ScreenDistort_HasLiveSources(void) { return s_distortReady && activeSourcesCount > 0; }

void ScreenDistort_Update(float dt) {
    if (!isfinite(dt) || dt <= 0.0f) return;
    s_projectionCached = false;
    for (int i = activeSourcesCount - 1; i >= 0; --i) {
        if (dt >= sources[i].lifetime) sources[i] = sources[--activeSourcesCount];
        else sources[i].lifetime -= dt;
    }
}

typedef struct {
    Vector2 centers[MAX_DISTORTION_SOURCES];
    float radii[MAX_DISTORTION_SOURCES], strengths[MAX_DISTORTION_SOURCES], progress[MAX_DISTORTION_SOURCES];
    float aspect;
    int count;
} ProjectedSources;

static ProjectedSources ProjectSources(Camera3D camera, Texture2D scene) {
    ProjectedSources out = {0};
    if (!ScreenDistort_HasLiveSources() || !TextureValid(scene) || !Finite3(camera.position) ||
        !Finite3(camera.target) || !Finite3(camera.up) || !isfinite(camera.fovy) || camera.fovy <= 0.0f ||
        (camera.projection != CAMERA_PERSPECTIVE && camera.projection != CAMERA_ORTHOGRAPHIC) ||
        (camera.projection == CAMERA_PERSPECTIVE && camera.fovy >= 179.0f)) return out;
    int w = GetScreenWidth(), h = GetScreenHeight();
    if (w <= 0 || h <= 0) return out;
    // HasVisibleSources and Draw usually query the same list back to back.
    // Compare fields explicitly to avoid testing Camera3D padding.
    static Camera3D cachedCamera;
    static ProjectedSources cached;
    static int cachedW, cachedH;
    if (s_projectionCached && w == cachedW && h == cachedH &&
        camera.projection == cachedCamera.projection && camera.fovy == cachedCamera.fovy &&
        camera.position.x == cachedCamera.position.x && camera.position.y == cachedCamera.position.y &&
        camera.position.z == cachedCamera.position.z && camera.target.x == cachedCamera.target.x &&
        camera.target.y == cachedCamera.target.y && camera.target.z == cachedCamera.target.z &&
        camera.up.x == cachedCamera.up.x && camera.up.y == cachedCamera.up.y && camera.up.z == cachedCamera.up.z)
        return cached;
    float iw = 1.0f / (float)w, ih = 1.0f / (float)h;
    out.aspect = (float)w * ih;
    Vector3 f = {camera.target.x - camera.position.x, camera.target.y - camera.position.y,
                 camera.target.z - camera.position.z};
    float len2 = f.x*f.x + f.y*f.y + f.z*f.z;
    if (!isfinite(len2) || len2 < 1e-12f) return out;
    float invLen = 1.0f / sqrtf(len2);
    f = (Vector3){f.x*invLen, f.y*invLen, f.z*invLen};
    Vector3 cross = {f.y*camera.up.z - f.z*camera.up.y, f.z*camera.up.x - f.x*camera.up.z,
                     f.x*camera.up.y - f.y*camera.up.x};
    float cross2 = cross.x*cross.x + cross.y*cross.y + cross.z*cross.z;
    if (!isfinite(cross2) || cross2 < 1e-12f) return out;
    for (int i = 0; i < activeSourcesCount; ++i) {
        const DistortionSource *s = &sources[i];
        Vector3 d = {s->worldPos.x-camera.position.x, s->worldPos.y-camera.position.y, s->worldPos.z-camera.position.z};
        float z = d.x*f.x + d.y*f.y + d.z*f.z;
        if (!isfinite(z) || z <= 0.01f) continue;
        float p = DistortClamp(1.0f - s->lifetime/s->maxLifetime, 0.0f, 1.0f);
        if (p <= 0.0f || p >= 1.0f) continue;
        Vector2 pos = GetWorldToScreen(s->worldPos, camera);
        if (!isfinite(pos.x) || !isfinite(pos.y)) continue;
        float rad = s->radius * p;
        // Circle/viewport intersection, not a fixed 200-pixel margin.
        float dx = pos.x - DistortClamp(pos.x, 0.0f, (float)w);
        float dy = pos.y - DistortClamp(pos.y, 0.0f, (float)h);
        if (dx*dx + dy*dy >= rad*rad) continue;
        float inner = fmaxf(rad - s->radius * 0.15f, 0.0f);
        float farX = fmaxf(fabsf(pos.x), fabsf(pos.x-(float)w));
        float farY = fmaxf(fabsf(pos.y), fabsf(pos.y-(float)h));
        if (farX*farX + farY*farY <= inner*inner) continue;
        // The shader uniform arrays contain 16 elements even in larger pools.
        if (out.count == 16) break;
        int j = out.count++;
        out.centers[j] = (Vector2){pos.x*iw, 1.0f-pos.y*ih};
        out.radii[j] = s->radius*iw;
        out.strengths[j] = s->strength;
        out.progress[j] = p;
    }
    cached = out;
    cachedW = w;
    cachedH = h;
    cachedCamera = camera;
    s_projectionCached = true;
    return out;
}

bool ScreenDistort_HasVisibleSources(Camera3D camera) {
    return ProjectSources(camera, SceneTargets_GetSceneTexture()).count != 0;
}

void ScreenDistort_Draw(Camera3D camera) {
    Texture2D scene = SceneTargets_GetSceneTexture();
    if (!TextureValid(scene)) return;
    ProjectedSources p = ProjectSources(camera, scene);
    rlDrawRenderBatchActive();
    if (p.count > 0) {
        BeginShaderMode(distortShader);
        SetShaderValue(distortShader, aspectLoc, &p.aspect, SHADER_UNIFORM_FLOAT);
        SetShaderValue(distortShader, countLoc, &p.count, SHADER_UNIFORM_INT);
        SetShaderValueV(distortShader, centersLoc, p.centers, SHADER_UNIFORM_VEC2, p.count);
        SetShaderValueV(distortShader, radiiLoc, p.radii, SHADER_UNIFORM_FLOAT, p.count);
        SetShaderValueV(distortShader, strengthsLoc, p.strengths, SHADER_UNIFORM_FLOAT, p.count);
        SetShaderValueV(distortShader, progressLoc, p.progress, SHADER_UNIFORM_FLOAT, p.count);
    }
    // Preserve existing caller contract: draw into PostFX's separate target, never scene itself.
    rlDisableColorBlend();
    DrawTexturePro(scene, (Rectangle){0,0,(float)scene.width,-(float)scene.height},
                   (Rectangle){0,0,(float)scene.width,(float)scene.height}, (Vector2){0,0}, 0, WHITE);
    rlDrawRenderBatchActive();
    rlEnableColorBlend();
    if (p.count > 0) EndShaderMode();
}

void ScreenDistort_RequestMeshPass(void) {
    if (s_meshReady) SceneTargets_RequestSceneSnapshot();
}
Shader ScreenDistort_GetMeshShader(void) { return meshDistortShader; }

static bool BeginMeshPassInternal(Texture2D flowMap, float strength, Vector2 flowSpeed, Color tintColor, bool allowInvisible) {
    if (!s_meshReady || s_meshActive) return false;
    Texture2D scene = SceneTargets_GetSceneTexture();
    if (!TextureValid(scene)) return false;
    Texture2D snapshot = SceneTargets_GetSceneSnapshotTexture();
    int hasScene = TextureValid(snapshot) && snapshot.id != scene.id &&
                   snapshot.width == scene.width && snapshot.height == scene.height && snapshot.format == scene.format;
    Texture2D fallback = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    int hasFlow = TextureValid(flowMap) && flowMap.id != scene.id ? 1 : -1;
    strength = isfinite(strength) ? DistortClamp(strength, 0.0f, 0.25f) : 0.0f;
    if (!allowInvisible && (!hasScene || strength <= 0.0f)) return false;
    flowSpeed.x = isfinite(flowSpeed.x) ? flowSpeed.x : 0.0f;
    flowSpeed.y = isfinite(flowSpeed.y) ? flowSpeed.y : 0.0f;
    // Wrap only the scroll offset, not elapsed time, to avoid discontinuities in ripple.
    double now = (double)TimeFX_Elapsed();
    if (!isfinite(now)) now = 0.0;
    // Period of sin(time*8). Separate scrolling phase keeps long sessions precise.
    float time = (float)fmod(now, 0.7853981633974483);
    Vector2 scroll = {(float)fmod((double)flowSpeed.x*now, 1.0),
                      (float)fmod((double)flowSpeed.y*now, 1.0)};
    Vector4 tint = {tintColor.r/255.0f, tintColor.g/255.0f, tintColor.b/255.0f, tintColor.a/255.0f};
    Vector2 resolution = {(float)scene.width, (float)scene.height};
    float edgeFade = 1.0f;
    SceneTargets_BeginVFXBody();
    rlDisableDepthMask();
    rlEnableColorBlend();
    BeginBlendMode(BLEND_ALPHA);
    BeginShaderMode(meshDistortShader);
    SetShaderValue(meshDistortShader, meshLocHasScene, &hasScene, SHADER_UNIFORM_INT);
    SetShaderValueTexture(meshDistortShader, meshLocSceneTex, hasScene ? snapshot : fallback);
    SetShaderValueTexture(meshDistortShader, meshLocFlowMap, hasFlow == 1 ? flowMap : fallback);
    SetShaderValue(meshDistortShader, meshLocHasFlow, &hasFlow, SHADER_UNIFORM_INT);
    SetShaderValue(meshDistortShader, meshLocStrength, &strength, SHADER_UNIFORM_FLOAT);
    SetShaderValue(meshDistortShader, meshLocFlowSpeed, &scroll, SHADER_UNIFORM_VEC2);
    SetShaderValue(meshDistortShader, meshLocTintColor, &tint, SHADER_UNIFORM_VEC4);
    SetShaderValue(meshDistortShader, meshLocEdgeFade, &edgeFade, SHADER_UNIFORM_FLOAT);
    SetShaderValue(meshDistortShader, meshLocTime, &time, SHADER_UNIFORM_FLOAT);
    SetShaderValue(meshDistortShader, meshLocResolution, &resolution, SHADER_UNIFORM_VEC2);
    s_meshActive = true;
    return true;
}
bool ScreenDistort_TryBeginMeshPass(Texture2D flowMap, float strength, Vector2 flowSpeed, Color tintColor) {
    return BeginMeshPassInternal(flowMap, strength, flowSpeed, tintColor, false);
}
void ScreenDistort_BeginMeshPass(Texture2D flowMap, float strength, Vector2 flowSpeed, Color tintColor) {
    (void)BeginMeshPassInternal(flowMap, strength, flowSpeed, tintColor, true);
}
void ScreenDistort_EndMeshPass(void) {
    if (!s_meshActive) return;
    rlDrawRenderBatchActive();
    EndShaderMode();
    EndBlendMode();
    rlEnableDepthMask();
    SceneTargets_EndVFXLayer();
    s_meshActive = false;
}

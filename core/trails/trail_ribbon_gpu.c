#include "core/trails/trail_ribbon_gpu.h"
#include "core/trails/trail_ribbon.h"
#include "core/motion/motion_wind_gpu.h"
#include "core/resource_manager.h"
#include "core/shading/shader_preprocessor.h"
#include <stddef.h>
#include <string.h>
#if defined(GRAPHICS_API_VULKAN) || defined(WUXING_USE_VULKAN)
#include "third_party/vulkan/rlvk.h"
#include "raymath.h"

static bool s_attempted, s_ready;
static unsigned int s_nodes, s_params, s_bodies, s_scene, s_wind, s_terrain;
static unsigned int s_compute, s_vao, s_vbo;
static Shader s_draw;
static TrailRibbonGpuParams s_slots[TRAIL_RIBBON_GPU_CAPACITY];
static MotionGpuScene s_sceneSnapshot;
static float s_time, s_updateDt;
static bool s_updatePending, s_terrainInitialized;
static bool s_terrainPresent;
static bool s_staged[TRAIL_RIBBON_GPU_CAPACITY];
static unsigned int s_terrainVersion;
static int s_computeDt, s_computeTime, s_computeSlot;
static int s_drawMvp, s_drawCamera, s_drawRight, s_drawSlot, s_drawCount, s_drawWidth, s_drawColor;

static bool RibbonBufferValid(unsigned int buffer) { return buffer && buffer != ~0u; }

bool TrailRibbonGpu_IsAvailable(void) {
    if (s_attempted) return s_ready;
    s_attempted = true;
    char *source = ShaderPreprocessor_Load("core/trails/shaders/trail_ribbon.comp");
    if (!source) return false;
    unsigned int shader = rlLoadShader(source, RL_COMPUTE_SHADER);
    MemFree(source);
    if (!RibbonBufferValid(shader)) return false;
    s_compute = rlLoadShaderProgramCompute(shader);
    rlUnloadShader(shader);
    if (!RibbonBufferValid(s_compute)) return false;
    s_draw = ResourceManager_LoadShader("core/trails/shaders/trail_ribbon_gpu.vs",
                                        "core/trails/shaders/trail_ribbon_gpu.fs");
    if (!RibbonBufferValid(s_draw.id) || s_draw.id == rlGetShaderIdDefault()) {
        TrailRibbonGpu_Unload();
        s_attempted = true;
        return false;
    }
    s_nodes = rlLoadShaderBuffer(TRAIL_RIBBON_GPU_CAPACITY * TRAIL_RIBBON_MAX_NODES * sizeof(TrailRibbonGpuNode), NULL, RL_DYNAMIC_DRAW);
    s_params = rlLoadShaderBuffer(sizeof(s_slots), s_slots, RL_DYNAMIC_DRAW);
    s_bodies = rlLoadShaderBuffer(TRAIL_RIBBON_GPU_CAPACITY * TRAIL_RIBBON_MAX_NODES * sizeof(MotionGpuBody), NULL, RL_DYNAMIC_DRAW);
    s_scene = rlLoadShaderBuffer(sizeof(MotionGpuScene), NULL, RL_DYNAMIC_DRAW);
    s_wind = rlLoadShaderBuffer(sizeof(WindGPU), NULL, RL_DYNAMIC_DRAW);
    s_terrain = rlLoadShaderBuffer(sizeof(WindTerrainGPU), NULL, RL_DYNAMIC_DRAW);
    const float quad[] = {-1, -1, 0,  1, -1, 0,  1, 1, 0,  -1, -1, 0,  1, 1, 0,  -1, 1, 0};
    s_vao = rlLoadVertexArray();
    if (!RibbonBufferValid(s_vao)) {
        TrailRibbonGpu_Unload();
        s_attempted = true;
        return false;
    }
    rlEnableVertexArray(s_vao);
    s_vbo = rlLoadVertexBuffer(quad, sizeof(quad), false);
    if (RibbonBufferValid(s_vbo)) {
        rlSetVertexAttribute(0, 3, RL_FLOAT, false, 0, 0);
        rlEnableVertexAttribute(0);
    }
    rlDisableVertexArray();
    rlDisableVertexBuffer();
    if (!RibbonBufferValid(s_nodes) || !RibbonBufferValid(s_params) || !RibbonBufferValid(s_bodies) ||
        !RibbonBufferValid(s_scene) || !RibbonBufferValid(s_wind) || !RibbonBufferValid(s_terrain) || !RibbonBufferValid(s_vbo)) {
        TrailRibbonGpu_Unload();
        s_attempted = true;
        return false;
    }
    s_computeDt = rlGetLocationUniform(s_compute, "u_dt");
    s_computeTime = rlGetLocationUniform(s_compute, "u_time");
    s_computeSlot = rlGetLocationUniform(s_compute, "u_slot");
    s_drawMvp = GetShaderLocation(s_draw, "mvp");
    s_drawCamera = GetShaderLocation(s_draw, "u_camera");
    s_drawRight = GetShaderLocation(s_draw, "u_right");
    s_drawSlot = GetShaderLocation(s_draw, "u_slot");
    s_drawCount = GetShaderLocation(s_draw, "u_count");
    s_drawWidth = GetShaderLocation(s_draw, "u_width");
    s_drawColor = GetShaderLocation(s_draw, "u_color");
    if (s_computeDt < 0 || s_computeTime < 0 || s_computeSlot < 0 || s_drawMvp < 0 || s_drawCamera < 0 ||
        s_drawRight < 0 || s_drawSlot < 0 || s_drawCount < 0 || s_drawWidth < 0 || s_drawColor < 0) {
        TrailRibbonGpu_Unload();
        s_attempted = true;
        return false;
    }
    s_terrainInitialized = false;
    s_terrainVersion = ~0u;
    s_ready = true;
    return true;
}

int TrailRibbonGpu_Spawn(const TrailRibbonState *state, const TrailRibbonMaterial *material) {
    if (!state || !material || state->count < 2 || state->count > TRAIL_RIBBON_MAX_NODES || !TrailRibbonGpu_IsAvailable())
        return -1;
    for (int slot = 0; slot < TRAIL_RIBBON_GPU_CAPACITY; slot++) {
        if (!s_slots[slot].meta[3]) {
            TrailRibbonGpuNode nodes[TRAIL_RIBBON_MAX_NODES];
            MotionGpuBody bodies[TRAIL_RIBBON_MAX_NODES];
            unsigned int receiverMask = material->receiverMask ? material->receiverMask : MOTION_RECEIVER_TRAIL;
            MotionGpuBody baseBody = MotionGpu_PackBodyForReceiver(&material->body, (Vector3){0}, (Vector3){0}, true, 0, receiverMask);
            float arc = 0.0f;
            for (int i = 0; i < state->count; i++) {
                if (i) arc += Vector3Distance(state->position[i-1], state->position[i]);
                nodes[i].positionRest = MotionGpu_V4(state->position[i], state->restLength[i]);
                nodes[i].velocity = MotionGpu_V4(state->velocity[i], i == 0 ? state->accumulator : 0.0f);
                nodes[i].previous = MotionGpu_V4(state->position[i], arc);
                bodies[i] = baseBody;
            }
            nodes[0].previous.w = arc;
            TrailRibbonGpuParams p = {0};
            p.meta[0] = (unsigned int)state->count;
            p.meta[1] = (unsigned int)(material->constraintIterations < 1 ? 1 : (material->constraintIterations > 32 ? 32 : material->constraintIterations));
            p.meta[2] = (state->mode == TRAIL_RIBBON_HEAD_ANCHORED) ? 1u : 0u;
            p.meta[3] = 1u;
            p.compliance = (Vector4){material->stretchCompliance, material->bendCompliance, 0.0f, 0.0f};
            s_slots[slot] = p;
            s_staged[slot] = false;
            rlUpdateShaderBuffer(s_nodes, nodes, state->count * sizeof(nodes[0]), slot * sizeof(nodes));
            rlUpdateShaderBuffer(s_bodies, bodies, state->count * sizeof(bodies[0]), slot * sizeof(bodies));
            rlUpdateShaderBuffer(s_params, &p, sizeof(p), slot * sizeof(p));
            return slot;
        }
    }
    return -1;
}

void TrailRibbonGpu_BeginUpdate(float dt, float time) {
    s_updatePending = false;
    s_updateDt = 0.0f;
    if (!s_ready || !isfinite(dt) || dt <= 0.0f || !isfinite(time)) return;
    memset(s_staged, 0, sizeof s_staged);
    s_time = time;
    s_updateDt = dt;
}

void TrailRibbonGpu_Update(int slot, float dt, const TrailRibbonAnchor *anchor) {
    if (!s_ready || slot < 0 || slot >= TRAIL_RIBBON_GPU_CAPACITY || !s_slots[slot].meta[3] || !isfinite(dt) || dt <= 0.0f)
        return;
    TrailRibbonGpuParams *p = &s_slots[slot];
    if (p->meta[2] && (!anchor || !anchor->valid)) p->meta[2] = 0;
    p->anchor = anchor ? MotionGpu_V4(anchor->position, anchor->valid ? 1.0f : 0.0f) : (Vector4){0};
    if (p->compliance.z < 0.5f)
        p->anchorVelocity = anchor ? MotionGpu_V4(anchor->velocity, anchor->discontinuity ? 1.0f : 0.0f) : (Vector4){0};
    s_staged[slot] = true;
    s_updatePending = true;
}

void TrailRibbonGpu_SetPathTransport(int slot, const MotionPathTransport *transport, float distanceM) {
    if (!s_ready || slot < 0 || slot >= TRAIL_RIBBON_GPU_CAPACITY || !s_slots[slot].meta[3] || !transport || !transport->field)
        return;
    TrailRibbonGpuParams *p = &s_slots[slot];
    p->meta[1] = transport->field;
    p->meta[3] = transport->respondToField ? 7u : 3u;
    p->anchorVelocity.w = transport->speedMps;
    p->compliance.w = distanceM;
    p->anchor = MotionGpu_V4(transport->laneOffset, 0.0f);
    s_staged[slot] = true;
    s_updatePending = true;
}

void TrailRibbonGpu_EndUpdate(void) {
    if (!s_ready || !s_updatePending || s_updateDt <= 0.0f) return;
    s_updatePending = false;
    int count = TRAIL_RIBBON_GPU_CAPACITY;
    while (count > 0 && !s_staged[count - 1]) --count;
    if (!count) return;

    /* Upload scene, wind, and terrain buffers lazily only when a dispatch actually runs */
    MotionFields_PackGpu(&s_sceneSnapshot);
    rlUpdateShaderBuffer(s_scene, &s_sceneSnapshot,
        offsetof(MotionGpuScene, fields) + s_sceneSnapshot.meta[0] * sizeof(MotionGpuField), 0);
    WindGPU wind;
    MotionGpu_PackWind(&wind);
    rlUpdateShaderBuffer(s_wind, &wind, sizeof(wind), 0);
    const WindTerrainGrid *grid = Wind_GetTerrainGrid();
    if (!s_terrainInitialized || (grid != NULL) != s_terrainPresent ||
        (grid && grid->version != s_terrainVersion)) {
        static WindTerrainGPU terrain;
        if (grid) MotionGpu_PackWindTerrain(grid, &terrain);
        else memset(&terrain, 0, sizeof terrain);
        rlUpdateShaderBuffer(s_terrain, &terrain, sizeof(terrain), 0);
        s_terrainInitialized = true;
        s_terrainPresent = grid != NULL;
        s_terrainVersion = grid ? grid->version : 0;
    }

    // A callback can reuse a slot after BeginUpdate. Only integrate the
    // generations staged this frame, preserving pending releases on others.
    static TrailRibbonGpuParams dispatch[TRAIL_RIBBON_GPU_CAPACITY];
    for (int i = 0; i < count; ++i) {
        if (s_staged[i]) dispatch[i] = s_slots[i];
        else dispatch[i].meta[3] = 0;
    }
    rlUpdateShaderBuffer(s_params, dispatch, (unsigned int)(count * sizeof(dispatch[0])), 0);
    int allSlots = -1;
    rlEnableShader(s_compute);
    rlSetUniform(s_computeDt, &s_updateDt, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_computeTime, &s_time, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_computeSlot, &allSlots, RL_SHADER_UNIFORM_INT, 1);
    rlBindShaderBuffer(s_nodes, 0);
    rlBindShaderBuffer(s_params, 1);
    rlBindShaderBuffer(s_wind, 3);
    rlBindShaderBuffer(s_terrain, 4);
    rlBindShaderBuffer(s_scene, 5);
    rlBindShaderBuffer(s_bodies, 6);
    rlComputeShaderDispatch((unsigned int)count, 1, 1);
    rlDisableShader();
    for (int i = 0; i < count; i++) if (s_staged[i]) s_slots[i].compliance.z = 0.0f;
}

void TrailRibbonGpu_Release(int slot, const TrailRibbonAnchor *anchor) {
    if (slot >= 0 && slot < TRAIL_RIBBON_GPU_CAPACITY && s_slots[slot].meta[2]) {
        s_slots[slot].meta[2] = 0;
        if (anchor && anchor->valid) {
            s_slots[slot].anchorVelocity = MotionGpu_V4(anchor->velocity, 0.0f);
            s_slots[slot].compliance.z = 1.0f;
        }
    }
}

void TrailRibbonGpu_Kill(int slot) {
    if (slot >= 0 && slot < TRAIL_RIBBON_GPU_CAPACITY) {
        s_staged[slot] = false;
        s_slots[slot] = (TrailRibbonGpuParams){0};
    }
}

void TrailRibbonGpu_Draw(int slot, Camera3D camera, float width, Color color, Texture2D texture) {
    if (!s_ready || slot < 0 || slot >= TRAIL_RIBBON_GPU_CAPACITY || !s_slots[slot].meta[3]) return;
    int count = (int)s_slots[slot].meta[0];
    if (count < 2) return;
    rlDrawRenderBatchActive();
    BeginBlendMode(BLEND_ALPHA);
    BeginShaderMode(s_draw);
    Matrix matView = GetCameraMatrix(camera);
    Matrix mvp = MatrixMultiply(matView, rlGetMatrixProjection());
    /* Extract orthonormal camera right vector directly from view matrix (avoids degenerate cross product when looking straight up/down) */
    Vector3 right = {matView.m0, matView.m4, matView.m8};
    float rgba[] = {color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f};
    SetShaderValueMatrix(s_draw, s_drawMvp, mvp);
    SetShaderValue(s_draw, s_drawCamera, &camera.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_draw, s_drawRight, &right, SHADER_UNIFORM_VEC3);
    SetShaderValue(s_draw, s_drawSlot, &slot, SHADER_UNIFORM_INT);
    SetShaderValue(s_draw, s_drawCount, &count, SHADER_UNIFORM_INT);
    SetShaderValue(s_draw, s_drawWidth, &width, SHADER_UNIFORM_FLOAT);
    SetShaderValue(s_draw, s_drawColor, rgba, SHADER_UNIFORM_VEC4);
    rlBindShaderBuffer(s_nodes, 0);
    rlActiveTextureSlot(0);
    rlEnableTexture(texture.id ? texture.id : rlGetTextureIdDefault());
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    rlEnableShader(s_draw.id);
    rlEnableVertexArray(s_vao);
    rlDrawVertexArrayInstanced(0, 6, count - 1);
    rlDisableVertexArray();
    rlDisableShader();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    rlDisableTexture();
    EndShaderMode();
    EndBlendMode();
}

static Shader s_appearanceShader;
static int s_appearanceLocs[11];
static bool s_appearanceAttempted;

bool TrailRibbonGpu_AppearanceAvailable(void) {
    if (!TrailRibbonGpu_IsAvailable()) return false;
    if (s_appearanceAttempted) return s_appearanceShader.id != 0;
    s_appearanceAttempted = true;
    Shader sh = ResourceManager_LoadShader(
        "core/trails/shaders/trail_ribbon_material_gpu.vs", "core/trails/shaders/trail_deform.fs");
    if (!RibbonBufferValid(sh.id) || sh.id == rlGetShaderIdDefault()) return false;
    const char *names[] = {"mvp", "u_camera", "u_right", "u_slot", "u_count", "u_width", "u_nodeArc",
                           "u_ribbonMode", "u_fixedNormal", "u_nodeColor", "u_nodeWidth"};
    for (int i = 0; i < 11; i++) {
        int loc = GetShaderLocation(sh, names[i]);
        if (loc < 0 && i == 9) loc = GetShaderLocation(sh, "u_nodeColor[0]");
        if (loc < 0 && i == 10) loc = GetShaderLocation(sh, "u_nodeWidth[0]");
        if (loc < 0) return false;
        s_appearanceLocs[i] = loc;
    }
    s_appearanceShader = sh;
    return true;
}

void TrailRibbonGpu_DrawAppearance(int slot, Camera3D camera, float width, Texture2D texture,
    const TrailEntity *trail, int layerFilter, const Vector4 *colors, const float *widths) {
    if (!s_ready || slot < 0 || slot >= TRAIL_RIBBON_GPU_CAPACITY || !s_slots[slot].meta[3] || !trail) return;
    int count = (int)s_slots[slot].meta[0];
    if (count < 2) return;
    if (!colors || !widths || !TrailRibbonGpu_AppearanceAvailable()) return;
    Shader sh = s_appearanceShader;
    if (!sh.id) return;
    rlDrawRenderBatchActive();
    BeginBlendMode(layerFilter == 0 ? BLEND_ALPHA : trail->blendMode);
    BeginShaderMode(sh);
    TrailRibbon_BindAppearance(sh, trail, camera, layerFilter);
    Matrix matView = GetCameraMatrix(camera);
    Matrix mvp = MatrixMultiply(matView, rlGetMatrixProjection());
    Vector3 right = {matView.m0, matView.m4, matView.m8};
    int one = 1;
    SetShaderValueMatrix(sh, s_appearanceLocs[0], mvp);
    SetShaderValue(sh, s_appearanceLocs[1], &camera.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, s_appearanceLocs[2], &right, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, s_appearanceLocs[3], &slot, SHADER_UNIFORM_INT);
    SetShaderValue(sh, s_appearanceLocs[4], &count, SHADER_UNIFORM_INT);
    SetShaderValue(sh, s_appearanceLocs[5], &width, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sh, s_appearanceLocs[6], &one, SHADER_UNIFORM_INT);
    SetShaderValue(sh, s_appearanceLocs[7], &trail->ribbonMode, SHADER_UNIFORM_INT);
    SetShaderValue(sh, s_appearanceLocs[8], &trail->fixedNormal, SHADER_UNIFORM_VEC3);
    if (s_appearanceLocs[9] >= 0) SetShaderValueV(sh, s_appearanceLocs[9], colors, SHADER_UNIFORM_VEC4, count);
    if (s_appearanceLocs[10] >= 0) SetShaderValueV(sh, s_appearanceLocs[10], widths, SHADER_UNIFORM_FLOAT, count);
    rlBindShaderBuffer(s_nodes, 0);
    rlActiveTextureSlot(0);
    rlEnableTexture(texture.id ? texture.id : rlGetTextureIdDefault());
    rlDisableBackfaceCulling();
    rlDisableDepthMask();
    rlEnableShader(sh.id);
    rlEnableVertexArray(s_vao);
    rlDrawVertexArrayInstanced(0, 6, count - 1);
    rlDisableVertexArray();
    rlDisableShader();
    rlEnableDepthMask();
    rlEnableBackfaceCulling();
    rlDisableTexture();
    EndShaderMode();
    EndBlendMode();
}

void TrailRibbonGpu_Unload(void) {
    s_appearanceAttempted = false;
    s_appearanceShader = (Shader){0};
    s_draw = (Shader){0};
    unsigned int buffers[] = {s_nodes, s_params, s_bodies, s_scene, s_wind, s_terrain};
    for (int i = 0; i < 6; i++) if (RibbonBufferValid(buffers[i])) rlUnloadShaderBuffer(buffers[i]);
    if (RibbonBufferValid(s_vao)) rlUnloadVertexArray(s_vao);
    if (RibbonBufferValid(s_vbo)) rlUnloadVertexBuffer(s_vbo);
    if (RibbonBufferValid(s_compute)) rlUnloadShaderProgram(s_compute);
    s_nodes = s_params = s_bodies = s_scene = s_wind = s_terrain = s_compute = s_vao = s_vbo = 0;
    memset(s_slots, 0, sizeof(s_slots));
    s_ready = false;
    s_attempted = false;
    s_updatePending = false;
    s_updateDt = 0.0f;
    s_terrainInitialized = false;
    s_terrainVersion = ~0u;
}
#else
bool TrailRibbonGpu_IsAvailable(void) {return false;}
bool TrailRibbonGpu_AppearanceAvailable(void) {return false;}
int TrailRibbonGpu_Spawn(const TrailRibbonState *s,const TrailRibbonMaterial *m) {(void)s;(void)m;return -1;}
void TrailRibbonGpu_BeginUpdate(float dt,float time) {(void)dt;(void)time;}
void TrailRibbonGpu_Update(int slot,float dt,const TrailRibbonAnchor *a) {(void)slot;(void)dt;(void)a;}
void TrailRibbonGpu_SetPathTransport(int slot,const MotionPathTransport *t,float d) {(void)slot;(void)t;(void)d;}
void TrailRibbonGpu_EndUpdate(void) {}
void TrailRibbonGpu_Release(int slot,const TrailRibbonAnchor *a) {(void)slot;(void)a;}
void TrailRibbonGpu_Kill(int slot) {(void)slot;}
void TrailRibbonGpu_Draw(int slot,Camera3D c,float w,Color color,Texture2D t) {(void)slot;(void)c;(void)w;(void)color;(void)t;}
void TrailRibbonGpu_Unload(void) {}
void TrailRibbonGpu_DrawAppearance(int slot,Camera3D camera,float width,Texture2D texture,
    const TrailEntity *trail,int layerFilter,const Vector4 *colors,const float *widths) {
    (void)slot;(void)camera;(void)width;(void)texture;(void)trail;(void)layerFilter;(void)colors;(void)widths;
}
#endif

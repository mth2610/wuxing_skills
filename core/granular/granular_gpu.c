#include "core/granular/granular_gpu.h"
#include "core/gfx_quality.h"
#include "core/motion/motion_gpu.h"
#include "core/resource_manager.h"
#include "core/shading/shader_preprocessor.h"
#include "environment/env_shadow.h"
#include "environment/wind/wind_system.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define GRANULAR_GPU_GRID_CELLS (32 * 32 * 32)
#define GRANULAR_STAMP_WRAP     250000
/* Must match granular_dem.comp: stride 8192, positive signed int. */
typedef char GranularGridCapacityCheck[(GRANULAR_GPU_MAX_GRAINS <= 8191 && (250000LL+2)*8192+GRANULAR_GPU_MAX_GRAINS <= 2147483647LL)?1:-1];

typedef struct {
    float px, py, pz, radius;
    float vx, vy, vz, life;
    float seed, materialId, contactAO, flags;
    float shearWork, rotPhase, angularSpeed, aspect;
} GranularGpuGrain;

typedef struct {
    float originX, originY, originZ, radius;
    float dirX, dirY, dirZ, topRadius;
    float length, axialSpeed, waveSpeed, swirlSpeed;
    float inwardPull, liftAccel, analyticLock, duration;
    float attackTime, fadeTime, elapsed, kind;
    float loopTop, stormVelX, stormVelY, stormVelZ;
    float spinDown, pad0, pad1, pad2;
} GranularGpuWave;

typedef char GranularGrainStrideCheck[(sizeof(GranularGpuGrain)==64)?1:-1];
typedef char GranularWaveStrideCheck[(sizeof(GranularGpuWave)==112)?1:-1];

static unsigned int s_stateA = 0, s_stateB = 0, s_heads = 0, s_next = 0, s_program = 0;
static unsigned int s_waveSsbo = 0, s_motionSceneSsbo = 0, s_motionBodySsbo = 0, s_bedSsbo = 0;
static MotionGpuScene s_motionScene;
static GranularGpuWave s_waveUpload[GRANULAR_MAX_ACTIVE_WAVES];
static int s_waveCount = 0;
static GranularGpuGrain s_uploadBuf[GRANULAR_GPU_MAX_GRAINS];
static MotionGpuBody s_bodyUploadBuf[GRANULAR_GPU_MAX_GRAINS];
static float s_elapsedTime = 0.0f;
static float s_lastStepDt=1.0f/60.0f;
static unsigned int s_vao = 0, s_vbo = 0;
static Shader s_renderShader = {0};
static Shader s_shadowShader = {0};
static bool s_available = false;
static bool s_initAttempted = false;
// Each upload owns one or more contiguous spans. Only the first slot in
// each span holds metadata. Reuse holes in place to preserve Motion body
// indices without readback, GPU copies or a scan of all grains per step.
typedef struct {
    int count, owner, vertices;
    float life, cellSize;
} GranularGpuSpan;
static GranularGpuSpan s_spans[GRANULAR_GPU_MAX_GRAINS];
static int s_grainCount = 0; // dispatch high water mark, includes holes
static int s_occupied = 0;
static int s_grainVertices = 0;
static int s_bedVertices = 0;
static unsigned char s_sceneHeader[offsetof(MotionGpuScene, fields)];
static bool s_sceneHeaderValid = false;
static int s_bedCount = 0;
static int s_gridStamp = 1;
static bool s_gridReady=false;
static float s_cellSize = 0.06f;
static Vector3 s_receiverPoint = {0.0f, 0.0f, 0.0f};
static Vector3 s_receiverNormal = {0.0f, 1.0f, 0.0f};
static GranularMaterialProfile s_activeMat = {0};

static Vector3 s_impulseCenter = {0};
static float s_impulseRadius = 0.0f;
static Vector3 s_impulseAccel = {0};
static float s_impulseSwirl = 0.0f;

static int s_funnelActive = 0;
static Vector3 s_funnelBase = {0};
static Vector3 s_funnelPrevBase = {0};
static bool s_funnelHasPrevBase = false;
static Vector3 s_funnelVelocity = {0};
static float s_funnelSpinDown = 0.0f;
static float s_funnelSpinDownTimer = 0.0f;
static float s_funnelBaseRadius = 0.42f;
static float s_funnelTopRadius = 1.65f;
static float s_funnelHeight = 3.6f;
static float s_funnelSwirlSpeed = 13.5f;
static float s_funnelUpdraftSpeed = 3.4f;
static float s_funnelSwayAmp = 0.24f;
static float s_funnelImplosion = 0.0f;

static struct {
    int phase, grainCount, gridCellCount, gridStamp;
    int dt, time, motionTimeOffset, cellSize, receiverPoint, receiverNormal, gridOrigin, bgWindVel;
    int springStiffness, dashpotDamping, shearFrictionMu, rollingResistance;
    int cohesion, airDrag, saltationSplash;
    int impulseCenter, impulseRadius, impulseAccel, impulseSwirl;
    int funnelActive, funnelBase, funnelVelocity, funnelSpinDown;
    int funnelBaseRadius, funnelTopRadius;
    int funnelHeight, funnelSwirlSpeed, funnelUpdraftSpeed;
    int funnelSwayAmp, funnelImplosion;
    int waveCount, waveTimeOffset;
} s_compUni;

static struct {
    int view, projection, lightVP, time, maxDrawDist;
    int baseColor, shadowColor, highlightColor;
    int glintIntensity, glintSharpness, lightDir, camPos;
    int shadowMap, shadowEnabled, shadowTexel;
} s_drawUni;

static struct {
    int lightVP, camPos, maxDrawDist;
} s_shadowUni;

static unsigned int GranularGpu_LoadCompute(void)
{
    char *src = ShaderPreprocessor_Load("core/granular/shaders/granular_dem.comp");
    if (!src) return 0;
    unsigned int shader = rlLoadShader(src, RL_COMPUTE_SHADER);
    RL_FREE(src);
    if (!shader) return 0;
    unsigned int program = rlLoadShaderProgramCompute(shader);
    rlUnloadShader(shader);
    return program;
}

static void GranularGpu_ClearGrid(void)
{
    if (!s_program || !s_heads) return;
    int phase = 0;
    int cells = GRANULAR_GPU_GRID_CELLS;
    rlEnableShader(s_program);
    rlBindShaderBuffer(s_heads, 2);
    rlSetUniform(s_compUni.phase, &phase, RL_SHADER_UNIFORM_INT, 1);
    rlSetUniform(s_compUni.gridCellCount, &cells, RL_SHADER_UNIFORM_INT, 1);
    rlComputeShaderDispatch((cells + 255) / 256, 1, 1);
    rlDisableShader();
    s_gridStamp = 1;
    s_gridReady=true;
}

bool GranularGpu_Init(void)
{
    if (s_available) return true;
    if (s_initAttempted) return false;
    s_initAttempted = true;

    const char *disabled = getenv("WUXING_GRANULAR_GPU_DISABLE");
    if (disabled && atoi(disabled) != 0) return false;

    s_program = GranularGpu_LoadCompute();
    if (!s_program) return false;

    s_stateA = rlLoadShaderBuffer(sizeof(GranularGpuGrain) * GRANULAR_GPU_MAX_GRAINS, NULL, RL_DYNAMIC_DRAW);
    s_stateB = rlLoadShaderBuffer(sizeof(GranularGpuGrain) * GRANULAR_GPU_MAX_GRAINS, NULL, RL_DYNAMIC_DRAW);
    s_heads  = rlLoadShaderBuffer(sizeof(int) * GRANULAR_GPU_GRID_CELLS, NULL, RL_DYNAMIC_DRAW);
    s_next   = rlLoadShaderBuffer(sizeof(int) * GRANULAR_GPU_MAX_GRAINS, NULL, RL_DYNAMIC_DRAW);
    s_waveSsbo        = rlLoadShaderBuffer(sizeof(GranularGpuWave) * GRANULAR_MAX_ACTIVE_WAVES, NULL, RL_DYNAMIC_DRAW);
    s_motionSceneSsbo = rlLoadShaderBuffer(sizeof(MotionGpuScene), NULL, RL_DYNAMIC_DRAW);
    s_motionBodySsbo  = rlLoadShaderBuffer(sizeof(MotionGpuBody) * GRANULAR_GPU_MAX_GRAINS, NULL, RL_DYNAMIC_DRAW);

    s_renderShader = ResourceManager_LoadShader(
        "core/granular/shaders/granular_grain.vs",
        "core/granular/shaders/granular_grain.fs");
    s_shadowShader = ResourceManager_LoadShader(
        "core/granular/shaders/granular_shadow.vs",
        "core/granular/shaders/granular_shadow.fs");

    // Unified 36-vertex (12-triangle) template VBO:
    // First 6 verts carry standard [-1..1]^2 quad corners in .xy (for fine continuum splats)
    // and .z carries vertex index 0..35 for true 3D procedural sub-meshes.
    static float tmpl[36 * 3];
    static const float quadXY[6][2] = {
        {-1.0f, -1.0f}, { 1.0f, -1.0f}, { 1.0f,  1.0f},
        {-1.0f, -1.0f}, { 1.0f,  1.0f}, {-1.0f,  1.0f}
    };
    for (int v = 0; v < 36; v++) {
        tmpl[v * 3 + 0] = (v < 6) ? quadXY[v][0] : 0.0f;
        tmpl[v * 3 + 1] = (v < 6) ? quadXY[v][1] : 0.0f;
        tmpl[v * 3 + 2] = (float)v;
    }
    s_vao = rlLoadVertexArray();
    rlEnableVertexArray(s_vao);
    s_vbo = rlLoadVertexBuffer(tmpl, sizeof(tmpl), false);
    rlSetVertexAttribute(0, 3, RL_FLOAT, 0, 0, 0);
    rlEnableVertexAttribute(0);
    rlDisableVertexArray();

    if (!s_stateA || !s_stateB || !s_heads || !s_next || !s_waveSsbo ||
        !s_motionSceneSsbo || !s_motionBodySsbo ||
        !s_vao || !s_vbo || !s_renderShader.id || s_renderShader.id == rlGetShaderIdDefault()) {
        GranularGpu_Unload();
        s_initAttempted = true;
        return false;
    }

    s_compUni.phase             = rlGetLocationUniform(s_program, "u_phase");
    s_compUni.grainCount        = rlGetLocationUniform(s_program, "u_grainCount");
    s_compUni.gridCellCount     = rlGetLocationUniform(s_program, "u_gridCellCount");
    s_compUni.gridStamp         = rlGetLocationUniform(s_program, "u_gridStamp");
    s_compUni.dt                = rlGetLocationUniform(s_program, "u_dt");
    s_compUni.time              = rlGetLocationUniform(s_program, "u_time");
    s_compUni.motionTimeOffset  = rlGetLocationUniform(s_program, "u_motionTimeOffset");
    s_compUni.cellSize          = rlGetLocationUniform(s_program, "u_cellSize");
    s_compUni.receiverPoint     = rlGetLocationUniform(s_program, "u_receiverPoint");
    s_compUni.receiverNormal    = rlGetLocationUniform(s_program, "u_receiverNormal");
    s_compUni.gridOrigin        = rlGetLocationUniform(s_program, "u_gridOrigin");
    s_compUni.bgWindVel         = rlGetLocationUniform(s_program, "u_bgWindVel");
    s_compUni.springStiffness   = rlGetLocationUniform(s_program, "u_springStiffness");
    s_compUni.dashpotDamping    = rlGetLocationUniform(s_program, "u_dashpotDamping");
    s_compUni.shearFrictionMu   = rlGetLocationUniform(s_program, "u_shearFrictionMu");
    s_compUni.rollingResistance = rlGetLocationUniform(s_program, "u_rollingResistance");
    s_compUni.cohesion          = rlGetLocationUniform(s_program, "u_cohesion");
    s_compUni.airDrag           = rlGetLocationUniform(s_program, "u_airDrag");
    s_compUni.saltationSplash   = rlGetLocationUniform(s_program, "u_saltationSplash");
    s_compUni.impulseCenter     = rlGetLocationUniform(s_program, "u_impulseCenter");
    s_compUni.impulseRadius     = rlGetLocationUniform(s_program, "u_impulseRadius");
    s_compUni.impulseAccel      = rlGetLocationUniform(s_program, "u_impulseAccel");
    s_compUni.impulseSwirl      = rlGetLocationUniform(s_program, "u_impulseSwirl");
    s_compUni.funnelActive       = rlGetLocationUniform(s_program, "u_funnelActive");
    s_compUni.funnelBase         = rlGetLocationUniform(s_program, "u_funnelBase");
    s_compUni.funnelVelocity     = rlGetLocationUniform(s_program, "u_funnelVelocity");
    s_compUni.funnelSpinDown     = rlGetLocationUniform(s_program, "u_funnelSpinDown");
    s_compUni.funnelBaseRadius   = rlGetLocationUniform(s_program, "u_funnelBaseRadius");
    s_compUni.funnelTopRadius    = rlGetLocationUniform(s_program, "u_funnelTopRadius");
    s_compUni.funnelHeight       = rlGetLocationUniform(s_program, "u_funnelHeight");
    s_compUni.funnelSwirlSpeed   = rlGetLocationUniform(s_program, "u_funnelSwirlSpeed");
    s_compUni.funnelUpdraftSpeed = rlGetLocationUniform(s_program, "u_funnelUpdraftSpeed");
    s_compUni.funnelSwayAmp      = rlGetLocationUniform(s_program, "u_funnelSwayAmp");
    s_compUni.funnelImplosion    = rlGetLocationUniform(s_program, "u_funnelImplosion");
    s_compUni.waveCount          = rlGetLocationUniform(s_program, "u_waveCount");

    s_compUni.waveTimeOffset     = rlGetLocationUniform(s_program, "u_waveTimeOffset");

    s_drawUni.view           = GetShaderLocation(s_renderShader, "u_view");
    s_drawUni.projection     = GetShaderLocation(s_renderShader, "u_projection");
    s_drawUni.lightVP        = GetShaderLocation(s_renderShader, "u_lightVP");
    s_drawUni.time           = GetShaderLocation(s_renderShader, "u_time");
    s_drawUni.maxDrawDist    = GetShaderLocation(s_renderShader, "u_maxDrawDist");
    s_drawUni.baseColor      = GetShaderLocation(s_renderShader, "u_baseColor");
    s_drawUni.shadowColor    = GetShaderLocation(s_renderShader, "u_shadowColor");
    s_drawUni.highlightColor = GetShaderLocation(s_renderShader, "u_highlightColor");
    s_drawUni.glintIntensity = GetShaderLocation(s_renderShader, "u_glintIntensity");
    s_drawUni.glintSharpness = GetShaderLocation(s_renderShader, "u_glintSharpness");
    s_drawUni.lightDir       = GetShaderLocation(s_renderShader, "u_lightDir");
    s_drawUni.camPos         = GetShaderLocation(s_renderShader, "u_camPos");
    s_drawUni.shadowMap      = GetShaderLocation(s_renderShader, "u_shadowMap");
    s_drawUni.shadowEnabled  = GetShaderLocation(s_renderShader, "u_shadowEnabled");
    s_drawUni.shadowTexel    = GetShaderLocation(s_renderShader, "u_shadowTexel");

    if (s_shadowShader.id > 0 && s_shadowShader.id != rlGetShaderIdDefault()) {
        s_shadowUni.lightVP     = GetShaderLocation(s_shadowShader, "u_lightVP");
        s_shadowUni.camPos      = GetShaderLocation(s_shadowShader, "u_camPos");
        s_shadowUni.maxDrawDist = GetShaderLocation(s_shadowShader, "u_maxDrawDist");
    } else {
        s_shadowUni.lightVP = s_shadowUni.camPos = s_shadowUni.maxDrawDist = -1;
    }

    s_available = true;
    return true;
}

void GranularGpu_Unload(void)
{
    if (s_stateA)  rlUnloadShaderBuffer(s_stateA);
    if (s_stateB)  rlUnloadShaderBuffer(s_stateB);
    if (s_heads)           rlUnloadShaderBuffer(s_heads);
    if (s_next)            rlUnloadShaderBuffer(s_next);
    if (s_waveSsbo)        rlUnloadShaderBuffer(s_waveSsbo);
    if (s_motionSceneSsbo) rlUnloadShaderBuffer(s_motionSceneSsbo);
    if (s_motionBodySsbo)  rlUnloadShaderBuffer(s_motionBodySsbo);
    if (s_bedSsbo)         rlUnloadShaderBuffer(s_bedSsbo);
    if (s_program) rlUnloadShaderProgram(s_program);
    if (s_vbo)     rlUnloadVertexBuffer(s_vbo);
    if (s_vao)     rlUnloadVertexArray(s_vao);
    s_stateA = s_stateB = s_heads = s_next = s_waveSsbo = s_motionSceneSsbo = s_motionBodySsbo = s_bedSsbo = s_program = s_vbo = s_vao = 0;
    s_available = false;
    s_gridReady=false;
    s_sceneHeaderValid=false;
    s_initAttempted = false;
    s_grainCount = 0;
    s_bedCount = 0;
    GranularGpu_Clear();
    s_elapsedTime=0.0f; s_lastStepDt=1.0f/60.0f;
}

bool GranularGpu_IsAvailable(void) { return s_available; }
int GranularGpu_GetGrainCount(void) { return s_occupied; }
void GranularGpu_Clear(void) {
    s_grainCount=s_occupied=s_grainVertices=0; s_waveCount=0;
    s_elapsedTime=0.0f; s_lastStepDt=1.0f/60.0f;
    s_impulseRadius=0; s_funnelActive=0; s_funnelHasPrevBase=false;
    s_funnelSpinDown=s_funnelSpinDownTimer=s_funnelImplosion=0;
    s_funnelVelocity=(Vector3){0};
}

static MotionGpuBody GranularGpu_PackBodyForGrain(const GranularGrainState *g,
                                                  const GranularMaterialProfile *gm)
{
    float massKg = (gm && gm->referenceMassKg > 1e-5f) ? gm->referenceMassKg : 0.012f;
    float r = g->radius > 0.005f ? g->radius : 0.02f;
    bool isLamina = gm && (gm->morphology == GRANULAR_MORPH_PLANAR_LAMINA ||
                           gm->morphology == GRANULAR_MORPH_ELONGATED_TWIG);
    unsigned int recvMask = MOTION_RECEIVER_PARTICLE | MOTION_RECEIVER_GRANULAR | (isLamina ? MOTION_RECEIVER_FOLIAGE : 0u);
    MotionBodyProfile bodyProf = {
        .inverseMassKg = 1.0f / massKg,
        .gravityScale = 1.0f,
        .linearDragPerSecond = gm ? gm->airDrag : 0.45f,
        .terminalSpeedMps = 28.0f,
        .windAccelerationScale = 1.0f,
        .windCouplingHz = isLamina ? 5.5f : 3.5f,
        .windSusceptibility = isLamina ? 1.0f : 0.65f,
        .steeringFrequencyHz = 0.0f,
        .aerodynamicAreaM2 = 3.14159265f * r * r * (isLamina ? 1.8f : 1.0f),
        .aerodynamicDragCoefficient = isLamina ? 1.28f : 0.47f,
        .airDensityKgM3 = 1.225f,
        .densityKgM3 = gm ? gm->densityKgM3 : 1600.0f
    };
    return MotionGpu_PackBodyForReceiver(&bodyProf, (Vector3){0}, (Vector3){0}, false,
                                         bodyProf.windSusceptibility, recvMask);
}

// Must match the template prefixes in granular_grain.vs and granular_shadow.vs.
// Mixed batches keep the maximum prefix, preserving the shader's per-grain cull.
static int GranularGpu_VertexCount(unsigned int materialId)
{
    switch (materialId) {
        case GRANULAR_MAT_DESERT_SAND:
        case GRANULAR_MAT_GOLD_IRON_SAND:
        case GRANULAR_MAT_VOLCANIC_ASH:
        case GRANULAR_MAT_SNOW_POWDER: return 6;
        case GRANULAR_MAT_ICE_SHARD:
        case GRANULAR_MAT_CRYSTAL_SHARD: return 36;
        default: return 24;
    }
}

static void GranularGpu_AgeSpans(float subDt, int removeOwner)
{
    int end = 0, occupied = 0, vertices = 0;
    float cellSize = 0.04f;
    for (int i = 0; i < s_grainCount; i += s_spans[i].count) {
        GranularGpuSpan *span = &s_spans[i];
        if (span->life <= 0.0f) continue;
        if (removeOwner && span->owner == removeOwner) {
            // Cancel before the next draw. Only state A is read at frame
            // boundaries and phase 1 overwrites the entire destination.
            unsigned int bytes = (unsigned int)(sizeof(*s_uploadBuf) * span->count);
            memset(s_uploadBuf, 0, bytes);
            rlUpdateShaderBuffer(s_stateA, s_uploadBuf, bytes, (unsigned int)(sizeof(*s_uploadBuf) * i));
            span->life = 0.0f;
            continue;
        }
        // Mirror both GPU decrements, including float rounding at expiry.
        span->life = (span->life - subDt) - subDt;
        if (span->life <= 0.0f) continue;
        if (i > end) s_spans[end] = (GranularGpuSpan){ .count = i - end };
        end = i + span->count;
        occupied += span->count;
        if (span->vertices > vertices) vertices = span->vertices;
        cellSize = fmaxf(cellSize, span->cellSize);
    }
    s_grainCount = end;
    s_occupied = occupied;
    s_grainVertices = vertices;
    s_cellSize = cellSize;
}

void GranularGpu_RemoveOwner(int owner)
{
    if (s_available && owner != 0) GranularGpu_AgeSpans(0.0f, owner);
}

static void GranularGpu_Insert(const GranularGrainState *grains, int count, float cellSize)
{
    int first = s_occupied == s_grainCount ? s_grainCount : 0;
    while (count > 0) {
        while (first < s_grainCount && s_spans[first].life > 0.0f) first += s_spans[first].count;
        int space = first < s_grainCount ? s_spans[first].count : GRANULAR_GPU_MAX_GRAINS - first;
        int n = count < space ? count : space;
        GranularGpuSpan span = { .count = n, .owner = grains[0].owner, .cellSize = fmaxf(cellSize, 0.04f) };
        for (int i = 0; i < n; i++) {
            const GranularGrainState *g = &grains[i];
            span.life = fmaxf(span.life, g->lifetime);
            span.cellSize = fmaxf(span.cellSize, g->radius * 2.3f);
            int vertices = GranularGpu_VertexCount(g->materialId);
            if (vertices > span.vertices) span.vertices = vertices;
            const GranularMaterialProfile *profile = GranularSim_GetMaterialProfile((GranularMaterialId)g->materialId);
            s_uploadBuf[i] = (GranularGpuGrain){
                g->position.x, g->position.y, g->position.z, g->radius,
                g->velocity.x, g->velocity.y, g->velocity.z, g->lifetime,
                g->seed, (float)g->materialId, g->contactAO, (float)g->flags,
                0.0f, g->seed * 6.2831853f, 2.0f + g->seed * 3.0f, profile->grainAspect
            };
            s_bodyUploadBuf[i] = GranularGpu_PackBodyForGrain(g, profile);
        }
        rlUpdateShaderBuffer(s_stateA, s_uploadBuf, (unsigned int)(sizeof(*s_uploadBuf) * n),
                             (unsigned int)(sizeof(*s_uploadBuf) * first));
        rlUpdateShaderBuffer(s_motionBodySsbo, s_bodyUploadBuf, (unsigned int)(sizeof(*s_bodyUploadBuf) * n),
                             (unsigned int)(sizeof(*s_bodyUploadBuf) * first));
        s_spans[first] = span;
        if (first == s_grainCount) s_grainCount += n;
        else if (space > n) s_spans[first + n] = (GranularGpuSpan){ .count = space - n };
        s_occupied += n;
        if (span.vertices > s_grainVertices) s_grainVertices = span.vertices;
        s_cellSize = fmaxf(s_cellSize, span.cellSize);
        first += n;
        grains += n;
        count -= n;
    }
}

void GranularGpu_UploadGrains(const GranularGrainState *grains, int count,
                              Vector3 receiverPoint, Vector3 receiverNormal,
                              float cellSize, const GranularMaterialProfile *mat)
{
    if (!s_available || !grains || count <= 0) return;
    if (count > GRANULAR_GPU_MAX_GRAINS) count = GRANULAR_GPU_MAX_GRAINS;
    if (!Granular_IsFiniteVec(receiverPoint) || !isfinite(cellSize)) return;
    for (int i=0;i<count;i++) if (!Granular_IsValidGrain(&grains[i])) return;

    s_grainCount = s_occupied = s_grainVertices = 0;
    s_receiverPoint = receiverPoint;
    s_receiverNormal = isfinite(Vector3LengthSqr(receiverNormal)) && Vector3LengthSqr(receiverNormal) > 1e-5f
        ? Vector3Normalize(receiverNormal) : (Vector3){0.0f, 1.0f, 0.0f};
    s_cellSize = 0.04f;
    if (mat) s_activeMat = *mat;
    GranularGpu_Insert(grains, count, cellSize);
    if (!s_gridReady) GranularGpu_ClearGrid();
}

int GranularGpu_AppendGrains(const GranularGrainState *grains, int count,
                             Vector3 receiverPoint, Vector3 receiverNormal,
                             float cellSize)
{
    if (!s_available || !grains || count <= 0) return 0;
    const int quality=GfxQuality_Get();
    int cap = quality <= GFX_LOW ? 1024 : (quality >= GFX_HIGH ? GRANULAR_GPU_MAX_GRAINS : 2048);
    if (!Granular_IsFiniteVec(receiverPoint) || !isfinite(cellSize)) return 0;
    int available=cap-s_occupied;
    if (available <= 0) return 0;
    if (count > available) count = available;
    for (int i=0;i<count;i++) if (!Granular_IsValidGrain(&grains[i])) return 0;
    if (s_occupied <= 0) {
        const GranularMaterialProfile *mat = GranularSim_GetMaterialProfile((GranularMaterialId)grains[0].materialId);
        GranularGpu_UploadGrains(grains, count, receiverPoint, receiverNormal, cellSize, mat);
    } else {
        GranularGpu_Insert(grains, count, cellSize);
    }
    return count;
}

void GranularGpu_SetWaves(const GranularWaveDesc *waves, int waveCount)
{
    if (!waves || waveCount <= 0) {
        s_waveCount = 0;
        return;
    }
    int n = waveCount > GRANULAR_MAX_ACTIVE_WAVES ? GRANULAR_MAX_ACTIVE_WAVES : waveCount;
    s_waveCount = 0;
    for (int i = 0; i < n; i++) {
        const GranularWaveDesc *w = &waves[i];
        if (!Granular_IsValidWave(w) || w->elapsed >= w->duration) continue;
        s_waveUpload[s_waveCount++] = (GranularGpuWave){
            .originX = w->origin.x, .originY = w->origin.y, .originZ = w->origin.z, .radius = w->radius,
            .dirX = w->direction.x, .dirY = w->direction.y, .dirZ = w->direction.z, .topRadius = w->topRadius,
            .length = w->length, .axialSpeed = w->axialSpeed, .waveSpeed = w->waveSpeed, .swirlSpeed = w->swirlSpeed,
            .inwardPull = w->inwardPull, .liftAccel = w->liftAccel, .analyticLock = w->analyticLock, .duration = w->duration,
            .attackTime = w->attackTime, .fadeTime = w->fadeTime, .elapsed = w->elapsed, .kind = (float)w->kind,
            .loopTop = w->loopTop ? 1.0f : 0.0f,
            .stormVelX = w->stormVelocity.x, .stormVelY = w->stormVelocity.y, .stormVelZ = w->stormVelocity.z,
            .spinDown = w->spinDown, .pad0 = w->implosionPull, .pad1 = w->swayAmp, .pad2 = 0.0f
        };
    }
}

void GranularGpu_SetImpulse(Vector3 center, float radius,
                            Vector3 accel, float swirlRadPerSec)
{
    if (!Granular_IsFiniteVec(center) || !Granular_IsFiniteVec(accel) || !isfinite(radius) || !isfinite(swirlRadPerSec)) return;
    s_impulseCenter = center;
    s_impulseRadius = radius;
    s_impulseAccel = accel;
    s_impulseSwirl = swirlRadPerSec;
}

void GranularGpu_SetTornadoFunnelEx(Vector3 basePos, float baseRadius, float topRadius,
                                    float height, float swirlSpeed, float updraftSpeed,
                                    float swayAmp, float implosionPull, bool active)
{
    if (active && (!Granular_IsFiniteVec(basePos) || !isfinite(baseRadius) || baseRadius<=0 ||
        !isfinite(topRadius) || topRadius<=0 || !isfinite(height) || height<=0 ||
        !isfinite(swirlSpeed) || !isfinite(updraftSpeed) || !isfinite(swayAmp) || !isfinite(implosionPull))) return;
    if (active) {
        s_funnelActive = 1;
        s_funnelSpinDown = 0.0f;
        s_funnelSpinDownTimer = 0.0f;
        if (s_funnelHasPrevBase) {
            float dtEst = fmaxf(s_lastStepDt,0.001f);
            Vector3 v = Vector3Scale(Vector3Subtract(basePos, s_funnelPrevBase), 1.0f / dtEst);
            float spd = Vector3Length(v);
            if (!isfinite(spd)) v=(Vector3){0};
            else if (spd > 25.0f) v = Vector3Scale(v, 25.0f / spd);
            s_funnelVelocity = Vector3Lerp(s_funnelVelocity, v, 1.0f-expf(-35.8702f*dtEst));
        } else {
            s_funnelVelocity = (Vector3){0};
            s_funnelHasPrevBase = true;
        }
        s_funnelPrevBase = basePos;
        s_funnelBase = basePos;
        s_funnelBaseRadius = baseRadius;
        s_funnelTopRadius = topRadius;
        s_funnelHeight = height;
        s_funnelSwirlSpeed = swirlSpeed;
        s_funnelUpdraftSpeed = updraftSpeed;
        s_funnelSwayAmp = swayAmp > 0.001f ? swayAmp : 0.24f;
        s_funnelImplosion = Clamp(implosionPull, 0.0f, 1.0f);
        s_receiverPoint = basePos;
    } else {
        if (s_funnelActive && s_funnelSpinDownTimer <= 0.0f) {
            // Enter 0.55s spin-down collapse instead of cutting centripetal force abruptly
            s_funnelSpinDownTimer = 0.55f;
            s_funnelSpinDown = 0.0f;
            s_funnelImplosion = 0.0f;
            s_funnelVelocity = Vector3Scale(s_funnelVelocity, 0.35f);
        }
        s_funnelHasPrevBase = false;
    }
}

void GranularGpu_SetTornadoFunnel(Vector3 basePos, float baseRadius, float topRadius,
                                  float height, float swirlSpeed, float updraftSpeed,
                                  bool active)
{
    GranularGpu_SetTornadoFunnelEx(basePos, baseRadius, topRadius, height,
                                   swirlSpeed, updraftSpeed, 0.24f, 0.0f, active);
}

void GranularGpu_Update(float dt)
{
    dt=Granular_StepTime(dt);
    if (!s_available || dt<=0.0f) return;
    s_lastStepDt=dt;

    if (s_funnelSpinDownTimer > 0.0f) {
        s_funnelSpinDownTimer -= dt;
        s_funnelSpinDown = Clamp(1.0f - (s_funnelSpinDownTimer / 0.55f), 0.0f, 1.0f);
        s_funnelVelocity = Vector3Scale(s_funnelVelocity, expf(-5.0f * dt));
        if (s_funnelSpinDownTimer <= 0.0f) {
            s_funnelActive = 0;
            s_funnelSpinDown = 0.0f;
            s_funnelSpinDownTimer = 0.0f;
            s_funnelVelocity = (Vector3){0};
        }
    }

    float startTime=s_elapsedTime;
    s_elapsedTime += dt;
    if (s_grainCount<=0) {s_impulseRadius=0.0f; return;}
    float subDt = dt * 0.5f;
    unsigned int groups = (unsigned int)((s_grainCount + 255) / 256);
    int cells = GRANULAR_GPU_GRID_CELLS;

    MotionFields_PackGpu(&s_motionScene);
    unsigned int sceneBytes = (unsigned int)(offsetof(MotionGpuScene, fields) +
                                             (s_motionScene.meta[0] > MOTION_GPU_MAX_FIELDS ? MOTION_GPU_MAX_FIELDS : s_motionScene.meta[0]) * sizeof(MotionGpuField));
    // Empty registries often keep identical zone wind for many frames.
    if (sceneBytes > sizeof(s_sceneHeader) || !s_sceneHeaderValid ||
        memcmp(s_sceneHeader, &s_motionScene, sizeof(s_sceneHeader)) != 0) {
        rlUpdateShaderBuffer(s_motionSceneSsbo, &s_motionScene, sceneBytes, 0);
        memcpy(s_sceneHeader, &s_motionScene, sizeof(s_sceneHeader));
        s_sceneHeaderValid = true;
    }
    if (s_waveCount > 0) {
        rlUpdateShaderBuffer(s_waveSsbo, s_waveUpload, (unsigned int)(sizeof(GranularGpuWave) * s_waveCount), 0);
    }

    if (!s_gridReady || s_gridStamp > GRANULAR_STAMP_WRAP) GranularGpu_ClearGrid();

    rlEnableShader(s_program);
    rlBindShaderBuffer(s_waveSsbo, 4);
    rlBindShaderBuffer(s_motionSceneSsbo, 5);
    rlBindShaderBuffer(s_motionBodySsbo, 6);
    rlSetUniform(s_compUni.gridCellCount, &cells, RL_SHADER_UNIFORM_INT, 1);
    rlSetUniform(s_compUni.grainCount, &s_grainCount, RL_SHADER_UNIFORM_INT, 1);
    rlSetUniform(s_compUni.dt, &subDt, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.cellSize, &s_cellSize, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.receiverPoint, &s_receiverPoint.x, RL_SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(s_compUni.receiverNormal, &s_receiverNormal.x, RL_SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(s_compUni.gridOrigin, &s_receiverPoint.x, RL_SHADER_UNIFORM_VEC3, 1);
    if (s_compUni.bgWindVel >= 0) {
        Vector3 bgWind = Wind_EvaluateBackgroundVelocity(s_receiverPoint, s_elapsedTime);
        if (!Granular_IsFiniteVec(bgWind)) bgWind = (Vector3){0};
        rlSetUniform(s_compUni.bgWindVel, &bgWind.x, RL_SHADER_UNIFORM_VEC3, 1);
    }

    rlSetUniform(s_compUni.springStiffness, &s_activeMat.springStiffness, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.dashpotDamping, &s_activeMat.dashpotDamping, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.shearFrictionMu, &s_activeMat.shearFrictionMu, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.rollingResistance, &s_activeMat.rollingResistance, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.cohesion, &s_activeMat.cohesion, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.airDrag, &s_activeMat.airDrag, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.saltationSplash, &s_activeMat.saltationSplash, RL_SHADER_UNIFORM_FLOAT, 1);

    rlSetUniform(s_compUni.impulseCenter, &s_impulseCenter.x, RL_SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(s_compUni.impulseRadius, &s_impulseRadius, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.impulseAccel, &s_impulseAccel.x, RL_SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(s_compUni.impulseSwirl, &s_impulseSwirl, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.funnelActive, &s_funnelActive, RL_SHADER_UNIFORM_INT, 1);
    rlSetUniform(s_compUni.funnelBase, &s_funnelBase.x, RL_SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(s_compUni.funnelVelocity, &s_funnelVelocity.x, RL_SHADER_UNIFORM_VEC3, 1);
    rlSetUniform(s_compUni.funnelSpinDown, &s_funnelSpinDown, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.funnelBaseRadius, &s_funnelBaseRadius, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.funnelTopRadius, &s_funnelTopRadius, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.funnelHeight, &s_funnelHeight, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.funnelSwirlSpeed, &s_funnelSwirlSpeed, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.funnelUpdraftSpeed, &s_funnelUpdraftSpeed, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s_compUni.funnelSwayAmp >= 0) rlSetUniform(s_compUni.funnelSwayAmp, &s_funnelSwayAmp, RL_SHADER_UNIFORM_FLOAT, 1);
    if (s_compUni.funnelImplosion >= 0) rlSetUniform(s_compUni.funnelImplosion, &s_funnelImplosion, RL_SHADER_UNIFORM_FLOAT, 1);
    rlSetUniform(s_compUni.waveCount, &s_waveCount, RL_SHADER_UNIFORM_INT, 1);

    for (int sub = 0; sub < 2; sub++) {
        float subTime=startTime+(float)sub*subDt;
        rlSetUniform(s_compUni.time,&subTime,RL_SHADER_UNIFORM_FLOAT,1);
        float motionOffset=-(float)(2-sub)*subDt;
        if (s_compUni.motionTimeOffset>=0) rlSetUniform(s_compUni.motionTimeOffset,&motionOffset,RL_SHADER_UNIFORM_FLOAT,1);
        /* Apply one-shot impulse on substep 0 only so it is never double-integrated. */
        float subImpRadius = (sub == 0) ? s_impulseRadius : 0.0f;
        rlSetUniform(s_compUni.impulseRadius, &subImpRadius, RL_SHADER_UNIFORM_FLOAT, 1);
        if (s_waveCount > 0) {
            float waveOffset = (float)sub * subDt;
            rlSetUniform(s_compUni.waveTimeOffset, &waveOffset, RL_SHADER_UNIFORM_FLOAT, 1);
        }
        // Phase 1: integrate + insert into grid
        s_gridStamp++;
        int phase = 1;
        rlBindShaderBuffer(s_stateA, 0);
        rlBindShaderBuffer(s_stateB, 1);
        rlBindShaderBuffer(s_heads, 2);
        rlBindShaderBuffer(s_next, 3);
        rlSetUniform(s_compUni.gridStamp, &s_gridStamp, RL_SHADER_UNIFORM_INT, 1);
        rlSetUniform(s_compUni.phase, &phase, RL_SHADER_UNIFORM_INT, 1);
        rlComputeShaderDispatch(groups, 1, 1);

        unsigned int tmp = s_stateA; s_stateA = s_stateB; s_stateB = tmp;

        // Phase 2: DEM 27-cell neighbor solve
        phase = 2;
        rlBindShaderBuffer(s_stateA, 0);
        rlBindShaderBuffer(s_stateB, 1);
        rlSetUniform(s_compUni.phase, &phase, RL_SHADER_UNIFORM_INT, 1);
        rlComputeShaderDispatch(groups, 1, 1);

        tmp = s_stateA; s_stateA = s_stateB; s_stateB = tmp;
        if (s_waveCount>0) {
            for (int i=0;i<s_waveCount;i++) s_waveUpload[i].elapsed += subDt;
        }
    }

    rlDisableShader();
    // A grain expiring during substep 2 can still collide in substep 1.
    // Retire its span and shrink the broad phase only after both dispatches.
    GranularGpu_AgeSpans(subDt, 0);
    s_impulseRadius = 0.0f;
}

void GranularGpu_DrawBody(Camera3D camera, const GranularMaterialProfile *mat)
{
    if (!s_available || (s_grainCount <= 0 && s_bedCount <= 0)) return;
    const GranularMaterialProfile *m = mat ? mat : &s_activeMat;

    Matrix view = MatrixLookAt(camera.position, camera.target, camera.up);
    float aspect = (float)GetScreenWidth() / (float)fmaxf((float)GetScreenHeight(), 1.0f);
    Matrix projection;
    if (camera.projection == CAMERA_ORTHOGRAPHIC) {
        double top = camera.fovy * 0.5;
        projection = MatrixOrtho(-top * aspect, top * aspect, -top, top, 0.0001, 150.0);
    } else {
        double top = tan(camera.fovy * 0.5 * DEG2RAD);
        projection = MatrixFrustum(-top * aspect, top * aspect, -top, top, 1.0, 1000.0);
    }

    float baseCol[3] = {m->baseColor.r / 255.0f, m->baseColor.g / 255.0f, m->baseColor.b / 255.0f};
    float shadCol[3] = {m->shadowColor.r / 255.0f, m->shadowColor.g / 255.0f, m->shadowColor.b / 255.0f};
    float highCol[3] = {m->highlightColor.r / 255.0f, m->highlightColor.g / 255.0f, m->highlightColor.b / 255.0f};
    float lightDir[3] = {0.42f, 0.82f, 0.39f};

    float shadowEnabled = (EnvShadow_IsEnabled() && GfxQuality_Get() > GFX_UNLIT) ? 1.0f : 0.0f;
    Matrix lightVP = EnvShadow_GetLightVP();
    Texture2D shadowMap = EnvShadow_GetShadowMap();
    float shadowTexel = (shadowMap.width > 0) ? (1.0f / (float)shadowMap.width) : (1.0f / 1024.0f);

    BeginShaderMode(s_renderShader);
    if (s_drawUni.view >= 0) SetShaderValueMatrix(s_renderShader, s_drawUni.view, view);
    if (s_drawUni.projection >= 0) SetShaderValueMatrix(s_renderShader, s_drawUni.projection, projection);
    if (s_drawUni.lightVP >= 0) SetShaderValueMatrix(s_renderShader, s_drawUni.lightVP, lightVP);
    if (s_drawUni.time >= 0) SetShaderValue(s_renderShader, s_drawUni.time, &s_elapsedTime, SHADER_UNIFORM_FLOAT);
    if (s_drawUni.baseColor >= 0) SetShaderValue(s_renderShader, s_drawUni.baseColor, baseCol, SHADER_UNIFORM_VEC3);
    if (s_drawUni.shadowColor >= 0) SetShaderValue(s_renderShader, s_drawUni.shadowColor, shadCol, SHADER_UNIFORM_VEC3);
    if (s_drawUni.highlightColor >= 0) SetShaderValue(s_renderShader, s_drawUni.highlightColor, highCol, SHADER_UNIFORM_VEC3);
    if (s_drawUni.glintIntensity >= 0) SetShaderValue(s_renderShader, s_drawUni.glintIntensity, &m->glintIntensity, SHADER_UNIFORM_FLOAT);
    if (s_drawUni.glintSharpness >= 0) SetShaderValue(s_renderShader, s_drawUni.glintSharpness, &m->glintSharpness, SHADER_UNIFORM_FLOAT);
    if (s_drawUni.lightDir >= 0) SetShaderValue(s_renderShader, s_drawUni.lightDir, lightDir, SHADER_UNIFORM_VEC3);
    if (s_drawUni.camPos >= 0) SetShaderValue(s_renderShader, s_drawUni.camPos, &camera.position.x, SHADER_UNIFORM_VEC3);
    if (s_drawUni.shadowEnabled >= 0) SetShaderValue(s_renderShader, s_drawUni.shadowEnabled, &shadowEnabled, SHADER_UNIFORM_FLOAT);
    if (shadowEnabled > 0.5f) {
        if (s_drawUni.shadowMap >= 0 && shadowMap.id > 0) SetShaderValueTexture(s_renderShader, s_drawUni.shadowMap, shadowMap);
        if (s_drawUni.shadowTexel >= 0) SetShaderValue(s_renderShader, s_drawUni.shadowTexel, &shadowTexel, SHADER_UNIFORM_FLOAT);
    }

    rlEnableShader(s_renderShader.id);
    rlEnableVertexArray(s_vao);
    if (s_grainCount > 0) {
        float noCull = 0.0f;
        if (s_drawUni.maxDrawDist >= 0) SetShaderValue(s_renderShader, s_drawUni.maxDrawDist, &noCull, SHADER_UNIFORM_FLOAT);
        rlBindShaderBuffer(s_stateA, 0);
        rlDrawVertexArrayInstanced(0, s_grainVertices, s_grainCount);
    }
    if (s_bedCount > 0 && s_bedSsbo > 0) {
        float bedCull = 30.0f;
        if (s_drawUni.maxDrawDist >= 0) SetShaderValue(s_renderShader, s_drawUni.maxDrawDist, &bedCull, SHADER_UNIFORM_FLOAT);
        rlBindShaderBuffer(s_bedSsbo, 0);
        rlDrawVertexArrayInstanced(0, s_bedVertices, s_bedCount);
    }
    rlDisableVertexArray();
    rlDisableShader();
    EndShaderMode();
}

void GranularGpu_UploadBed(const GranularGrainState *grains, int count)
{
    if (!s_available || !grains || count <= 0) {
        s_bedCount = 0;
        return;
    }
    if (count > GRANULAR_MAP_BED_MAX) count = GRANULAR_MAP_BED_MAX;
    if (!s_bedSsbo) {
        s_bedSsbo = rlLoadShaderBuffer(sizeof(GranularGpuGrain) * GRANULAR_MAP_BED_MAX, NULL, RL_DYNAMIC_DRAW);
        if (!s_bedSsbo) {s_bedCount=0; return;}
    }

    static GranularGpuGrain s_bedUpload[GRANULAR_MAP_BED_MAX];
    s_bedVertices = 0;
    for (int i = 0; i < count; i++) {
        const GranularGrainState *g = &grains[i];
        int vertices = GranularGpu_VertexCount(g->materialId);
        if (vertices > s_bedVertices) s_bedVertices = vertices;
        s_bedUpload[i] = (GranularGpuGrain){
            g->position.x, g->position.y, g->position.z, g->radius,
            0.0f, 0.0f, 0.0f, g->lifetime,
            g->seed, (float)g->materialId, 0.25f, 1.0f,
            0.0f, g->seed * 6.2831853f, 0.0f,
            GranularSim_GetMaterialProfile((GranularMaterialId)g->materialId)->grainAspect
        };
    }
    rlUpdateShaderBuffer(s_bedSsbo, s_bedUpload, (unsigned int)(sizeof(GranularGpuGrain) * count), 0);
    s_bedCount = count;
}

void GranularGpu_HideBedIndices(const int *indices, int count)
{
    if (!s_available || !s_bedSsbo || !indices || count <= 0) return;
    static const GranularGpuGrain kZeroGrain = {0};
    for (int i = 0; i < count; i++) {
        int idx = indices[i];
        if (idx >= 0 && idx < s_bedCount) {
            rlUpdateShaderBuffer(s_bedSsbo, &kZeroGrain, sizeof(GranularGpuGrain),
                                 (unsigned int)(idx * (int)sizeof(GranularGpuGrain)));
        }
    }
}

void GranularGpu_ClearBed(void)
{
    s_bedCount = 0;
}

void GranularGpu_DrawShadowPass(void)
{
    if (!s_available || !EnvShadow_IsEnabled() || GfxQuality_Get() < GFX_MED) return;
    if (s_shadowShader.id == 0 || s_shadowShader.id == rlGetShaderIdDefault()) return;
    // Fine continuum grains already return before projection in the shadow VS.
    bool dynamicShadow = s_grainCount > 0 && s_grainVertices > 6;
    bool bedShadow = s_bedCount > 0 && s_bedSsbo > 0 && s_bedVertices > 6;
    if (!dynamicShadow && !bedShadow) return;

    Matrix lightVP = EnvShadow_GetLightVP();
    Vector3 focus = EnvShadow_GetFocus();

    BeginShaderMode(s_shadowShader);
    if (s_shadowUni.lightVP >= 0) SetShaderValueMatrix(s_shadowShader, s_shadowUni.lightVP, lightVP);
    if (s_shadowUni.camPos >= 0) SetShaderValue(s_shadowShader, s_shadowUni.camPos, &focus.x, SHADER_UNIFORM_VEC3);

    rlEnableShader(s_shadowShader.id);
    rlEnableVertexArray(s_vao);
    if (dynamicShadow) {
        float noCull = 0.0f;
        if (s_shadowUni.maxDrawDist >= 0) SetShaderValue(s_shadowShader, s_shadowUni.maxDrawDist, &noCull, SHADER_UNIFORM_FLOAT);
        rlBindShaderBuffer(s_stateA, 0);
        rlDrawVertexArrayInstanced(0, s_grainVertices, s_grainCount);
    }
    if (bedShadow) {
        float bedShadowCull = 20.0f;
        if (s_shadowUni.maxDrawDist >= 0) SetShaderValue(s_shadowShader, s_shadowUni.maxDrawDist, &bedShadowCull, SHADER_UNIFORM_FLOAT);
        rlBindShaderBuffer(s_bedSsbo, 0);
        rlDrawVertexArrayInstanced(0, s_bedVertices, s_bedCount);
    }
    rlDisableVertexArray();
    rlDisableShader();
    EndShaderMode();
}

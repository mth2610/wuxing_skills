#include "core/liquid/liquid_surface.h"
#include "core/time_fx.h"
#include "core/resource_manager.h"
#include "core/scene_targets.h"
#include "core/screen_distort.h"
#include "core/particles/particle_manager.h"
#include "core/liquid/liquid_pbd_gpu.h"
#include "core/liquid/liquid_capture_cpu.h"
#include "core/liquid/liquid_capture_budget.h"
#include "core/particles/gpu/particle_gpu_legacy.h"
#include "core/gfx_quality.h"
#include "core/presets/vc_material.h"
#include "core/vfx_light.h"
#include "environment/environment_system.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

#define LIQUID_OPTICAL_POINT_LIGHTS 4
#define LIQUID_SURFACE_MAX_GPU_STREAMS 16
#define LIQUID_SURFACE_MAX_CPU_STREAMS 32
#define LIQUID_GATE_STAMP_TTL 0.10
#define LIQUID_TIGHT_BOUNDS_MAX_COVERAGE 0.75f

typedef LiquidCaptureCPUInstance LiquidSurfaceParticle;
typedef struct LiquidScreenRectNorm {
    float u0, top0, u1, bot1;
    bool valid;
} LiquidScreenRectNorm;

static LiquidSurfaceParticle s_particles[LIQUID_SURFACE_MAX_PARTICLES];
static ParticleSurfaceSample s_cpuSamples[LIQUID_SURFACE_MAX_PARTICLES];
static int s_count;
static ParticleRenderStream s_gpuStreams[LIQUID_SURFACE_MAX_GPU_STREAMS];
static int s_gpuStreamMaterial[LIQUID_SURFACE_MAX_GPU_STREAMS];
static float s_gpuStreamKernel[LIQUID_SURFACE_MAX_GPU_STREAMS];
static int s_gpuStreamCount;
static ParticleRenderStream s_cpuStreams[LIQUID_SURFACE_MAX_CPU_STREAMS];
static int s_cpuStreamMaterial[LIQUID_SURFACE_MAX_CPU_STREAMS];
static float s_cpuStreamKernel[LIQUID_SURFACE_MAX_CPU_STREAMS];
static int s_cpuStreamCount;
static LiquidSurfaceStats s_stats;
static int s_streamRejected, s_directRequested;
static bool s_captureBatch = true, s_cpuImpostor = true, s_profile;
static bool s_useTightBounds = true;
static bool s_shadersBroken;
static bool s_frameCaptured;
static unsigned int s_profileFrames;
static RenderTexture2D s_occupancy;
static Shader s_occupancyShader;
static int s_occupancyLoc = -1, s_useOccupancyLoc = -1;
static bool s_useOccupancy = false;

LiquidSurfaceStats LiquidSurface_GetStats(void) { return s_stats; }
static double LiquidSurface_HostClock(void) { return s_profile ? GetTime() : 0.0; }
static double LiquidSurface_HostElapsed(double start) { return s_profile ? (GetTime() - start) * 1000.0 : 0.0; }

static LiquidDesc s_materials[LIQUID_SURFACE_MATERIAL_SLOTS];
static unsigned int s_materialUse[LIQUID_SURFACE_MATERIAL_SLOTS];
static unsigned int s_materialClock = 1;
static int s_materialCount;
static int s_currentMaterial;
static Texture2D s_surfaceTex;
static RenderTexture2D s_capture, s_captureBack, s_thickness, s_thicknessScratch, s_smoothA, s_smoothB;
static RenderTexture2D s_sceneCopy;
static Shader s_captureShader, s_captureBackShader, s_smooth, s_composite;
static Shader s_thicknessResolve, s_thicknessBlur;
static int s_captureMaterialLoc = -1;
static int s_captureBackMaterialLoc = -1, s_captureBackMatchLoc = -1, s_captureBackFrontTexLoc = -1;
static int s_resolveBackLoc = -1, s_resolveInverseProjectionLoc = -1;
static int s_blurTexelLoc = -1, s_blurDirectionLoc = -1, s_blurRadiusLoc = -1;
static int s_texelLoc = -1, s_dirLoc = -1, s_fillLoc = -1;
static int s_smoothProjectionLoc = -1, s_smoothInverseProjectionLoc = -1;
static int s_kernelRadiusLoc = -1, s_filterRadiusLoc = -1, s_filter2DLoc = -1;
static int s_compositeTexelLoc = -1, s_sceneTexelLoc = -1, s_thicknessLoc = -1;
static int s_sceneLoc = -1, s_sceneDepthLoc = -1, s_hasDepthLoc = -1;
static int s_materialIdTexLoc = -1;
static int s_projectionLoc = -1, s_inverseProjectionLoc = -1, s_viewToWorldLoc = -1, s_qualityTierLoc = -1;
static int s_sunDirectionLoc = -1, s_sunColorLoc = -1, s_skyAmbientLoc = -1, s_groundAmbientLoc = -1;
static int s_pointLightCountLoc = -1, s_pointLightPosLoc = -1, s_pointLightColorLoc = -1;
static int s_materialBodyLoc = -1, s_materialGlowLoc = -1, s_materialSoftLoc = -1, s_materialOpticsLoc = -1;
static int s_timeLoc = -1;
static int s_compositeKernelRadiusLoc = -1;
static int s_compositeMultiLoc = -1, s_compositeSingleLoc = -1;
static int s_smoothMaterialLoc = -1, s_smoothKernelsLoc = -1, s_smoothMultiLoc = -1, s_smoothSourceMaterialLoc = -1;
static int s_compositeKernelsLoc = -1;

/* Material topology of the frame being composited. `u_multipleMaterials == 0`
 * lets the composite skip the 8-24 tap identity search entirely: with one
 * participant every fringe pixel belongs to that participant by construction. */
static int s_frameMultipleMaterials;
static int s_frameSingleMaterial;
static LiquidScreenRectNorm s_frameTightRect;
static Matrix s_fluidView, s_fluidProjection, s_fluidInverseProjection, s_fluidViewToWorld;
static Color s_materialBody = {32, 152, 148, 255};
static Color s_materialGlow = {36, 189, 173, 255};
static Color s_materialSoft = {168, 232, 224, 255};
static float s_reconstructionRadius = 0.022f;
static float s_submissionKernelRadius = 0.022f;
static float s_materialKernel[LIQUID_SURFACE_MATERIAL_SLOTS];

static float s_frameBodyRadiusPx = -1.0f;
static float s_frameKernelRadiusPx = -1.0f;
static bool s_frameBoundsValid;
static Vector3 s_frameBoundsMin, s_frameBoundsMax;
static int s_reconstructionRoundOverride;
static unsigned int s_reconstructionABSeed = 0x5f3759dfu;
static int s_reconstructionABFrame, s_reconstructionABPrevRounds;
static double s_reconstructionABMs[3];
static int s_reconstructionABCount[3];

static Camera3D s_lastCamera;
static bool s_hasCamera;
static double s_surfaceRunStamp = -1000.0;
static double s_radiusOwnerStamp = -1000.0;
static int s_radiusOwnerPriority = -1;
static int s_frameOwnerPriority = -1;
static float s_frameTimeEmaMs = 16.6f;
static double s_frameTimeEmaStamp = -1000.0;
static float s_captureScaleOverride;

static inline void LiquidSurface_SetUniform(Shader shader, int loc, const void *value, int type)
{
    if (loc >= 0)
        SetShaderValue(shader, loc, value, type);
}

static inline void LiquidSurface_SetUniformV(Shader shader, int loc, const void *value, int type, int count)
{
    if (loc >= 0)
        SetShaderValueV(shader, loc, value, type, count);
}

static inline void LiquidSurface_SetUniformMatrix(Shader shader, int loc, Matrix mat)
{
    if (loc >= 0)
        SetShaderValueMatrix(shader, loc, mat);
}

static inline void LiquidSurface_SetUniformTexture(Shader shader, int loc, Texture2D tex)
{
    if (loc >= 0)
        SetShaderValueTexture(shader, loc, tex);
}

static void LiquidSurface_SceneSize(int *outW, int *outH)
{
    int w = SceneTargets_GetWidth();
    int h = SceneTargets_GetHeight();
    if (w <= 0 || h <= 0)
    {
        w = GetScreenWidth();
        h = GetScreenHeight();
    }
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    *outW = w;
    *outH = h;
}

static bool LiquidSurface_TargetsReady(void)
{
    return s_capture.id != 0 && s_captureBack.id != 0 &&
           s_thickness.id != 0 && s_thicknessScratch.id != 0 &&
           s_smoothA.id != 0 && s_smoothB.id != 0;
}

static void LiquidSurface_RecordKernel(int slot, float radius)
{
    if (slot >= 0 && slot < LIQUID_SURFACE_MATERIAL_SLOTS && isfinite(radius) && radius > 0.0f)
        s_materialKernel[slot] = fmaxf(s_materialKernel[slot], radius);
}

static void LiquidSurface_ResetFrameState(void)
{
    for (int slot = 0; slot < LIQUID_SURFACE_MATERIAL_SLOTS; slot++)
        s_materialKernel[slot] = 0.0f;
    s_count = 0;
    s_cpuStreamCount = 0;
    s_gpuStreamCount = 0;
    s_directRequested = 0;
    s_streamRejected = 0;
    s_frameBodyRadiusPx = -1.0f;
    s_frameKernelRadiusPx = -1.0f;
    s_frameBoundsValid = false;
    s_frameTightRect.valid = false;
    s_frameCaptured = false;
    s_frameOwnerPriority = -1;
}

static Vector3 LiquidSurface_ColorToVec3(Color color)
{
    return (Vector3){
        color.r / 255.0f,
        color.g / 255.0f,
        color.b / 255.0f};
}

static Vector3 LiquidSurface_TransformDirection(Vector3 direction, Matrix matrix)
{
    return (Vector3){
        matrix.m0 * direction.x + matrix.m4 * direction.y + matrix.m8 * direction.z,
        matrix.m1 * direction.x + matrix.m5 * direction.y + matrix.m9 * direction.z,
        matrix.m2 * direction.x + matrix.m6 * direction.y + matrix.m10 * direction.z};
}

static Matrix LiquidSurface_MakeProjection(Camera3D camera)
{
    int sceneW, sceneH;
    LiquidSurface_SceneSize(&sceneW, &sceneH);
    float aspect = (float)sceneW / (float)sceneH;
    if (camera.projection == CAMERA_ORTHOGRAPHIC)
    {
        double top = camera.fovy * 0.5;
        double right = top * aspect;
        return MatrixOrtho(-right, right, -top, top, 0.0001, 150.0);
    }
    double top = tan(camera.fovy * 0.5 * DEG2RAD);
    double right = top * aspect;
    return MatrixFrustum(-right, right, -top, top, 1.0, 1000.0);
}

static void LiquidSurface_BeginCaptureMode3D(int targetW, int targetH)
{
    rlDrawRenderBatchActive();
    rlViewport(0, 0, targetW, targetH);
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(s_fluidProjection));
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(s_fluidView));
    rlEnableDepthTest();
}

static void LiquidSurface_EndCaptureMode3D(void)
{
    rlDrawRenderBatchActive();
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlLoadIdentity();
    rlDisableDepthTest();
}

static RenderTexture2D LiquidSurface_LoadDepthTargetEx(int w, int h, bool carriesMaterial)
{
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id)
        return t;
    rlEnableFramebuffer(t.id);
    int format = carriesMaterial ? RL_PIXELFORMAT_UNCOMPRESSED_R32G32B32A32
                                 : RL_PIXELFORMAT_UNCOMPRESSED_R32;
    t.texture.id = rlLoadTexture(NULL, w, h, format, 1);
    t.texture.width = w;
    t.texture.height = h;
    t.texture.format = format;
    t.texture.mipmaps = 1;
    t.depth.id = rlLoadTextureDepth(w, h, false);
    t.depth.width = w;
    t.depth.height = h;
    t.depth.mipmaps = 1;
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
    rlFramebufferAttach(t.id, t.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(t.id))
        TraceLog(LOG_WARNING, "LiquidSurface: depth target incomplete");
    rlDisableFramebuffer();
    SetTextureFilter(t.texture, carriesMaterial ? TEXTURE_FILTER_POINT
                                                : TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
    return t;
}

static RenderTexture2D LiquidSurface_LoadColorTarget(int w, int h, int format)
{
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id)
        return t;
    rlEnableFramebuffer(t.id);
    t.texture.id = rlLoadTexture(NULL, w, h, format, 1);
    t.texture.width = w;
    t.texture.height = h;
    t.texture.format = format;
    t.texture.mipmaps = 1;
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0,
                        RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(t.id))
        TraceLog(LOG_WARNING, "LiquidSurface: scene copy target incomplete");
    rlDisableFramebuffer();
    SetTextureFilter(t.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
    return t;
}

static RenderTexture2D LiquidSurface_LoadScalarTarget(int w, int h)
{
    RenderTexture2D t = {0};
    t.id = rlLoadFramebuffer();
    if (!t.id)
        return t;
    rlEnableFramebuffer(t.id);
    t.texture.id = rlLoadTexture(NULL, w, h, RL_PIXELFORMAT_UNCOMPRESSED_R32, 1);
    t.texture.width = w;
    t.texture.height = h;
    t.texture.format = RL_PIXELFORMAT_UNCOMPRESSED_R32;
    t.texture.mipmaps = 1;
    rlFramebufferAttach(t.id, t.texture.id, RL_ATTACHMENT_COLOR_CHANNEL0,
                        RL_ATTACHMENT_TEXTURE2D, 0);
    if (!rlFramebufferComplete(t.id))
        TraceLog(LOG_WARNING, "LiquidSurface: scalar target incomplete");
    rlDisableFramebuffer();
    SetTextureFilter(t.texture, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(t.texture, TEXTURE_WRAP_CLAMP);
    return t;
}

static void LiquidSurface_UnloadTarget(RenderTexture2D *target)
{
    if (target->id)
    {
        UnloadRenderTexture(*target);
        *target = (RenderTexture2D){0};
    }
}

static void LiquidSurface_DrawEllipsoid(const LiquidSurfaceParticle *sp)
{
    rlPushMatrix();
    rlTranslatef(sp->position.x, sp->position.y, sp->position.z);
    rlScalef(sp->radii.x, sp->radii.y, sp->radii.z);
    DrawSphereEx((Vector3){0.0f, 0.0f, 0.0f}, 1.0f, 6, 6, WHITE);
    rlPopMatrix();
}

static float LiquidSurface_TargetScale(void)
{
    float scale = GfxQuality_Get() >= GFX_HIGH ? 0.75f : 0.60f;
    if (s_captureScaleOverride > 0.0f)
        scale = s_captureScaleOverride;
    if (scale < 0.25f)
        scale = 0.25f;
    if (scale > 1.0f)
        scale = 1.0f;
    return scale;
}

static void LiquidSurface_CreateTargets(int baseWidth, int baseHeight)
{
    if (baseWidth < 1)
        baseWidth = 1;
    if (baseHeight < 1)
        baseHeight = 1;
    float scale = LiquidSurface_TargetScale();
    int w = (int)(baseWidth * scale);
    int h = (int)(baseHeight * scale);
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;

    LiquidSurface_UnloadTarget(&s_capture);
    LiquidSurface_UnloadTarget(&s_captureBack);
    LiquidSurface_UnloadTarget(&s_thickness);
    LiquidSurface_UnloadTarget(&s_thicknessScratch);
    LiquidSurface_UnloadTarget(&s_smoothA);
    LiquidSurface_UnloadTarget(&s_smoothB);
    LiquidSurface_UnloadTarget(&s_occupancy);

    s_capture = LiquidSurface_LoadDepthTargetEx(w, h, true);
    s_captureBack = LiquidSurface_LoadDepthTargetEx(w, h, false);
    int tw = w / 2 > 1 ? w / 2 : 1;
    int th = h / 2 > 1 ? h / 2 : 1;
    s_thickness = LiquidSurface_LoadScalarTarget(tw, th);
    s_thicknessScratch = LiquidSurface_LoadScalarTarget(tw, th);
    s_smoothA = LiquidSurface_LoadScalarTarget(w, h);
    s_smoothB = LiquidSurface_LoadScalarTarget(w, h);
    SetTextureFilter(s_smoothA.texture, TEXTURE_FILTER_POINT);
    SetTextureFilter(s_smoothB.texture, TEXTURE_FILTER_POINT);
    s_occupancy = LiquidSurface_LoadScalarTarget((w + 7) / 8, (h + 7) / 8);
    SetTextureFilter(s_occupancy.texture, TEXTURE_FILTER_POINT);
}

static void LiquidSurface_SyncTargets(void)
{
    int baseWidth, baseHeight;
    LiquidSurface_SceneSize(&baseWidth, &baseHeight);
    float scale = LiquidSurface_TargetScale();
    int w = (int)(baseWidth * scale);
    int h = (int)(baseHeight * scale);
    if (w < 1)
        w = 1;
    if (h < 1)
        h = 1;
    if (s_capture.id && s_capture.texture.width == w && s_capture.texture.height == h)
        return;
    LiquidSurface_CreateTargets(baseWidth, baseHeight);
}

/* Projects the world-space AABB into normalized screen coordinates [u0, top0, u1, bot1].
 * Returns valid=false when any corner crosses behind the near plane so callers fall back
 * safely to full-screen quads. */
static LiquidScreenRectNorm LiquidSurface_ProjectBounds(Vector3 bmin, Vector3 bmax,
                                                        Matrix view, Matrix proj)
{
    LiquidScreenRectNorm out = {0.0f, 0.0f, 1.0f, 1.0f, false};
    float minU = 1e9f, maxU = -1e9f;
    float minTop = 1e9f, maxTop = -1e9f;

    for (int mask = 0; mask < 8; mask++)
    {
        Vector3 corner = {
            (mask & 1) ? bmax.x : bmin.x,
            (mask & 2) ? bmax.y : bmin.y,
            (mask & 4) ? bmax.z : bmin.z};
        Vector3 v = Vector3Transform(corner, view);
        float cx = proj.m0 * v.x + proj.m4 * v.y + proj.m8 * v.z + proj.m12;
        float cy = proj.m1 * v.x + proj.m5 * v.y + proj.m9 * v.z + proj.m13;
        float cw = proj.m3 * v.x + proj.m7 * v.y + proj.m11 * v.z + proj.m15;
        if (cw <= 0.001f)
            return out;
        float invW = 1.0f / cw;
        float u = cx * invW * 0.5f + 0.5f;
        float top = 0.5f - cy * invW * 0.5f;
        if (u < minU)
            minU = u;
        if (u > maxU)
            maxU = u;
        if (top < minTop)
            minTop = top;
        if (top > maxTop)
            maxTop = top;
    }

    out.u0 = Clamp(minU, 0.0f, 1.0f);
    out.u1 = Clamp(maxU, 0.0f, 1.0f);
    out.top0 = Clamp(minTop, 0.0f, 1.0f);
    out.bot1 = Clamp(maxTop, 0.0f, 1.0f);
    if (out.u1 <= out.u0 || out.bot1 <= out.top0)
        return out;
    out.valid = true;
    return out;
}

/* Draws either a padded sub-rectangle (exact UV match to full-screen flipY quad)
 * or the full target when bounds are unavailable or cover most of the screen. */
static void LiquidSurface_DrawQuadPass(Texture2D srcTex, int dstW, int dstH,
                                       const LiquidScreenRectNorm *rect, int padDstPx)
{
    if (rect && rect->valid)
    {
        int x0 = (int)floorf(rect->u0 * (float)dstW) - padDstPx;
        int x1 = (int)ceilf(rect->u1 * (float)dstW) + padDstPx;
        int y0 = (int)floorf(rect->top0 * (float)dstH) - padDstPx;
        int y1 = (int)ceilf(rect->bot1 * (float)dstH) + padDstPx;
        if (x0 < 0)
            x0 = 0;
        if (y0 < 0)
            y0 = 0;
        if (x1 > dstW)
            x1 = dstW;
        if (y1 > dstH)
            y1 = dstH;
        if (x1 <= x0 || y1 <= y0)
            return;

        float coverage = (float)(x1 - x0) * (float)(y1 - y0) / (float)(dstW * dstH);
        if (coverage < LIQUID_TIGHT_BOUNDS_MAX_COVERAGE)
        {
            float fx0 = (float)x0 / (float)dstW;
            float fx1 = (float)x1 / (float)dstW;
            float fy0 = (float)y0 / (float)dstH;
            float fy1 = (float)y1 / (float)dstH;
            float srcX = fx0 * (float)srcTex.width;
            float srcW = (fx1 - fx0) * (float)srcTex.width;
            float srcH = (fy1 - fy0) * (float)srcTex.height;
            float srcY = (1.0f - fy1) * (float)srcTex.height;
            DrawTexturePro(srcTex,
                           (Rectangle){srcX, srcY, srcW, -srcH},
                           (Rectangle){(float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0)},
                           (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
            return;
        }
    }

    DrawTexturePro(srcTex,
                   (Rectangle){0.0f, 0.0f, (float)srcTex.width, -(float)srcTex.height},
                   (Rectangle){0.0f, 0.0f, (float)dstW, (float)dstH},
                   (Vector2){0.0f, 0.0f}, 0.0f, WHITE);
}

void LiquidSurface_Init(int width, int height)
{
    s_shadersBroken = false;
    LiquidSurface_ResetFrameState();

    const char *batch = getenv("WUXING_LIQUID_CAPTURE_BATCH");
    const char *cpu = getenv("WUXING_LIQUID_CPU_IMPOSTOR");
    const char *roi = getenv("WUXING_LIQUID_OCCUPANCY");
    const char *tight = getenv("WUXING_LIQUID_TIGHT_BOUNDS");
    s_captureBatch = !batch || atoi(batch) != 0;
    s_cpuImpostor = (!cpu || atoi(cpu) != 0) && LiquidCaptureCPU_Init();
    /* Occupancy tiles are OFF unless asked for. The 8x8 tile pass is 1/64 of the
     * screen in pixels, but on MoltenVK the extra render pass + barrier costs
     * more than the tiles it lets the depth filter skip: measured on the
     * LIQUID BENCH (5 bodies, 1280x720) at 19.0 ms/frame with tiles vs 14.4 ms
     * without, and on a single WATER ORB at 20.0 ms vs 16.3 ms. It never pays
     * for itself here, so it is an opt-in diagnostic (WUXING_LIQUID_OCCUPANCY=1),
     * not a default. */
    s_useOccupancy = roi && atoi(roi) != 0;
    s_useTightBounds = !tight || atoi(tight) != 0;
    const char *profile = getenv("WUXING_LIQUID_PROFILE");
    s_profile = profile && atoi(profile) != 0;
    const char *capScale = getenv("WUXING_LIQUID_CAPTURE_SCALE");
    s_captureScaleOverride = (capScale && *capScale) ? (float)atof(capScale) : 0.0f;
    const char *roundOverride = getenv("WUXING_LIQUID_RECON_ROUNDS");
    if (!roundOverride)
        roundOverride = getenv("WUXING_FLUID_RECON_ROUNDS");
    s_reconstructionRoundOverride = roundOverride ? atoi(roundOverride) : 0;
    if (s_reconstructionRoundOverride < 1 || s_reconstructionRoundOverride > 3)
        s_reconstructionRoundOverride = 0;

    LiquidSurface_CreateTargets(width, height);
    s_occupancyShader = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_occupancy.fs");
    if (s_occupancyShader.id == rlGetShaderIdDefault())
        s_useOccupancy = false;
    s_captureShader = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_capture.fs");
    s_captureBackShader = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_capture_back.fs");
    s_thicknessResolve = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_thickness_resolve.fs");
    s_thicknessBlur = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_thickness_blur.fs");
    s_smooth = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_depth_narrow_range.fs");
    s_composite = ResourceManager_LoadShader(NULL, "core/liquid/shaders/liquid_surface.fs");

    unsigned int defaultShaderId = rlGetShaderIdDefault();
    if (s_smooth.id == defaultShaderId || s_composite.id == defaultShaderId ||
        s_thicknessResolve.id == defaultShaderId || s_thicknessBlur.id == defaultShaderId ||
        (!s_cpuImpostor && (s_captureShader.id == defaultShaderId || s_captureBackShader.id == defaultShaderId)))
    {
        TraceLog(LOG_ERROR, "LIQUID: surface shader failed to compile — screen-space fluid disabled");
        s_shadersBroken = true;
    }

    if (s_surfaceTex.id)
    {
        UnloadTexture(s_surfaceTex);
        s_surfaceTex = (Texture2D){0};
    }
    Image img = GenImageGradientRadial(64, 64, 0.0f, WHITE, BLANK);
    s_surfaceTex = LoadTextureFromImage(img);
    UnloadImage(img);
    SetTextureFilter(s_surfaceTex, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(s_surfaceTex, TEXTURE_WRAP_CLAMP);

    s_captureMaterialLoc = GetShaderLocation(s_captureShader, "u_materialId");
    s_captureBackMaterialLoc = GetShaderLocation(s_captureBackShader, "u_materialId");
    s_captureBackMatchLoc = GetShaderLocation(s_captureBackShader, "u_matchFrontMaterial");
    s_captureBackFrontTexLoc = GetShaderLocation(s_captureBackShader, "u_frontDepthTex");

    s_texelLoc = GetShaderLocation(s_smooth, "u_texel");
    s_dirLoc = GetShaderLocation(s_smooth, "u_direction");
    s_fillLoc = GetShaderLocation(s_smooth, "u_fillHoles");
    s_occupancyLoc = GetShaderLocation(s_smooth, "u_occupancyTex");
    s_useOccupancyLoc = GetShaderLocation(s_smooth, "u_useOccupancy");
    s_smoothProjectionLoc = GetShaderLocation(s_smooth, "u_projection");
    s_smoothInverseProjectionLoc = GetShaderLocation(s_smooth, "u_inverseProjection");
    s_kernelRadiusLoc = GetShaderLocation(s_smooth, "u_kernelRadius");
    s_smoothMaterialLoc = GetShaderLocation(s_smooth, "u_materialIdTex");
    s_smoothKernelsLoc = GetShaderLocation(s_smooth, "u_materialKernels");
    s_smoothMultiLoc = GetShaderLocation(s_smooth, "u_multipleMaterials");
    s_smoothSourceMaterialLoc = GetShaderLocation(s_smooth, "u_sourceCarriesMaterial");
    s_compositeKernelsLoc = GetShaderLocation(s_composite, "u_materialKernels");
    s_compositeMultiLoc = GetShaderLocation(s_composite, "u_multipleMaterials");
    s_compositeSingleLoc = GetShaderLocation(s_composite, "u_singleMaterial");
    s_filterRadiusLoc = GetShaderLocation(s_smooth, "u_filterRadius");
    s_filter2DLoc = GetShaderLocation(s_smooth, "u_filter2D");
    s_resolveBackLoc = GetShaderLocation(s_thicknessResolve, "u_backDepthTex");
    s_resolveInverseProjectionLoc = GetShaderLocation(s_thicknessResolve, "u_inverseProjection");
    s_blurTexelLoc = GetShaderLocation(s_thicknessBlur, "u_texel");
    s_blurDirectionLoc = GetShaderLocation(s_thicknessBlur, "u_direction");
    s_blurRadiusLoc = GetShaderLocation(s_thicknessBlur, "u_radius");
    s_compositeTexelLoc = GetShaderLocation(s_composite, "u_texel");
    s_sceneTexelLoc = GetShaderLocation(s_composite, "u_sceneTexel");
    s_thicknessLoc = GetShaderLocation(s_composite, "u_thicknessTex");
    s_sceneLoc = GetShaderLocation(s_composite, "u_sceneTex");
    s_sceneDepthLoc = GetShaderLocation(s_composite, "u_sceneDepthTex");
    s_hasDepthLoc = GetShaderLocation(s_composite, "u_hasSceneDepth");
    s_materialIdTexLoc = GetShaderLocation(s_composite, "u_materialIdTex");
    s_projectionLoc = GetShaderLocation(s_composite, "u_projection");
    s_inverseProjectionLoc = GetShaderLocation(s_composite, "u_inverseProjection");
    s_viewToWorldLoc = GetShaderLocation(s_composite, "u_viewToWorld");
    s_qualityTierLoc = GetShaderLocation(s_composite, "u_qualityTier");
    s_compositeKernelRadiusLoc = GetShaderLocation(s_composite, "u_kernelRadius");
    s_sunDirectionLoc = GetShaderLocation(s_composite, "u_sunDirectionView");
    s_sunColorLoc = GetShaderLocation(s_composite, "u_sunColor");
    s_skyAmbientLoc = GetShaderLocation(s_composite, "u_skyAmbient");
    s_groundAmbientLoc = GetShaderLocation(s_composite, "u_groundAmbient");
    s_pointLightCountLoc = GetShaderLocation(s_composite, "u_pointLightCount");
    s_pointLightPosLoc = GetShaderLocation(s_composite, "u_pointLightPosRadius");
    s_pointLightColorLoc = GetShaderLocation(s_composite, "u_pointLightColor");
    s_materialBodyLoc = GetShaderLocation(s_composite, "u_materialBody");
    s_materialGlowLoc = GetShaderLocation(s_composite, "u_materialGlow");
    s_materialSoftLoc = GetShaderLocation(s_composite, "u_materialSoft");
    s_materialOpticsLoc = GetShaderLocation(s_composite, "u_materialOptics");
    s_timeLoc = GetShaderLocation(s_composite, "u_time");
    {
        LiquidDesc water = LiquidSurface_DielectricDesc(s_materialBody, s_materialGlow, s_materialSoft);
        s_materialClock = 1;
        for (int i = 0; i < LIQUID_SURFACE_MATERIAL_SLOTS; i++)
        {
            s_materials[i] = water;
            s_materialUse[i] = 0;
        }
        s_materialCount = 1;
        s_currentMaterial = 0;
        s_materialUse[0] = ++s_materialClock;
    }
}

void LiquidSurface_Unload(void)
{
    LiquidCaptureCPU_Unload();
    LiquidSurface_UnloadTarget(&s_occupancy);
    if (s_surfaceTex.id)
    {
        UnloadTexture(s_surfaceTex);
        s_surfaceTex = (Texture2D){0};
    }
    LiquidSurface_UnloadTarget(&s_capture);
    LiquidSurface_UnloadTarget(&s_captureBack);
    LiquidSurface_UnloadTarget(&s_thickness);
    LiquidSurface_UnloadTarget(&s_thicknessScratch);
    LiquidSurface_UnloadTarget(&s_smoothA);
    LiquidSurface_UnloadTarget(&s_smoothB);
    LiquidSurface_UnloadTarget(&s_sceneCopy);
    LiquidSurface_ResetFrameState();
    s_hasCamera = false;
    s_shadersBroken = false;
    s_materialCount = 0;
    s_currentMaterial = 0;
    s_materialClock = 1;
    s_surfaceRunStamp = -1000.0;
    s_radiusOwnerStamp = -1000.0;
    s_radiusOwnerPriority = -1;
    s_frameTimeEmaMs = 16.6f;
    s_frameTimeEmaStamp = -1000.0;
}

static float LiquidSurface_ProjectedRadiusPx(Vector3 center, float worldRadius)
{
    if (!isfinite(worldRadius) || worldRadius <= 0.0f)
        return 0.0f;
    if (!s_hasCamera)
        return 1e9f;

    int sceneW, sceneH;
    LiquidSurface_SceneSize(&sceneW, &sceneH);
    (void)sceneW;

    Vector3 forward = Vector3Subtract(s_lastCamera.target, s_lastCamera.position);
    float fwdLen = Vector3Length(forward);
    Vector3 toBody = Vector3Subtract(center, s_lastCamera.position);
    float viewDepth = (fwdLen > 1e-5f) ? Vector3DotProduct(toBody, Vector3Scale(forward, 1.0f / fwdLen))
                                       : Vector3Length(toBody);

    /* Reject bodies strictly behind the camera plane (with margin for 1-frame camera lag). */
    if (viewDepth <= -worldRadius * 1.5f)
        return 0.0f;

    if (s_lastCamera.projection == CAMERA_ORTHOGRAPHIC)
    {
        float halfHeight = s_lastCamera.fovy * 0.5f;
        if (halfHeight <= 0.0001f)
            return 1e9f;
        return worldRadius / halfHeight * (float)sceneH * 0.5f;
    }

    if (viewDepth <= worldRadius)
        return 1e9f;
    float halfFovTan = tanf(s_lastCamera.fovy * 0.5f * DEG2RAD);
    if (halfFovTan <= 0.0001f)
        return 1e9f;
    return worldRadius / (viewDepth * halfFovTan) * (float)sceneH * 0.5f;
}

static float LiquidSurface_SampleBudgetMs(void)
{
    double now = GetTime();
    if (now != s_frameTimeEmaStamp)
    {
        float rawMs = Clamp(GetFrameTime() * 1000.0f, 0.0f, 66.0f);
        if (s_frameTimeEmaStamp < 0.0)
            s_frameTimeEmaMs = rawMs;
        else
            s_frameTimeEmaMs = s_frameTimeEmaMs * 0.65f + rawMs * 0.35f;
        s_frameTimeEmaStamp = now;
    }
    return s_frameTimeEmaMs;
}

bool LiquidSurface_RequestBody(LiquidSurfacePriority priority, Vector3 center,
                               float worldRadius, bool alreadyRunning)
{
    if (s_shadersBroken || !LiquidSurface_TargetsReady())
        return false;
    if (priority <= LIQUID_PRIORITY_MINION)
        return false;
    if (!alreadyRunning && !TimeFX_IsDeterministic() &&
        LiquidSurface_SampleBudgetMs() > LIQUID_SURFACE_BUDGET_MS &&
        priority < LIQUID_PRIORITY_ULTIMATE)
        return false;
    if (priority <= LIQUID_PRIORITY_BASIC &&
        GetTime() - s_surfaceRunStamp > LIQUID_GATE_STAMP_TTL)
        return false;

    float admitRadius = alreadyRunning ? LIQUID_SURFACE_MIN_PROJECTED_RADIUS_PX * 0.6f
                                       : LIQUID_SURFACE_MIN_PROJECTED_RADIUS_PX;
    if (LiquidSurface_ProjectedRadiusPx(center, worldRadius) < admitRadius)
        return false;

    if ((int)priority > s_frameOwnerPriority)
        s_frameOwnerPriority = (int)priority;
    return true;
}

static void LiquidSurface_ExtendFrameBounds(Vector3 position, float radius, bool exact)
{
    if (!isfinite(position.x) || !isfinite(position.y) || !isfinite(position.z) ||
        !isfinite(radius) || radius <= 0.0f)
        return;
    float pad = exact ? radius * 1.5f + 0.05f : radius * 1.35f + 0.35f;
    if (!s_frameBoundsValid)
    {
        s_frameBoundsMin = (Vector3){position.x - pad, position.y - pad, position.z - pad};
        s_frameBoundsMax = (Vector3){position.x + pad, position.y + pad, position.z + pad};
        s_frameBoundsValid = true;
    }
    else
    {
        s_frameBoundsMin.x = fminf(s_frameBoundsMin.x, position.x - pad);
        s_frameBoundsMin.y = fminf(s_frameBoundsMin.y, position.y - pad);
        s_frameBoundsMin.z = fminf(s_frameBoundsMin.z, position.z - pad);
        s_frameBoundsMax.x = fmaxf(s_frameBoundsMax.x, position.x + pad);
        s_frameBoundsMax.y = fmaxf(s_frameBoundsMax.y, position.y + pad);
        s_frameBoundsMax.z = fmaxf(s_frameBoundsMax.z, position.z + pad);
    }
}

void LiquidSurface_HintBody(Vector3 center, float worldRadius)
{
    if (!isfinite(worldRadius) || worldRadius <= 0.0f)
        return;
    float bodyPx = LiquidSurface_ProjectedRadiusPx(center, worldRadius);
    float kernelPx = LiquidSurface_ProjectedRadiusPx(center, s_reconstructionRadius);
    if (bodyPx > s_frameBodyRadiusPx)
        s_frameBodyRadiusPx = bodyPx;
    if (kernelPx > s_frameKernelRadiusPx)
        s_frameKernelRadiusPx = kernelPx;

    LiquidSurface_ExtendFrameBounds(center, worldRadius, false);
}

LiquidDesc LiquidSurface_DielectricDesc(Color body, Color glow, Color soft)
{
    LiquidDesc d = {0};
    d.body = body;
    d.glow = glow;
    d.soft = soft;
    d.liquidClass = LIQUID_CLASS_DIELECTRIC;
    d.emission = 0.0f;
    d.ior = 1.333f;
    d.roughnessScale = 0.72f;
    d.opacityPerMetre = 2.4f;
    d.foam = 1.0f;
    return d;
}

LiquidDesc LiquidSurface_ProfileDesc(LiquidMotionProfile profile)
{
    LiquidDesc d;
    switch (profile)
    {
    case LIQUID_MOTION_POISON:
        d = LiquidSurface_DielectricDesc((Color){52, 175, 42, 255},
                                         (Color){175, 255, 45, 255},
                                         (Color){220, 255, 130, 255});
        d.ior = 1.38f;
        d.roughnessScale = 0.95f;
        d.opacityPerMetre = 4.8f;
        d.emission = 0.22f;
        d.foam = 0.50f;
        return d;
    case LIQUID_MOTION_MUD:
    {
        const VFX_ElementMaterial *m = VFX_Material(VC_MAT_EARTH);
        Color mudGlow = m ? m->glow : (Color){115, 76, 46, 255};
        d = LiquidSurface_DielectricDesc((Color){92, 58, 34, 255}, mudGlow,
                                         (Color){138, 98, 62, 255});
        d.ior = 1.48f;
        d.roughnessScale = 2.40f;
        d.opacityPerMetre = 38.0f;
        d.foam = 0.05f;
        return d;
    }
    case LIQUID_MOTION_LAVA:
        d = LiquidSurface_DielectricDesc((Color){78, 16, 5, 255},
                                         (Color){255, 175, 35, 255},
                                         (Color){255, 225, 95, 255});
        d.liquidClass = LIQUID_CLASS_EMISSIVE;
        d.emission = 1.65f;
        d.ior = 1.62f;
        d.roughnessScale = 3.20f;
        d.opacityPerMetre = 42.0f;
        d.foam = 1.0f;
        return d;
    case LIQUID_MOTION_LIQUID_METAL:
        d = LiquidSurface_DielectricDesc((Color){226, 224, 218, 255},
                                         (Color){242, 246, 252, 255},
                                         (Color){255, 252, 242, 255});
        d.liquidClass = LIQUID_CLASS_CONDUCTOR;
        d.ior = 2.50f;
        d.roughnessScale = 0.45f;
        d.opacityPerMetre = 64.0f;
        d.foam = 0.0f;
        return d;
    case LIQUID_MOTION_WATER:
    default:
        /* Unified with song_quao river jade-emerald water palette */
        d = LiquidSurface_DielectricDesc((Color){32, 152, 148, 255},
                                         (Color){36, 189, 173, 255},
                                         (Color){168, 232, 224, 255});
        d.ior = 1.333f;
        d.roughnessScale = 0.35f;
        d.opacityPerMetre = 0.32f;
        d.foam = 1.0f;
        return d;
    }
}

static unsigned int LiquidSurface_NextMaterialClock(void)
{
    if (++s_materialClock == 0u)
    {
        /* Re-normalize LRU timestamps on rare 32-bit wraparound. */
        unsigned int minUse = s_materialUse[0];
        for (int i = 1; i < LIQUID_SURFACE_MATERIAL_SLOTS; i++)
            if (s_materialUse[i] < minUse)
                minUse = s_materialUse[i];
        unsigned int maxUse = 1u;
        for (int i = 0; i < LIQUID_SURFACE_MATERIAL_SLOTS; i++)
        {
            s_materialUse[i] = (s_materialUse[i] - minUse) + 1u;
            if (s_materialUse[i] > maxUse)
                maxUse = s_materialUse[i];
        }
        s_materialClock = maxUse + 1u;
    }
    return s_materialClock;
}

static bool LiquidSurface_DescEqual(const LiquidDesc *a, const LiquidDesc *b)
{
    return a->body.r == b->body.r && a->body.g == b->body.g && a->body.b == b->body.b &&
           a->glow.r == b->glow.r && a->glow.g == b->glow.g && a->glow.b == b->glow.b &&
           a->soft.r == b->soft.r && a->soft.g == b->soft.g && a->soft.b == b->soft.b &&
           a->liquidClass == b->liquidClass &&
           fabsf(a->emission - b->emission) <= 1e-4f &&
           fabsf(a->ior - b->ior) <= 1e-4f &&
           fabsf(a->roughnessScale - b->roughnessScale) <= 1e-4f &&
           fabsf(a->opacityPerMetre - b->opacityPerMetre) <= 1e-4f &&
           fabsf(a->foam - b->foam) <= 1e-4f;
}

int LiquidSurface_BindMaterial(const LiquidDesc *desc)
{
    if (!desc)
        return s_currentMaterial;
    LiquidDesc d = *desc;
    if (!isfinite(d.ior) || d.ior <= 1.0f)
        d.ior = 1.333f;
    if (!isfinite(d.roughnessScale) || d.roughnessScale <= 0.0f)
        d.roughnessScale = 1.0f;
    if (!isfinite(d.opacityPerMetre) || d.opacityPerMetre < 0.0f)
        d.opacityPerMetre = 0.0f;
    if (!isfinite(d.emission) || d.emission < 0.0f)
        d.emission = 0.0f;
    if (!isfinite(d.foam))
        d.foam = 0.0f;
    d.foam = Clamp(d.foam, 0.0f, 1.0f);

    for (int i = 0; i < s_materialCount; i++)
    {
        if (LiquidSurface_DescEqual(&s_materials[i], &d))
        {
            s_materialUse[i] = LiquidSurface_NextMaterialClock();
            s_currentMaterial = i;
            return i;
        }
    }
    int slot;
    if (s_materialCount < LIQUID_SURFACE_MATERIAL_SLOTS)
    {
        slot = s_materialCount++;
    }
    else
    {
        slot = 0;
        for (int i = 1; i < LIQUID_SURFACE_MATERIAL_SLOTS; i++)
            if (s_materialUse[i] < s_materialUse[slot])
                slot = i;
    }
    s_materials[slot] = d;
    s_materialUse[slot] = LiquidSurface_NextMaterialClock();
    s_currentMaterial = slot;
    return slot;
}

int LiquidSurface_CurrentMaterial(void) { return s_currentMaterial; }

void LiquidSurface_SetMaterialColors(Color body, Color glow, Color soft)
{
    LiquidDesc d = LiquidSurface_DielectricDesc(body, glow, soft);
    LiquidSurface_BindMaterial(&d);
    s_materialBody = body;
    s_materialGlow = glow;
    s_materialSoft = soft;
}

void LiquidSurface_SetReconstructionRadiusFor(LiquidSurfacePriority priority, float radius)
{
    if (!isfinite(radius) || radius <= 0.0001f)
        return;
    s_submissionKernelRadius = radius;
    bool ownerCurrent = (GetTime() - s_radiusOwnerStamp) <= LIQUID_GATE_STAMP_TTL;
    if (ownerCurrent && (int)priority < s_radiusOwnerPriority)
        return;
    s_radiusOwnerPriority = (int)priority;
    s_radiusOwnerStamp = GetTime();
    s_reconstructionRadius = radius;
}

void LiquidSurface_SetReconstructionRadius(float radius)
{
    if (!isfinite(radius) || radius <= 0.0001f)
        return;
    s_submissionKernelRadius = radius;
    s_radiusOwnerPriority = -1;
    s_radiusOwnerStamp = -1000.0;
    s_reconstructionRadius = radius;
}

void LiquidSurface_RegisterParticle(Vector3 p, float r)
{
    LiquidSurface_RegisterEllipsoid(p, (Vector3){r, r, r});
}

void LiquidSurface_RegisterEllipsoid(Vector3 p, Vector3 radii)
{
    if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z) ||
        !isfinite(radii.x) || !isfinite(radii.y) || !isfinite(radii.z) ||
        radii.x <= 1e-5f || radii.y <= 1e-5f || radii.z <= 1e-5f)
        return;
    s_directRequested++;
    if (s_count < LIQUID_SURFACE_MAX_PARTICLES)
    {
        float extent = fmaxf(radii.x, fmaxf(radii.y, radii.z));
        LiquidSurface_ExtendFrameBounds(p, extent, true);
        LiquidSurface_RecordKernel(s_currentMaterial, s_submissionKernelRadius);
        s_particles[s_count++] = (LiquidSurfaceParticle){p, radii, s_currentMaterial};
    }
}

bool LiquidSurface_SubmitParticleStream(const ParticleRenderStream *stream)
{
    if (!stream || stream->mode != PARTICLE_RENDER_SURFACE_INPUT)
        return false;
    if (stream->backend == PARTICLE_RENDER_BACKEND_CPU)
    {
        if (s_cpuStreamCount >= LIQUID_SURFACE_MAX_CPU_STREAMS)
        {
            s_streamRejected++;
            return false;
        }
        s_cpuStreamMaterial[s_cpuStreamCount] = s_currentMaterial;
        s_cpuStreamKernel[s_cpuStreamCount] = s_submissionKernelRadius;
        s_cpuStreams[s_cpuStreamCount++] = *stream;
        return true;
    }
    if (s_gpuStreamCount >= LIQUID_SURFACE_MAX_GPU_STREAMS)
    {
        s_streamRejected++;
        return false;
    }
    s_gpuStreamMaterial[s_gpuStreamCount] = s_currentMaterial;
    s_gpuStreamKernel[s_gpuStreamCount] = s_submissionKernelRadius;
    s_gpuStreams[s_gpuStreamCount++] = *stream;
    return true;
}

bool LiquidSurface_HasPending(void)
{
    return !s_shadersBroken && LiquidSurface_TargetsReady() &&
           (s_count > 0 || s_cpuStreamCount > 0 || s_gpuStreamCount > 0 || LiquidPBDGPU_IsActive());
}

static void LiquidSurface_PrepareCPUStreams(void)
{
    s_stats.cpuRequested = s_directRequested;
    if (s_cpuStreamCount <= 0)
    {
        s_stats.cpuAdmitted = s_count;
        s_stats.cpuDropped = (s_stats.cpuRequested > s_count) ? (s_stats.cpuRequested - s_count) : 0;
        return;
    }

    int demand[LIQUID_SURFACE_MAX_CPU_STREAMS] = {0};
    int admitted[LIQUID_SURFACE_MAX_CPU_STREAMS] = {0};
    for (int i = 0; i < s_cpuStreamCount; i++)
    {
        int d = ParticleManager_CountSurfaceSamples(&s_cpuStreams[i]);
        demand[i] = d > 0 ? d : 0;
        s_stats.cpuRequested += demand[i];
    }

    int remaining = LIQUID_SURFACE_MAX_PARTICLES - s_count;
    if (remaining < 0)
        remaining = 0;
    LiquidCaptureBudget_Allocate(demand, s_cpuStreamCount, remaining, admitted);

    for (int i = 0; i < s_cpuStreamCount; i++)
    {
        int spaceLeft = LIQUID_SURFACE_MAX_PARTICLES - s_count;
        if (spaceLeft <= 0)
            break;
        int want = admitted[i];
        if (want <= 0 || demand[i] <= 0)
            continue;
        if (want > spaceLeft)
            want = spaceLeft;

        int count = ParticleManager_CopySurfaceSamplesSpaced(&s_cpuStreams[i], s_cpuSamples, want);
        if (count <= 0)
            continue;
        if (count > spaceLeft)
            count = spaceLeft;

        float opticalScale = LiquidCaptureBudget_OpticalScale(demand[i], count);
        int slot = s_cpuStreamMaterial[i];
        int added = 0;
        for (int j = 0; j < count; j++)
        {
            float r = s_cpuSamples[j].radius * opticalScale;
            Vector3 pos = s_cpuSamples[j].position;
            if (!isfinite(r) || r <= 1e-5f ||
                !isfinite(pos.x) || !isfinite(pos.y) || !isfinite(pos.z))
                continue;
            LiquidSurface_ExtendFrameBounds(pos, r, true);
            s_particles[s_count++] = (LiquidSurfaceParticle){pos, {r, r, r}, slot};
            added++;
        }
        if (added > 0)
            LiquidSurface_RecordKernel(slot, s_cpuStreamKernel[i] * opticalScale);
    }

    s_stats.cpuAdmitted = s_count;
    s_stats.cpuDropped = (s_stats.cpuRequested > s_count) ? (s_stats.cpuRequested - s_count) : 0;
}

static void LiquidSurface_TouchLiveMaterials(void)
{
    unsigned int activeMask = 0u;
    for (int i = 0; i < s_gpuStreamCount; i++)
    {
        int slot = s_gpuStreamMaterial[i];
        if (slot >= 0 && slot < LIQUID_SURFACE_MATERIAL_SLOTS)
            activeMask |= (1u << slot);
    }
    for (int i = 0; i < s_count; i++)
    {
        int slot = s_particles[i].material;
        if (slot >= 0 && slot < LIQUID_SURFACE_MATERIAL_SLOTS)
            activeMask |= (1u << slot);
    }
    if (LiquidPBDGPU_IsActive())
    {
        int slot = LiquidPBDGPU_GetMaterial();
        if (slot >= 0 && slot < LIQUID_SURFACE_MATERIAL_SLOTS)
            activeMask |= (1u << slot);
    }
    for (int slot = 0; slot < LIQUID_SURFACE_MATERIAL_SLOTS; slot++)
    {
        if (activeMask & (1u << slot))
            s_materialUse[slot] = LiquidSurface_NextMaterialClock();
    }
}

void LiquidSurface_Capture(Camera3D camera)
{
    s_frameCaptured = false;
    if (!LiquidSurface_HasPending())
        return;

    LiquidSurface_SyncTargets();
    if (!LiquidSurface_TargetsReady())
        return;

    s_stats = (LiquidSurfaceStats){0};
    s_stats.streamRejected = s_streamRejected;
    s_stats.gpuStreams = s_gpuStreamCount;
    LiquidSurface_PrepareCPUStreams();

    bool pbdActive = LiquidPBDGPU_IsActive();
    s_lastCamera = camera;
    s_hasCamera = true;
    s_fluidView = MatrixLookAt(camera.position, camera.target, camera.up);
    s_fluidProjection = LiquidSurface_MakeProjection(camera);
    s_fluidInverseProjection = MatrixInvert(s_fluidProjection);
    s_fluidViewToWorld = MatrixInvert(s_fluidView);

    bool cpuPrepared = s_cpuImpostor;
    int cpuVisible = (cpuPrepared && s_count > 0)
                         ? LiquidCaptureCPU_Prepare(s_particles, s_count, s_fluidView, s_fluidProjection)
                         : 0;

    /* Early out BEFORE scene copy and all render passes when nothing is actually visible. */
    if (s_gpuStreamCount == 0 && !pbdActive && ((cpuPrepared && cpuVisible == 0) || (!cpuPrepared && s_count == 0)))
        return;

    double stageStart = LiquidSurface_HostClock();
    if (s_reconstructionRoundOverride == 3)
    {
        s_reconstructionABFrame++;
        if (s_reconstructionABFrame > 12 && s_reconstructionABPrevRounds > 0)
        {
            int r = s_reconstructionABPrevRounds;
            s_reconstructionABMs[r] += GetFrameTime() * 1000.0;
            s_reconstructionABCount[r]++;
            int total = s_reconstructionABCount[1] + s_reconstructionABCount[2];
            if (total == 64 && s_reconstructionABCount[1] > 0 && s_reconstructionABCount[2] > 0)
            {
                double oneAvg = s_reconstructionABMs[1] / (double)s_reconstructionABCount[1];
                double twoAvg = s_reconstructionABMs[2] / (double)s_reconstructionABCount[2];
                TraceLog(LOG_INFO,
                         "LIQUID_PERF recon interleaved samples=%d one=%.3f ms two=%.3f ms delta=%.3f ms",
                         total, oneAvg, twoAvg, twoAvg - oneAvg);
            }
        }
    }

    /* Record material kernels only for actual active participants so single-material
     * frames keep u_multipleMaterials == 0 (skipping the 8-24 tap composite search). */
    for (int i = 0; i < s_gpuStreamCount; i++)
        LiquidSurface_RecordKernel(s_gpuStreamMaterial[i], s_gpuStreamKernel[i]);
    if (pbdActive)
        LiquidSurface_RecordKernel(LiquidPBDGPU_GetMaterial(), LiquidPBDGPU_GetReconstructionRadius());
    LiquidSurface_TouchLiveMaterials();

    int materialParticipants = 0;
    int singleMaterial = s_currentMaterial;
    for (int slot = 0; slot < LIQUID_SURFACE_MATERIAL_SLOTS; slot++)
    {
        if (s_materialKernel[slot] > 0.0f)
        {
            if (materialParticipants == 0)
                singleMaterial = slot;
            materialParticipants++;
        }
    }
    int multipleMaterials = materialParticipants > 1;
    s_frameMultipleMaterials = multipleMaterials;
    s_frameSingleMaterial = singleMaterial;
    for (int slot = 0; slot < LIQUID_SURFACE_MATERIAL_SLOTS; slot++)
        if (s_materialKernel[slot] <= 0.0f)
            s_materialKernel[slot] = s_reconstructionRadius;

    Texture2D liveScene = SceneTargets_GetSceneTexture();
    if (liveScene.id)
    {
        if (s_sceneCopy.id == 0 || s_sceneCopy.texture.width != liveScene.width ||
            s_sceneCopy.texture.height != liveScene.height ||
            s_sceneCopy.texture.format != liveScene.format)
        {
            LiquidSurface_UnloadTarget(&s_sceneCopy);
            s_sceneCopy = LiquidSurface_LoadColorTarget(liveScene.width, liveScene.height,
                                                        liveScene.format);
        }
        if (s_sceneCopy.id)
        {
            BeginTextureMode(s_sceneCopy);
            rlDisableColorBlend();
            DrawTextureRec(liveScene,
                           (Rectangle){0.0f, 0.0f, (float)liveScene.width, -(float)liveScene.height},
                           (Vector2){0.0f, 0.0f}, WHITE);
            rlDrawRenderBatchActive();
            rlEnableColorBlend();
            EndTextureMode();
        }
    }
    s_stats.sceneCopyHostMs = LiquidSurface_HostElapsed(stageStart);
    stageStart = LiquidSurface_HostClock();

    /* Derive projected radius from frame bounds when emitters did not call HintBody. */
    if (s_frameBoundsValid && s_frameBodyRadiusPx <= 0.0f)
    {
        Vector3 boxCenter = Vector3Scale(Vector3Add(s_frameBoundsMin, s_frameBoundsMax), 0.5f);
        Vector3 boxHalf = Vector3Scale(Vector3Subtract(s_frameBoundsMax, s_frameBoundsMin), 0.5f);
        float maxExtent = fmaxf(boxHalf.x, fmaxf(boxHalf.y, boxHalf.z));
        s_frameBodyRadiusPx = LiquidSurface_ProjectedRadiusPx(boxCenter, maxExtent);
        s_frameKernelRadiusPx = LiquidSurface_ProjectedRadiusPx(boxCenter, s_reconstructionRadius);
    }

    /* Only enable tight screen-space bounds when 100% of active particles are covered by
     * exact world bounds (no unbounded GPU streams or PBD bodies). */
    s_frameTightRect.valid = false;
    if (s_useTightBounds && s_frameBoundsValid && s_gpuStreamCount == 0 && !pbdActive)
        s_frameTightRect = LiquidSurface_ProjectBounds(s_frameBoundsMin, s_frameBoundsMax,
                                                       s_fluidView, s_fluidProjection);

    ParticleSurfaceCaptureStream streams[LIQUID_SURFACE_MAX_GPU_STREAMS];
    for (int i = 0; i < s_gpuStreamCount; i++)
        streams[i] = (ParticleSurfaceCaptureStream){s_gpuStreams[i], (float)s_gpuStreamMaterial[i]};

    /* --- Front depth + material capture ----------------------------------- */
    BeginTextureMode(s_capture);
    ClearBackground((Color){255, 0, 0, 0});
    LiquidSurface_BeginCaptureMode3D(s_capture.texture.width, s_capture.texture.height);
    if (s_captureBatch && s_gpuStreamCount > 0)
    {
        if (ParticleManager_DrawSurfaceStreams(streams, s_gpuStreamCount, camera, s_surfaceTex))
            s_stats.captureDraws++;
        s_stats.gpuCaptureInstances = ParticleManager_GetSurfaceCaptureInstanceCount();
    }
    else
    {
        for (int i = 0; i < s_gpuStreamCount; i++)
        {
            GpuParticleSystem_SetSurfaceMaterialId((float)s_gpuStreamMaterial[i]);
            ParticleManager_DrawSurfaceStream(&s_gpuStreams[i], camera, s_surfaceTex);
            s_stats.gpuCaptureInstances += 8192;
            s_stats.captureDraws++;
        }
    }
    if (pbdActive)
    {
        GpuParticleSystem_SetSurfaceMaterialId((float)LiquidPBDGPU_GetMaterial());
        LiquidPBDGPU_DrawSurfaceDepth(camera);
        s_stats.captureDraws++;
    }
    if (cpuPrepared)
    {
        if (cpuVisible > 0)
        {
            LiquidCaptureCPU_Draw(false);
            s_stats.captureDraws++;
        }
    }
    else if (s_count > 0)
    {
        for (int slot = 0; slot < LIQUID_SURFACE_MATERIAL_SLOTS; ++slot)
        {
            bool any = false;
            for (int i = 0; i < s_count && !any; i++)
                any = (s_particles[i].material == slot);
            if (!any)
                continue;
            s_stats.captureDraws++;
            BeginShaderMode(s_captureShader);
            float slotValue = (float)slot;
            LiquidSurface_SetUniform(s_captureShader, s_captureMaterialLoc, &slotValue, SHADER_UNIFORM_FLOAT);
            for (int i = 0; i < s_count; i++)
                if (s_particles[i].material == slot)
                    LiquidSurface_DrawEllipsoid(&s_particles[i]);
            EndShaderMode();
        }
    }
    LiquidSurface_EndCaptureMode3D();
    EndTextureMode();

    s_stats.frontHostMs = LiquidSurface_HostElapsed(stageStart);
    stageStart = LiquidSurface_HostClock();

    Vector2 texel = {1.0f / (float)s_capture.texture.width, 1.0f / (float)s_capture.texture.height};
    Matrix captureInverseProjection = s_fluidInverseProjection;
    const LiquidScreenRectNorm *tightRect = s_frameTightRect.valid ? &s_frameTightRect : NULL;

    /* --- Back depth capture + thickness resolve & blur -------------------- */
    {
        ParticleManager_SetSurfaceCaptureFrontDepth(s_capture.texture);
        LiquidCaptureCPU_SetFrontDepth(s_capture.texture);
        LiquidPBDGPU_SetSurfaceFrontDepth(s_capture.texture);
        BeginTextureMode(s_captureBack);
        ClearBackground(BLANK);
        LiquidSurface_BeginCaptureMode3D(s_captureBack.texture.width, s_captureBack.texture.height);
        if (s_captureBatch && s_gpuStreamCount > 0)
        {
            if (ParticleManager_DrawSurfaceBackStreams(streams, s_gpuStreamCount, camera))
                s_stats.captureDraws++;
        }
        else
        {
            for (int i = 0; i < s_gpuStreamCount; i++)
            {
                GpuParticleSystem_SetSurfaceMaterialId((float)s_gpuStreamMaterial[i]);
                ParticleManager_DrawSurfaceBackStream(&s_gpuStreams[i], camera);
                s_stats.captureDraws++;
            }
        }
        if (pbdActive)
        {
            GpuParticleSystem_SetSurfaceMaterialId((float)LiquidPBDGPU_GetMaterial());
            LiquidPBDGPU_DrawSurfaceBackDepth(camera);
            s_stats.captureDraws++;
        }
        if (cpuPrepared)
        {
            if (cpuVisible > 0)
            {
                LiquidCaptureCPU_Draw(true);
                s_stats.captureDraws++;
            }
        }
        else if (s_count > 0)
        {
            rlDrawRenderBatchActive();
            rlSetCullFace(RL_CULL_FACE_FRONT);
            for (int slot = 0; slot < LIQUID_SURFACE_MATERIAL_SLOTS; slot++)
            {
                bool any = false;
                for (int i = 0; i < s_count && !any; i++)
                    any = (s_particles[i].material == slot);
                if (!any)
                    continue;
                BeginShaderMode(s_captureBackShader);
                float material = (float)slot, match = 1.0f;
                LiquidSurface_SetUniform(s_captureBackShader, s_captureBackMaterialLoc, &material, SHADER_UNIFORM_FLOAT);
                LiquidSurface_SetUniform(s_captureBackShader, s_captureBackMatchLoc, &match, SHADER_UNIFORM_FLOAT);
                LiquidSurface_SetUniformTexture(s_captureBackShader, s_captureBackFrontTexLoc, s_capture.texture);
                for (int i = 0; i < s_count; i++)
                    if (s_particles[i].material == slot)
                        LiquidSurface_DrawEllipsoid(&s_particles[i]);
                EndShaderMode();
                s_stats.captureDraws++;
            }
            rlDrawRenderBatchActive();
            rlSetCullFace(RL_CULL_FACE_BACK);
        }
        LiquidSurface_EndCaptureMode3D();
        EndTextureMode();
        ParticleManager_SetSurfaceCaptureFrontDepth((Texture2D){0});
        LiquidCaptureCPU_SetFrontDepth((Texture2D){0});
        LiquidPBDGPU_SetSurfaceFrontDepth((Texture2D){0});

        s_stats.backHostMs = LiquidSurface_HostElapsed(stageStart);
        stageStart = LiquidSurface_HostClock();

        int thicknessBlurRadius = 2;
        int thickPad = thicknessBlurRadius + 4;

        BeginTextureMode(s_thickness);
        ClearBackground(BLANK);
        rlDisableColorBlend();
        BeginShaderMode(s_thicknessResolve);
        LiquidSurface_SetUniformMatrix(s_thicknessResolve, s_resolveInverseProjectionLoc, captureInverseProjection);
        LiquidSurface_SetUniformTexture(s_thicknessResolve, s_resolveBackLoc, s_captureBack.texture);
        LiquidSurface_DrawQuadPass(s_capture.texture, s_thickness.texture.width, s_thickness.texture.height,
                                   tightRect, thickPad);
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();

        Vector2 thicknessTexel = {1.0f / (float)s_thickness.texture.width, 1.0f / (float)s_thickness.texture.height};
        Vector2 horizontal = {1.0f, 0.0f}, vertical = {0.0f, 1.0f};

        BeginTextureMode(s_thicknessScratch);
        ClearBackground(BLANK);
        rlDisableColorBlend();
        BeginShaderMode(s_thicknessBlur);
        LiquidSurface_SetUniform(s_thicknessBlur, s_blurTexelLoc, &thicknessTexel, SHADER_UNIFORM_VEC2);
        LiquidSurface_SetUniform(s_thicknessBlur, s_blurDirectionLoc, &horizontal, SHADER_UNIFORM_VEC2);
        LiquidSurface_SetUniform(s_thicknessBlur, s_blurRadiusLoc, &thicknessBlurRadius, SHADER_UNIFORM_INT);
        LiquidSurface_DrawQuadPass(s_thickness.texture, s_thicknessScratch.texture.width, s_thicknessScratch.texture.height,
                                   tightRect, thickPad);
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();

        BeginTextureMode(s_thickness);
        ClearBackground(BLANK);
        rlDisableColorBlend();
        BeginShaderMode(s_thicknessBlur);
        LiquidSurface_SetUniform(s_thicknessBlur, s_blurTexelLoc, &thicknessTexel, SHADER_UNIFORM_VEC2);
        LiquidSurface_SetUniform(s_thicknessBlur, s_blurDirectionLoc, &vertical, SHADER_UNIFORM_VEC2);
        LiquidSurface_SetUniform(s_thicknessBlur, s_blurRadiusLoc, &thicknessBlurRadius, SHADER_UNIFORM_INT);
        LiquidSurface_DrawQuadPass(s_thicknessScratch.texture, s_thickness.texture.width, s_thickness.texture.height,
                                   tightRect, thickPad);
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();
    }
    s_stats.thicknessHostMs = LiquidSurface_HostElapsed(stageStart);
    stageStart = LiquidSurface_HostClock();

    /* --- Adaptive Narrow-Range Depth Reconstruction ----------------------- */
    int tier = (int)GfxQuality_Get();
    int maxFilterRadius = tier >= GFX_HIGH ? 16 : (tier >= GFX_MED ? 12 : 7);
    int filterRadius = maxFilterRadius;
    if (s_frameKernelRadiusPx > 0.0f && s_frameKernelRadiusPx < 1e6f)
    {
        /* Convert screen-space pixel radius to capture-target texels so the
         * filter kernel stays consistent with target downscale factor. */
        float kernelCaptureTexels = s_frameKernelRadiusPx * LiquidSurface_TargetScale();
        int adaptive = (int)ceilf(kernelCaptureTexels * 2.25f);
        filterRadius = (int)Clamp((float)adaptive, 6.0f, (float)maxFilterRadius);
    }

    if (s_useOccupancy && s_occupancy.id)
    {
        BeginTextureMode(s_occupancy);
        ClearBackground(BLANK);
        rlDisableColorBlend();
        BeginShaderMode(s_occupancyShader);
        LiquidSurface_DrawQuadPass(s_capture.texture, s_occupancy.texture.width, s_occupancy.texture.height,
                                   tightRect, 2);
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();
    }

    /* Compact bodies (< LIQUID_SURFACE_COMPACT_BODY_PX) finish in 1 round;
     * broad/close-up bodies or unhinted GPU streams keep 2 rounds on MED/HIGH. */
    int reconstructionRounds = (tier >= GFX_MED) ? 2 : 1;
    if (reconstructionRounds > 1 &&
        s_frameBodyRadiusPx > 0.0f && s_frameBodyRadiusPx < LIQUID_SURFACE_COMPACT_BODY_PX)
        reconstructionRounds = 1;

    if (s_reconstructionRoundOverride >= 1 && s_reconstructionRoundOverride <= 2 && tier >= GFX_HIGH)
        reconstructionRounds = s_reconstructionRoundOverride;
    else if (s_reconstructionRoundOverride == 3 && tier >= GFX_HIGH)
    {
        s_reconstructionABSeed = s_reconstructionABSeed * 1664525u + 1013904223u;
        reconstructionRounds = 1 + (int)((s_reconstructionABSeed >> 31) & 1u);
    }
    if (s_reconstructionRoundOverride == 3)
        s_reconstructionABPrevRounds = reconstructionRounds;

    /* Use separable 1D Narrow-Range Filter (H + V passes) across all quality
     * tiers: ~10x fewer texture taps than the 2D nested loop while supporting
     * wider smoothing radii to fuse spheres without crease artifacts. */
    s_stats.reconstructionPasses = reconstructionRounds * 2;

    int smoothPad = filterRadius * reconstructionRounds + 4;
    int zero = 0;
    int mask = (s_useOccupancy && s_occupancy.id) ? 1 : 0;
    Vector2 horizontal = {1.0f, 0.0f}, vertical = {0.0f, 1.0f};

    for (int iteration = 0; iteration < reconstructionRounds; ++iteration)
    {
        Texture2D source = iteration ? s_smoothB.texture : s_capture.texture;
        int fillHoles = iteration == 0 ? 1 : 0;
        int sourceIsCapture = iteration == 0 ? 1 : 0;

        BeginTextureMode(s_smoothA);
        ClearBackground(WHITE);
        rlDisableColorBlend();
        BeginShaderMode(s_smooth);
        if (iteration == 0)
        {
            LiquidSurface_SetUniformV(s_smooth, s_smoothKernelsLoc, s_materialKernel,
                                      SHADER_UNIFORM_FLOAT, LIQUID_SURFACE_MATERIAL_SLOTS);
            LiquidSurface_SetUniform(s_smooth, s_smoothMultiLoc, &multipleMaterials, SHADER_UNIFORM_INT);
            LiquidSurface_SetUniform(s_smooth, s_filter2DLoc, &zero, SHADER_UNIFORM_INT);
            LiquidSurface_SetUniform(s_smooth, s_useOccupancyLoc, &mask, SHADER_UNIFORM_INT);
            LiquidSurface_SetUniform(s_smooth, s_texelLoc, &texel, SHADER_UNIFORM_VEC2);
            LiquidSurface_SetUniform(s_smooth, s_kernelRadiusLoc, &s_reconstructionRadius, SHADER_UNIFORM_FLOAT);
            LiquidSurface_SetUniform(s_smooth, s_filterRadiusLoc, &filterRadius, SHADER_UNIFORM_INT);
            LiquidSurface_SetUniformMatrix(s_smooth, s_smoothProjectionLoc, s_fluidProjection);
            LiquidSurface_SetUniformMatrix(s_smooth, s_smoothInverseProjectionLoc, captureInverseProjection);
        }
        LiquidSurface_SetUniform(s_smooth, s_dirLoc, &horizontal, SHADER_UNIFORM_VEC2);
        LiquidSurface_SetUniform(s_smooth, s_fillLoc, &fillHoles, SHADER_UNIFORM_INT);
        LiquidSurface_SetUniform(s_smooth, s_smoothSourceMaterialLoc, &sourceIsCapture, SHADER_UNIFORM_INT);
        LiquidSurface_SetUniformTexture(s_smooth, s_smoothMaterialLoc, s_capture.texture);
        if (mask)
            LiquidSurface_SetUniformTexture(s_smooth, s_occupancyLoc, s_occupancy.texture);
        LiquidSurface_DrawQuadPass(source, s_smoothA.texture.width, s_smoothA.texture.height,
                                   tightRect, smoothPad);
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();

        fillHoles = 0;
        sourceIsCapture = 0;
        BeginTextureMode(s_smoothB);
        ClearBackground(WHITE);
        rlDisableColorBlend();
        BeginShaderMode(s_smooth);
        LiquidSurface_SetUniform(s_smooth, s_dirLoc, &vertical, SHADER_UNIFORM_VEC2);
        LiquidSurface_SetUniform(s_smooth, s_fillLoc, &fillHoles, SHADER_UNIFORM_INT);
        LiquidSurface_SetUniform(s_smooth, s_smoothSourceMaterialLoc, &sourceIsCapture, SHADER_UNIFORM_INT);
        LiquidSurface_SetUniformTexture(s_smooth, s_smoothMaterialLoc, s_capture.texture);
        if (mask)
            LiquidSurface_SetUniformTexture(s_smooth, s_occupancyLoc, s_occupancy.texture);
        LiquidSurface_DrawQuadPass(s_smoothA.texture, s_smoothB.texture.width, s_smoothB.texture.height,
                                   tightRect, smoothPad);
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableColorBlend();
        EndTextureMode();
    }

    s_frameCaptured = true;
    s_stats.reconstructionHostMs = LiquidSurface_HostElapsed(stageStart);
}

void LiquidSurface_Composite(void)
{
    if (!s_frameCaptured || !LiquidSurface_TargetsReady())
    {
        LiquidSurface_ResetFrameState();
        return;
    }

    double stageStart = LiquidSurface_HostClock();
    int sceneW, sceneH;
    LiquidSurface_SceneSize(&sceneW, &sceneH);

    Texture2D scene = s_sceneCopy.id ? s_sceneCopy.texture : SceneTargets_GetSceneTexture();
    int sceneTexW = scene.id && scene.width > 0 ? scene.width : sceneW;
    int sceneTexH = scene.id && scene.height > 0 ? scene.height : sceneH;

    Vector2 texel = {1.0f / (float)s_smoothB.texture.width, 1.0f / (float)s_smoothB.texture.height};
    Vector2 sceneTexel = {1.0f / (float)sceneTexW, 1.0f / (float)sceneTexH};
    /* Use the separate linear-depth snapshot instead of renderTex.depth to avoid
     * a Vulkan read/write attachment feedback hazard while compositing into renderTex (§15). */
    Texture2D sceneDepth = SceneTargets_GetCurrentDepthTexture();
    SceneTargets_RequestDepth();
    int has = sceneDepth.id ? 2 : 0;
    int qualityTier = (int)GfxQuality_Get();

    Vector3 sunRaw = Vector3Negate(Environment_GetSunDirection());
    Vector3 sunToLight = (Vector3LengthSqr(sunRaw) > 1e-6f) ? Vector3Normalize(sunRaw)
                                                            : (Vector3){0.0f, 1.0f, 0.0f};
    Vector3 sunDirectionView = Vector3Normalize(
        LiquidSurface_TransformDirection(sunToLight, s_fluidView));
    Vector3 sunColor = Vector3Scale(LiquidSurface_ColorToVec3(Environment_GetSunColor()),
                                    Environment_GetSunIntensity());
    Vector3 skyAmbient = LiquidSurface_ColorToVec3(Environment_GetSkyAmbient());
    Vector3 groundAmbient = LiquidSurface_ColorToVec3(Environment_GetGroundAmbient());

    float materialBody[LIQUID_SURFACE_MATERIAL_SLOTS * 4];
    float materialGlow[LIQUID_SURFACE_MATERIAL_SLOTS * 4];
    float materialSoft[LIQUID_SURFACE_MATERIAL_SLOTS * 4];
    float materialOptics[LIQUID_SURFACE_MATERIAL_SLOTS * 4];
    for (int i = 0; i < LIQUID_SURFACE_MATERIAL_SLOTS; i++)
    {
        const LiquidDesc *m = &s_materials[i];
        Vector3 body = LiquidSurface_ColorToVec3(m->body);
        Vector3 glow = LiquidSurface_ColorToVec3(m->glow);
        Vector3 soft = LiquidSurface_ColorToVec3(m->soft);
        materialBody[i * 4 + 0] = body.x;
        materialBody[i * 4 + 1] = body.y;
        materialBody[i * 4 + 2] = body.z;
        materialBody[i * 4 + 3] = (float)m->liquidClass;
        materialGlow[i * 4 + 0] = glow.x;
        materialGlow[i * 4 + 1] = glow.y;
        materialGlow[i * 4 + 2] = glow.z;
        materialGlow[i * 4 + 3] = m->emission;
        materialSoft[i * 4 + 0] = soft.x;
        materialSoft[i * 4 + 1] = soft.y;
        materialSoft[i * 4 + 2] = soft.z;
        materialSoft[i * 4 + 3] = m->foam;
        materialOptics[i * 4 + 0] = m->ior;
        materialOptics[i * 4 + 1] = m->roughnessScale;
        materialOptics[i * 4 + 2] = m->opacityPerMetre;
        materialOptics[i * 4 + 3] = 0.0f;
    }
    float opticalTime = TimeFX_Elapsed();

    int lightBudget = qualityTier >= GFX_HIGH ? LIQUID_OPTICAL_POINT_LIGHTS : (qualityTier >= GFX_MED ? 2 : 0);
    VFXLightData lights[LIQUID_OPTICAL_POINT_LIGHTS];
    int rawLightCount = 0;
    if (lightBudget > 0)
        VFXLight_GetActive(lights, &rawLightCount, lightBudget);
    if (rawLightCount < 0)
        rawLightCount = 0;
    if (rawLightCount > lightBudget)
        rawLightCount = lightBudget;

    float pointLightPos[LIQUID_OPTICAL_POINT_LIGHTS * 4] = {0};
    float pointLightColor[LIQUID_OPTICAL_POINT_LIGHTS * 4] = {0};
    int pointLightCount = 0;
    for (int i = 0; i < rawLightCount; i++)
    {
        float intensity = lights[i].color.a / 255.0f;
        if (!isfinite(lights[i].radius) || lights[i].radius <= 1e-4f || intensity <= 1e-4f)
            continue;
        Vector3 viewPosition = Vector3Transform(lights[i].position, s_fluidView);
        pointLightPos[pointLightCount * 4 + 0] = viewPosition.x;
        pointLightPos[pointLightCount * 4 + 1] = viewPosition.y;
        pointLightPos[pointLightCount * 4 + 2] = viewPosition.z;
        pointLightPos[pointLightCount * 4 + 3] = lights[i].radius;
        pointLightColor[pointLightCount * 4 + 0] = lights[i].color.r / 255.0f * intensity;
        pointLightColor[pointLightCount * 4 + 1] = lights[i].color.g / 255.0f * intensity;
        pointLightColor[pointLightCount * 4 + 2] = lights[i].color.b / 255.0f * intensity;
        pointLightColor[pointLightCount * 4 + 3] = 1.0f;
        pointLightCount++;
    }

    BeginBlendMode(BLEND_ALPHA);
    BeginShaderMode(s_composite);
    LiquidSurface_SetUniform(s_composite, s_compositeTexelLoc, &texel, SHADER_UNIFORM_VEC2);
    LiquidSurface_SetUniform(s_composite, s_sceneTexelLoc, &sceneTexel, SHADER_UNIFORM_VEC2);
    LiquidSurface_SetUniform(s_composite, s_hasDepthLoc, &has, SHADER_UNIFORM_INT);
    LiquidSurface_SetUniformMatrix(s_composite, s_projectionLoc, s_fluidProjection);
    LiquidSurface_SetUniformMatrix(s_composite, s_inverseProjectionLoc, s_fluidInverseProjection);
    LiquidSurface_SetUniformMatrix(s_composite, s_viewToWorldLoc, s_fluidViewToWorld);
    LiquidSurface_SetUniform(s_composite, s_qualityTierLoc, &qualityTier, SHADER_UNIFORM_INT);
    LiquidSurface_SetUniform(s_composite, s_compositeKernelRadiusLoc, &s_reconstructionRadius, SHADER_UNIFORM_FLOAT);
    LiquidSurface_SetUniformV(s_composite, s_compositeKernelsLoc, s_materialKernel,
                              SHADER_UNIFORM_FLOAT, LIQUID_SURFACE_MATERIAL_SLOTS);
    LiquidSurface_SetUniform(s_composite, s_compositeMultiLoc, &s_frameMultipleMaterials, SHADER_UNIFORM_INT);
    LiquidSurface_SetUniform(s_composite, s_compositeSingleLoc, &s_frameSingleMaterial, SHADER_UNIFORM_INT);
    LiquidSurface_SetUniform(s_composite, s_sunDirectionLoc, &sunDirectionView, SHADER_UNIFORM_VEC3);
    LiquidSurface_SetUniform(s_composite, s_sunColorLoc, &sunColor, SHADER_UNIFORM_VEC3);
    LiquidSurface_SetUniform(s_composite, s_skyAmbientLoc, &skyAmbient, SHADER_UNIFORM_VEC3);
    LiquidSurface_SetUniform(s_composite, s_groundAmbientLoc, &groundAmbient, SHADER_UNIFORM_VEC3);
    LiquidSurface_SetUniformV(s_composite, s_materialBodyLoc, materialBody,
                              SHADER_UNIFORM_VEC4, LIQUID_SURFACE_MATERIAL_SLOTS);
    LiquidSurface_SetUniformV(s_composite, s_materialGlowLoc, materialGlow,
                              SHADER_UNIFORM_VEC4, LIQUID_SURFACE_MATERIAL_SLOTS);
    LiquidSurface_SetUniformV(s_composite, s_materialSoftLoc, materialSoft,
                              SHADER_UNIFORM_VEC4, LIQUID_SURFACE_MATERIAL_SLOTS);
    LiquidSurface_SetUniformV(s_composite, s_materialOpticsLoc, materialOptics,
                              SHADER_UNIFORM_VEC4, LIQUID_SURFACE_MATERIAL_SLOTS);
    LiquidSurface_SetUniform(s_composite, s_timeLoc, &opticalTime, SHADER_UNIFORM_FLOAT);
    LiquidSurface_SetUniform(s_composite, s_pointLightCountLoc, &pointLightCount, SHADER_UNIFORM_INT);
    LiquidSurface_SetUniformV(s_composite, s_pointLightPosLoc, pointLightPos,
                              SHADER_UNIFORM_VEC4, LIQUID_OPTICAL_POINT_LIGHTS);
    LiquidSurface_SetUniformV(s_composite, s_pointLightColorLoc, pointLightColor,
                              SHADER_UNIFORM_VEC4, LIQUID_OPTICAL_POINT_LIGHTS);
    LiquidSurface_SetUniformTexture(s_composite, s_thicknessLoc, s_thickness.texture);
    LiquidSurface_SetUniformTexture(s_composite, s_materialIdTexLoc, s_capture.texture);
    LiquidSurface_SetUniformTexture(s_composite, s_sceneLoc, scene);
    if (has)
        LiquidSurface_SetUniformTexture(s_composite, s_sceneDepthLoc, sceneDepth);

    const LiquidScreenRectNorm *tightRect = s_frameTightRect.valid ? &s_frameTightRect : NULL;
    /* Extra margin on composite covers smoothed fringe + screen-space refraction offsets. */
    LiquidSurface_DrawQuadPass(s_smoothB.texture, sceneW, sceneH, tightRect, 48);
    rlDrawRenderBatchActive();
    EndShaderMode();
    EndBlendMode();

    s_stats.compositeHostMs = LiquidSurface_HostElapsed(stageStart);
    if (s_profile && (++s_profileFrames % 60) == 0)
        TraceLog(LOG_INFO, "LIQUID_PROFILE host_ms copy=%.3f front=%.3f back=%.3f thickness=%.3f recon=%.3f composite=%.3f cpu=%d/%d dropped=%d gpu_streams=%d front_instances=%d draws=%d recon_passes=%d rejected=%d",
                 s_stats.sceneCopyHostMs, s_stats.frontHostMs, s_stats.backHostMs,
                 s_stats.thicknessHostMs, s_stats.reconstructionHostMs, s_stats.compositeHostMs,
                 s_stats.cpuAdmitted, s_stats.cpuRequested, s_stats.cpuDropped, s_stats.gpuStreams,
                 s_stats.gpuCaptureInstances, s_stats.captureDraws, s_stats.reconstructionPasses, s_stats.streamRejected);

    LiquidSurface_ResetFrameState();
    s_surfaceRunStamp = GetTime();
}

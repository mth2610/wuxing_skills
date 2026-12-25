#include "environment/local_shadow_atlas.h"
#include "environment/env_shadow.h"
#include "core/gfx_quality.h"
#include "rlgl.h"
#include "raymath.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

#define LOCAL_ATLAS_COLS 4
#define LOCAL_ATLAS_ROWS 2

static unsigned int s_atlasFbo = 0;
static unsigned int s_atlasColor = 0;
static unsigned int s_atlasDepth = 0;
static Texture2D s_atlasTex = {0};
static int s_atlasW = 0, s_atlasH = 0;
static int s_tileW = 0, s_tileH = 0;
static bool s_ready = false;
static int s_openSlot = -1;
static LocalShadowTile s_tiles[LOCAL_SHADOW_MAX_TILES];

void LocalShadowAtlas_Init(void)
{
    LocalShadowAtlas_Shutdown();
    memset(s_tiles, 0, sizeof(s_tiles));

    int tileRes = (GfxQuality_Get() >= GFX_HIGH) ? 512 : 256;
#if defined(__ANDROID__)
    tileRes = 256;
#endif
    s_tileW = tileRes;
    s_tileH = tileRes;
    s_atlasW = tileRes * LOCAL_ATLAS_COLS;
    s_atlasH = tileRes * LOCAL_ATLAS_ROWS;

    s_atlasColor = rlLoadTexture(NULL, s_atlasW, s_atlasH, RL_PIXELFORMAT_UNCOMPRESSED_R32, 1);
#if !defined(GRAPHICS_API_VULKAN)
    s_atlasDepth = rlLoadTextureDepth(s_atlasW, s_atlasH, false);
#else
    s_atlasDepth = 0;
#endif
    s_atlasFbo = rlLoadFramebuffer();
    if (!s_atlasFbo || !s_atlasColor) {
        LocalShadowAtlas_Shutdown();
        return;
    }

    rlEnableFramebuffer(s_atlasFbo);
    rlFramebufferAttach(s_atlasFbo, s_atlasColor, RL_ATTACHMENT_COLOR_CHANNEL0, RL_ATTACHMENT_TEXTURE2D, 0);
#if !defined(GRAPHICS_API_VULKAN)
    if (s_atlasDepth)
        rlFramebufferAttach(s_atlasFbo, s_atlasDepth, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
#endif
    bool ok = rlFramebufferComplete(s_atlasFbo);
    rlDisableFramebuffer();
    if (!ok) {
        LocalShadowAtlas_Shutdown();
        return;
    }

    s_atlasTex = (Texture2D){
        .id = s_atlasColor, .width = s_atlasW, .height = s_atlasH,
        .mipmaps = 1, .format = RL_PIXELFORMAT_UNCOMPRESSED_R32
    };
    SetTextureFilter(s_atlasTex, TEXTURE_FILTER_POINT);
    SetTextureWrap(s_atlasTex, TEXTURE_WRAP_CLAMP);

    for (int i = 0; i < LOCAL_SHADOW_MAX_TILES; i++) {
        int cx = i % LOCAL_ATLAS_COLS;
        int cy = i / LOCAL_ATLAS_COLS;
        s_tiles[i].atlasRect = (Vector4){
            (float)cx / (float)LOCAL_ATLAS_COLS,
            (float)cy / (float)LOCAL_ATLAS_ROWS,
            1.0f / (float)LOCAL_ATLAS_COLS,
            1.0f / (float)LOCAL_ATLAS_ROWS
        };
    }

    s_ready = true;
    TraceLog(LOG_INFO, "LOCAL_SHADOW_ATLAS: ready (%dx%d, %d tiles of %d^2)",
             s_atlasW, s_atlasH, LOCAL_SHADOW_MAX_TILES, tileRes);
}

void LocalShadowAtlas_Shutdown(void)
{
    if (s_atlasFbo)   { rlUnloadFramebuffer(s_atlasFbo); s_atlasFbo = 0; }
    if (s_atlasDepth) { rlUnloadTexture(s_atlasDepth);   s_atlasDepth = 0; }
    if (s_atlasColor) { rlUnloadTexture(s_atlasColor);   s_atlasColor = 0; }
    s_atlasTex = (Texture2D){0};
    s_atlasW = s_atlasH = s_tileW = s_tileH = 0;
    s_openSlot = -1;
    s_ready = false;
}

bool LocalShadowAtlas_SetSpotTile(int slot, Vector3 pos, Vector3 dir,
                                  float outerConeDeg, float range, bool isStatic)
{
    if (!s_ready || slot < 0 || slot >= LOCAL_SHADOW_MAX_TILES) return false;
    Vector3 d = (Vector3LengthSqr(dir) > 1e-6f) ? Vector3Normalize(dir) : (Vector3){0.0f, -1.0f, 0.0f};
    Vector3 up = (fabsf(d.y) > 0.96f) ? (Vector3){0.0f, 0.0f, 1.0f} : (Vector3){0.0f, 1.0f, 0.0f};
    float fovy = Clamp(outerConeDeg * 2.0f, 15.0f, 150.0f) * DEG2RAD;
    float farP = (range > 0.5f) ? range : 8.0f;

    Matrix view = MatrixLookAt(pos, Vector3Add(pos, d), up);
    Matrix proj = MatrixPerspective(fovy, 1.0, 0.15, farP);
    Matrix vp   = MatrixMultiply(view, proj);

    LocalShadowTile *tile = &s_tiles[slot];
    bool changed = !tile->active || !isStatic ||
                   memcmp(&tile->lightVP, &vp, sizeof(Matrix)) != 0;
    tile->lightVP = vp;
    tile->active = true;
    tile->isStatic = isStatic;
    if (changed) tile->dirty = true;
    return true;
}

void LocalShadowAtlas_InvalidateTile(int slot)
{
    if (slot >= 0 && slot < LOCAL_SHADOW_MAX_TILES)
        s_tiles[slot].dirty = true;
}

void LocalShadowAtlas_InvalidateAll(void)
{
    for (int i = 0; i < LOCAL_SHADOW_MAX_TILES; i++) s_tiles[i].dirty = true;
}

bool LocalShadowAtlas_BeginTileCapture(int slot)
{
    if (!s_ready || s_openSlot >= 0 || slot < 0 || slot >= LOCAL_SHADOW_MAX_TILES) return false;
    LocalShadowTile *tile = &s_tiles[slot];
    if (!tile->active || !tile->dirty) return false;

    int cx = slot % LOCAL_ATLAS_COLS;
    int cy = slot / LOCAL_ATLAS_COLS;
    int vx = cx * s_tileW;
    int vy = cy * s_tileH;

    s_openSlot = slot;
    rlDrawRenderBatchActive();
#if defined(GRAPHICS_API_VULKAN)
    rlDisableDepthTest();
    rlDisableDepthMask();
    rlSetBlendFactors(1, 0, 0x8007 /*GL_MIN*/);
    rlSetBlendMode(RL_BLEND_CUSTOM);
#else
    rlEnableDepthTest();
    rlEnableDepthMask();
#endif
    rlEnableFramebuffer(s_atlasFbo);
    rlViewport(vx, vy, s_tileW, s_tileH);

    // Clear only this tile via scissor/quad if needed; safe full-viewport depth reset for tile
    rlMatrixMode(RL_PROJECTION);
    rlPushMatrix();
    rlLoadIdentity();
    rlMultMatrixf(MatrixToFloat(tile->lightVP));
    rlMatrixMode(RL_MODELVIEW);
    rlPushMatrix();
    rlLoadIdentity();
    BeginShaderMode(EnvShadow_GetDepthShader());
    return true;
}

void LocalShadowAtlas_EndTileCapture(void)
{
    if (s_openSlot < 0) return;
    EndShaderMode();
    rlDrawRenderBatchActive();
#if defined(GRAPHICS_API_VULKAN)
    rlSetBlendMode(RL_BLEND_ALPHA);
    rlEnableDepthTest();
    rlEnableDepthMask();
#endif
    rlMatrixMode(RL_PROJECTION);
    rlPopMatrix();
    rlMatrixMode(RL_MODELVIEW);
    rlPopMatrix();
    rlDisableFramebuffer();
    rlViewport(0, 0, GetScreenWidth(), GetScreenHeight());
    s_tiles[s_openSlot].dirty = false;
    s_openSlot = -1;
}

Texture2D LocalShadowAtlas_GetTexture(void) { return s_atlasTex; }
bool      LocalShadowAtlas_IsReady(void)    { return s_ready; }

const LocalShadowTile *LocalShadowAtlas_GetTile(int slot)
{
    if (slot < 0 || slot >= LOCAL_SHADOW_MAX_TILES) return NULL;
    return &s_tiles[slot];
}

void LocalShadowAtlas_BindToShader(Shader sh)
{
    if (!s_ready || !sh.id || sh.id == rlGetShaderIdDefault()) return;
    int locAtlas = GetShaderLocation(sh, "u_localShadowAtlas");
    if (locAtlas >= 0 && s_atlasTex.id)
        SetShaderValueTexture(sh, locAtlas, s_atlasTex);

    int locRects = GetShaderLocation(sh, "u_localShadowRects[0]");
    if (locRects < 0) locRects = GetShaderLocation(sh, "u_localShadowRects");
    if (locRects >= 0) {
        Vector4 rects[LOCAL_SHADOW_MAX_TILES];
        for (int i = 0; i < LOCAL_SHADOW_MAX_TILES; i++)
            rects[i] = s_tiles[i].active ? s_tiles[i].atlasRect : (Vector4){0, 0, 0, 0};
        SetShaderValueV(sh, locRects, rects, SHADER_UNIFORM_VEC4, LOCAL_SHADOW_MAX_TILES);
    }
}

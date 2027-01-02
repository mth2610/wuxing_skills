// maps/toolkit/map_village_kit.c
// Reusable, Map-Agnostic Vietnamese / Wuxia Rural Village Architecture & Prop Toolkit.
// Strict C99, backend-agnostic raylib/rlgl, ResourceManager-backed textures.
#include "maps/toolkit/map_village_kit.h"
#include "maps/toolkit/map_shadow.h"
#include "environment/environment_system.h"

#include "core/gfx_quality.h"
#include "core/resource_manager.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <string.h>
#include <limits.h>
#include <stdlib.h>

typedef VillageKitTexId VkTexId;

static const char *const kVkTexPaths[VK_TEX_COUNT] = {
    "assets/textures/village/wall_wattle.png",
    "assets/textures/village/roof_thatch.png",
    "assets/textures/village/roof_tile.png",
    "assets/textures/village/wood_plank.png",
    "assets/textures/village/woven_mat.png",
    "assets/textures/village/yard_earth.png",
    "assets/textures/village/foundation_stone.png",
    "assets/textures/village/split_bamboo.png",
    "assets/textures/village/fired_square.png",
    "assets/textures/village/brick_bond.png",
    "assets/textures/village/tile_nose.png",
    "assets/textures/village/lacquer_grain.png",
    "assets/textures/village/karst.png",
    "assets/textures/village/rammed_earth.png",
    "assets/textures/village/bronze_patina.png",
    "assets/textures/village/champa_brick.png",
    "assets/textures/village/champa_sandstone.png",
    "assets/textures/village/laterite_stone.png",
};

// VK_TEX_STONE repeat is 2.63 m (1/0.38, prop_lit's rock uvScale) so dressed
// stone grain matches natural boulders at the same distance.
static const float kVkTexScale[VK_TEX_COUNT] = {
    1.8f, 1.4f, 1.3f, 1.5f, 1.2f, 2.6f, 2.63f, 1.4f, 3.20f, 1.92f, 1.80f, 2.4f, 3.5f, 2.6f, 1.6f, 1.8f, 2.0f, 2.0f
};

static const float kVkArchTexMeters[VK_TEX_COUNT] = {
    2.15f, 1.55f, 1.45f, 1.70f, 0.95f, 2.40f, 2.63f, 0.75f, 3.20f, 1.92f, 1.80f, 2.4f, 3.5f, 2.6f, 1.6f, 1.8f, 2.0f, 2.0f
};

static Texture2D         s_tex[VK_TEX_COUNT];
static bool              s_ready = false;

// --- Built-stone profile shared with the rock system -------------------------
// Diffuse/normal/roughness paths are byte-identical to the rock archetype
// tables in map_props_rocks.inl (guarded by maps/tests/test_village_stone.py).
typedef struct {
    MapRockArchetype archetype;
    const char      *diffuse;
    const char      *normal;
    const char      *roughness;
    Color            base, dark, moss, bleached;
} VkStoneProfileDef;

static const VkStoneProfileDef kVkStoneProfiles[VK_STONE_COUNT] = {
    { MAP_ROCK_LIMESTONE, // Thanh Hóa limestone: pale warm diffuse, blue-grey dressed tint
      "assets/textures/rocks/limestone_diffuse.png", "assets/textures/rocks/limestone_normal.png",
      "assets/textures/rocks/limestone_roughness.png",
      {132, 142, 148, 255}, {96, 104, 108, 255}, {104, 118, 104, 255}, {168, 172, 162, 255} },
    { MAP_ROCK_GRANITE,
      "assets/textures/rocks/granite_diffuse.png", "assets/textures/rocks/granite_normal.png",
      "assets/textures/rocks/granite_roughness.png",
      {160, 172, 178, 255}, {118, 126, 130, 255}, {112, 128, 112, 255}, {196, 200, 192, 255} },
    { MAP_ROCK_SLATE,
      "assets/textures/rocks/slate_diffuse.png", "assets/textures/rocks/slate_normal.png",
      "assets/textures/rocks/slate_roughness.png",
      {210, 196, 178, 255}, {150, 142, 130, 255}, {120, 140, 116, 255}, {232, 224, 204, 255} },
    { MAP_ROCK_SANDSTONE,
      "assets/textures/rocks/sandstone_diffuse.png", "assets/textures/rocks/sandstone_normal.png",
      "assets/textures/rocks/sandstone_roughness.png",
      {150, 168, 176, 255}, {112, 126, 128, 255}, {108, 124, 104, 255}, {188, 196, 188, 255} },
    { MAP_ROCK_RIVER_STONE,
      "assets/textures/rocks/river_stone_diffuse.png", "assets/textures/rocks/river_stone_normal.png",
      "assets/textures/rocks/river_stone_roughness.png",
      {196, 190, 198, 255}, {144, 140, 148, 255}, {128, 146, 122, 255}, {224, 220, 214, 255} },
};

static VillageStoneProfile s_stoneProfile = VK_STONE_LIMESTONE;

static int VkTextureFilter(void)
{
    const GfxQuality q = GfxQuality_Get();
    return (q >= GFX_HIGH) ? TEXTURE_FILTER_ANISOTROPIC_8X
         : (q == GFX_MED)  ? TEXTURE_FILTER_ANISOTROPIC_4X
                           : TEXTURE_FILTER_TRILINEAR;
}

static Texture2D VkLoadTexturePath(const char *path)
{
    if (!path || !FileExists(path)) return (Texture2D){0};
    Texture2D tex = ResourceManager_LoadTextureVariant(path, true, VkTextureFilter(), TEXTURE_WRAP_REPEAT);
    if (tex.id == 0) {
        tex = ResourceManager_LoadTexture(path);
        if (tex.id != 0) {
            SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
            SetTextureWrap(tex, TEXTURE_WRAP_REPEAT);
        }
    }
    return tex;
}

static Texture2D VkLoadStoneTexture(void)
{
    const char *path = kVkStoneProfiles[s_stoneProfile].diffuse;
    Texture2D tex = VkLoadTexturePath(path);
    if (tex.id == 0) tex = VkLoadTexturePath(kVkTexPaths[VK_TEX_STONE]); // legacy foundation_stone fallback
    return tex;
}

typedef enum { VK_TINT_BASE = 0, VK_TINT_DARK, VK_TINT_MOSS, VK_TINT_BLEACHED } VkStoneTintKind;

static Color VkStoneTint(VkStoneTintKind kind)
{
    const VkStoneProfileDef *p = &kVkStoneProfiles[s_stoneProfile];
    switch (kind) {
        case VK_TINT_DARK:     return p->dark;
        case VK_TINT_MOSS:     return p->moss;
        case VK_TINT_BLEACHED: return p->bleached;
        default:               return p->base;
    }
}

// Stone-weathering strength carried by a baked bucket / immediate texture:
// dressed stone 1.0, fired courtyard brick 0.55, everything else off.
static float VkBucketStoneStrength(Texture2D tex)
{
    if (!s_ready || tex.id == 0) return 0.0f;
    if (tex.id == s_tex[VK_TEX_STONE].id) return 1.0f;
    if (tex.id == s_tex[VK_TEX_FIRED_SQUARE].id) return 0.55f;
    return 0.0f;
}

// Immediate-mode stone weathering state (helpers follow s_ctx below).
static MapSurfaceShader s_vkActiveSurface;
static bool             s_vkActiveSurfaceValid = false;
static VillageKitContext s_ctx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
    .sunDirection = {0.4f, -0.8f, 0.4f},
    .directLight = 0.85f,
};

// VillageScene registers the active batch receiver around dynamic/fallback
// draws; maps drawing VillageKit directly under their own MapSurface_Begin
// can register theirs via VillageKit_SetStoneWeatherShader.
static void VkApplyStoneWeather(float strength)
{
    if (s_ctx.shadowPass || !s_vkActiveSurfaceValid || s_vkActiveSurface.shader.id == 0) return;
    rlEnableShader(s_vkActiveSurface.shader.id);
    MapSurface_SetStoneWeather(s_vkActiveSurface, strength);
}

static void VkApplyStoneWeatherTex(Texture2D tex) { VkApplyStoneWeather(VkBucketStoneStrength(tex)); }

static void VkApplyStoneWeatherId(VillageKitTexId texId)
{
    VkApplyStoneWeather(texId == VK_TEX_STONE ? 1.0f
                      : texId == VK_TEX_FIRED_SQUARE ? 0.55f : 0.0f);
}

// -----------------------------------------------------------------------------
// Static Architecture Mesh Baker
// -----------------------------------------------------------------------------

typedef struct {
    Texture2D      texture;
    bool           alphaBlended;
    float         *vertices;
    float         *texcoords;
    unsigned char *colors;
    int            vertexCount;
    int            vertexCapacity;
} VkBakeBucketBuf;

typedef struct {
    bool             active;
    bool             shadowOnly;
    bool             failed;
    bool             previousShadowPass;
    bool             hasTransform;
    Matrix           transform;
    VkBakeBucketBuf *buckets;
    int              bucketCount;
    int              bucketCapacity;
    int              lastBucket;
} VkBakeState;

static VkBakeState s_bake = {0};

static void VkBakeFreeBuffers(void)
{
    for (int i = 0; i < s_bake.bucketCount; ++i) {
        if (s_bake.buckets[i].vertices)  MemFree(s_bake.buckets[i].vertices);
        if (s_bake.buckets[i].texcoords) MemFree(s_bake.buckets[i].texcoords);
        if (s_bake.buckets[i].colors)    MemFree(s_bake.buckets[i].colors);
    }
    if (s_bake.buckets) MemFree(s_bake.buckets);
    s_bake.buckets = NULL;
    s_bake.bucketCount = 0;
    s_bake.bucketCapacity = 0;
    s_bake.lastBucket = -1;
}

static VkBakeBucketBuf *VkBakeGetBucket(Texture2D tex, bool alphaBlended)
{
    if (s_bake.failed) return NULL;
    if (s_bake.shadowOnly) {
        tex = (Texture2D){0};
        alphaBlended = false;
    }
    // Most successive triangles share a material. Keep an index because
    // growing the bucket array may invalidate its old address.
    if (s_bake.lastBucket >= 0 && s_bake.lastBucket < s_bake.bucketCount) {
        VkBakeBucketBuf *last = &s_bake.buckets[s_bake.lastBucket];
        if (last->texture.id == tex.id && last->alphaBlended == alphaBlended) return last;
    }
    for (int i = 0; i < s_bake.bucketCount; ++i) {
        if (s_bake.buckets[i].texture.id == tex.id &&
            s_bake.buckets[i].alphaBlended == alphaBlended) {
            s_bake.lastBucket = i;
            return &s_bake.buckets[i];
        }
    }
    if (s_bake.bucketCount >= s_bake.bucketCapacity) {
        if ((size_t)s_bake.bucketCapacity > UINT_MAX / (2u * sizeof(VkBakeBucketBuf))) {
            s_bake.failed = true;
            return NULL;
        }
        int newCap = s_bake.bucketCapacity ? s_bake.bucketCapacity * 2 : 12;
        VkBakeBucketBuf *grown = (VkBakeBucketBuf *)MemRealloc(
            s_bake.buckets, (unsigned int)newCap * sizeof(VkBakeBucketBuf));
        if (!grown) { s_bake.failed = true; return NULL; }
        s_bake.buckets = grown;
        s_bake.bucketCapacity = newCap;
    }
    s_bake.lastBucket = s_bake.bucketCount;
    VkBakeBucketBuf *b = &s_bake.buckets[s_bake.bucketCount++];
    memset(b, 0, sizeof(*b));
    b->texture = tex;
    b->alphaBlended = alphaBlended;
    return b;
}

static bool VkBakeReserve(VkBakeBucketBuf *b, int addVerts)
{
    // MemRealloc may move each allocation independently. Commit each pointer
    // immediately; a failed bake is discarded transactionally at End().
    const int limit = (int)(INT_MAX / (3 * sizeof(float)));
    if (!b || addVerts < 0 || addVerts > limit - b->vertexCount) {
        s_bake.failed = true; return false;
    }
    int needed = b->vertexCount + addVerts;
    if (needed <= b->vertexCapacity) return true;
    int cap = b->vertexCapacity ? b->vertexCapacity : 384;
    while (cap < needed) cap = cap > limit / 2 ? needed : cap * 2;
    float *v = MemRealloc(b->vertices, (unsigned int)cap * 3u * sizeof(float));
    if (!v) { s_bake.failed = true; return false; }
    b->vertices = v;
    if (!s_bake.shadowOnly) {
        float *uv = MemRealloc(b->texcoords, (unsigned int)cap * 2u * sizeof(float));
        if (!uv) { s_bake.failed = true; return false; }
        b->texcoords = uv;
        unsigned char *c = MemRealloc(b->colors, (unsigned int)cap * 4u);
        if (!c) { s_bake.failed = true; return false; }
        b->colors = c;
    }
    b->vertexCapacity = cap;
    return true;
}

static inline Vector3 VkBakeXform(Vector3 p)
{
    return s_bake.hasTransform ? Vector3Transform(p, s_bake.transform) : p;
}

static inline void VkBakePushVert(VkBakeBucketBuf *b, Vector3 p, Vector2 uv, Color c)
{
    int idx = b->vertexCount++;
    float *vp = b->vertices + idx * 3;
    vp[0] = p.x; vp[1] = p.y; vp[2] = p.z;
    if (!s_bake.shadowOnly) {
        float *tp = b->texcoords + idx * 2;
        tp[0] = uv.x; tp[1] = uv.y;
        unsigned char *cp = b->colors + idx * 4;
        cp[0] = c.r; cp[1] = c.g; cp[2] = c.b; cp[3] = c.a;
    }
}

void VillageBake_Begin(bool shadowOnly)
{
    if (s_bake.active) { s_ctx.shadowPass = s_bake.previousShadowPass; }
    VkBakeFreeBuffers();
    s_bake.failed = false;
    s_bake.previousShadowPass = s_ctx.shadowPass;
    s_ctx.shadowPass = shadowOnly;
    s_bake.active = true;
    s_bake.shadowOnly = shadowOnly;
    s_bake.hasTransform = false;
    s_bake.transform = MatrixIdentity();
}

static BoundingBox VkBakeUpload(Mesh *mesh)
{
    // Both passes bake world-space positions and draw with the identity transform.
    const int sourceCount = mesh->vertexCount;
    (void)MapProp_IndexStaticMesh(mesh);
    const BoundingBox bounds = GetMeshBoundingBox(*mesh);
    UploadMesh(mesh, false);
    const char *trace = getenv("WUXING_VILLAGE_BAKE_TRACE");
    if (trace && trace[0] == '1')
        TraceLog(LOG_INFO, "VILLAGE_BAKE: shadow=%d source=%d uploaded=%d triangles=%d",
                 s_bake.shadowOnly, sourceCount, mesh->vertexCount, mesh->triangleCount);
    return bounds;
}

// Keep existing public void API; scene manager uses the checked result.
static bool VkBakeEndChecked(VillageBakedGroup *outGroup)
{
    if (!s_bake.active) return false;
    const bool shadowOnly = s_bake.shadowOnly;
    s_bake.active = false;
    s_bake.hasTransform = false;
    s_ctx.shadowPass = s_bake.previousShadowPass;
    if (!outGroup || s_bake.failed) { VkBakeFreeBuffers(); return false; }
    if (shadowOnly) {
        Mesh m = {0};
        if (s_bake.bucketCount > 0 && s_bake.buckets[0].vertexCount >= 3) {
            VkBakeBucketBuf *b = &s_bake.buckets[0];
            m.vertexCount = b->vertexCount;
            m.triangleCount = b->vertexCount / 3;
            m.vertices = b->vertices; b->vertices = NULL;
            outGroup->shadowBounds = VkBakeUpload(&m);
        }
        if (outGroup->shadowReady && outGroup->shadowMesh.vertexCount > 0)
            UnloadMesh(outGroup->shadowMesh);
        outGroup->shadowMesh = m;
        outGroup->shadowReady = true;
    } else {
        int count = 0;
        for (int i = 0; i < s_bake.bucketCount; ++i)
            if (s_bake.buckets[i].vertexCount >= 3) ++count;
        if ((size_t)count > UINT_MAX / sizeof(VillageBakedBucket)) { VkBakeFreeBuffers(); return false; }
        VillageBakedBucket *next = count ? MemAlloc((unsigned int)count * sizeof(*next)) : NULL;
        if (count && !next) { VkBakeFreeBuffers(); return false; }
        int out = 0;
        for (int pass = 0; pass < 2; ++pass) {
            for (int i = 0; i < s_bake.bucketCount; ++i) {
                VkBakeBucketBuf *b = &s_bake.buckets[i];
                if (b->vertexCount < 3 || b->alphaBlended != (pass == 0)) continue;
                Mesh m = {0};
                m.vertexCount = b->vertexCount; m.triangleCount = b->vertexCount / 3;
                m.vertices = b->vertices; m.texcoords = b->texcoords; m.colors = b->colors;
                b->vertices = NULL; b->texcoords = NULL; b->colors = NULL;
                const BoundingBox bounds = VkBakeUpload(&m);
                next[out++] = (VillageBakedBucket){.mesh = m, .texture = b->texture,
                    .alphaBlended = b->alphaBlended,
                    .stoneWeather = VkBucketStoneStrength(b->texture), .bounds = bounds};
            }
        }
        if (outGroup->buckets) {
            for (int i = 0; i < outGroup->bucketCount; ++i) UnloadMesh(outGroup->buckets[i].mesh);
            MemFree(outGroup->buckets);
        }
        outGroup->buckets = next; outGroup->bucketCount = out; outGroup->opaqueReady = true;
    }
    VkBakeFreeBuffers();
    return true;
}

void VillageBake_End(VillageBakedGroup *outGroup) { (void)VkBakeEndChecked(outGroup); }

void VillageBake_Unload(VillageBakedGroup *group)
{
    if (!group) return;
    if (group->buckets) {
        for (int i = 0; i < group->bucketCount; ++i) UnloadMesh(group->buckets[i].mesh);
        MemFree(group->buckets);
    }
    if (group->shadowMesh.vaoId != 0 || group->shadowMesh.vertices != NULL)
        UnloadMesh(group->shadowMesh);
    memset(group, 0, sizeof(*group));
}

bool VillageBake_IsActive(void) { return s_bake.active; }
bool VillageBake_IsShadow(void) { return s_bake.active && s_bake.shadowOnly; }

void VillageBake_SetTransform(Matrix m)
{
    s_bake.transform = m;
    s_bake.hasTransform = true;
}

void VillageBake_ClearTransform(void)
{
    s_bake.hasTransform = false;
    s_bake.transform = MatrixIdentity();
}

void VillageBake_EmitTri(Texture2D tex, bool alphaBlended,
                         Vector3 a, Vector2 uva, Color ca,
                         Vector3 b, Vector2 uvb, Color cb,
                         Vector3 c, Vector2 uvc, Color cc)
{
    if (!s_bake.active) {
        rlCheckRenderBatchLimit(3);
        VkApplyStoneWeatherTex(tex);
        rlSetTexture(s_ctx.shadowPass ? 0u : tex.id);
        rlBegin(RL_TRIANGLES);
        rlColor4ub(ca.r, ca.g, ca.b, ca.a); rlTexCoord2f(uva.x, uva.y); rlVertex3f(a.x, a.y, a.z);
        rlColor4ub(cb.r, cb.g, cb.b, cb.a); rlTexCoord2f(uvb.x, uvb.y); rlVertex3f(b.x, b.y, b.z);
        rlColor4ub(cc.r, cc.g, cc.b, cc.a); rlTexCoord2f(uvc.x, uvc.y); rlVertex3f(c.x, c.y, c.z);
        rlEnd();
        rlSetTexture(0);
        return;
    }
    VkBakeBucketBuf *bk = VkBakeGetBucket(tex, alphaBlended);
    if (!VkBakeReserve(bk, 3)) return;
    VkBakePushVert(bk, VkBakeXform(a), uva, ca);
    VkBakePushVert(bk, VkBakeXform(b), uvb, cb);
    VkBakePushVert(bk, VkBakeXform(c), uvc, cc);
}

void VillageBake_EmitQuad(Texture2D tex, bool alphaBlended,
                          Vector3 a, Vector2 uva, Color ca,
                          Vector3 b, Vector2 uvb, Color cb,
                          Vector3 c, Vector2 uvc, Color cc,
                          Vector3 d, Vector2 uvd, Color cd)
{
    if (!s_bake.active) {
        rlCheckRenderBatchLimit(4);
        VkApplyStoneWeatherTex(tex);
        rlSetTexture(s_ctx.shadowPass ? 0u : tex.id);
        rlBegin(RL_QUADS);
        rlColor4ub(ca.r, ca.g, ca.b, ca.a); rlTexCoord2f(uva.x, uva.y); rlVertex3f(a.x, a.y, a.z);
        rlColor4ub(cb.r, cb.g, cb.b, cb.a); rlTexCoord2f(uvb.x, uvb.y); rlVertex3f(b.x, b.y, b.z);
        rlColor4ub(cc.r, cc.g, cc.b, cc.a); rlTexCoord2f(uvc.x, uvc.y); rlVertex3f(c.x, c.y, c.z);
        rlColor4ub(cd.r, cd.g, cd.b, cd.a); rlTexCoord2f(uvd.x, uvd.y); rlVertex3f(d.x, d.y, d.z);
        rlEnd();
        rlSetTexture(0);
        return;
    }
    VkBakeBucketBuf *bk = VkBakeGetBucket(tex, alphaBlended);
    if (!VkBakeReserve(bk, 6)) return;
    Vector3 ta = VkBakeXform(a), tb = VkBakeXform(b), tc = VkBakeXform(c), td = VkBakeXform(d);
    VkBakePushVert(bk, ta, uva, ca);
    VkBakePushVert(bk, tb, uvb, cb);
    VkBakePushVert(bk, tc, uvc, cc);
    VkBakePushVert(bk, ta, uva, ca);
    VkBakePushVert(bk, tc, uvc, cc);
    VkBakePushVert(bk, td, uvd, cd);
}

void VillageBake_EmitCube(Vector3 center, float w, float h, float d, Color color)
{
    if (!(w > 0 && h > 0 && d > 0)) return;
    if (!s_bake.active) {
        VkApplyStoneWeatherTex((Texture2D){0});
        DrawCube(center, w, h, d, color);
        return;
    }
    VkBakeBucketBuf *bk = VkBakeGetBucket((Texture2D){0}, color.a < 255);
    if (!VkBakeReserve(bk, 36)) return;
    const float hx = w * 0.5f, hy = h * 0.5f, hz = d * 0.5f;
    Vector3 c[8];
    for (int i = 0; i < 8; ++i) {
        c[i] = VkBakeXform((Vector3){
            center.x + ((i & 1) ? hx : -hx),
            center.y + ((i & 2) ? hy : -hy),
            center.z + ((i & 4) ? hz : -hz),
        });
    }
    static const unsigned char faces[6][4] = {
        {4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7},
        {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4},
    };
    const Vector2 z = {0.0f, 0.0f};
    for (int f = 0; f < 6; ++f) {
        Vector3 v0 = c[faces[f][0]], v1 = c[faces[f][1]], v2 = c[faces[f][2]], v3 = c[faces[f][3]];
        VkBakePushVert(bk, v0, z, color); VkBakePushVert(bk, v1, z, color); VkBakePushVert(bk, v2, z, color);
        VkBakePushVert(bk, v0, z, color); VkBakePushVert(bk, v2, z, color); VkBakePushVert(bk, v3, z, color);
    }
}

void VillageBake_EmitCylinder(Vector3 pos, float rTop, float rBot, float height, int slices, Color color)
{
    if (!(height > 0) || !(rTop >= 0 && rBot >= 0) || fmaxf(rTop, rBot) <= 1e-5f) return;
    if (!s_bake.active) {
        VkApplyStoneWeatherTex((Texture2D){0});
        DrawCylinder(pos, rTop, rBot, height, slices, color);
        return;
    }
    if (slices < 3) slices = 3;
    if (slices > 128) slices = 128;
    const bool hasTop = (rTop > 1e-5f);
    const bool hasBot = (rBot > 1e-5f);
    const int trisPerSlice = 2 + (hasTop ? 1 : 0) + (hasBot ? 1 : 0);
    VkBakeBucketBuf *bk = VkBakeGetBucket((Texture2D){0}, color.a < 255);
    if (!VkBakeReserve(bk, slices * trisPerSlice * 3)) return;
    const Vector2 z = {0.0f, 0.0f};
    const float y0 = pos.y, y1 = pos.y + height;
    const Vector3 topC = VkBakeXform((Vector3){pos.x, y1, pos.z});
    const Vector3 botC = VkBakeXform((Vector3){pos.x, y0, pos.z});
    const float step = (2.0f * PI) / (float)slices;
    for (int i = 0; i < slices; ++i) {
        const float a0 = (float)i * step;
        const float a1 = (float)(i + 1) * step;
        const float c0 = cosf(a0), s0 = sinf(a0);
        const float c1 = cosf(a1), s1 = sinf(a1);
        const Vector3 b0 = VkBakeXform((Vector3){pos.x + rBot * c0, y0, pos.z + rBot * s0});
        const Vector3 t0 = VkBakeXform((Vector3){pos.x + rTop * c0, y1, pos.z + rTop * s0});
        const Vector3 t1 = VkBakeXform((Vector3){pos.x + rTop * c1, y1, pos.z + rTop * s1});
        const Vector3 b1 = VkBakeXform((Vector3){pos.x + rBot * c1, y0, pos.z + rBot * s1});
        if (hasBot && hasTop) {
            VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, t0, z, color); VkBakePushVert(bk, t1, z, color);
            VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, t1, z, color); VkBakePushVert(bk, b1, z, color);
        } else if (hasBot) {
            VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, topC, z, color); VkBakePushVert(bk, b1, z, color);
        } else if (hasTop) {
            VkBakePushVert(bk, botC, z, color); VkBakePushVert(bk, t0, z, color); VkBakePushVert(bk, t1, z, color);
        }
        if (hasTop) {
            VkBakePushVert(bk, topC, z, color); VkBakePushVert(bk, t1, z, color); VkBakePushVert(bk, t0, z, color);
        }
        if (hasBot) {
            VkBakePushVert(bk, botC, z, color); VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, b1, z, color);
        }
    }
}

void VillageBake_EmitCylinderEx(Vector3 start, Vector3 end, float startR, float endR, int sides, Color color)
{
    if (!(startR >= 0 && endR >= 0) || fmaxf(startR, endR) <= 1e-5f || Vector3DistanceSqr(start, end) < 1e-12f) return;
    if (!s_bake.active) {
        VkApplyStoneWeatherTex((Texture2D){0});
        DrawCylinderEx(start, end, startR, endR, sides, color);
        return;
    }
    Vector3 axis = Vector3Subtract(end, start);
    float len = Vector3Length(axis);
    if (len < 1e-6f) return;
    if (sides < 3) sides = 3;
    if (sides > 128) sides = 128;
    Vector3 dir = Vector3Scale(axis, 1.0f / len);
    Vector3 ref = (fabsf(dir.y) < 0.99f) ? (Vector3){0.0f, 1.0f, 0.0f} : (Vector3){1.0f, 0.0f, 0.0f};
    Vector3 right = Vector3Normalize(Vector3CrossProduct(dir, ref));
    Vector3 fwd = Vector3CrossProduct(right, dir);
    const bool hasStart = (startR > 1e-5f);
    const bool hasEnd = (endR > 1e-5f);
    const int trisPerSide = 2 + (hasStart ? 1 : 0) + (hasEnd ? 1 : 0);
    VkBakeBucketBuf *bk = VkBakeGetBucket((Texture2D){0}, color.a < 255);
    if (!VkBakeReserve(bk, sides * trisPerSide * 3)) return;
    const Vector2 z = {0.0f, 0.0f};
    const Vector3 startC = VkBakeXform(start);
    const Vector3 endC = VkBakeXform(end);
    const float step = (2.0f * PI) / (float)sides;
    for (int i = 0; i < sides; ++i) {
        const float a0 = (float)i * step;
        const float a1 = (float)(i + 1) * step;
        const float c0 = cosf(a0), s0 = sinf(a0);
        const float c1 = cosf(a1), s1 = sinf(a1);
        Vector3 n0 = Vector3Add(Vector3Scale(right, c0), Vector3Scale(fwd, s0));
        Vector3 n1 = Vector3Add(Vector3Scale(right, c1), Vector3Scale(fwd, s1));
        Vector3 b0 = VkBakeXform(Vector3Add(start, Vector3Scale(n0, startR)));
        Vector3 t0 = VkBakeXform(Vector3Add(end,   Vector3Scale(n0, endR)));
        Vector3 t1 = VkBakeXform(Vector3Add(end,   Vector3Scale(n1, endR)));
        Vector3 b1 = VkBakeXform(Vector3Add(start, Vector3Scale(n1, startR)));
        if (hasStart && hasEnd) {
            VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, t0, z, color); VkBakePushVert(bk, t1, z, color);
            VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, t1, z, color); VkBakePushVert(bk, b1, z, color);
        } else if (hasStart) {
            VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, endC, z, color); VkBakePushVert(bk, b1, z, color);
        } else if (hasEnd) {
            VkBakePushVert(bk, startC, z, color); VkBakePushVert(bk, t0, z, color); VkBakePushVert(bk, t1, z, color);
        }
        if (hasEnd) {
            VkBakePushVert(bk, endC, z, color); VkBakePushVert(bk, t1, z, color); VkBakePushVert(bk, t0, z, color);
        }
        if (hasStart) {
            VkBakePushVert(bk, startC, z, color); VkBakePushVert(bk, b0, z, color); VkBakePushVert(bk, b1, z, color);
        }
    }
}

void VillageBake_EmitSphereEx(Vector3 center, float radius, int rings, int slices, Color color)
{
    if (!(radius > 0)) return;
    if (!s_bake.active) {
        DrawSphereEx(center, radius, rings, slices, color);
        return;
    }
    if (rings < 2) rings = 2;
    if (rings > 64) rings = 64;
    if (slices < 3) slices = 3;
    if (slices > 128) slices = 128;
    VkBakeBucketBuf *bk = VkBakeGetBucket((Texture2D){0}, color.a < 255);
    if (!VkBakeReserve(bk, rings * slices * 6)) return;
    const Vector2 z = {0.0f, 0.0f};
    const float dPhi = PI / (float)rings;
    const float dTheta = (2.0f * PI) / (float)slices;
    for (int r = 0; r < rings; ++r) {
        const float phi0 = (float)r * dPhi;
        const float phi1 = (float)(r + 1) * dPhi;
        const float sp0 = sinf(phi0), cp0 = cosf(phi0);
        const float sp1 = sinf(phi1), cp1 = cosf(phi1);
        for (int s = 0; s < slices; ++s) {
            const float th0 = (float)s * dTheta;
            const float th1 = (float)(s + 1) * dTheta;
            const float ct0 = cosf(th0), st0 = sinf(th0);
            const float ct1 = cosf(th1), st1 = sinf(th1);
            Vector3 p00 = VkBakeXform((Vector3){center.x + radius * sp0 * ct0, center.y + radius * cp0, center.z + radius * sp0 * st0});
            Vector3 p01 = VkBakeXform((Vector3){center.x + radius * sp0 * ct1, center.y + radius * cp0, center.z + radius * sp0 * st1});
            Vector3 p11 = VkBakeXform((Vector3){center.x + radius * sp1 * ct1, center.y + radius * cp1, center.z + radius * sp1 * st1});
            Vector3 p10 = VkBakeXform((Vector3){center.x + radius * sp1 * ct0, center.y + radius * cp1, center.z + radius * sp1 * st0});
            if (r > 0) {
                VkBakePushVert(bk, p00, z, color); VkBakePushVert(bk, p01, z, color); VkBakePushVert(bk, p11, z, color);
            }
            if (r + 1 < rings) {
                VkBakePushVert(bk, p00, z, color); VkBakePushVert(bk, p11, z, color); VkBakePushVert(bk, p10, z, color);
            }
        }
    }
}

static const Color kVkWood      = { 98,  70,  47, 255 };
static const Color kVkWoodDark  = { 64,  44,  30, 255 };
static const Color kVkWoodLight = {132,  98,  68, 255 };
static const Color kVkBamboo    = {118, 114,  78, 255 };
static const Color kVkBambooFresh     = {114, 116, 76, 255};
static const Color kVkBambooWeathered = {144, 132, 104, 255};
static const Color kVkRopeDark        = {76, 58, 40, 255};
static const Color kVkStone     = {132, 130, 120, 255 };
static const Color kVkThatch    = {167, 138,  88, 255 };
static const Color kVkClayTile  = {120,  72,  56, 255 };
static const Color kVkClayPot   = {124,  86,  60, 255 };
static const Color kVkLeaf      = { 68, 114,  54, 255 };
static const Color kVkGourd     = {138, 174,  86, 255 };
static const Color kVkLantern   = {252, 194,  96, 255 };

static float VkHash01(unsigned int x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x & 0xFFFFu) / 65535.0f;
}

static Color VkTint(Color base)
{
    if (s_ctx.shadowPass) return WHITE;
    return (Color){
        (unsigned char)((int)base.r * (int)s_ctx.propTint.r / 255),
        (unsigned char)((int)base.g * (int)s_ctx.propTint.g / 255),
        (unsigned char)((int)base.b * (int)s_ctx.propTint.b / 255),
        base.a
    };
}

static Color VkShadeFace(Color c, Vector3 n)
{
    // Only contact/hemisphere darkening belongs in the static mesh.
    // The surface shader owns the moving sun and its shadows.
    return ColorBrightness(c, -0.075f * (1.0f - n.y));
}

static Vector3 VkLocalToWorld(Vector3 origin, float cosY, float sinY, Vector3 local)
{
    return (Vector3){
        origin.x + local.x * cosY + local.z * sinY,
        origin.y + local.y,
        origin.z - local.x * sinY + local.z * cosY
    };
}

static Vector3 VkRotateNormal(float cosY, float sinY, Vector3 n)
{
    return (Vector3){
        n.x * cosY + n.z * sinY,
        n.y,
        -n.x * sinY + n.z * cosY
    };
}

// Draws an oriented textured box whose bottom face sits at local.y = yBase.
static void VkSlopedBoxTex(Vector3 origin, float cosY, float sinY,
                     float lx, float yBase, float lz,
                     float w, float h, float d,
                     VkTexId texId, Color tint, float rise)
{
    if (!(w > 0 && h > 0 && d > 0)) return;
    const float hx = w * 0.5f, hz = d * 0.5f;
    const float y0 = yBase, y1 = yBase + h;
    const unsigned int tid = (!s_ctx.shadowPass && (unsigned int)texId < VK_TEX_COUNT) ? s_tex[texId].id : 0u;
    const float invScale = ((unsigned int)texId < VK_TEX_COUNT && kVkTexScale[texId] > 0.01f) ? (1.0f / kVkTexScale[texId]) : 1.0f;
    const Color base = VkTint(tint);

    float faceN[6][3] = {
        { 0,  0,  1}, { 0,  0, -1},
        { 1,  0,  0}, {-1,  0,  0},
        { 0,  1,  0}, { 0, -1,  0}
    };
    if (rise != 0.0f) {
        const float inv = 1.0f / hypotf(d, rise);
        faceN[4][1] = d * inv;
        faceN[4][2] = -rise * inv;
        faceN[5][1] = -faceN[4][1];
        faceN[5][2] = -faceN[4][2];
    }
    // Transform eight shared corners once. Keep the original face winding,
    // UV seams and flat shading when emitting the 24 immediate vertices.
    Vector3 corners[8];
    for (int i = 0; i < 8; ++i) {
        corners[i] = VkLocalToWorld(origin, cosY, sinY, (Vector3){
            (i & 1) ? lx + hx : lx - hx, ((i & 2) ? y1 : y0) + ((i & 4) ? rise : 0.0f), (i & 4) ? lz + hz : lz - hz
        });
    }
    static const unsigned char faces[6][4] = {
        {4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7},
        {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4},
    };
    const float uvW[6] = { w, w, d, d, w, w };
    const float uvOffset = (texId == VK_TEX_WALL || texId == VK_TEX_STONE || texId == VK_TEX_PLANK || texId == VK_TEX_BAMBOO) ? 0.45f*sinf(origin.x*1.37f+origin.z*2.19f+lx*0.81f+lz*0.63f) : 0.0f;
    const float uvH[6] = { h, h, h, h, d, d };

    if (s_bake.active) {
        const Texture2D texObj = (!s_ctx.shadowPass && (unsigned int)texId < VK_TEX_COUNT) ? s_tex[texId] : (Texture2D){0};
        for (int f = 0; f < 6; ++f) {
            Color col = WHITE;
            if (!s_ctx.shadowPass) {
                Vector3 wn = VkRotateNormal(cosY, sinY, (Vector3){faceN[f][0], faceN[f][1], faceN[f][2]});
                col = VkShadeFace(base, wn);
            }
            float u = uvW[f] * invScale;
            float vv = uvH[f] * invScale;
            // Ground-contact foot darkening on walls, bamboo pickets, and stone plinths +
            // subtle under-eave top shading on vertical mud walls.
            const bool groundedFoot = (texId == VK_TEX_WALL || texId == VK_TEX_BAMBOO || texId == VK_TEX_STONE) && f < 4 && !s_ctx.shadowPass;
            const float footDim = (texId == VK_TEX_BAMBOO) ? -0.26f : (texId == VK_TEX_WALL ? -0.22f : -0.16f);
            Color foot = groundedFoot ? ColorBrightness(col, footDim) : col;
            Color head = (texId == VK_TEX_WALL && f < 4 && !s_ctx.shadowPass) ? ColorBrightness(col, -0.09f) : col;
            VillageBake_EmitQuad(texObj,col.a<255,
                corners[faces[f][0]],(Vector2){uvOffset,vv},foot,
                corners[faces[f][1]],(Vector2){u+uvOffset,vv},foot,
                corners[faces[f][2]],(Vector2){u+uvOffset,0},head,
                corners[faces[f][3]],(Vector2){uvOffset,0},head);
        }
        return;
    }

    rlCheckRenderBatchLimit(24);
    VkApplyStoneWeatherId(texId);
    rlSetTexture(tid);
    rlBegin(RL_QUADS);
    if (s_ctx.shadowPass) rlColor4ub(255, 255, 255, 255);
    for (int f = 0; f < 6; ++f) {
        if (s_ctx.shadowPass) {
            for (int k = 0; k < 4; ++k) {
                const Vector3 wp = corners[faces[f][k]];
                rlVertex3f(wp.x, wp.y, wp.z);
            }
            continue;
        }
        Vector3 wn = VkRotateNormal(cosY, sinY, (Vector3){faceN[f][0], faceN[f][1], faceN[f][2]});
        Color col = VkShadeFace(base, wn);
        rlColor4ub(col.r, col.g, col.b, col.a);
        rlNormal3f(wn.x, wn.y, wn.z);
        float u = uvW[f] * invScale;
        float vv = uvH[f] * invScale;
        const float uCoords[4] = { 0.0f, u, u, 0.0f };
        const float vCoords[4] = { vv, vv, 0.0f, 0.0f };
        for (int k = 0; k < 4; ++k) {
            const Vector3 wp = corners[faces[f][k]];
            const bool groundedFoot = (texId == VK_TEX_WALL || texId == VK_TEX_BAMBOO || texId == VK_TEX_STONE) && f < 4 && k < 2;
            const float footDim = (texId == VK_TEX_BAMBOO) ? -0.26f : (texId == VK_TEX_WALL ? -0.22f : -0.16f);
            Color tone = groundedFoot ? ColorBrightness(col, footDim)
                       : (texId == VK_TEX_WALL && f < 4 && k >= 2 ? ColorBrightness(col, -0.09f) : col);
            rlColor4ub(tone.r,tone.g,tone.b,tone.a);
            rlTexCoord2f(uCoords[k]+uvOffset, vCoords[k]);
            rlVertex3f(wp.x, wp.y, wp.z);
        }
    }
    rlEnd();
    rlSetTexture(0);
}

static void VkBoxTex(Vector3 origin, float cosY, float sinY,
                     float lx, float yBase, float lz,
                     float w, float h, float d,
                     VkTexId texId, Color tint)
{
    VkSlopedBoxTex(origin, cosY, sinY, lx, yBase, lz, w, h, d, texId, tint, 0.0f);
}

static void VkBoxColor(Vector3 origin, float cosY, float sinY,
                       float lx, float yBase, float lz,
                       float w, float h, float d, Color col)
{
    VkBoxTex(origin, cosY, sinY, lx, yBase, lz, w, h, d, VK_TEX_COUNT, col);
}

static void VkPost(Vector3 a, Vector3 b, float r0, float r1, Color col)
{
    const float r = fmaxf(r0,r1);
    VillageBake_EmitCylinderEx(a, b, r0, r1, r < 0.04f ? 5 : r < 0.075f ? 6 : 8, VkTint(col));
}

static void VkPostLocal(Vector3 origin, float cosY, float sinY,
                        Vector3 la, Vector3 lb, float r0, float r1, Color col)
{
    VkPost(VkLocalToWorld(origin, cosY, sinY, la),
           VkLocalToWorld(origin, cosY, sinY, lb), r0, r1, col);
}

// Defined with the props below; forward-declared so the gate (drawn earlier in
// this file) can build bundled culm posts the same way fences do.
static void VkLathe(Vector3 origin, const Vector2 *profile, int count, int sides,
                    VillageKitTexId texId, Color tint, float rotation);
static void VkBambooCulm(Vector3 base, float height, float radius, Color tint, float phase);
static void VkBambooNodeBand(Vector3 centre, Vector3 axis, float radius, Color tint);

typedef struct {
    Vector3 a, b, topA, topB;
    float   rise, cornerLift, pitchCurve, courseDepth;
    int     rows;
} VkRoofPatch;

static Vector3 VkRoofPoint(VkRoofPatch patch, float u, float t, float lap);
static void VkRoofFace(VkRoofPatch patch, VillageKitTexId tex, Color tint, bool near, float underside);
static void VkRoofEave(VkRoofPatch patch, VillageKitTexId tex, float thickness, Color tint, bool near);

void VillageKit_DrawTileSlope(Vector3 a, Vector3 b, Vector3 topA, Vector3 topB,
                              float lift, float curvature, float thickness, Color clay, Color fascia)
{
    if (!s_ready) VillageKit_Init();
    if (Vector3DistanceSqr(a, b) < 1e-8f || thickness <= 0.0f) return;
    const float rise = 0.5f * (topA.y + topB.y - a.y - b.y);
    const VkRoofPatch patch = {a, b, topA, topB, rise, lift, curvature, 0.0f, 6};
    const VkTexId tile = s_tex[VK_TEX_TILE_NOSE].id ? VK_TEX_TILE_NOSE : VK_TEX_TILE;
    VkRoofFace(patch, tile, VkTint(clay), true, 0);
    VkRoofEave(patch, VK_TEX_PLANK, thickness, VkTint(fascia), true);
    if (!s_ctx.shadowPass)
        VkRoofFace(patch, VK_TEX_PLANK, VkTint((Color){166,126,90,255}), true, thickness);
}

// A shared curved roof profile for rotated cottages, communal gates and pavilions.
static void VkRoof(Vector3 origin, float cosY, float sinY,
                   float lx, float yBase, float lz,
                   float w, float d, float rise, VillageKitRoofStyle style)
{
    if (!(w > 0 && d > 0 && rise > 0)) return;
    const bool thatch = style == VK_ROOF_THATCH;
    const bool dinh = style == VK_ROOF_DINH_CURVED;
    const bool indigo = style == VK_ROOF_INDIGO_TILE;
    const VkTexId tex = thatch ? VK_TEX_THATCH : VK_TEX_TILE;
    // Calibrated weathered straw (#A78A58 family) & muted terracotta tile (reduces yellow cast)
    const Color surface = indigo ? (Color){98, 114, 146, 255}
                        : s_tex[tex].id ? (thatch ? (Color){192, 184, 170, 255} : (Color){212, 204, 196, 255})
                        : (thatch ? kVkThatch : kVkClayTile);
    const Color ridgeCol = indigo ? (Color){54, 62, 82, 255}
                         : thatch ? (Color){114, 96, 68, 255} : (Color){78, 68, 60, 255};
    const Color fascia = indigo ? (Color){78, 86, 108, 255} : (Color){142, 104, 72, 255};
    const float hip = w * (dinh ? 0.34f : 0.38f), hx = w * 0.5f, hz = d * 0.5f;
    const float thickness = dinh ? 0.18f : thatch ? 0.28f : 0.12f;
    const float lift = dinh ? fminf(0.45f, rise * 0.35f) : thatch ? 0.025f : 0.075f;
    const float curve = dinh ? 0.42f : thatch ? -0.26f : 0.15f;
    const float courseDepth = thatch ? 0.072f : 0.0f;
    const int rows = dinh ? 5 : thatch ? 8 : 3;
    const Vector3 local[4] = {{lx-hx,yBase,lz+hz},{lx+hx,yBase,lz+hz},{lx+hx,yBase,lz-hz},{lx-hx,yBase,lz-hz}};
    const Vector3 l = VkLocalToWorld(origin,cosY,sinY,(Vector3){lx-hip,yBase+rise,lz});
    const Vector3 r = VkLocalToWorld(origin,cosY,sinY,(Vector3){lx+hip,yBase+rise,lz});
    const Vector3 ridges[4] = {l,r,r,l};
    for (int side=0; side<4; ++side) {
        int next = (side+1)%4;
        VkRoofPatch patch = {VkLocalToWorld(origin,cosY,sinY,local[side]), VkLocalToWorld(origin,cosY,sinY,local[next]), ridges[side], ridges[next], rise, lift, curve, courseDepth, rows};
        if (!thatch) {
            VillageKit_DrawTileSlope(patch.a, patch.b, patch.topA, patch.topB,
                                     lift, curve, thickness, surface, fascia);
            Vector3 prev = VkRoofPoint(patch, 0, 0, 0);
            for (int i = 1; i <= 6; ++i) {
                const Vector3 point = VkRoofPoint(patch, 0, i / 6.0f, 0);
                VkPost(prev, point, 0.065f, 0.065f, ridgeCol);
                prev = point;
            }
            continue;
        }
        Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(patch.b,patch.a),Vector3Subtract(patch.topA,patch.a)));
        const Color face = VkShadeFace(VkTint(surface),n);
        VkRoofFace(patch,tex,face,true,0.0f);
        VkRoofEave(patch,tex,thickness,ColorBrightness(face,-0.20f),true);
        if (!s_ctx.shadowPass) VkRoofFace(patch,VK_TEX_PLANK,VkTint((Color){110,88,65,255}),true,thickness);
    }
    VkPostLocal(origin,cosY,sinY,(Vector3){lx-hip-0.10f,yBase+rise+0.025f,lz},(Vector3){lx+hip+0.10f,yBase+rise+0.025f,lz},thatch?0.10f:0.085f,thatch?0.10f:0.085f,ridgeCol);
    if (dinh) for (int side=-1; side<=1; side+=2)
        VkPostLocal(origin,cosY,sinY,(Vector3){lx+side*hip,yBase+rise,lz},(Vector3){lx+side*(hip+0.30f),yBase+rise+0.16f,lz},0.085f,0.035f,ridgeCol);
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------

void VillageKit_Init(void)
{
    if (s_ready) return;
    for (int i = 0; i < VK_TEX_COUNT; ++i) {
        // Dressed stone loads the active profile's rock-system diffuse (same
        // texture set as the matching MapRockArchetype), falling back to the
        // legacy foundation_stone plate if that file is missing.
        s_tex[i] = (i == VK_TEX_STONE) ? VkLoadStoneTexture() : VkLoadTexturePath(kVkTexPaths[i]);
    }
    s_ready = true;
}

void VillageKit_SetContext(const VillageKitContext *ctx)
{
    if (!ctx) return;
    s_ctx = *ctx;
}

void VillageKit_SetStoneProfile(VillageStoneProfile profile)
{
    if ((int)profile < 0 || profile >= VK_STONE_COUNT) return;
    if (profile == s_stoneProfile) return;
    s_stoneProfile = profile;
    if (s_ready) {
        const Texture2D tex = VkLoadStoneTexture();
        if (tex.id != 0) s_tex[VK_TEX_STONE] = tex;
    }
}

VillageStoneProfile VillageKit_GetStoneProfile(void) { return s_stoneProfile; }

VillageStoneMaterial VillageKit_GetStoneMaterial(void)
{
    const VkStoneProfileDef *p = &kVkStoneProfiles[s_stoneProfile];
    return (VillageStoneMaterial){
        .profile = s_stoneProfile, .archetype = p->archetype,
        .diffusePath = p->diffuse, .normalPath = p->normal, .roughnessPath = p->roughness,
        .baseTint = p->base, .darkTint = p->dark, .mossTint = p->moss, .bleachedTint = p->bleached,
        .texMeters = kVkArchTexMeters[VK_TEX_STONE]};
}

void VillageKit_SetStoneWeatherShader(const MapSurfaceShader *surface)
{
    if (surface && surface->shader.id != 0) {
        s_vkActiveSurface = *surface;
        s_vkActiveSurfaceValid = true;
    } else {
        s_vkActiveSurface = (MapSurfaceShader){0};
        s_vkActiveSurfaceValid = false;
    }
}

// -----------------------------------------------------------------------------
// Architecture
// -----------------------------------------------------------------------------

void VillageKit_DrawHouse(const VillageHouseSpec *spec)
{
    if (!spec) return;
    if (!s_ready) VillageKit_Init();

    const float rad = spec->yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float w = spec->width > 1.0f ? spec->width : 7.2f;
    const float d = spec->depth > 1.0f ? spec->depth : 5.0f;
    const float h = spec->wallHeight > 1.0f ? spec->wallHeight : 2.25f;
    const VkTexId wallTex = (spec->wallStyle == VK_WALL_TIMBER) ? VK_TEX_PLANK : VK_TEX_WALL;
    // Muted earthen mud-plaster tint (#B59A72 perceptual target on warm wall_wattle.png)
    const Color wallCol = (spec->wallStyle == VK_WALL_TIMBER)
                              ? (Color){184, 152, 122, 255}
                              : (Color){210, 204, 194, 255};

    // 1. Courtyard apron: ancient moss-grouted stone paving or swept earth
    if (spec->hasStonePaving && !s_ctx.shadowPass) {
        Vector3 yardCenter = VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){0.0f, 0.012f, d * 0.5f + 2.35f});
        unsigned int pSeed = (unsigned int)(fabsf(spec->origin.x) * 37.0f + fabsf(spec->origin.z) * 73.0f) + 17u;
        VillageKit_DrawAncientPaving(yardCenter, spec->yawDeg, w + 1.8f, 3.8f,
                                     VK_PAVING_COURTYARD_BRICK, pSeed);
    } else if (spec->hasYardApron && !s_ctx.shadowPass) {
        VkBoxTex(spec->origin, cosY, sinY, 0.0f, -0.04f, d * 0.5f + 2.2f,
                 w + 3.4f, 0.05f, 4.8f, VK_TEX_EARTH, (Color){192, 160, 118, 255});
    }

    // 2. Stone foundation plinth + front entry stone step
    VkBoxTex(spec->origin, cosY, sinY, 0.0f, -0.18f, 0.0f,
             w + 0.52f, 0.44f, d + 0.52f, VK_TEX_STONE, (Color){168, 164, 152, 255});
    VkBoxTex(spec->origin, cosY, sinY, 0.0f, -0.05f, d * 0.5f + 0.52f,
             1.85f, 0.22f, 0.65f, VK_TEX_STONE, (Color){162, 158, 146, 255});

    // 3. Main wall body + dark timber corner & bay columns + top lintel beams
    VkBoxTex(spec->origin, cosY, sinY, 0.0f, 0.24f, 0.0f, w, h, d, wallTex, wallCol);
    const int bays = (spec->bays >= 3) ? 3 : 1;
    const int colCount = bays + 1;
    for (int i = 0; i < colCount; ++i) {
        float cx = -w * 0.5f + w * ((float)i / (float)bays);
        VkBoxColor(spec->origin, cosY, sinY, cx, 0.24f,  d * 0.5f, 0.16f, h + 0.04f, 0.18f, kVkWoodDark);
        VkBoxColor(spec->origin, cosY, sinY, cx, 0.24f, -d * 0.5f, 0.16f, h + 0.04f, 0.18f, kVkWoodDark);
    }
    VkBoxColor(spec->origin, cosY, sinY, 0.0f, 0.24f + h - 0.14f,  d * 0.5f + 0.04f, w + 0.18f, 0.16f, 0.16f, kVkWoodDark);
    VkBoxColor(spec->origin, cosY, sinY, 0.0f, 0.24f + h - 0.14f, -d * 0.5f - 0.04f, w + 0.18f, 0.16f, 0.16f, kVkWoodDark);

    // 4. Timber doorway & warm night-lit shuttered windows
    const float fz = d * 0.5f + 0.08f;
    VkBoxTex(spec->origin, cosY, sinY, 0.0f, 0.24f, fz, 1.30f, 1.88f, 0.12f, VK_TEX_PLANK, (Color){126, 88, 56, 255});
    VkBoxColor(spec->origin, cosY, sinY, 0.0f, 0.24f + 1.88f, fz + 0.02f, 1.56f, 0.14f, 0.16f, kVkWoodDark);
    const Color winCol = ColorLerp((Color){78, 58, 40, 255}, kVkLantern, Clamp(s_ctx.nightFactor * 1.15f, 0.0f, 1.0f));
    // Door jambs and meeting stile give the flat facade a readable timber frame.
    for(int side=-1;side<=1;side+=2)
        VkBoxColor(spec->origin,cosY,sinY,side*0.68f,0.24f,fz+0.04f,0.11f,1.88f,0.16f,kVkWoodDark);
    VkBoxColor(spec->origin,cosY,sinY,0,0.27f,fz+0.07f,0.055f,1.78f,0.04f,kVkWoodDark);
    // Recessed paired panels with a horizontal rail and bronze pulls.
    for (int side = -1; side <= 1; side += 2) {
        for (int k = 0; k < 2; ++k)
            VkBoxTex(spec->origin, cosY, sinY, side*0.33f, 0.36f + k*0.82f, fz+0.061f,
                     0.49f, 0.70f, 0.022f, VK_TEX_PLANK, (Color){205,163,126,255});
        VkBoxColor(spec->origin, cosY, sinY, side*0.11f, 1.09f, fz+0.085f,
                   0.05f, 0.13f, 0.04f, (Color){183,132,64,255});
    }
    const float winOff = w * 0.30f;
    for (int side = -1; side <= 1; side += 2) {
        VkBoxColor(spec->origin, cosY, sinY, side * winOff, 1.18f, fz, 0.92f, 0.72f, 0.08f, winCol);
        for(int j=-1;j<=1;j+=2)
            VkBoxColor(spec->origin,cosY,sinY,side*winOff+j*0.48f,1.18f,fz+0.04f,0.075f,0.72f,0.12f,kVkWoodDark);
        VkBoxColor(spec->origin,cosY,sinY,side*winOff,1.18f,fz+0.06f,0.045f,0.72f,0.045f,kVkWoodDark);
        for (int j = -1; j <= 1; j += 2) {
            VkBoxColor(spec->origin,cosY,sinY,side*winOff+j*0.22f,1.18f,fz+0.06f,
                       0.033f,0.72f,0.045f,kVkWoodLight);
            VkBoxColor(spec->origin,cosY,sinY,side*winOff,1.53f+j*0.16f,fz+0.076f,
                       0.92f,0.032f,0.04f,kVkWoodLight);
        }
        // Wooden window sill & lintel
        VkBoxColor(spec->origin, cosY, sinY, side * winOff, 1.12f, fz + 0.03f, 1.04f, 0.07f, 0.12f, kVkWoodDark);
        VkBoxColor(spec->origin, cosY, sinY, side * winOff, 1.90f, fz + 0.03f, 1.04f, 0.07f, 0.12f, kVkWoodDark);
    }

    // 5. Front veranda (hiên nhà) with eaves columns & stone pads
    float roofDepth = d + 1.55f;
    float roofZ = 0.0f;
    if (spec->hasVeranda) {
        const float vz = d * 0.5f + 1.15f;
        VkBoxTex(spec->origin, cosY, sinY, 0.0f, -0.10f, d * 0.5f + 0.65f,
                 w + 0.40f, 0.32f, 1.35f, VK_TEX_STONE, (Color){158, 154, 142, 255});
        for (int i = 0; i < colCount; ++i) {
            float cx = -w * 0.46f + (w * 0.92f) * ((float)i / (float)bays);
            VkBoxTex(spec->origin, cosY, sinY, cx, 0.16f, vz, 0.30f, 0.14f, 0.30f, VK_TEX_STONE, kVkStone);
            VkPostLocal(spec->origin, cosY, sinY,
                        (Vector3){cx, 0.28f, vz}, (Vector3){cx, 0.24f + h - 0.10f, vz},
                        0.095f, 0.082f, kVkWood);
        }
        VkBoxColor(spec->origin, cosY, sinY, 0.0f, 0.24f + h - 0.18f, vz, w + 0.10f, 0.14f, 0.14f, kVkWoodDark);
        for (int i = 0; i < colCount; ++i) {
            float x = w * 0.92f * ((float)i / bays - 0.5f);
            VkBoxColor(spec->origin,cosY,sinY,x,h-0.03f,vz,0.43f,0.13f,0.25f,kVkWoodLight);
            VkPostLocal(spec->origin,cosY,sinY,(Vector3){x,h-0.42f,vz},
                        (Vector3){x,h+0.12f,vz+0.60f},0.072f,0.05f,kVkWood);
        }
        roofDepth = d + 2.85f;
        roofZ = 0.55f;
    }

    // 6. Main roof
    const float rise = (spec->roofStyle == VK_ROOF_CLAY_TILE || spec->roofStyle == VK_ROOF_INDIGO_TILE) ? 1.55f : 1.85f;
    VkRoof(spec->origin, cosY, sinY, 0.0f, 0.24f + h, roofZ, w + 1.50f, roofDepth, rise, spec->roofStyle);

    // 7. Optional side kitchen annex (+X)
    if (spec->hasKitchenAnnex) {
        const float kx = w * 0.5f + 1.75f;
        const float kw = 3.2f, kd = d * 0.78f, kh = h * 0.80f;
        VkBoxTex(spec->origin, cosY, sinY, kx, -0.10f, -0.15f, kw + 0.3f, 0.30f, kd + 0.3f, VK_TEX_STONE, kVkStone);
        VkBoxTex(spec->origin, cosY, sinY, kx, 0.18f, -0.15f, kw, kh, kd, VK_TEX_WALL, (Color){174, 168, 162, 255});
        VkRoof(spec->origin, cosY, sinY, kx, 0.18f + kh, -0.15f, kw + 1.0f, kd + 1.1f, 0.92f, VK_ROOF_THATCH);
    }

    // 8. Optional veranda jar, lamp & bamboo back fence
    if (spec->hasWaterJar) {
        Vector3 jp = VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){w * 0.36f, 0.20f, d * 0.5f + 0.72f});
        VillageKit_DrawWaterJar(jp, 1.0f);
    }
    if (spec->hasLamp) {
        Vector3 lp = VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){-w * 0.36f, 0.62f, d * 0.5f + 0.95f});
        VkBoxColor(spec->origin, cosY, sinY, -w * 0.36f, 0.20f, d * 0.5f + 0.95f, 0.42f, 0.42f, 0.42f, kVkWood);
        VillageKit_DrawOilLamp(lp);
    }
    if (spec->hasBackFence) {
        float fx0 = -w * 0.5f - 1.4f;
        float fx1 = w * 0.5f + (spec->hasKitchenAnnex ? 4.2f : 1.4f);
        float fzBack = -d * 0.5f - 1.35f;
        float fzFront = d * 0.5f + 2.4f;
        VillageKit_DrawBambooFence(
            VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){fx0, 0.0f, fzBack}),
            VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){fx1, 0.0f, fzBack}), 1.08f);
        VillageKit_DrawBambooFence(
            VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){fx0, 0.0f, fzBack}),
            VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){fx0, 0.0f, fzFront}), 1.08f);
    }
}

void VillageKit_AddHouseSolids(MapSolidColliderSet *solids, const VillageHouseSpec *spec)
{
    if (!solids || !spec) return;
    const float rad = spec->yawDeg * DEG2RAD;
    const float c = fabsf(cosf(rad)), s = fabsf(sinf(rad));
    const float w = spec->width > 1.0f ? spec->width : 7.2f;
    const float d = spec->depth > 1.0f ? spec->depth : 5.0f;
    const float h = spec->wallHeight > 1.0f ? spec->wallHeight : 2.25f;
    const float rx = (w * 0.5f + 0.15f) * c + (d * 0.5f + 0.15f) * s;
    const float rz = (w * 0.5f + 0.15f) * s + (d * 0.5f + 0.15f) * c;
    MapProp_AddSolidCollider(solids, spec->origin.x, spec->origin.z, rx, rz,
                             spec->origin.y + h + 0.25f, false);
    if (spec->hasKitchenAnnex) {
        Vector3 kc = VkLocalToWorld(spec->origin, cosf(rad), sinf(rad), (Vector3){w * 0.5f + 1.75f, 0.0f, -0.15f});
        MapProp_AddSolidCollider(solids, kc.x, kc.z, 1.75f*c + d*0.42f*s, 1.75f*s + d*0.42f*c,
                                 spec->origin.y + h * 0.85f, false);
    }
}

void VillageKit_DrawPavilion(Vector3 origin, float yawDeg, float radius, float height, bool tiledRoof)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float r = radius > 1.2f ? radius : 2.6f;
    const float h = height > 1.8f ? height : 2.85f;

    // Octagonal/square stone dais
    VkBoxTex(origin, cosY, sinY, 0.0f, -0.15f, 0.0f, r * 2.15f, 0.42f, r * 2.15f, VK_TEX_STONE, kVkStone);
    const float cOff = r * 0.78f;
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){ix * cOff, 0.26f, iz * cOff},
                        (Vector3){ix * cOff, 0.26f + h, iz * cOff}, 0.12f, 0.105f, kVkWoodDark);
        }
    }
    // Top eaves ring & low wooden seating benches on 3 sides
    VkBoxColor(origin, cosY, sinY, 0.0f, 0.26f + h - 0.16f,  cOff, cOff * 2.1f, 0.16f, 0.16f, kVkWood);
    VkBoxColor(origin, cosY, sinY, 0.0f, 0.26f + h - 0.16f, -cOff, cOff * 2.1f, 0.16f, 0.16f, kVkWood);
    VkBoxColor(origin, cosY, sinY,  cOff, 0.26f + h - 0.16f, 0.0f, 0.16f, 0.16f, cOff * 2.1f, kVkWood);
    VkBoxColor(origin, cosY, sinY, -cOff, 0.26f + h - 0.16f, 0.0f, 0.16f, 0.16f, cOff * 2.1f, kVkWood);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.62f, -cOff + 0.22f, cOff * 1.65f, 0.10f, 0.45f, VK_TEX_PLANK, kVkWoodLight);
    // Double-tiered roof
    VkRoof(origin, cosY, sinY, 0.0f, 0.26f + h, 0.0f, r * 2.55f, r * 2.55f, 1.25f,
           tiledRoof ? VK_ROOF_DINH_CURVED : VK_ROOF_THATCH);
    if (tiledRoof) {
        VkRoof(origin, cosY, sinY, 0.0f, 0.26f + h + 0.92f, 0.0f, r * 1.55f, r * 1.55f, 0.85f, VK_ROOF_DINH_CURVED);
    }
}

void VillageKit_DrawVillageGate(Vector3 origin, float yawDeg, float clearWidth, bool withFences)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float halfSpan = (clearWidth > 3.0f ? clearWidth : 5.6f) * 0.5f + 0.30f;

    for (int side = -1; side <= 1; side += 2) {
        const float px = side * halfSpan;
        VkBoxTex(origin, cosY, sinY, px, -0.10f, 0.0f, 1.15f, 1.05f, 1.15f, VK_TEX_STONE, kVkStone);
        VkPostLocal(origin, cosY, sinY,
                    (Vector3){px, 0.92f, 0.0f}, (Vector3){px, 4.48f, 0.0f}, 0.21f, 0.19f, kVkWoodDark);
        // Side buttress strut
        VkPostLocal(origin, cosY, sinY,
                    (Vector3){px + side * 0.62f, 0.90f, 0.0f}, (Vector3){px, 3.60f, 0.0f}, 0.08f, 0.07f, kVkWood);
    }
    VkBoxColor(origin, cosY, sinY, 0.0f, 3.64f, 0.0f, halfSpan * 2.38f, 0.28f, 0.34f, kVkWoodDark);
    VkBoxColor(origin, cosY, sinY, 0.0f, 4.28f, 0.0f, halfSpan * 2.24f, 0.24f, 0.30f, kVkWoodDark);
    // Rope lashings binding each beam into its post.
    for (int side = -1; side <= 1; side += 2) {
        const Vector3 pp = VkLocalToWorld(origin, cosY, sinY, (Vector3){side * halfSpan, 0.0f, 0.0f});
        VillageBake_EmitCylinder((Vector3){pp.x, pp.y + 3.68f, pp.z}, 0.255f, 0.255f, 0.20f, 8, VkTint(kVkRopeDark));
        VillageBake_EmitCylinder((Vector3){pp.x, pp.y + 4.30f, pp.z}, 0.245f, 0.245f, 0.18f, 8, VkTint(kVkRopeDark));
    }
    // Lacquered plaque in a bamboo frame
    VkBoxTex(origin, cosY, sinY, 0.0f, 3.94f, 0.17f, 2.55f, 0.56f, 0.10f, VK_TEX_LACQUER, (Color){128, 52, 36, 255});
    VkBoxTex(origin, cosY, sinY, 0.0f, 3.94f + 0.315f, 0.235f, 2.72f, 0.07f, 0.03f, VK_TEX_BAMBOO, kVkBambooFresh);
    VkBoxTex(origin, cosY, sinY, 0.0f, 3.94f - 0.315f, 0.235f, 2.72f, 0.07f, 0.03f, VK_TEX_BAMBOO, kVkBambooFresh);
    VkBoxTex(origin, cosY, sinY, -1.325f, 3.94f, 0.235f, 0.07f, 0.70f, 0.03f, VK_TEX_BAMBOO, kVkBambooFresh);
    VkBoxTex(origin, cosY, sinY,  1.325f, 3.94f, 0.235f, 0.07f, 0.70f, 0.03f, VK_TEX_BAMBOO, kVkBambooFresh);
    VkRoof(origin, cosY, sinY, 0.0f, 4.42f, 0.0f, halfSpan * 2.70f, 2.50f, 1.18f, VK_ROOF_DINH_CURVED);

    // Roadside stone lantern pair flanking the passage
    VillageKit_DrawStoneLantern(VkLocalToWorld(origin, cosY, sinY, (Vector3){halfSpan + 1.25f, 0.0f, 0.85f}));
    VillageKit_DrawStoneLantern(VkLocalToWorld(origin, cosY, sinY, (Vector3){-halfSpan - 1.25f, 0.0f, 0.85f}));

    if (withFences) {
        VillageKit_DrawBambooFence(
            VkLocalToWorld(origin, cosY, sinY, (Vector3){-halfSpan - 5.5f, 0.0f, 0.0f}),
            VkLocalToWorld(origin, cosY, sinY, (Vector3){-halfSpan - 0.65f, 0.0f, 0.0f}), 1.26f);
        VillageKit_DrawBambooFence(
            VkLocalToWorld(origin, cosY, sinY, (Vector3){halfSpan + 0.65f, 0.0f, 0.0f}),
            VkLocalToWorld(origin, cosY, sinY, (Vector3){halfSpan + 5.8f, 0.0f, 0.0f}), 1.26f);
    }
}

void VillageKit_DrawBambooGate(Vector3 origin, float yawDeg, float clearWidth)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float half = (clearWidth > 2.2f ? clearWidth : 3.6f) * 0.5f;
    const unsigned int seed = (unsigned int)(int)(origin.x * 131.0f + origin.z * 17.0f) ^ 0x51ed270bu;

    for (int side = -1; side <= 1; side += 2) {
        const float px = side * half;
        // Dressed-stone footing (shared stone profile) under a 3-culm bundle.
        VkBoxTex(origin, cosY, sinY, px, -0.08f, 0.0f, 0.62f, 0.30f, 0.62f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
        const Vector3 centre = VkLocalToWorld(origin, cosY, sinY, (Vector3){px, 0.18f, 0.0f});
        VkBambooCulm(centre, 2.42f, 0.062f, kVkBambooFresh, centre.x + centre.z);
        const Vector3 front = VkLocalToWorld(origin, cosY, sinY, (Vector3){px, 0.18f, 0.16f});
        const Vector3 back = VkLocalToWorld(origin, cosY, sinY, (Vector3){px, 0.18f, -0.16f});
        VkBambooCulm(front, 2.30f, 0.050f, ColorLerp(kVkBambooFresh, kVkBambooWeathered, 0.35f), front.x - front.z);
        VkBambooCulm(back, 2.36f, 0.050f, ColorLerp(kVkBambooFresh, kVkBambooWeathered, 0.55f), back.x - back.z);
        // Rope lashings around the bundle at each beam height.
        VillageBake_EmitCylinder((Vector3){centre.x, centre.y + 1.85f, centre.z}, 0.175f, 0.175f, 0.20f, 8, VkTint(kVkRopeDark));
        VillageBake_EmitCylinder((Vector3){centre.x, centre.y + 2.32f, centre.z}, 0.165f, 0.165f, 0.18f, 8, VkTint(kVkRopeDark));
    }

    // Horizontal culm beams with node bands, lashed into the bundles.
    const float beamY[2] = {2.03f, 2.50f};
    const float beamR[2] = {0.068f, 0.056f};
    const Vector3 beamAxis = {cosY, 0.0f, -sinY};
    for (int b = 0; b < 2; ++b) {
        VkPostLocal(origin, cosY, sinY,
                    (Vector3){-half - 0.55f, beamY[b], 0.0f}, (Vector3){half + 0.55f, beamY[b], 0.0f},
                    beamR[b], beamR[b], kVkBambooFresh);
        for (float lx = -half - 0.35f; lx < half + 0.45f; lx += 0.82f) {
            const Vector3 c = VkLocalToWorld(origin, cosY, sinY, (Vector3){lx, beamY[b], 0.0f});
            VkBambooNodeBand(c, beamAxis, beamR[b] * 1.18f, kVkBambooWeathered);
        }
    }

    // Thatch eyebrow roof over the beams (same VK_TEX_THATCH as roofs/haystacks).
    VkRoof(origin, cosY, sinY, 0.0f, 2.66f, 0.0f, half * 2.0f + 1.9f, 1.35f, 0.52f, VK_ROOF_THATCH);

    // Hanging lacquered sign on rope drops.
    const float sx = half * 0.45f;
    VkBoxTex(origin, cosY, sinY, sx, 1.52f, 0.10f, 0.95f, 0.34f, 0.05f, VK_TEX_LACQUER, (Color){150, 60, 40, 255});
    VkPostLocal(origin, cosY, sinY, (Vector3){sx - 0.35f, 2.03f, 0.10f}, (Vector3){sx - 0.35f, 1.72f, 0.10f}, 0.013f, 0.013f, kVkRopeDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){sx + 0.35f, 2.03f, 0.10f}, (Vector3){sx + 0.35f, 1.72f, 0.10f}, 0.013f, 0.013f, kVkRopeDark);

    // Short picket wings tying the gate into the surrounding fence line.
    const VillageBambooFenceSpec wingL = {.height = 1.05f, .seed = seed, .gapStart = 0.0f, .gapLength = 0.0f};
    const VillageBambooFenceSpec wingR = {.height = 1.05f, .seed = seed ^ 0x85ebca6bu, .gapStart = 0.0f, .gapLength = 0.0f};
    VillageKit_DrawBambooFenceEx(
        VkLocalToWorld(origin, cosY, sinY, (Vector3){-half - 0.40f, 0.0f, 0.0f}),
        VkLocalToWorld(origin, cosY, sinY, (Vector3){-half - 2.70f, 0.0f, 0.0f}), &wingL);
    VillageKit_DrawBambooFenceEx(
        VkLocalToWorld(origin, cosY, sinY, (Vector3){half + 0.40f, 0.0f, 0.0f}),
        VkLocalToWorld(origin, cosY, sinY, (Vector3){half + 2.70f, 0.0f, 0.0f}), &wingR);
}

void VillageKit_DrawMarketStall(Vector3 origin, float yawDeg, int variant)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            const float h = 2.02f;
            VkPostLocal(origin,cosY,sinY,(Vector3){ix*1.65f,1.56f,iz*1.15f},
                        (Vector3){ix*1.18f,1.97f,iz*1.15f},0.042f,0.042f,kVkBamboo);
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){ix * 1.65f, 0.0f, iz * 1.15f},
                        (Vector3){ix * 1.65f, h, iz * 1.15f}, 0.068f, 0.056f, kVkBamboo);
        }
    }
    for (int side = -1; side <= 1; side += 2)
        VkBoxTex(origin,cosY,sinY,0,1.91f,side*1.15f,3.55f,0.12f,0.10f,VK_TEX_BAMBOO,kVkWoodLight);
    // Folded fabric and a hanging woven sun screen at the rear of each stall.
    const Color cloth = (variant & 1) ? (Color){178,66,44,255} : (Color){68,113,118,255};
    VkBoxTex(origin,cosY,sinY,0,0.66f,-1.14f,3.22f,1.26f,0.045f,VK_TEX_MAT,(Color){232,200,142,255});
    VkBoxColor(origin,cosY,sinY,1.28f,1.17f,1.17f,0.44f,0.74f,0.026f,cloth);
    for (int i = 0; i < 2; ++i)
        VkBoxColor(origin,cosY,sinY,1.28f,1.23f+i*0.065f,1.19f,0.44f,0.026f,0.012f,kVkLantern);
    VkRoof(origin, cosY, sinY, 0.0f, 2.02f, 0.0f, 3.85f, 2.85f, 0.56f, VK_ROOF_THATCH);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.62f, 0.35f, 3.10f, 0.10f, 0.95f, VK_TEX_PLANK, kVkWoodLight);
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.25f, 0.0f, 0.35f}, (Vector3){-1.25f, 0.62f, 0.35f}, 0.075f, 0.075f, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 1.25f, 0.0f, 0.35f}, (Vector3){ 1.25f, 0.62f, 0.35f}, 0.075f, 0.075f, kVkWood);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.72f, 0.35f, 2.75f, 0.03f, 0.80f, VK_TEX_MAT, (Color){228, 208, 160, 255});

    if ((variant & 1) == 0) {
        // Fruit piled in three shallow baskets.
        const Color fruit[] = {{186,69,34,255}, {135,155,57,255}, {227,146,38,255}};
        for (int basket = 0; basket < 3; ++basket) {
            for (int i = 0; i < 7; ++i) {
                const float a = i * PI / 3;
                Vector3 p = {(basket-1)*0.83f + (i<6 ? cosf(a)*0.13f : 0),
                             i<6 ? 0.94f : 1.025f, 0.35f + (i<6 ? sinf(a)*0.13f : 0)};
                VillageBake_EmitSphereEx(VkLocalToWorld(origin,cosY,sinY,p),0.079f,4,6,VkTint(fruit[basket]));
            }
        }
        VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.85f, 0.75f, 0.35f}), 0.25f, 0.19f, 0.18f, 10, VkTint(kVkThatch));
        VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){ 0.00f, 0.75f, 0.35f}), 0.22f, 0.17f, 0.16f, 10, VkTint((Color){145, 166, 78, 255}));
        VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){ 0.82f, 0.75f, 0.35f}), 0.24f, 0.18f, 0.17f, 10, VkTint((Color){194, 134, 72, 255}));
    } else {
        // Pottery & cloth goods
        VillageKit_DrawWaterJar(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.75f, 0.75f, 0.35f}), 0.55f);
        VillageKit_DrawWaterJar(VkLocalToWorld(origin, cosY, sinY, (Vector3){ 0.15f, 0.75f, 0.35f}), 0.62f);
        VkBoxColor(origin, cosY, sinY, 0.90f, 0.75f, 0.35f, 0.55f, 0.24f, 0.48f, (Color){168, 66, 54, 255});
    }
}

// Short timber boards follow the same eight spans as movement and water queries.
// A recessed dark substrate closes joints without a second coplanar surface.
void VillageKit_DrawTimberDeck(const MapBridge *bridge, bool rails, bool piles, float bedY)
{
    if (!bridge || bridge->width < 0.8f) return;
    const Vector3 origin = bridge->start;
    const Vector3 diff = Vector3Subtract(bridge->end, origin);
    const float length = hypotf(diff.x, diff.z);
    if (length < 0.8f) return;
    const float c = diff.z/length, s = diff.x/length;
    const float span = length/MAP_BRIDGE_SPANS;
    const int boards = (int)Clamp(ceilf(span/0.31f), 1, 32);
    const float step = span/boards;
    const float edge = bridge->width*0.5f - 0.11f;
    for (int i = 0; i < MAP_BRIDGE_SPANS; ++i) {
        const float y0 = MapBridge_Height(bridge,i) - origin.y;
        const float dy = MapBridge_Height(bridge,i+1) - origin.y - y0;
        float z = span*i;
        VkSlopedBoxTex(origin,c,s,0,y0-0.19f,z+span*0.5f,bridge->width-0.14f,
                        0.105f,span,VK_TEX_PLANK,kVkWoodDark,dy);
        for (int j = 0; j < boards; ++j) {
            float h = VkHash01(2387u + (unsigned)(i*boards+j)*71u);
            Color col = ColorLerp((Color){139,107,83,255},(Color){207,179,137,255},h);
            float width = bridge->width + (h-0.5f)*0.065f;
            float gap = fminf(0.012f,step*0.09f);
            float y = y0 + dy * (j*step + gap*0.5f)/span;
            VkSlopedBoxTex(origin,c,s,0,y-0.09f,z+(j+0.5f)*step,width,0.09f,
                           step-gap,VK_TEX_PLANK,col,dy*(step-gap)/span);
        }
        for (int side = -1; side <= 1; side += 2) {
            float x = side*edge;
            VkSlopedBoxTex(origin,c,s,x,y0-0.32f,z+0.5f*span,0.21f,0.23f,span,VK_TEX_PLANK,kVkWoodDark,dy);
            if (rails) {
                for (int r = 0; r < 2; ++r)
                    VkSlopedBoxTex(origin,c,s,x,y0+0.31f+0.53f*r,z+0.5f*span,0.12f,0.10f,span,
                                   VK_TEX_PLANK,r ? kVkWoodLight : kVkWoodDark,dy);
            }
            int splits = rails ? (int)ceilf(span/2.85f) : 1;
            for (int j = 0; j < splits + (i == MAP_BRIDGE_SPANS-1); ++j) {
                const float t = (float)j / splits;
                const bool pile = piles && j == 0 && i%2 == 0;
                if (!rails && !pile) continue;
                float ht = y0 + dy*t;
                float base = pile ? fminf(bedY-origin.y, ht-0.4f) : ht-0.3f;
                float post = rails ? 1.03f : 0.53f;
                VkBoxTex(origin,c,s,x,base,z+t*span,0.18f,ht+post-base,0.18f,VK_TEX_PLANK,kVkWoodDark);
                VkBoxTex(origin,c,s,x,ht+post-0.11f,z+t*span,0.21f,0.068f,0.21f,VK_TEX_MAT,kVkWoodLight);
                VkBoxTex(origin,c,s,x,ht+post,z+t*span,0.23f,0.05f,0.23f,VK_TEX_PLANK,kVkWoodLight);
            }
        }
    }
}

void VillageKit_DrawBridgeDeck(const MapBridge *bridge, Color tint)
{
    const Vector3 diff = Vector3Subtract(bridge->end, bridge->start);
    const float length = hypotf(diff.x, diff.z);
    if (length < 0.8f || bridge->width <= 0.0f) return;
    const float span = length / MAP_BRIDGE_SPANS;
    const float thickness = bridge->covered ? 0.22f : 0.12f;
    for (int i = 0; i < MAP_BRIDGE_SPANS; ++i) {
        const float y0 = MapBridge_Height(bridge, i);
        const float y1 = MapBridge_Height(bridge, i + 1);
        VkSlopedBoxTex(bridge->start, diff.z / length, diff.x / length,
                       0.0f, y0 - bridge->start.y - thickness, (i + 0.5f) * span,
                       bridge->width, thickness, span, VK_TEX_PLANK, tint, y1 - y0);
    }
}

void VillageKit_DrawFootbridge(Vector3 start, Vector3 end, float width, float archHeight)
{
    if (!s_ready) VillageKit_Init();
    Vector3 diff = Vector3Subtract(end, start);
    float len = hypotf(diff.x, diff.z);
    if (len < 0.8f) return;
    float yaw = atan2f(diff.x, diff.z);
    float cosY = cosf(yaw), sinY = sinf(yaw);
    Vector3 mid = Vector3Lerp(start, end, 0.5f);

    const MapBridge bridge = MapBridge_Foot(start, end, width, archHeight);
    VillageKit_DrawBridgeDeck(&bridge, kVkWoodLight);
    // Side handrails & posts
    for (int side = -1; side <= 1; side += 2) {
        float rx = side * (width * 0.5f - 0.08f);
        Vector3 prevTop = {0};
        for (int i = 0; i <= 4; ++i) {
            float t = (float)i / 4.0f;
            float arch = sinf(PI * t) * archHeight + (t - 0.5f) * diff.y;
            float lz = (t - 0.5f) * len;
            Vector3 pBot = VkLocalToWorld(mid, cosY, sinY, (Vector3){rx, arch - 0.45f, lz});
            Vector3 pTop = VkLocalToWorld(mid, cosY, sinY, (Vector3){rx, arch + 0.88f, lz});
            VkPost(pBot, pTop, 0.06f, 0.055f, kVkWoodDark);
            if (i > 0) VkPost(prevTop, pTop, 0.045f, 0.045f, kVkWood);
            prevTop = pTop;
        }
    }
}

void VillageKit_DrawRiverPierSkiff(Vector3 bankOrigin, float yawDeg, float length, float waterY)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    float bob = 0.035f * sinf(s_ctx.timeSec * 1.9f);
    Vector3 boatPos = VkLocalToWorld(bankOrigin, cosY, sinY,
                                     (Vector3){2.25f, waterY - bankOrigin.y + 0.06f + bob, length * 0.78f});
    VkBoxColor(boatPos, cosY, sinY, 0.0f, 0.0f, 0.0f, 1.14f, 0.28f, 3.65f, (Color){118, 86, 58, 255});
    VkBoxColor(boatPos, cosY, sinY, 0.0f, 0.24f, 0.0f, 0.84f, 0.10f, 3.05f, (Color){86, 62, 42, 255});
    VkPostLocal(boatPos, cosY, sinY,
                (Vector3){0.22f, 0.24f, -1.35f}, (Vector3){-0.16f, 0.44f, 1.55f},
                0.028f, 0.024f, kVkBamboo);
}

void VillageKit_DrawRiverPier(Vector3 bankOrigin, float yawDeg, float length, float waterY, bool drawMooredSkiff)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float deckY = waterY + 0.54f - bankOrigin.y;
    const int pilings = 4;

    for (int i = 0; i < pilings; ++i) {
        float lz = length * ((float)i / (float)(pilings - 1));
        for (int side = -1; side <= 1; side += 2) {
            VkPostLocal(bankOrigin, cosY, sinY,
                        (Vector3){side * 1.05f, deckY - 1.65f, lz},
                        (Vector3){side * 1.05f, deckY + 0.58f, lz}, 0.10f, 0.088f, kVkWoodDark);
        }
    }
    VkBoxTex(bankOrigin, cosY, sinY, 0.0f, deckY - 0.10f, length * 0.5f,
             2.35f, 0.12f, length + 0.4f, VK_TEX_PLANK, (Color){162, 134, 104, 255});

    if (drawMooredSkiff && !s_bake.active) {
        VillageKit_DrawRiverPierSkiff(bankOrigin, yawDeg, length, waterY);
    }
}

// -----------------------------------------------------------------------------
// Code-Generated Props & Items
// -----------------------------------------------------------------------------

// Vertical bamboo culm with node rings (đốt tre) bulging from a lathed
// profile in VK_TEX_BAMBOO. Nodes every ~0.45 m, capped flat at the top.
static void VkBambooCulm(Vector3 base, float height, float radius, Color tint, float phase)
{
    if (!(height > 0.05f) || !(radius > 0.005f)) return;
    Vector2 pts[44];
    int n = 0;
    pts[n++] = (Vector2){radius * 0.96f, 0.0f};
    const float node = 0.45f;
    for (float y = node; y < height - 0.06f && n < 42; y += node) {
        pts[n++] = (Vector2){radius * 0.95f, y - 0.035f};
        pts[n++] = (Vector2){radius * 1.08f, y};
        pts[n++] = (Vector2){radius * 0.95f, y + 0.035f};
    }
    pts[n++] = (Vector2){radius * 0.93f, height};
    pts[n++] = (Vector2){0.0f, height};
    VkLathe(base, pts, n, 8, VK_TEX_BAMBOO, tint, phase);
}

// Short darker band of a horizontal culm at a node position (shared by rails
// and gate beams so the node rhythm reads along every horizontal member).
static void VkBambooNodeBand(Vector3 centre, Vector3 axis, float radius, Color tint)
{
    const Vector3 half = Vector3Scale(axis, 0.016f);
    VillageBake_EmitCylinderEx(Vector3Subtract(centre, half), Vector3Add(centre, half),
                               radius, radius, 6, VkTint(tint));
}

void VillageKit_DrawBambooFenceEx(Vector3 a, Vector3 b, const VillageBambooFenceSpec *spec)
{
    if (!s_ready) VillageKit_Init();
    const float height = (spec && spec->height > 0.2f) ? spec->height : 1.1f;
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.35f) return;
    unsigned int seed = (spec && spec->seed) ? spec->seed
        : (unsigned int)(int)(a.x * 131.0f + a.z * 17.0f) ^ ((unsigned int)(int)(b.x * 7.0f + b.z * 3.0f) << 8);
    if (!seed) seed = 1u;
    const float gapStart = (spec && spec->gapLength > 0.05f) ? Clamp(spec->gapStart, 0.0f, len) : -1.0f;
    const float gapEnd = (gapStart >= 0.0f) ? fminf(gapStart + spec->gapLength, len) : -1.0f;
    const bool inGap = gapStart >= 0.0f;
    const float yaw = atan2f(dx, dz);
    const float cosY = cosf(yaw), sinY = sinf(yaw);
    const Vector3 perp = {dz / len, 0.0f, -dx / len}; // local +X side of the run

    // Structural culm posts: ends, every ~1.9 m, and flanking any gap.
    const int spans = (int)Clamp(ceilf(len / 1.9f), 1.0f, 64.0f);
    for (int i = 0; i <= spans; ++i) {
        const float dist = len * (float)i / (float)spans;
        if (inGap && dist > gapStart + 0.05f && dist < gapEnd - 0.05f) continue;
        Vector3 p = Vector3Lerp(a, b, (float)i / (float)spans);
        const float ph = VkHash01(seed + (unsigned int)i * 41u);
        VkBambooCulm(p, height * (1.01f + 0.05f * ph), 0.046f,
                     ColorLerp(kVkBambooFresh, kVkBambooWeathered, ph * 0.45f),
                     p.x * 1.7f + p.z * 0.3f);
    }
    if (inGap) {
        const Vector3 g0 = Vector3Lerp(a, b, gapStart / len);
        const Vector3 g1 = Vector3Lerp(a, b, gapEnd / len);
        VkBambooCulm(g0, height * 1.06f, 0.05f, kVkBambooFresh, g0.x + g0.z);
        VkBambooCulm(g1, height * 1.06f, 0.05f, kVkBambooFresh, g1.x + g1.z);
    }

    // Rear rails with node bands, lashed to the posts (skipped across a gap).
    const float railHeights[2] = {height * 0.36f, height * 0.78f};
    for (int r = 0; r < 2; ++r) {
        const Vector3 off = Vector3Scale(perp, -0.055f);
        const int segs = inGap ? 2 : 1;
        for (int sgi = 0; sgi < segs; ++sgi) {
            const float d0 = (sgi == 0) ? 0.0f : gapEnd;
            const float d1 = (sgi == 0) ? (inGap ? gapStart : len) : len;
            if (d1 - d0 < 0.05f) continue;
            Vector3 p0 = Vector3Add(Vector3Lerp(a, b, d0 / len), off);
            Vector3 p1 = Vector3Add(Vector3Lerp(a, b, d1 / len), off);
            p0.y += railHeights[r];
            p1.y += railHeights[r];
            VkPost(p0, p1, 0.030f, 0.030f, kVkBambooFresh);
            const Vector3 axis = Vector3Normalize(Vector3Subtract(p1, p0));
            for (float d = d0 + 0.42f; d < d1 - 0.08f; d += 0.85f) {
                const Vector3 c = Vector3Add(Vector3Lerp(a, b, d / len), off);
                VkBambooNodeBand((Vector3){c.x, c.y + railHeights[r], c.z}, axis, 0.035f, kVkBambooWeathered);
            }
        }
    }

    // Dense split-bamboo pickets: rustic height/depth/color variation & embedded foot, capped count.
    const float pitch = fmaxf(0.13f, len / 420.0f);
    const int pickets = (int)floorf(len / pitch);
    for (int i = 0; i <= pickets; ++i) {
        const float dist = (float)i * pitch;
        if (inGap && dist > gapStart && dist < gapEnd) continue;
        const float h1 = VkHash01(seed + (unsigned int)i * 37u + 11u);
        const float h2 = VkHash01(seed + (unsigned int)i * 91u + 53u);
        const float h3 = VkHash01(seed + (unsigned int)i * 157u + 29u);
        Vector3 p = Vector3Lerp(a, b, dist / len);
        p.x += perp.x * ((h2 - 0.5f) * 0.028f);
        p.z += perp.z * ((h2 - 0.5f) * 0.028f);
        const float ph = height * (0.89f + 0.19f * h1);
        const float pw = 0.072f + 0.024f * h3;
        const float leanDeg = (h3 - 0.5f) * 6.5f;
        const float radP = yaw + leanDeg * DEG2RAD;
        const float cP = cosf(radP), sP = sinf(radP);
        Color agedDark = (Color){102, 92, 68, 255};
        Color tint = (h2 < 0.28f) ? ColorLerp(kVkBambooWeathered, agedDark, h1 * 0.65f)
                   : (h2 < 0.72f) ? ColorLerp(kVkBambooFresh, kVkBambooWeathered, 0.35f + 0.55f * h1)
                                  : ColorLerp(kVkBambooFresh, agedDark, h3 * 0.45f);
        if (i == 0) {
            VkBoxTex(p, cosY, sinY, 0.0f, -0.05f, 0.0f, 0.026f, ph + 0.05f, pw, VK_TEX_BAMBOO, tint);
        } else {
            VkSlopedBoxTex(p, cP, sP, 0.0f, -0.05f, 0.0f, 0.024f + 0.008f * h2, ph + 0.05f, pw,
                           VK_TEX_BAMBOO, tint, (h2 - 0.5f) * 0.032f);
        }
    }

    // Rope lashings where each rail crosses a post.
    for (int i = 0; i <= spans; ++i) {
        const float dist = len * (float)i / (float)spans;
        if (inGap && dist > gapStart + 0.05f && dist < gapEnd - 0.05f) continue;
        Vector3 p = Vector3Lerp(a, b, (float)i / (float)spans);
        for (int r = 0; r < 2; ++r) {
            VillageBake_EmitCylinder((Vector3){p.x, p.y + railHeights[r] - 0.05f, p.z},
                                     0.060f, 0.060f, 0.10f, 8, VkTint(kVkRopeDark));
        }
    }
}

void VillageKit_DrawBambooFence(Vector3 a, Vector3 b, float height)
{
    const VillageBambooFenceSpec spec = {.height = height, .seed = 0, .gapStart = 0.0f, .gapLength = 0.0f};
    VillageKit_DrawBambooFenceEx(a, b, &spec);
}

void VillageKit_DrawGourdTrellis(Vector3 center, float yawDeg, float width, float depth, float height, unsigned int seed)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float hx = width * 0.5f, hz = depth * 0.5f;

    // Bamboo uprights & lattice beams
    const int cols = (int)Clamp(roundf(width / 2.2f), 2.0f, 6.0f);
    for (int side = -1; side <= 1; side += 2) {
        VkPostLocal(center, cosY, sinY, (Vector3){-hx, height - 0.05f, side * hz},
                    (Vector3){hx, height - 0.05f, side * hz}, 0.052f, 0.048f, kVkBamboo);
        for (int i = 0; i <= cols; ++i) {
            float lx = -hx + width * ((float)i / (float)cols);
            VkPostLocal(center, cosY, sinY, (Vector3){lx, 0.0f, side * hz},
                        (Vector3){lx, height + 0.08f, side * hz}, 0.068f, 0.052f, kVkBamboo);
        }
    }
    const int ribs = (int)Clamp(roundf(width / 0.85f), 4.0f, 12.0f);
    for (int i = 0; i <= ribs; ++i) {
        float lx = -hx + width * ((float)i / (float)ribs);
        VkPostLocal(center, cosY, sinY, (Vector3){lx, height, -hz - 0.15f},
                    (Vector3){lx, height, hz + 0.15f}, 0.032f, 0.030f, kVkBamboo);
    }
    for (int j = 1; j <= 4; ++j) {
        float lz = -hz + depth * ((float)j / 5.0f);
        VkPostLocal(center, cosY, sinY, (Vector3){-hx - 0.12f, height + 0.04f, lz},
                    (Vector3){hx + 0.12f, height + 0.04f, lz}, 0.026f, 0.024f, kVkBamboo);
    }

    // Climbing vine stems wrapping up two trellis corner posts
    for (int p = 0; p < 2; ++p) {
        const float px = (p == 0 ? -hx : hx);
        const float pz = (p == 0 ? -hz : hz);
        Vector3 prev = VkLocalToWorld(center, cosY, sinY, (Vector3){px + 0.07f, 0.0f, pz});
        for (int s = 1; s <= 7; ++s) {
            const float f = (float)s / 7.0f;
            const float ang = f * 4.2f * PI + (float)p * 1.5f;
            Vector3 next = VkLocalToWorld(center, cosY, sinY, (Vector3){
                px + cosf(ang) * 0.085f, height * f, pz + sinf(ang) * 0.085f
            });
            VkPost(prev, next, 0.018f, 0.016f, kVkLeaf);
            prev = next;
        }
    }

    // Delicate thin vine leaf clusters + creeping vine tendrils + pear-shaped bottle gourds
    for (int r = 0; r < 5; ++r) {
        float lz = -hz * 0.85f + depth * 0.85f * ((float)r / 4.0f);
        float zShift = 0.25f * sinf((float)(r + seed));
        VkPostLocal(center, cosY, sinY,
                    (Vector3){-hx * 0.9f, height + 0.05f, lz},
                    (Vector3){ hx * 0.9f, height + 0.05f, lz + zShift}, 0.011f, 0.009f, (Color){62, 102, 46, 255});
    }
    const int vineClusters = 26;
    for (int k = 0; k < vineClusters; ++k) {
        float u = VkHash01(seed + (unsigned int)k * 31u + 7u);
        float v = VkHash01(seed + (unsigned int)k * 59u + 13u);
        float lx = -hx * 0.90f + width * 0.90f * u;
        float lz = -hz * 0.90f + depth * 0.90f * v;
        float rPad = 0.16f + 0.13f * VkHash01(seed + (unsigned int)k * 97u);
        float yOff = 0.055f + 0.045f * VkHash01(seed + (unsigned int)k * 131u);
        Color leafCol = (k % 3 == 0) ? (Color){88, 134, 58, 255}
                      : (k % 3 == 1) ? kVkLeaf
                                     : (Color){52, 92, 42, 255};
        // Thin overlapping leaf cluster (3 small delicate leaves per node)
        for (int sub = 0; sub < 3; ++sub) {
            float ang = VkHash01(seed + (unsigned int)(k * 23 + sub * 53)) * 2.0f * PI;
            float dist = (sub == 0) ? 0.0f : rPad * (0.68f + 0.35f * (float)sub);
            float lr = (sub == 0) ? rPad : rPad * (0.68f - 0.10f * (float)sub);
            Vector3 sp = VkLocalToWorld(center, cosY, sinY, (Vector3){
                lx + cosf(ang) * dist, height + yOff + 0.014f * (float)sub, lz + sinf(ang) * dist
            });
            // Folded leaf blade, two-sided; 8 triangles vs 32 for a cylinder.
            Vector3 f = {cosf(ang),0,sinf(ang)}, right = {-f.z,0,f.x};
            Vector3 a=Vector3Add(sp,Vector3Scale(f,-lr));
            Vector3 b=Vector3Add(sp,Vector3Scale(right,-lr*0.70f));
            Vector3 c=Vector3Add(sp,Vector3Scale(f,lr));
            Vector3 d=Vector3Add(sp,Vector3Scale(right,lr*0.70f));
            Vector3 m={sp.x,sp.y+lr*0.22f,sp.z};
            Vector3 points[4]={a,b,c,d};
            Color leaf=VkTint(leafCol), mid=ColorBrightness(leaf,0.12f);
            const Vector2 zero={0,0};
            for(int j=0;j<4;++j){
                Vector3 x=points[j],y=points[(j+1)%4];
                VillageBake_EmitTri((Texture2D){0},false,x,zero,leaf,y,zero,leaf,m,zero,mid);
                VillageBake_EmitTri((Texture2D){0},false,y,zero,leaf,x,zero,leaf,m,zero,mid);
            }
        }
        if (k < 6 && !s_bake.active) {
            // Hanging bottle gourd (quả bầu) with slender neck and plump lower belly
            float sway = 0.016f * sinf(s_ctx.timeSec * 1.7f + (float)k);
            Vector3 gTop = VkLocalToWorld(center, cosY, sinY, (Vector3){lx, height - 0.01f, lz});
            Vector3 gNeck = VkLocalToWorld(center, cosY, sinY, (Vector3){lx + sway * 0.7f, height - 0.16f, lz});
            Vector3 gMid = VkLocalToWorld(center, cosY, sinY, (Vector3){lx + sway, height - 0.24f, lz});
            Vector3 gBot = VkLocalToWorld(center, cosY, sinY, (Vector3){lx + sway * 1.35f, height - 0.37f, lz});
            VkPost(gTop, gNeck, 0.008f, 0.016f, kVkLeaf);
            VillageBake_EmitSphereEx(gMid, 0.052f, 8, 10, VkTint(kVkGourd));
            VillageBake_EmitSphereEx(gBot, 0.088f, 8, 10, VkTint(kVkGourd));
        }
    }
}

void VillageKit_DrawGourdTrellisDynamic(Vector3 center, float yawDeg, float width, float depth, float height, unsigned int seed)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float hx = width * 0.5f, hz = depth * 0.5f;
    for (int k = 0; k < 6; ++k) {
        float u = VkHash01(seed + (unsigned int)k * 31u + 7u);
        float v = VkHash01(seed + (unsigned int)k * 59u + 13u);
        float lx = -hx * 0.90f + width * 0.90f * u;
        float lz = -hz * 0.90f + depth * 0.90f * v;
        float sway = 0.016f * sinf(s_ctx.timeSec * 1.7f + (float)k);
        Vector3 gTop = VkLocalToWorld(center, cosY, sinY, (Vector3){lx, height - 0.01f, lz});
        Vector3 gNeck = VkLocalToWorld(center, cosY, sinY, (Vector3){lx + sway * 0.7f, height - 0.16f, lz});
        Vector3 gMid = VkLocalToWorld(center, cosY, sinY, (Vector3){lx + sway, height - 0.24f, lz});
        Vector3 gBot = VkLocalToWorld(center, cosY, sinY, (Vector3){lx + sway * 1.35f, height - 0.37f, lz});
        VkPost(gTop, gNeck, 0.008f, 0.016f, kVkLeaf);
        DrawSphereEx(gMid, 0.052f, 8, 10, VkTint(kVkGourd));
        DrawSphereEx(gBot, 0.088f, 8, 10, VkTint(kVkGourd));
    }
}

void VillageKit_DrawHaystackEx(Vector3 origin, float yawDeg, float radius, float height, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float r = radius > 0.6f ? radius : 1.52f;
    const float h = height > 1.2f ? height : 3.15f;
    const unsigned int sd = seed ? seed
        : (unsigned int)(int)(origin.x * 131.0f + origin.z * 17.0f) ^ 0x9e3779b9u;
    const float phase = yawDeg * DEG2RAD;

    // Bulged lathed stack in the shared roof-thatch material, ring radii
    // jittered per seed so no two stacks share the perfect cone silhouette.
    // Profile rows: (radius fraction, height fraction), bottom to top.
    static const float prof[10][2] = {
        {0.98f, 0.00f}, {1.03f, 0.07f}, {1.00f, 0.20f}, {0.94f, 0.40f}, {0.84f, 0.57f},
        {0.70f, 0.71f}, {0.52f, 0.83f}, {0.32f, 0.93f}, {0.12f, 0.99f}, {0.0f, 1.04f},
    };
    Vector2 pts[10];
    for (int i = 0; i < 10; ++i) {
        const float jit = (i > 0 && i < 9) ? 0.97f + 0.06f * VkHash01(sd + (unsigned int)i * 77u) : 1.0f;
        pts[i] = (Vector2){r * prof[i][0] * jit, h * prof[i][1]};
    }
    const Color stackTint = s_tex[VK_TEX_THATCH].id ? (Color){228, 220, 196, 255} : kVkThatch;
    VkLathe(origin, pts, 10, 20, VK_TEX_THATCH, stackTint, phase);

    // Centre pole standing proud of the top, with a messy tuft of straw.
    VkPost(origin, (Vector3){origin.x, origin.y + h * 1.10f, origin.z}, 0.055f, 0.038f, kVkWood);
    for (int i = 0; i < 7; ++i) {
        const float ang = phase + VkHash01(sd + (unsigned int)i * 31u) * 2.0f * PI;
        const float tilt = 0.22f + 0.25f * VkHash01(sd + (unsigned int)i * 57u);
        const Vector3 top = {origin.x + cosf(ang) * tilt * r * 0.4f,
                             origin.y + h * (0.99f - tilt * 0.25f),
                             origin.z + sinf(ang) * tilt * r * 0.4f};
        VkPost((Vector3){origin.x, origin.y + h * 0.96f, origin.z}, top, 0.016f, 0.008f, stackTint);
    }

    // Two rope bands proud of the stack surface (profile radius at band height).
    static const float bandY[2] = {0.34f, 0.63f};
    static const float bandR[2] = {0.99f, 0.78f};
    for (int i = 0; i < 2; ++i) {
        VillageBake_EmitCylinder((Vector3){origin.x, origin.y + h * bandY[i] - 0.035f, origin.z},
                                 r * bandR[i] + 0.018f, r * bandR[i] + 0.018f, 0.07f, 20,
                                 VkTint(kVkRopeDark));
    }

    // Straw fringe skirt leaning off the lower stack, plus loose straw
    // scattered radially at the foot — the parts that sell hand-stacked hay.
    const int fringe = 26;
    for (int i = 0; i < fringe; ++i) {
        const float ang = phase + (float)i / (float)fringe * 2.0f * PI
                        + (VkHash01(sd + (unsigned int)i * 13u) - 0.5f) * 0.16f;
        const float ca = cosf(ang), sa = sinf(ang);
        const Vector3 top = {origin.x + ca * r * 1.00f, origin.y + h * 0.20f, origin.z + sa * r * 1.00f};
        const Vector3 foot = {origin.x + ca * r * (1.18f + 0.12f * VkHash01(sd + (unsigned int)i * 29u)),
                              origin.y + 0.01f,
                              origin.z + sa * r * (1.18f + 0.12f * VkHash01(sd + (unsigned int)i * 29u))};
        VkPost(top, foot, 0.015f, 0.007f, i & 1 ? stackTint : kVkThatch);
    }
    for (int i = 0; i < 14; ++i) {
        const float ang = phase + VkHash01(sd + 500u + (unsigned int)i * 43u) * 2.0f * PI;
        const float dist = r * (1.15f + 0.85f * VkHash01(sd + 700u + (unsigned int)i * 61u));
        const float lenS = 0.35f + 0.55f * VkHash01(sd + 900u + (unsigned int)i * 71u);
        const Vector3 c = {origin.x + cosf(ang) * dist, origin.y + 0.02f, origin.z + sinf(ang) * dist};
        const Vector3 a2 = {c.x - cosf(ang + 1.35f) * lenS * 0.5f, c.y, c.z - sinf(ang + 1.35f) * lenS * 0.5f};
        const Vector3 b2 = {c.x + cosf(ang + 1.35f) * lenS * 0.5f, c.y, c.z + sinf(ang + 1.35f) * lenS * 0.5f};
        VkPost(a2, b2, 0.011f, 0.011f, i & 1 ? stackTint : kVkThatch);
    }
}

void VillageKit_DrawHaystack(Vector3 origin, float radius, float height)
{
    VillageKit_DrawHaystackEx(origin, 0.0f, radius, height, 0);
}

void VillageKit_DrawOxCart(Vector3 origin, float yawDeg, bool loadedSacks)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Two 12-spoke wooden wheels with dark rim bands
    for (int side = -1; side <= 1; side += 2) {
        Vector3 hub = VkLocalToWorld(origin, cosY, sinY, (Vector3){side * 0.88f, 0.56f, 0.0f});
        VillageBake_EmitSphereEx(hub, 0.11f, 7, 10, VkTint(kVkWoodDark));
        for (int sp = 0; sp < 12; ++sp) {
            float a = (float)sp * (2.0f * PI / 12.0f);
            float aNext = (float)(sp + 1) * (2.0f * PI / 12.0f);
            Vector3 rimA = VkLocalToWorld(origin, cosY, sinY, (Vector3){side * 0.88f, 0.56f + sinf(a) * 0.54f, cosf(a) * 0.54f});
            Vector3 rimB = VkLocalToWorld(origin, cosY, sinY, (Vector3){side * 0.88f, 0.56f + sinf(aNext) * 0.54f, cosf(aNext) * 0.54f});
            VkPost(hub, rimA, 0.022f, 0.020f, kVkWood);
            VkPost(rimA, rimB, 0.044f, 0.044f, kVkWoodDark);
        }
    }
    // Axle + plank bed + slatted side rails + forward draft shafts + prop stick
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.98f, 0.56f, 0.0f}, (Vector3){0.98f, 0.56f, 0.0f}, 0.062f, 0.062f, kVkWoodDark);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.62f, 0.0f, 1.52f, 0.10f, 2.38f, VK_TEX_PLANK, kVkWoodLight);
    for (int side = -1; side <= 1; side += 2) {
        for (int p = -1; p <= 1; ++p) {
            VkPostLocal(origin, cosY, sinY, (Vector3){side * 0.73f, 0.66f, (float)p * 0.96f},
                        (Vector3){side * 0.73f, 1.18f, (float)p * 0.96f}, 0.036f, 0.034f, kVkWoodDark);
        }
        VkBoxTex(origin, cosY, sinY, side * 0.73f, 0.82f, 0.0f, 0.055f, 0.12f, 2.30f, VK_TEX_PLANK, kVkWood);
        VkBoxTex(origin, cosY, sinY, side * 0.73f, 1.04f, 0.0f, 0.055f, 0.12f, 2.30f, VK_TEX_PLANK, kVkWood);
        VkPostLocal(origin, cosY, sinY, (Vector3){side * 0.48f, 0.64f, 1.15f},
                    (Vector3){side * 0.42f, 0.36f, 2.85f}, 0.052f, 0.042f, kVkWood);
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){0.0f, 0.0f, 2.25f}, (Vector3){0.0f, 0.46f, 2.15f}, 0.032f, 0.028f, kVkWoodDark);
    if (loadedSacks) {
        // Textured burlap grain sacks stacked inside the slatted bed
        VkBoxTex(origin, cosY, sinY, -0.32f, 0.72f, -0.35f, 0.62f, 0.34f, 0.88f, VK_TEX_MAT, (Color){196, 174, 130, 255});
        VkBoxTex(origin, cosY, sinY,  0.32f, 0.72f, -0.25f, 0.60f, 0.32f, 0.84f, VK_TEX_MAT, (Color){184, 162, 120, 255});
        VkBoxTex(origin, cosY, sinY,  0.00f, 0.72f,  0.52f, 0.86f, 0.32f, 0.62f, VK_TEX_MAT, (Color){202, 180, 138, 255});
        VkBoxTex(origin, cosY, sinY, -0.02f, 1.04f, -0.10f, 0.72f, 0.28f, 0.82f, VK_TEX_MAT, (Color){192, 170, 128, 255});
    }
}

// Lathed vessel/well profile. A continuous strip avoids hidden internal caps,
// supports a real recessed mouth and reuses the kit's existing material buckets.
static void VkLathe(Vector3 origin, const Vector2 *profile, int count, int sides,
                    VillageKitTexId texId, Color tint, float rotation)
{
    if (count<2 || sides<3 || sides>32) return;
    const bool shadow=s_ctx.shadowPass;
    const Texture2D tex=(!shadow && (unsigned)texId<VK_TEX_COUNT)?s_tex[texId]:(Texture2D){0};
    const float inv=(unsigned)texId<VK_TEX_COUNT?1.0f/kVkArchTexMeters[texId]:1.0f;
    Vector2 circle[33];
    for(int j=0;j<=sides;++j){float ang=rotation+2.0f*PI*j/sides;circle[j]=(Vector2){cosf(ang),sinf(ang)};}
    float v=0;
    for(int i=0;i<count-1;++i){
        const Vector2 a=profile[i], b=profile[i+1];
        const float dr=b.x-a.x, dy=b.y-a.y, length=hypotf(dr,dy);
        if(length<1e-5f) continue;
        const float uScale=2.0f*PI*fmaxf(a.x,b.x)*inv/sides, vNext=v+length*inv;
        if(!s_bake.active){rlCheckRenderBatchLimit(sides*6);VkApplyStoneWeatherTex(tex);rlSetTexture(tex.id);rlBegin(RL_TRIANGLES);}
        for(int j=0;j<sides;++j){
            Vector2 c0=circle[j],c1=circle[j+1];
            Vector3 p0={origin.x+a.x*c0.x,origin.y+a.y,origin.z+a.x*c0.y};
            Vector3 p1={origin.x+b.x*c0.x,origin.y+b.y,origin.z+b.x*c0.y};
            Vector3 p2={origin.x+b.x*c1.x,origin.y+b.y,origin.z+b.x*c1.y};
            Vector3 p3={origin.x+a.x*c1.x,origin.y+a.y,origin.z+a.x*c1.y};
            Vector3 n=Vector3Normalize((Vector3){dy*(c0.x+c1.x)*0.5f,-dr,dy*(c0.y+c1.y)*0.5f});
            Color col=shadow?WHITE:VkShadeFace(VkTint(tint),n);
            if(!shadow && dy<0) col=ColorBrightness(col,-0.23f);
            const Vector2 t0={j*uScale,v},t1={j*uScale,vNext},t2={(j+1)*uScale,vNext},t3={(j+1)*uScale,v};
            const bool hasA=a.x>1e-5f, hasB=b.x>1e-5f;
            if(s_bake.active){
                if(hasA&&hasB) VillageBake_EmitQuad(tex,false,p0,t0,col,p1,t1,col,p2,t2,col,p3,t3,col);
                else if(hasB) VillageBake_EmitTri(tex,false,p0,t0,col,p1,t1,col,p2,t2,col);
                else if(hasA) VillageBake_EmitTri(tex,false,p0,t0,col,p2,t2,col,p3,t3,col);
            } else {
                const Vector3 pp[6]={p0,p1,p2,p0,p2,p3};const Vector2 tt[6]={t0,t1,t2,t0,t2,t3};
                rlColor4ub(col.r,col.g,col.b,col.a);rlNormal3f(n.x,n.y,n.z);
                for(int k=0;k<6;++k){if((k<3&&!hasB)||(k>=3&&!hasA))continue;rlTexCoord2f(tt[k].x,tt[k].y);rlVertex3f(pp[k].x,pp[k].y,pp[k].z);}
            }
        }
        if(!s_bake.active){rlEnd();rlSetTexture(0);}
        v=vNext;
    }
}

void VillageKit_DrawLacquerPost(Vector3 base, float height, float radius, Color finish)
{
    if (!(height > 0 && radius > 0)) return;
    if (!s_ready) VillageKit_Init();
    const Vector2 profile[] = {{radius,0},{radius*0.88f,height}};
    VkLathe(base,profile,2,16,VK_TEX_LACQUER,finish,base.x+base.z);
}

void VillageKit_DrawStoneWell(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Stepped ancient mossy stone well coping + dressed-stone apron, both in
    // the shared profile material (same bucket/weathering as paving & rocks).
    if (!s_ctx.shadowPass) {
        const Vector2 apron[]={{0.0f,0.02f},{1.40f,0.02f},{1.44f,0.07f},{0.0f,0.07f}};
        VkLathe(origin,apron,4,16,VK_TEX_STONE,VkStoneTint(VK_TINT_DARK),rad);
    }
    const Vector2 well[]={{1.04f,0.05f},{0.94f,0.70f},{1.02f,0.70f},{1.02f,0.82f},{0.73f,0.82f},{0.73f,0.35f}};
    VkLathe(origin,well,6,16,VK_TEX_STONE,VkStoneTint(VK_TINT_BASE),rad);
    if(!s_ctx.shadowPass) VillageBake_EmitCylinder((Vector3){origin.x,origin.y+0.34f,origin.z},0.735f,0.735f,0.015f,16,VkTint((Color){38,52,48,255}));
    // Timber posts + small clay-tiled shelter roof + wooden windlass roller & bucket
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.96f, 0.06f, 0.0f}, (Vector3){-0.92f, 2.30f, 0.0f}, 0.072f, 0.062f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 0.96f, 0.06f, 0.0f}, (Vector3){ 0.92f, 2.30f, 0.0f}, 0.072f, 0.062f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.96f, 1.72f, 0.0f}, (Vector3){ 0.96f, 1.72f, 0.0f}, 0.058f, 0.058f, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 0.96f, 1.72f, 0.0f}, (Vector3){ 1.18f, 1.72f, 0.0f}, 0.028f, 0.028f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 1.18f, 1.72f, 0.0f}, (Vector3){ 1.18f, 1.50f, 0.0f}, 0.025f, 0.025f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){0.0f, 1.72f, 0.0f}, (Vector3){0.0f, 1.16f, 0.0f}, 0.015f, 0.015f, kVkThatch);
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.90f, 0.0f}), 0.16f, 0.13f, 0.26f, 12, VkTint(kVkWoodLight));
    VkRoof(origin, cosY, sinY, 0.0f, 2.26f, 0.0f, 2.65f, 1.85f, 0.62f, VK_ROOF_CLAY_TILE);
}

void VillageKit_DrawWaterJar(Vector3 origin, float scale)
{
    float size=scale>0.1f?scale:1.0f;
    Vector2 jar[]={{0.18f,0},{0.24f,0.09f},{0.29f,0.28f},{0.29f,0.42f},{0.21f,0.59f},{0.19f,0.64f},{0.22f,0.65f},{0.22f,0.70f},{0.165f,0.70f},{0.165f,0.57f}};
    for(int i=0;i<10;++i){jar[i].x*=size;jar[i].y*=size;}
    VkLathe(origin,jar,10,12,VK_TEX_COUNT,(Color){143,96,65,255},0);
    if(!s_ctx.shadowPass){ const Vector2 water[]={{0.168f*size,0.573f*size},{0,0.573f*size}}; VkLathe(origin,water,2,12,VK_TEX_COUNT,(Color){47,59,53,255},0); }
}

void VillageKit_DrawFestivalFlag(Vector3 origin, float height, Color bannerColor, float phase)
{
    if (s_bake.active) return;
    float h = height > 2.0f ? height : 5.2f;
    float sway = 0.14f * sinf(s_ctx.timeSec * 2.4f + phase);
    Vector3 top = {origin.x + sway * 0.45f, origin.y + h, origin.z + sway * 0.25f};
    VkPost(origin, top, 0.065f, 0.032f, kVkBamboo);
    // Horizontal cross-spar + fluttering triangular festival pennant
    Vector3 sparEnd = {top.x + 0.92f, top.y - 0.14f, top.z + sway * 0.5f};
    VkPost((Vector3){top.x, top.y - 0.12f, top.z}, sparEnd, 0.024f, 0.018f, kVkBamboo);
    Vector3 tail = {top.x + 0.48f + sway * 1.4f, top.y - 1.65f, top.z + sway * 0.9f};
    Color c = VkTint(bannerColor);
    DrawTriangle3D((Vector3){top.x, top.y - 0.16f, top.z}, sparEnd, tail, c);
    DrawTriangle3D(sparEnd, (Vector3){top.x, top.y - 0.16f, top.z}, tail, c);
}

void VillageKit_DrawFirewoodStack(Vector3 origin, float yawDeg)
{
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Wooden retaining stakes at both ends
    for (int end = -1; end <= 1; end += 2) {
        VkPostLocal(origin, cosY, sinY, (Vector3){-0.28f, 0.0f, end * 0.60f}, (Vector3){-0.28f, 0.68f, end * 0.60f}, 0.036f, 0.032f, kVkWoodDark);
        VkPostLocal(origin, cosY, sinY, (Vector3){ 0.28f, 0.0f, end * 0.60f}, (Vector3){ 0.28f, 0.68f, end * 0.60f}, 0.036f, 0.032f, kVkWoodDark);
    }
    for (int row = 0; row < 3; ++row) {
        int count = 5 - row;
        for (int i = 0; i < count; ++i) {
            float lz = ((float)i - (float)(count - 1) * 0.5f) * 0.21f;
            float ly = 0.085f + (float)row * 0.16f;
            float len = 0.52f + 0.06f * sinf((float)(i * 3 + row * 7));
            Color bark = ((i + row) % 2 == 0) ? kVkWoodDark : kVkWood;
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){-len, ly, lz}, (Vector3){len, ly, lz},
                        0.082f, 0.076f, bark);
            // Bright split-wood end caps
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){len, ly, lz}, (Vector3){len + 0.015f, ly, lz},
                        0.072f, 0.070f, kVkWoodLight);
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){-len - 0.015f, ly, lz}, (Vector3){-len, ly, lz},
                        0.074f, 0.072f, kVkWoodLight);
        }
    }
    // Weathered chopping stump with lighter cut-wood top face
    Vector3 stump = VkLocalToWorld(origin, cosY, sinY, (Vector3){0.92f, 0.0f, 0.14f});
    VillageBake_EmitCylinder(stump, 0.21f, 0.26f, 0.44f, 12, VkTint(kVkWoodDark));
    VillageBake_EmitCylinder((Vector3){stump.x, stump.y + 0.435f, stump.z}, 0.195f, 0.205f, 0.018f, 12, VkTint(kVkWoodLight));
}

void VillageKit_DrawDryingRack(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    for (int side = -1; side <= 1; side += 2) {
        VkPostLocal(origin, cosY, sinY, (Vector3){side * 1.25f, 0.0f, -0.46f}, (Vector3){side * 1.25f, 0.86f, -0.36f}, 0.042f, 0.036f, kVkBamboo);
        VkPostLocal(origin, cosY, sinY, (Vector3){side * 1.25f, 0.0f,  0.46f}, (Vector3){side * 1.25f, 0.86f,  0.36f}, 0.042f, 0.036f, kVkBamboo);
        VkPostLocal(origin, cosY, sinY, (Vector3){side * 1.25f, 0.42f, -0.41f}, (Vector3){side * 1.25f, 0.42f,  0.41f}, 0.028f, 0.028f, kVkBamboo);
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.36f, 0.84f, -0.36f}, (Vector3){1.36f, 0.84f, -0.36f}, 0.032f, 0.032f, kVkBamboo);
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.36f, 0.84f,  0.36f}, (Vector3){1.36f, 0.84f,  0.36f}, 0.032f, 0.032f, kVkBamboo);
    // Textured woven bamboo drying mats (mẹt phơi) with dark bamboo rims & mounded grain/herbs
    for (int m = 0; m < 2; ++m) {
        const float mx = (m == 0) ? -0.58f : 0.58f;
        VkBoxTex(origin, cosY, sinY, mx, 0.855f, 0.0f, 1.02f, 0.045f, 0.92f, VK_TEX_MAT,
                 (Color){216, 194, 146, 255});
        VkPostLocal(origin, cosY, sinY, (Vector3){mx - 0.51f, 0.90f, -0.46f}, (Vector3){mx + 0.51f, 0.90f, -0.46f}, 0.024f, 0.024f, kVkWood);
        VkPostLocal(origin, cosY, sinY, (Vector3){mx - 0.51f, 0.90f,  0.46f}, (Vector3){mx + 0.51f, 0.90f,  0.46f}, 0.024f, 0.024f, kVkWood);
        VkPostLocal(origin, cosY, sinY, (Vector3){mx - 0.51f, 0.90f, -0.46f}, (Vector3){mx - 0.51f, 0.90f,  0.46f}, 0.024f, 0.024f, kVkWood);
        VkPostLocal(origin, cosY, sinY, (Vector3){mx + 0.51f, 0.90f, -0.46f}, (Vector3){mx + 0.51f, 0.90f,  0.46f}, 0.024f, 0.024f, kVkWood);
        Color pileCol = (m == 0) ? (Color){206, 174, 92, 255} : (Color){78, 108, 54, 255};
        for (int p = 0; p < 5; ++p) {
            float px = mx + ((float)(p % 3) - 1.0f) * 0.22f;
            float pz = ((float)(p / 3) - 0.5f) * 0.24f;
            VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){px, 0.90f, pz}),
                                     0.09f, 0.17f, 0.045f, 8, VkTint(pileCol));
        }
    }
}

void VillageKit_DrawStoneLantern(Vector3 origin)
{
    if (!s_ready) VillageKit_Init();
    // Hexagonal lathed body (base, shaft, collar) and cap in the shared
    // dressed-stone material: previously flat vertex-colour cylinders, now the
    // same VK_TEX_STONE bucket (grain + world weathering) as wells and paving.
    const float phase = origin.x * 1.7f + origin.z * 0.3f;
    const Vector2 body[] = {{0.38f, 0.00f}, {0.30f, 0.16f}, {0.27f, 0.16f}, {0.20f, 0.26f},
                            {0.135f, 0.26f}, {0.105f, 1.18f}, {0.26f, 1.18f}, {0.14f, 1.30f}, {0.0f, 1.30f}};
    VkLathe(origin, body, 9, 6, VK_TEX_STONE, VkStoneTint(VK_TINT_BASE), phase);
    const Vector2 cap[] = {{0.0f, 1.60f}, {0.42f, 1.60f}, {0.16f, 1.74f}, {0.05f, 1.82f}, {0.0f, 1.90f}};
    VkLathe(origin, cap, 5, 6, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK), phase);
    Color glow = s_ctx.nightFactor > 0.35f ? kVkLantern : VkTint((Color){198, 148, 86, 255});
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 1.32f, origin.z}, 0.10f, 0.11f, 0.24f, 8, glow);
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            VkPost((Vector3){origin.x + ix * 0.15f, origin.y + 1.30f, origin.z + iz * 0.15f},
                   (Vector3){origin.x + ix * 0.15f, origin.y + 1.60f, origin.z + iz * 0.15f},
                   0.024f, 0.024f, VkStoneTint(VK_TINT_DARK));
        }
    }
}

void VillageKit_DrawOilLamp(Vector3 origin)
{
    VillageBake_EmitCylinder(origin, 0.11f, 0.14f, 0.06f, 8, VkTint(kVkWoodDark));
    Color glow = s_ctx.nightFactor > 0.35f ? kVkLantern : VkTint(kVkLantern);
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.06f, origin.z}, 0.075f, 0.085f, 0.22f, 8, glow);
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.28f, origin.z}, 0.03f, 0.14f, 0.07f, 8, VkTint(kVkWoodDark));
}

void VillageKit_DrawBasketsCluster(Vector3 origin, unsigned int seed)
{
    for (int i = 0; i < 3; ++i) {
        float ang = VkHash01(seed + (unsigned int)i * 41u) * 6.283f;
        float dist = (i == 0) ? 0.0f : (0.50f + 0.18f * (float)i);
        Vector3 p = {origin.x + cosf(ang) * dist, origin.y, origin.z + sinf(ang) * dist};
        float rTop = 0.24f + 0.05f * (float)(i % 2);
        float rBot = rTop * 0.68f;
        float h = 0.24f + 0.07f * (float)((i + 1) % 2);
        Color weave = (i == 0) ? (Color){166, 138, 86, 255}
                    : (i == 1) ? (Color){148, 124, 76, 255}
                               : (Color){174, 146, 94, 255};
        VillageBake_EmitCylinder(p, rTop, rBot, h, 14, VkTint(weave));
        VillageBake_EmitCylinder((Vector3){p.x, p.y + h - 0.025f, p.z}, rTop + 0.018f, rTop + 0.014f, 0.032f, 14, VkTint(kVkWood));
        VillageBake_EmitCylinder((Vector3){p.x, p.y + h - 0.01f, p.z}, rTop - 0.025f, rTop - 0.025f, 0.012f, 14, VkTint((Color){48, 42, 32, 255}));
        Color fill = (i == 0) ? (Color){74, 114, 52, 255}
                   : (i == 1) ? (Color){204, 174, 96, 255}
                              : (Color){142, 92, 54, 255};
        VillageBake_EmitCylinder((Vector3){p.x, p.y + h - 0.005f, p.z}, rTop * 0.45f, rTop * 0.84f, 0.075f, 12, VkTint(fill));
        if (i == 0) {
            Vector3 hL = {p.x - rTop * 0.92f, p.y + h, p.z};
            Vector3 hT = {p.x, p.y + h + 0.24f, p.z};
            Vector3 hR = {p.x + rTop * 0.92f, p.y + h, p.z};
            VkPost(hL, hT, 0.014f, 0.014f, kVkWood);
            VkPost(hT, hR, 0.014f, 0.014f, kVkWood);
        }
    }
}

void VillageKit_DrawLotusCluster(Vector3 waterCenter, float radius, int count, unsigned int seed)
{
    if (s_ctx.shadowPass || s_bake.active) return;
    int n = count > 0 ? count : 16;
    for (int i = 0; i < n; ++i) {
        float ang = VkHash01(seed + (unsigned int)i * 67u) * 6.283f;
        float dist = sqrtf(VkHash01(seed + (unsigned int)i * 113u)) * radius;
        float bob = 0.008f * sinf(s_ctx.timeSec * 1.6f + (float)i);
        Vector3 p = {
            waterCenter.x + cosf(ang) * dist,
            waterCenter.y + 0.015f + bob,
            waterCenter.z + sinf(ang) * dist
        };
        float padR = 0.22f + 0.16f * VkHash01(seed + (unsigned int)i * 29u);
        Color padCol = (i % 2 == 0) ? (Color){52, 108, 56, 255} : (Color){68, 124, 62, 255};
        DrawCylinder(p, padR, padR, 0.012f, 12, VkTint(padCol));
        if (i % 3 == 0) {
            Vector3 stemTop = {p.x + 0.04f, p.y + 0.24f + 0.08f * VkHash01(seed + (unsigned int)i * 19u), p.z};
            VkPost(p, stemTop, 0.010f, 0.008f, padCol);
            DrawCylinder(stemTop, 0.105f, 0.045f, 0.075f, 8, VkTint((Color){236, 148, 166, 255}));
            DrawCylinder((Vector3){stemTop.x, stemTop.y + 0.03f, stemTop.z}, 0.068f, 0.035f, 0.065f, 8, VkTint((Color){248, 186, 198, 255}));
            DrawSphereEx((Vector3){stemTop.x, stemTop.y + 0.08f, stemTop.z}, 0.035f, 5, 6, VkTint((Color){238, 198, 72, 255}));
        }
    }
}

// A continuous UV field keeps 40 cm fired squares at the same scale on a
// doorstep and a city square. The coarse mesh only carries dirt and wear.
static void VkFiredPaving(Vector3 center, float c, float sn, float w, float d,
                          VillagePavingStyle style, unsigned seed)
{
    const int nx = (int)Clamp(ceilf(w / 2.0f), 2, 64);
    const int nz = (int)Clamp(ceilf(d / 2.0f), 2, 64);
    const float inv = 1.0f / kVkArchTexMeters[VK_TEX_FIRED_SQUARE];
    const bool diagonal = style == VK_PAVING_FIRED_DIAGONAL;
    const float off = (seed % 8) * 0.125f;
    Vector3 p[2][65];
    Vector2 uv[2][65];
    Color tint[2][65];
    for (int j = 0; j <= nz; ++j) {
        const int row = j & 1, prev = row ^ 1;
        for (int i = 0; i <= nx; ++i) {
            const float x = w * ((float)i / nx - 0.5f);
            const float z = d * ((float)j / nz - 0.5f);
            p[row][i] = VkLocalToWorld(center,c,sn,(Vector3){x,0.052f,z});
            uv[row][i] = diagonal ? (Vector2){(x-z)*0.70710678f*inv+off,(x+z)*0.70710678f*inv}
                                  : (Vector2){x*inv+off,z*inv};
            const float age = VkHash01(seed + 71u*j + 193u*i);
            const bool edge = !j || j == nz || !i || i == nx;
            const Color base = style == VK_PAVING_COURTYARD_BRICK ? (Color){197,220,225,255} : WHITE;
            const float stains = 0.16f + 0.13f*sinf(x*0.72f + z*0.51f + sinf(z*0.91f));
            tint[row][i] = VkTint(ColorLerp(base,(Color){112,141,118,255},
                                           age*0.30f + stains + (edge ? 0.38f : 0)));
            if (i && j)
                VillageBake_EmitQuad(s_tex[VK_TEX_FIRED_SQUARE],false,
                    p[row][i-1],uv[row][i-1],tint[row][i-1],p[row][i],uv[row][i],tint[row][i],
                    p[prev][i],uv[prev][i],tint[prev][i],p[prev][i-1],uv[prev][i-1],tint[prev][i-1]);
        }
    }
}

void VillageKit_DrawAncientPaving(Vector3 center, float yawDeg, float width, float depth,
                                  VillagePavingStyle style, unsigned int seed)
{
    if (s_ctx.shadowPass) return;
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    if (!(width > 0 && depth > 0)) return;
    if (style != VK_PAVING_DINH_FLAGSTONE && s_tex[VK_TEX_FIRED_SQUARE].id) {
        VkFiredPaving(center,cosY,sinY,width,depth,style,seed);
        return;
    }

    const bool isDinh = (style == VK_PAVING_DINH_FLAGSTONE);
    const float slabW = isDinh ? 1.04f : 0.66f;
    const float slabD = isDinh ? 0.80f : 0.50f;
    const float gap = isDinh ? 0.019f : 0.016f;
    const int cols = (int)Clamp(floorf(width / (slabW + gap)), 2.0f, 22.0f);
    const int rows = (int)Clamp(floorf(depth / (slabD + gap)), 2.0f, 18.0f);
    const float stepX = width / (float)cols;
    const float stepZ = depth / (float)rows;

    for (int r = 0; r < rows; ++r) {
        const float stagger = ((r & 1) != 0) ? (stepX * 0.42f) : 0.0f;
        const float lz = -depth * 0.5f + ((float)r + 0.5f) * stepZ;
        const float edgeZ = fminf((float)r, (float)(rows - 1 - r));
        for (int c = 0; c < cols; ++c) {
            unsigned int h = seed ^ ((unsigned int)r * 73856093u) ^ ((unsigned int)c * 19349663u);
            float lx = -width * 0.5f + ((float)c + 0.5f) * stepX + stagger;
            if (lx > width * 0.5f - stepX * 0.25f) continue;

            // Organic perimeter erosion so paving blends into grass/earth naturally
            const float edgeX = fminf((float)c, (float)(cols - 1 - c));
            const float edgeMin = fminf(edgeX, edgeZ);
            const float h0 = VkHash01(h + 11u);
            if (edgeMin < 0.5f && h0 < 0.14f) continue;
            if (edgeX < 0.5f && edgeZ < 0.5f && h0 < 0.38f) continue;

            const float h1 = VkHash01(h + 29u);
            const float h2 = VkHash01(h + 53u);
            const float wVar = (stepX - gap) * (0.976f + 0.024f * h1);
            const float dVar = (stepZ - gap) * (0.976f + 0.024f * h2);
            const float yJitter = -0.008f + 0.018f * VkHash01(h + 71u);
            const float thick = 0.048f + 0.016f * h1;
            const float jx = (edgeMin < 0.5f) ? (VkHash01(h + 109u) - 0.5f) * 0.08f : 0.0f;
            const float jz = (edgeMin < 0.5f) ? (VkHash01(h + 131u) - 0.5f) * 0.08f : 0.0f;

            // Per-slab recessed mossy earth grout bed eliminates sharp protruding
            // rectangle corners where perimeter stones are eroded away.
            VkBoxTex(center, cosY, sinY, lx + jx, -0.024f, lz + jz,
                     wVar + gap * 1.4f, 0.032f, dVar + gap * 1.4f,
                     VK_TEX_EARTH, (Color){74, 82, 56, 255});

            // Per-slab tint from the shared stone profile; the shader adds the
            // continuous world-space weathering field on top of this variation.
            Color col;
            if (isDinh) {
                col = (h2 < 0.22f) ? VkStoneTint(VK_TINT_MOSS)
                    : (h2 < 0.62f) ? VkStoneTint(VK_TINT_BASE)
                                   : VkStoneTint(VK_TINT_BLEACHED);
            } else {
                col = (h2 < 0.24f) ? VkStoneTint(VK_TINT_MOSS)
                    : (h2 < 0.64f) ? VkStoneTint(VK_TINT_BLEACHED)
                                   : VkStoneTint(VK_TINT_BASE);
            }
            VkBoxTex(center, cosY, sinY, lx + jx, yJitter, lz + jz, wVar, thick, dVar, VK_TEX_STONE, col);

            if (edgeMin < 1.5f && VkHash01(h + 97u) < 0.26f) {
                Vector3 mp = VkLocalToWorld(center, cosY, sinY, (Vector3){
                    lx + jx + wVar * 0.48f, 0.015f, lz + jz + dVar * 0.44f
                });
                VillageBake_EmitCylinder(mp, 0.06f, 0.11f, 0.025f, 6, VkTint((Color){64, 96, 48, 255}));
            }
        }
    }
}

void VillageKit_DrawSteppingStones(Vector3 start, Vector3 end, int count, unsigned int seed)
{
    if (s_ctx.shadowPass || count <= 0) return;
    if (!s_ready) VillageKit_Init();
    Vector3 diff = Vector3Subtract(end, start);
    float len = hypotf(diff.x, diff.z);
    if (len < 0.4f) return;
    float yaw = atan2f(diff.x, diff.z);
    float cosY = cosf(yaw), sinY = sinf(yaw);
    for (int i = 0; i < count; ++i) {
        float t = ((float)i + 0.5f) / (float)count;
        float sway = (VkHash01(seed + (unsigned int)i * 37u) - 0.5f) * 0.28f;
        Vector3 p = Vector3Lerp(start, end, t);
        p.x += cosY * sway;
        p.z -= sinY * sway;
        float sw = 0.58f + 0.24f * VkHash01(seed + (unsigned int)i * 71u);
        float sd = 0.42f + 0.18f * VkHash01(seed + (unsigned int)i * 97u);
        Color col = (i % 3 == 0) ? VkStoneTint(VK_TINT_DARK) : VkStoneTint(VK_TINT_BASE);
        VkBoxTex(p, cosY, sinY, 0.0f, -0.005f, 0.0f, sw, 0.048f, sd, VK_TEX_STONE, col);
    }
}

void VillageKit_DrawStoneLanternRow(Vector3 a, Vector3 b, int count, float sideOffset, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    if (count < 1) count = 1;
    Vector3 dir = Vector3Subtract(b, a);
    const float len = hypotf(dir.x, dir.z);
    if (count > 1 && len < 0.4f) return;
    const Vector3 perp = (len > 1e-4f) ? (Vector3){dir.z / len, 0.0f, -dir.x / len} : (Vector3){1.0f, 0.0f, 0.0f};
    for (int i = 0; i < count; ++i) {
        const float t = (count > 1) ? (float)i / (float)(count - 1) : 0.5f;
        // Perpendicular jitter keeps the row from reading as a ruled line.
        const float sway = (VkHash01(seed + (unsigned int)i * 37u) - 0.5f) * 0.12f;
        Vector3 p = Vector3Lerp(a, b, t);
        p.x += perp.x * (sideOffset + sway);
        p.z += perp.z * (sideOffset + sway);
        VillageKit_DrawStoneLantern(p);
    }
}

void VillageKit_DrawWellCourt(Vector3 origin, float yawDeg, float courtWidth, float courtDepth,
                              VillagePavingStyle style, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float w = (courtWidth >= 3.4f) ? courtWidth : 5.2f;
    const float d = (courtDepth >= 3.4f) ? courtDepth : 5.2f;
    VillageKit_DrawAncientPaving(origin, yawDeg, w, d, style, seed);
    VillageKit_DrawStoneWell(origin, yawDeg);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    VillageKit_DrawStoneLantern(VkLocalToWorld(origin, cosY, sinY, (Vector3){-w * 0.5f + 0.75f, 0.0f, d * 0.5f - 0.75f}));
    VillageKit_DrawStoneLantern(VkLocalToWorld(origin, cosY, sinY, (Vector3){ w * 0.5f - 0.75f, 0.0f, d * 0.5f - 0.75f}));
}

// -----------------------------------------------------------------------------
// Reusable Craft Ward, Artisan & Riverfront Props
// -----------------------------------------------------------------------------

void VillageKit_DrawIndigoDyeRack(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float span = 3.20f;
    const float height = 2.85f;
    static const Color kIndigoPalette[3] = {
        { 38,  58,  98, 255},
        { 52,  78, 126, 255},
        { 28,  44,  76, 255},
    };
    // Twin bamboo culm A-frame uprights on stone pads
    for (int side = -1; side <= 1; side += 2) {
        const float px = side * (span * 0.5f);
        VkBoxTex(origin, cosY, sinY, px, -0.04f, 0.0f, 0.34f, 0.14f, 0.92f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
        Vector3 foot = VkLocalToWorld(origin, cosY, sinY, (Vector3){px, 0.08f, 0.0f});
        VkBambooCulm(foot, height, 0.056f, kVkBambooWeathered, (float)(seed + (unsigned)side * 19u));
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.08f, -0.38f}, (Vector3){px, 1.35f, -0.04f}, 0.036f, 0.030f, kVkBambooFresh);
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.08f,  0.38f}, (Vector3){px, 1.35f,  0.04f}, 0.036f, 0.030f, kVkBambooFresh);
        VkBambooNodeBand(VkLocalToWorld(origin, cosY, sinY, (Vector3){px, height - 0.18f, 0.0f}),
                         (Vector3){0.0f, 1.0f, 0.0f}, 0.068f, kVkRopeDark);
    }
    // Lashed horizontal drying poles
    VkPostLocal(origin, cosY, sinY, (Vector3){-span * 0.56f, height - 0.18f, 0.0f},
                (Vector3){span * 0.56f, height - 0.18f, 0.0f}, 0.042f, 0.040f, kVkBambooWeathered);
    VkPostLocal(origin, cosY, sinY, (Vector3){-span * 0.54f, height - 0.72f, 0.0f},
                (Vector3){span * 0.54f, height - 0.72f, 0.0f}, 0.036f, 0.034f, kVkBambooFresh);
    // Draped indigo cloth panels hanging from the upper & lower poles
    const int bolts = 3;
    for (int i = 0; i < bolts; ++i) {
        const float cx = ((float)i - 1.0f) * 0.94f + (VkHash01(seed + (unsigned)i * 41u) - 0.5f) * 0.08f;
        const float cw = 0.76f + 0.10f * VkHash01(seed + (unsigned)i * 53u);
        const float poleY = (i == 1) ? (height - 0.72f) : (height - 0.18f);
        const float drop = (i == 1) ? 1.56f : (1.88f + 0.18f * VkHash01(seed + (unsigned)i * 67u));
        const float swayZ = (VkHash01(seed + (unsigned)i * 83u) - 0.5f) * 0.12f;
        const Color col = kIndigoPalette[(seed + (unsigned)i) % 3u];
        // Front & back faces of slightly bowed hanging cloth bolt
        VkBoxTex(origin, cosY, sinY, cx, poleY - drop * 0.5f,  0.04f, cw, drop * 0.5f, 0.024f, VK_TEX_MAT, col);
        VkBoxTex(origin, cosY, sinY, cx, poleY - drop, swayZ + 0.04f, cw, drop * 0.5f, 0.024f, VK_TEX_MAT, ColorBrightness(col, -0.06f));
        VkBoxTex(origin, cosY, sinY, cx, poleY - drop * 0.88f, -0.04f, cw, drop * 0.88f, 0.022f, VK_TEX_MAT, ColorBrightness(col, -0.14f));
        VkBoxTex(origin, cosY, sinY, cx, poleY - 0.02f, 0.0f, cw, 0.065f, 0.11f, VK_TEX_MAT, ColorBrightness(col, 0.08f));
    }
}

void VillageKit_DrawDyeVatCluster(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    static const Vector2 kVatProfile[] = {
        {0.34f, 0.00f}, {0.42f, 0.18f}, {0.47f, 0.44f}, {0.44f, 0.68f}, {0.49f, 0.74f}, {0.40f, 0.74f}
    };
    const Vector3 offsets[3] = {
        {-0.62f, 0.0f, -0.22f}, {0.42f, 0.0f, -0.28f}, {-0.08f, 0.0f, 0.62f}
    };
    for (int i = 0; i < 3; ++i) {
        const Vector3 vp = VkLocalToWorld(origin, cosY, sinY, offsets[i]);
        const float phase = VkHash01(seed + (unsigned)i * 29u) * 6.283f;
        const Color vatCol = (i % 2 == 0) ? (Color){78, 72, 68, 255} : (Color){96, 82, 72, 255};
        VkLathe(vp, kVatProfile, 6, 12, VK_TEX_STONE, vatCol, phase);
        // Deep indigo dye surface inside vat rim
        const Color liquid = (i == 2) ? (Color){26, 46, 88, 255} : (Color){18, 32, 64, 255};
        VillageBake_EmitCylinder((Vector3){vp.x, vp.y + 0.64f, vp.z}, 0.40f, 0.39f, 0.03f, 12, VkTint(liquid));
    }
    // Wooden stirring paddle leaning against the front vat
    VkPostLocal(origin, cosY, sinY, (Vector3){0.36f, 0.0f, 0.96f}, (Vector3){0.02f, 1.18f, 0.56f}, 0.022f, 0.022f, kVkWoodLight);
    VkBoxTex(origin, cosY, sinY, 0.34f, 0.02f, 0.94f, 0.14f, 0.30f, 0.035f, VK_TEX_PLANK, (Color){44, 62, 102, 255});
    // Low stone drain slab beneath the cluster + cloth basket
    VkBoxTex(origin, cosY, sinY, -0.06f, -0.02f, 0.04f, 2.35f, 0.06f, 1.98f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VillageKit_DrawBasketsCluster(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.86f, 0.0f, 0.48f}), seed + 77u);
}

void VillageKit_DrawSmithyForge(Vector3 origin, float yawDeg, bool withRoof)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Stone & brick hearth base
    VkBoxTex(origin, cosY, sinY, -0.65f, -0.06f, -0.25f, 1.75f, 0.86f, 1.25f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VkBoxTex(origin, cosY, sinY, -0.65f,  0.80f, -0.58f, 1.75f, 0.72f, 0.58f, VK_TEX_BRICK_BOND, (Color){132, 92, 74, 255});
    // Glowing charcoal ember bed (warmer at night)
    const Color ember = ColorLerp((Color){196, 86, 36, 255}, (Color){255, 146, 54, 255},
                                  Clamp(0.35f + s_ctx.nightFactor * 0.65f, 0.0f, 1.0f));
    VkBoxColor(origin, cosY, sinY, -0.65f, 0.80f, -0.04f, 0.92f, 0.14f, 0.62f, ember);
    // Wooden bellows box on -X flank
    VkBoxTex(origin, cosY, sinY, -1.78f, 0.0f, -0.22f, 0.56f, 0.96f, 0.74f, VK_TEX_PLANK, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.56f, 0.72f, -0.18f}, (Vector3){-1.12f, 0.82f, -0.12f}, 0.04f, 0.03f, (Color){68, 66, 68, 255});
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.82f, 0.78f,  0.22f}, (Vector3){-1.82f, 0.78f,  0.66f}, 0.025f, 0.025f, kVkWoodLight);
    // Iron anvil resting on timber chopping stump
    Vector3 stump = VkLocalToWorld(origin, cosY, sinY, (Vector3){0.72f, 0.0f, 0.18f});
    VillageBake_EmitCylinder(stump, 0.28f, 0.34f, 0.56f, 12, VkTint(kVkWoodDark));
    VkBoxColor(origin, cosY, sinY, 0.72f, 0.56f, 0.18f, 0.42f, 0.26f, 0.20f, (Color){54, 56, 62, 255});
    VkBoxColor(origin, cosY, sinY, 0.72f, 0.82f, 0.18f, 0.58f, 0.12f, 0.24f, (Color){72, 74, 82, 255});
    VkPostLocal(origin, cosY, sinY, (Vector3){1.00f, 0.86f, 0.18f}, (Vector3){1.24f, 0.86f, 0.18f}, 0.065f, 0.018f, (Color){78, 82, 90, 255});
    // Quench water trough (thùng nước tôi sắt)
    VkBoxTex(origin, cosY, sinY, 0.78f, 0.0f, -0.68f, 0.92f, 0.58f, 0.56f, VK_TEX_PLANK, kVkWoodDark);
    VkBoxColor(origin, cosY, sinY, 0.78f, 0.52f, -0.68f, 0.78f, 0.05f, 0.42f, (Color){36, 48, 56, 255});
    // Leaning iron bars & tongs beside the hearth
    for (int i = 0; i < 3; ++i) {
        const float ix = -0.04f + (float)i * 0.10f;
        VkPostLocal(origin, cosY, sinY, (Vector3){ix, 0.0f, -0.78f}, (Vector3){ix + 0.04f, 1.05f, -0.52f}, 0.020f, 0.018f, (Color){48, 48, 54, 255});
    }
    if (withRoof) {
        const float colH = 2.75f;
        for (int ix = -1; ix <= 1; ix += 2) {
            for (int iz = -1; iz <= 1; iz += 2) {
                const float cx = ix * 1.98f;
                const float cz = iz * 1.28f;
                VkBoxTex(origin, cosY, sinY, cx, -0.05f, cz, 0.28f, 0.18f, 0.28f, VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
                VkPostLocal(origin, cosY, sinY, (Vector3){cx, 0.12f, cz}, (Vector3){cx, colH, cz}, 0.095f, 0.085f, kVkWoodDark);
            }
        }
        VkRoof(origin, cosY, sinY, -0.1f, colH, -0.05f, 4.95f, 3.65f, 1.08f, VK_ROOF_CLAY_TILE);
    }
}

void VillageKit_DrawInstrumentRack(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Timber upright frame for hanging bronze gong (chiêng) & wooden slit drum (mõ)
    for (int side = -1; side <= 1; side += 2) {
        const float sx = side * 0.92f;
        VkBoxTex(origin, cosY, sinY, sx, 0.0f, 0.0f, 0.22f, 0.10f, 0.62f, VK_TEX_PLANK, kVkWoodDark);
        VkPostLocal(origin, cosY, sinY, (Vector3){sx, 0.08f, 0.0f}, (Vector3){sx, 1.88f, 0.0f}, 0.058f, 0.052f, kVkWood);
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.12f, 1.84f, 0.0f}, (Vector3){1.12f, 1.84f, 0.0f}, 0.054f, 0.054f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.92f, 0.42f, 0.0f}, (Vector3){0.92f, 0.42f, 0.0f}, 0.042f, 0.042f, kVkWood);
    // Suspended bronze gong with boss (chiêng)
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.38f, 1.82f, 0.0f}, (Vector3){-0.38f, 1.38f, 0.0f}, 0.012f, 0.012f, kVkRopeDark);
    const Vector3 gongPos = VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.38f, 1.08f, 0.0f});
    VillageBake_EmitCylinderEx((Vector3){gongPos.x - sinY * 0.04f, gongPos.y, gongPos.z - cosY * 0.04f},
                               (Vector3){gongPos.x + sinY * 0.04f, gongPos.y, gongPos.z + cosY * 0.04f},
                               0.34f, 0.34f, 14, VkTint((Color){194, 152, 62, 255}));
    VillageBake_EmitSphereEx((Vector3){gongPos.x + sinY * 0.05f, gongPos.y, gongPos.z + cosY * 0.05f},
                             0.09f, 6, 8, VkTint((Color){222, 182, 84, 255}));
    // Wooden slit drum (mõ gỗ) & resting lute beside the frame
    VkBoxTex(origin, cosY, sinY, 0.42f, 0.44f, 0.0f, 0.44f, 0.24f, 0.26f, VK_TEX_PLANK, kVkWoodLight);
    VkBoxColor(origin, cosY, sinY, 0.42f, 0.56f, 0.135f, 0.30f, 0.035f, 0.025f, kVkWoodDark);
    // Frame drum (trống) resting on a low side stand
    const Vector3 drumPos = VkLocalToWorld(origin, cosY, sinY, (Vector3){1.42f, 0.22f, 0.10f});
    VkBoxTex(origin, cosY, sinY, 1.42f, 0.0f, 0.10f, 0.42f, 0.22f, 0.42f, VK_TEX_PLANK, kVkWoodDark);
    VillageBake_EmitCylinder(drumPos, 0.30f, 0.30f, 0.46f, 14, VkTint((Color){134, 48, 38, 255}));
    VillageBake_EmitCylinder((Vector3){drumPos.x, drumPos.y + 0.455f, drumPos.z}, 0.29f, 0.29f, 0.02f, 14, VkTint((Color){220, 198, 156, 255}));
}

void VillageKit_DrawTimberStack(Vector3 origin, float yawDeg, int layers, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const int nLayers = (layers >= 1 && layers <= 5) ? layers : 3;
    // Transverse sleepers (đòn kê) keeping timber off wet earth
    for (int side = -1; side <= 1; side += 2) {
        VkBoxTex(origin, cosY, sinY, side * 1.45f, -0.02f, 0.0f, 0.24f, 0.20f, 2.25f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    }
    for (int row = 0; row < nLayers; ++row) {
        const int count = 5 - (row > 2 ? 2 : row);
        for (int i = 0; i < count; ++i) {
            const float lz = ((float)i - (float)(count - 1) * 0.5f) * 0.38f;
            const float ly = 0.34f + (float)row * 0.31f;
            const float r = 0.165f - 0.01f * (float)(row % 2);
            const float halfLen = 2.15f + (VkHash01(seed + (unsigned)(row * 17 + i * 7)) - 0.5f) * 0.36f;
            const Color bark = ((i + row) % 2 == 0) ? kVkWood : kVkWoodDark;
            VkPostLocal(origin, cosY, sinY, (Vector3){-halfLen, ly, lz}, (Vector3){halfLen, ly, lz}, r, r * 0.94f, bark);
            VkPostLocal(origin, cosY, sinY, (Vector3){halfLen, ly, lz}, (Vector3){halfLen + 0.02f, ly, lz}, r * 0.88f, r * 0.86f, kVkWoodLight);
            VkPostLocal(origin, cosY, sinY, (Vector3){-halfLen - 0.02f, ly, lz}, (Vector3){-halfLen, ly, lz}, r * 0.92f, r * 0.90f, kVkWoodLight);
        }
    }
}

void VillageKit_DrawFishingNetRack(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float span = 2.85f;
    // Bamboo A-frame poles for drying river nets
    for (int side = -1; side <= 1; side += 2) {
        const float px = side * (span * 0.5f);
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.0f, -0.52f}, (Vector3){px, 1.98f, 0.02f}, 0.044f, 0.036f, kVkBambooWeathered);
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.0f,  0.52f}, (Vector3){px, 1.98f, -0.02f}, 0.044f, 0.036f, kVkBambooFresh);
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){-span * 0.56f, 1.88f, 0.0f}, (Vector3){span * 0.56f, 1.88f, 0.0f}, 0.036f, 0.036f, kVkBambooWeathered);
    // Draped brown net bands with woven slats & signature red wooden float (phao đỏ)
    const Color netDark = (Color){62, 54, 42, 255};
    const Color netCord = (Color){92, 78, 60, 255};
    for (int i = 0; i < 6; ++i) {
        const float nx = -1.05f + (float)i * 0.42f;
        const float drop = 1.48f + 0.14f * VkHash01(seed + (unsigned)i * 31u);
        VkPostLocal(origin, cosY, sinY, (Vector3){nx, 1.88f, 0.0f}, (Vector3){nx + 0.04f, 1.88f - drop, 0.18f}, 0.018f, 0.018f, netDark);
        VkPostLocal(origin, cosY, sinY, (Vector3){nx, 1.88f, 0.0f}, (Vector3){nx - 0.04f, 1.88f - drop * 0.92f, -0.16f}, 0.016f, 0.016f, netDark);
    }
    for (int r = 0; r < 5; ++r) {
        const float ry = 0.56f + (float)r * 0.28f;
        VkPostLocal(origin, cosY, sinY, (Vector3){-1.12f, ry, 0.16f - (float)r * 0.035f}, (Vector3){1.12f, ry, 0.16f - (float)r * 0.035f}, 0.014f, 0.014f, netCord);
    }
    // Red wooden float hanging near the lower hem
    const Vector3 floatPos = VkLocalToWorld(origin, cosY, sinY, (Vector3){0.36f, 0.58f, 0.22f});
    VillageBake_EmitCylinder(floatPos, 0.085f, 0.075f, 0.22f, 10, VkTint((Color){186, 54, 42, 255}));
    // Fish basket & leaning oar
    VillageKit_DrawBasketsCluster(VkLocalToWorld(origin, cosY, sinY, (Vector3){-1.15f, 0.0f, 0.52f}), seed + 23u);
    VkPostLocal(origin, cosY, sinY, (Vector3){1.24f, 0.0f, 0.62f}, (Vector3){1.42f, 2.05f, -0.18f}, 0.026f, 0.022f, kVkWoodLight);
    VkBoxTex(origin, cosY, sinY, 1.24f, 0.06f, 0.60f, 0.18f, 0.42f, 0.032f, VK_TEX_PLANK, kVkWood);
}

void VillageKit_DrawTrainingRack(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Overhead beam holding twin hanging sandbags (knee-height & shoulder-height)
    for (int side = -1; side <= 1; side += 2) {
        const float px = side * 1.45f;
        VkBoxTex(origin, cosY, sinY, px, -0.05f, 0.0f, 0.34f, 0.16f, 0.34f, VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.10f, 0.0f}, (Vector3){px, 2.68f, 0.0f}, 0.092f, 0.082f, kVkWoodDark);
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.68f, 2.64f, 0.0f}, (Vector3){1.68f, 2.64f, 0.0f}, 0.082f, 0.082f, kVkWoodDark);
    // Low sandbag (-0.56) & high sandbag (+0.52)
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.56f, 2.62f, 0.0f}, (Vector3){-0.56f, 1.32f, 0.0f}, 0.014f, 0.014f, kVkRopeDark);
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.56f, 0.42f, 0.0f}), 0.21f, 0.22f, 0.90f, 10, VkTint((Color){166, 138, 102, 255}));
    VkPostLocal(origin, cosY, sinY, (Vector3){0.52f, 2.62f, 0.0f}, (Vector3){0.52f, 1.88f, 0.0f}, 0.014f, 0.014f, kVkRopeDark);
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.52f, 0.96f, 0.0f}), 0.22f, 0.23f, 0.92f, 10, VkTint((Color){152, 124, 92, 255}));
    // Three low woven target screens (tấm phên) in front/side
    for (int i = 0; i < 3; ++i) {
        const float sx = -1.10f + (float)i * 1.10f;
        VkPostLocal(origin, cosY, sinY, (Vector3){sx, 0.0f, -1.85f}, (Vector3){sx, 1.24f, -1.85f}, 0.032f, 0.028f, kVkBamboo);
        VkBoxTex(origin, cosY, sinY, sx, 0.22f, -1.82f, 0.58f, 0.94f, 0.055f, VK_TEX_MAT, (Color){184, 158, 110, 255});
    }
    // Brick/stone strike plinth with padded cap (bệ đất nung & đệm chịu nhiệt)
    VkBoxTex(origin, cosY, sinY, 2.38f, -0.04f, -0.25f, 0.86f, 0.98f, 0.86f, VK_TEX_BRICK_BOND, (Color){142, 92, 72, 255});
    VkBoxTex(origin, cosY, sinY, 2.38f,  0.94f, -0.25f, 0.78f, 0.16f, 0.78f, VK_TEX_MAT, (Color){92, 74, 62, 255});
}

// -----------------------------------------------------------------------------
// Reusable Heritage Pond, Bronze Craft, Culinary, Defense & Mechanism Props
// -----------------------------------------------------------------------------

void VillageKit_DrawSemiCircularWellCourt(Vector3 origin, float yawDeg, float pondRadius,
                                          float wellRadius, VillagePavingStyle style, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float pr = fmaxf(pondRadius, 4.5f);
    const float wr = Clamp(wellRadius, 1.3f, pr * 0.42f);

    // Straight entry stone quay along +Z framing the semi-circular pond rim.
    const float quayW = pr * 2.25f;
    VillageKit_DrawAncientPaving(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.0f, pr * 0.34f}),
                                 yawDeg, quayW, 3.4f, style, seed + 3u);

    // Curved semi-circular stone embankment (ao bán nguyệt) behind -Z.
    const int segs = 16;
    const float curbW = 0.62f;
    const float rimH = 0.44f;
    for (int i = 0; i < segs; ++i) {
        const float a0 = PI * ((float)i / (float)segs);
        const float a1 = PI * ((float)(i + 1) / (float)segs);
        const float am = 0.5f * (a0 + a1);
        const float sx = cosf(am) * pr;
        const float sz = -sinf(am) * pr;
        const float segLen = (PI * pr / (float)segs) + 0.14f;
        const float segYaw = yawDeg + (am * RAD2DEG) - 90.0f;
        const float sRad = segYaw * DEG2RAD;
        const Vector3 segPos = VkLocalToWorld(origin, cosY, sinY, (Vector3){sx, 0.0f, sz});
        const Color stoneCol = (i % 2 == 0) ? VkStoneTint(VK_TINT_BASE) : VkStoneTint(VK_TINT_DARK);
        VkBoxTex(segPos, cosf(sRad), sinf(sRad), 0.0f, -1.05f, 0.0f, segLen, 1.05f + rimH, curbW, VK_TEX_STONE, stoneCol);
        VkBoxTex(segPos, cosf(sRad), sinf(sRad), 0.0f, rimH, 0.0f, segLen + 0.05f, 0.10f, curbW + 0.14f,
                 VK_TEX_STONE, VkStoneTint(VK_TINT_BLEACHED));
    }
    // Straight retaining wall closing the +Z chord edge of the pond.
    for (int side = -1; side <= 1; side += 2) {
        const float wingW = (pr - 1.55f);
        if (wingW > 0.4f) {
            const float wx = (float)side * (1.55f + wingW * 0.5f);
            VkBoxTex(origin, cosY, sinY, wx, -1.05f, 0.0f, wingW, 1.05f + rimH, curbW, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
            VkBoxTex(origin, cosY, sinY, wx, rimH, 0.0f, wingW + 0.06f, 0.10f, curbW + 0.14f,
                     VK_TEX_STONE, VkStoneTint(VK_TINT_BLEACHED));
        }
    }

    // Flat stone causeway stepping from the +Z quay out to the circular wellhead.
    const float wellZ = -pr * 0.42f;
    const float causeLen = fabsf(wellZ) - wr + 0.4f;
    VkBoxTex(origin, cosY, sinY, 0.0f, -0.95f, wellZ + wr + causeLen * 0.5f - 0.15f, 2.35f, 1.04f, causeLen,
             VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.09f, wellZ + wr + causeLen * 0.5f - 0.15f, 2.55f, 0.14f, causeLen + 0.08f,
             VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
    for (int side = -1; side <= 1; side += 2) {
        VkBoxTex(origin, cosY, sinY, (float)side * 1.18f, 0.23f, wellZ + wr + causeLen * 0.5f - 0.15f,
                 0.20f, 0.26f, causeLen, VK_TEX_STONE, VkStoneTint(VK_TINT_BLEACHED));
    }

    // Circular stepped stone wellhead sitting inside the semi-circular pond.
    const Vector3 wellCenter = VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, 0.0f, wellZ});
    const int wSegs = 12;
    const float wSegLen = (2.0f * PI * wr / (float)wSegs) + 0.10f;
    for (int i = 0; i < wSegs; ++i) {
        const float ang = ((float)i + 0.5f) * (2.0f * PI / (float)wSegs);
        const float wx = cosf(ang) * wr;
        const float wz = sinf(ang) * wr;
        const float sYaw = yawDeg - ang * RAD2DEG + 90.0f;
        const float sRad = sYaw * DEG2RAD;
        const Vector3 p = VkLocalToWorld(wellCenter, cosY, sinY, (Vector3){wx, 0.0f, wz});
        const float h = (i == 2 || i == 3) ? 0.34f : 0.72f;
        VkBoxTex(p, cosf(sRad), sinf(sRad), 0.0f, -1.05f, 0.0f, wSegLen, 1.05f + h, 0.46f,
                 VK_TEX_STONE, (i & 1) ? VkStoneTint(VK_TINT_BASE) : VkStoneTint(VK_TINT_MOSS));
        VkBoxTex(p, cosf(sRad), sinf(sRad), 0.0f, h, 0.0f, wSegLen + 0.04f, 0.11f, 0.56f,
                 VK_TEX_STONE, VkStoneTint(VK_TINT_BLEACHED));
    }

    // Stone entry lanterns flanking the causeway threshold.
    for (int side = -1; side <= 1; side += 2) {
        VillageKit_DrawStoneLantern(VkLocalToWorld(origin, cosY, sinY, (Vector3){(float)side * 2.1f, 0.05f, 1.4f}));
    }
}

#include "maps/toolkit/map_dong_son.inl"

void VillageKit_DrawBronzeArtifactTable(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Heavy timber artisan bench
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            VkPostLocal(origin, cosY, sinY, (Vector3){ix * 1.15f, -0.02f, iz * 0.42f},
                        (Vector3){ix * 1.15f, 0.78f, iz * 0.42f}, 0.065f, 0.055f, kVkWoodDark);
        }
    }
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.76f, 0.0f, 2.65f, 0.09f, 1.10f, VK_TEX_PLANK, kVkWoodLight);
    // 3-piece stone arrowhead casting mold halves (khuôn đá 3 mảnh đúc mũi tên ba cạnh)
    for (int m = 0; m < 3; ++m) {
        const float mx = -0.88f + (float)m * 0.28f;
        const float mz = -0.18f + 0.06f * (VkHash01(seed + (unsigned int)m * 17u) - 0.5f);
        VkBoxTex(origin, cosY, sinY, mx, 0.85f, mz, 0.18f, 0.09f, 0.36f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    }
    // Neat row of cast tri-lobed bronze arrowheads resting on a cloth mat
    VkBoxTex(origin, cosY, sinY, 0.45f, 0.85f, -0.04f, 0.92f, 0.02f, 0.58f, VK_TEX_MAT, (Color){168, 146, 108, 255});
    for (int r = 0; r < 2; ++r) {
        for (int c = 0; c < 4; ++c) {
            const float ax = 0.12f + (float)c * 0.20f;
            const float az = -0.16f + (float)r * 0.24f;
            VkPostLocal(origin, cosY, sinY, (Vector3){ax, 0.885f, az - 0.06f},
                        (Vector3){ax, 0.885f, az + 0.08f}, 0.022f, 0.005f, (Color){132, 114, 72, 255});
        }
    }
    // Raw bronze ingot block + clay crucible cup
    VkBoxTex(origin, cosY, sinY, 1.02f, 0.85f, 0.20f, 0.28f, 0.08f, 0.16f, VK_TEX_BRONZE_PATINA, (Color){176, 148, 92, 255});
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.25f, 0.85f, 0.28f}),
                             0.09f, 0.07f, 0.16f, 10, VkTint((Color){126, 98, 78, 255}));
}

void VillageKit_DrawBronzeFoundry(Vector3 origin, float yawDeg, bool withRoof, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Compacted rammed-earth casting pad underneath the pit furnace.
    VkBoxTex(origin, cosY, sinY, -0.35f, -0.06f, -0.10f, 5.2f, 0.14f, 4.0f, VK_TEX_RAMMED_EARTH, (Color){206, 200, 188, 255});
    // Rammed-earth circular pit furnace ("lò đúc đồng") with clay tuyere & glowing charcoal bed.
    const Vector3 kilnPos = VkLocalToWorld(origin, cosY, sinY, (Vector3){-1.15f, 0.06f, -0.25f});
    VillageBake_EmitCylinder(kilnPos, 0.86f, 1.02f, 1.08f, 12, VkTint((Color){158, 138, 114, 255}));
    VkBoxTex(origin, cosY, sinY, -1.15f, 0.06f, -0.25f, 1.38f, 0.96f, 1.38f, VK_TEX_RAMMED_EARTH, (Color){202, 192, 174, 255});
    const Color ember = ColorLerp((Color){214, 96, 36, 255}, (Color){255, 162, 62, 255},
                                  Clamp(0.45f + s_ctx.nightFactor * 0.55f, 0.0f, 1.0f));
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-1.15f, 1.06f, -0.25f}),
                             0.52f, 0.52f, 0.10f, 12, VkTint(ember));
    // Clay bellows pipe & twin-box air pump on -X flank
    VkBoxTex(origin, cosY, sinY, -2.28f, 0.06f, -0.25f, 0.58f, 0.86f, 0.72f, VK_TEX_PLANK, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){-2.05f, 0.58f, -0.25f}, (Vector3){-1.52f, 0.62f, -0.25f},
                0.06f, 0.05f, (Color){126, 98, 78, 255});
    // Clay crucibles & quench trough beside the furnace
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.25f, 0.06f, 0.52f}),
                             0.18f, 0.13f, 0.34f, 10, VkTint((Color){132, 100, 78, 255}));
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.68f, 0.06f, 0.74f}),
                             0.16f, 0.12f, 0.30f, 10, VkTint((Color){118, 88, 72, 255}));
    VkBoxTex(origin, cosY, sinY, 0.35f, 0.06f, -0.95f, 1.05f, 0.56f, 0.62f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VkBoxColor(origin, cosY, sinY, 0.35f, 0.56f, -0.95f, 0.88f, 0.04f, 0.44f, (Color){38, 56, 62, 255});
    // Bronze tone-test chime rack (giá thử âm sắc đồng cho người thợ đúc mù — Ch.II H2)
    VkPostLocal(origin, cosY, sinY, (Vector3){1.25f, 0.06f, -1.20f}, (Vector3){1.25f, 1.85f, -1.20f}, 0.06f, 0.055f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){2.35f, 0.06f, -1.20f}, (Vector3){2.35f, 1.85f, -1.20f}, 0.06f, 0.055f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){1.10f, 1.80f, -1.20f}, (Vector3){2.50f, 1.80f, -1.20f}, 0.055f, 0.055f, kVkWoodDark);
    for (int i = 0; i < 3; ++i) {
        const float px = 1.48f + (float)i * 0.32f;
        const float plateH = 0.44f - (float)i * 0.06f;
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 1.78f, -1.20f}, (Vector3){px, 1.38f, -1.20f}, 0.012f, 0.012f, kVkRopeDark);
        VkBoxTex(origin, cosY, sinY, px, 1.38f - plateH, -1.20f, 0.22f, plateH, 0.035f,
                 VK_TEX_BRONZE_PATINA, (Color){184, 162, 108, 255});
    }
    // Artifact & 3-piece stone mold workbench in front right
    VillageKit_DrawBronzeArtifactTable(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.95f, 0.06f, 0.72f}), yawDeg, seed + 17u);
    if (withRoof) {
        const float colH = 2.95f;
        for (int ix = -1; ix <= 1; ix += 2) {
            for (int iz = -1; iz <= 1; iz += 2) {
                const float cx = -0.15f + (float)ix * 2.55f;
                const float cz = -0.10f + (float)iz * 1.80f;
                VkBoxTex(origin, cosY, sinY, cx, -0.04f, cz, 0.30f, 0.20f, 0.30f, VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
                VkPostLocal(origin, cosY, sinY, (Vector3){cx, 0.14f, cz}, (Vector3){cx, colH, cz}, 0.10f, 0.09f, kVkWoodDark);
            }
        }
        VkRoof(origin, cosY, sinY, -0.15f, colH, -0.10f, 6.20f, 4.70f, 1.30f, VK_ROOF_CLAY_TILE);
    }
}

void VillageKit_DrawNoodleStall(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Open bamboo-and-timber vermicelli stall ("quán bún Mạch Tràng")
    VkBoxTex(origin, cosY, sinY, 0.0f, -0.04f, 0.0f, 4.4f, 0.10f, 3.2f, VK_TEX_RAMMED_EARTH, (Color){212, 206, 194, 255});
    const float colH = 2.38f;
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            const float cx = (float)ix * 1.92f;
            const float cz = (float)iz * 1.28f;
            VkBoxTex(origin, cosY, sinY, cx, 0.0f, cz, 0.22f, 0.16f, 0.22f, VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
            VkPostLocal(origin, cosY, sinY, (Vector3){cx, 0.14f, cz}, (Vector3){cx, colH + (iz < 0 ? 0.18f : 0.0f), cz},
                        0.075f, 0.068f, kVkWoodDark);
        }
    }
    VkRoof(origin, cosY, sinY, 0.0f, colH + 0.06f, 0.0f, 4.85f, 3.65f, 1.05f, VK_ROOF_THATCH);
    // Earthen broth stove with terracotta pot & faint glowing ember firebox
    VkBoxTex(origin, cosY, sinY, -1.18f, 0.04f, -0.45f, 0.92f, 0.68f, 0.88f, VK_TEX_RAMMED_EARTH, (Color){202, 190, 172, 255});
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-1.18f, 0.72f, -0.45f}),
                             0.36f, 0.30f, 0.38f, 12, VkTint((Color){126, 78, 56, 255}));
    // Warm amber broth surface
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-1.18f, 1.06f, -0.45f}),
                             0.30f, 0.30f, 0.04f, 10, VkTint((Color){212, 168, 96, 255}));
    // Serving table with bowls & woven trays of pale rice vermicelli skeins
    VkBoxTex(origin, cosY, sinY, 0.45f, 0.72f, -0.15f, 2.25f, 0.07f, 0.82f, VK_TEX_PLANK, kVkWoodLight);
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            VkPostLocal(origin, cosY, sinY, (Vector3){0.45f + ix * 0.95f, 0.04f, -0.15f + iz * 0.30f},
                        (Vector3){0.45f + ix * 0.95f, 0.72f, -0.15f + iz * 0.30f}, 0.045f, 0.04f, kVkWoodDark);
        }
    }
    for (int i = 0; i < 4; ++i) {
        const float bx = -0.25f + (float)i * 0.42f;
        const float bz = -0.16f + 0.14f * (VkHash01(seed + (unsigned int)i * 19u) - 0.5f);
        VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){bx, 0.79f, bz}),
                                 0.11f, 0.06f, 0.09f, 10, VkTint((Color){222, 214, 194, 255}));
    }
    // Low wooden customer bench in front (+Z)
    VkBoxTex(origin, cosY, sinY, 0.45f, 0.42f, 0.78f, 2.15f, 0.06f, 0.34f, VK_TEX_PLANK, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.42f, 0.04f, 0.78f}, (Vector3){-0.42f, 0.42f, 0.78f}, 0.04f, 0.035f, kVkWoodDark);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 1.32f, 0.04f, 0.78f}, (Vector3){ 1.32f, 0.42f, 0.78f}, 0.04f, 0.035f, kVkWoodDark);
    // Bamboo drying rack of white vermicelli sheets flanking +X
    VkPostLocal(origin, cosY, sinY, (Vector3){1.82f, 0.04f, -0.45f}, (Vector3){1.82f, 1.48f, -0.45f}, 0.035f, 0.03f, kVkBamboo);
    VkPostLocal(origin, cosY, sinY, (Vector3){1.82f, 0.04f,  0.55f}, (Vector3){1.82f, 1.48f,  0.55f}, 0.035f, 0.03f, kVkBamboo);
    VkBoxTex(origin, cosY, sinY, 1.82f, 0.85f, 0.05f, 0.05f, 0.56f, 1.05f, VK_TEX_MAT, (Color){236, 228, 206, 255});
    VillageKit_DrawOilLamp(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.48f, 0.79f, 0.05f}));
}

void VillageKit_DrawMechanismRig(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Heavy dressed-stone machine plinth & timber gantry framing the fictional bronze mechanism.
    VkBoxTex(origin, cosY, sinY, 0.0f, -0.06f, 0.0f, 3.2f, 0.42f, 2.2f, VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.36f, 0.0f, 2.8f, 0.14f, 1.8f, VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
    // Twin upright gantry frames holding the horizontal bronze axle
    for (int side = -1; side <= 1; side += 2) {
        const float px = (float)side * 0.96f;
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.48f, -0.52f}, (Vector3){px, 2.45f, -0.10f}, 0.095f, 0.085f, kVkWoodDark);
        VkPostLocal(origin, cosY, sinY, (Vector3){px, 0.48f,  0.52f}, (Vector3){px, 2.45f,  0.10f}, 0.095f, 0.085f, kVkWoodDark);
        VkBoxTex(origin, cosY, sinY, px, 1.48f, 0.0f, 0.24f, 0.34f, 0.34f, VK_TEX_BRONZE_PATINA, (Color){164, 140, 88, 255});
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.15f, 2.42f, 0.0f}, (Vector3){1.15f, 2.42f, 0.0f}, 0.09f, 0.09f, kVkWoodDark);
    // Horizontal trigger rail / crossbow-latch cradle box sitting on the plinth front
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.50f, 0.56f, 1.95f, 0.36f, 0.46f, VK_TEX_PLANK, kVkWoodLight);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.86f, 0.56f, 0.62f, 0.24f, 0.38f, VK_TEX_BRONZE_PATINA, (Color){182, 152, 94, 255});
}

void VillageKit_DrawMechanismRigDynamic(Vector3 origin, float yawDeg, float timeSec, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float spin = timeSec * 0.42f + VkHash01(seed + 41u) * 6.28318f;
    const Vector3 hub = {0.0f, 1.65f, 0.0f};
    const Color bronzeCol = (Color){168, 142, 86, 255};
    const Color bronzeDark = (Color){114, 108, 82, 255};

    // Main horizontal axle
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.12f, hub.y, hub.z}, (Vector3){1.12f, hub.y, hub.z},
                0.085f, 0.085f, bronzeDark);
    // Rotating spoked bronze ratchet wheel in local YZ plane
    const int teeth = 10;
    const float rInner = 0.22f, rRim = 0.68f, rTooth = 0.84f;
    for (int i = 0; i < teeth; ++i) {
        const float a = spin + (2.0f * PI * (float)i) / (float)teeth;
        const float cy = cosf(a), sy = sinf(a);
        const Vector3 pIn = {0.0f, hub.y + cy * rInner, hub.z + sy * rInner};
        const Vector3 pRim = {0.0f, hub.y + cy * rRim, hub.z + sy * rRim};
        const Vector3 pTip = {0.0f, hub.y + cy * rTooth, hub.z + sy * rTooth};
        VkPostLocal(origin, cosY, sinY, pIn, pRim, 0.042f, 0.036f, bronzeCol);
        VkPostLocal(origin, cosY, sinY, pRim, pTip, 0.055f, 0.025f, bronzeCol);
        const float aNext = spin + (2.0f * PI * (float)(i + 1)) / (float)teeth;
        const Vector3 pRimNext = {0.0f, hub.y + cosf(aNext) * rRim, hub.z + sinf(aNext) * rRim};
        VkPostLocal(origin, cosY, sinY, pRim, pRimNext, 0.052f, 0.052f, bronzeDark);
    }
    // Oscillating latch pawl arm tapping the ratchet teeth
    const float pawlLift = 0.08f * sinf(spin * (float)teeth);
    VkPostLocal(origin, cosY, sinY, (Vector3){0.0f, 0.96f, 0.64f},
                (Vector3){0.0f, 1.18f + pawlLift, 0.16f}, 0.042f, 0.028f, bronzeCol);
}

void VillageKit_DrawTimberPalisade(Vector3 a, Vector3 b, float height, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.25f) return;
    const float h = (height > 0.5f) ? height : 1.85f;
    const float yaw = atan2f(-dz, dx) * RAD2DEG;
    const float cosY = cosf(yaw * DEG2RAD), sinY = sinf(yaw * DEG2RAD);
    const unsigned int baseSeed = seed ? seed : (unsigned int)(a.x * 31.0f + a.z * 97.0f + b.x * 13.0f);
    const int posts = (int)Clamp(ceilf(len / 0.28f), 2.0f, 160.0f);
    for (int i = 0; i <= posts; ++i) {
        const float t = (float)i / (float)posts;
        const float u = VkHash01(baseSeed + (unsigned int)i * 71u);
        const float ph = h * (0.90f + 0.18f * u);
        const Vector3 p = Vector3Lerp(a, b, t);
        const Color c = ColorLerp(kVkWoodDark, kVkWood, 0.25f + 0.5f * VkHash01(baseSeed + (unsigned int)i * 19u));
        VkPostLocal(p, cosY, sinY, (Vector3){0.0f, -0.18f, 0.0f}, (Vector3){0.0f, ph, 0.0f},
                    0.10f, 0.06f, c);
    }
    // Two horizontal bracing logs pinned along the inner (-Z) side
    for (int rail = 0; rail < 2; ++rail) {
        const float ry = h * (rail == 0 ? 0.34f : 0.72f);
        const Vector3 r0 = VkLocalToWorld(a, cosY, sinY, (Vector3){0.0f, ry, -0.13f});
        const Vector3 r1 = VkLocalToWorld(b, cosY, sinY, (Vector3){0.0f, ry, -0.13f});
        VillageBake_EmitCylinderEx(r0, r1, 0.065f, 0.065f, 6, VkTint(kVkWoodLight));
    }
}

void VillageKit_DrawWoodenBarge(Vector3 origin, float yawDeg, float length, float width,
                                float waterY, bool loaded, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const float L = fmaxf(length, 5.2f);
    const float W = fmaxf(width, 1.8f);
    const Vector3 hullOrigin = {origin.x, waterY + 0.08f, origin.z};

    // Flat bottom deck + raised side gunwales
    VkBoxTex(hullOrigin, cosY, sinY, 0.0f, -0.22f, 0.0f, W * 0.78f, 0.32f, L * 0.76f, VK_TEX_PLANK, kVkWoodDark);
    for (int side = -1; side <= 1; side += 2) {
        VkBoxTex(hullOrigin, cosY, sinY, (float)side * (W * 0.42f), 0.06f, 0.0f, 0.14f, 0.44f, L * 0.78f,
                 VK_TEX_PLANK, kVkWood);
    }
    // Upturned tapered bow (+Z) & stern (-Z) prows
    for (int end = -1; end <= 1; end += 2) {
        const float pz = (float)end * (L * 0.38f);
        const float tipZ = (float)end * (L * 0.56f);
        VkPostLocal(hullOrigin, cosY, sinY, (Vector3){0.0f, 0.05f, pz}, (Vector3){0.0f, 0.68f, tipZ},
                    W * 0.36f, 0.12f, kVkWoodDark);
    }
    // Woven-bamboo arched cargo cabin ("mui thuyền lá / cót ép")
    const int ribs = 4;
    for (int r = 0; r < ribs; ++r) {
        const float rz = Lerp(-L * 0.24f, L * 0.22f, (float)r / (float)(ribs - 1));
        for (int a = 0; a < 6; ++a) {
            const float t0 = PI * ((float)a / 6.0f);
            const float t1 = PI * ((float)(a + 1) / 6.0f);
            const Vector3 p0 = {cosf(t0) * (W * 0.45f), 0.44f + sinf(t0) * 1.15f, rz};
            const Vector3 p1 = {cosf(t1) * (W * 0.45f), 0.44f + sinf(t1) * 1.15f, rz};
            VkPostLocal(hullOrigin, cosY, sinY, p0, p1, 0.04f, 0.04f, kVkBamboo);
        }
    }
    VkBoxTex(hullOrigin, cosY, sinY, 0.0f, 1.38f, -L * 0.01f, W * 0.64f, 0.08f, L * 0.48f,
             VK_TEX_MAT, (Color){188, 166, 122, 255});
    for (int side = -1; side <= 1; side += 2) {
        VkBoxTex(hullOrigin, cosY, sinY, (float)side * (W * 0.42f), 0.44f, -L * 0.01f, 0.07f, 0.96f, L * 0.48f,
                 VK_TEX_MAT, (Color){174, 152, 110, 255});
    }
    if (loaded) {
        VkBoxTex(hullOrigin, cosY, sinY, -0.25f, 0.10f, L * 0.28f, 0.62f, 0.38f, 0.72f,
                 VK_TEX_MAT, (Color){194, 172, 128, 255});
        VillageBake_EmitCylinder(VkLocalToWorld(hullOrigin, cosY, sinY, (Vector3){0.38f, 0.10f, L * 0.26f}),
                                 0.22f, 0.18f, 0.46f, 10, VkTint((Color){126, 86, 62, 255}));
    }
    // Mooring pole planted into the riverbed beside the bow
    const float poleSide = (VkHash01(seed + 11u) > 0.5f) ? 1.0f : -1.0f;
    VkPostLocal(hullOrigin, cosY, sinY, (Vector3){poleSide * (W * 0.56f), -2.2f, L * 0.30f},
                (Vector3){poleSide * (W * 0.56f), 1.45f, L * 0.30f}, 0.065f, 0.055f, kVkWoodDark);
}

void VillageKit_DrawBronzeBrazier(Vector3 origin, float yawDeg, float scale, bool lit, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    (void)seed;
    const float sc = fmaxf(scale, 0.5f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const Color bronzeDark = {82, 84, 68, 255};
    const Color bronzeMid  = {124, 118, 86, 255};
    const Color bronzeHi   = {166, 146, 98, 255};

    // Stepped dressed stone pedestal
    VkBoxTex(origin, cosY, sinY, 0.0f, -0.06f, 0.0f, 1.45f * sc, 0.24f * sc, 1.45f * sc,
             VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.18f * sc, 0.0f, 1.12f * sc, 0.16f * sc, 1.12f * sc,
             VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
    const float y = 0.34f * sc;

    // Three splayed cast-bronze tripod legs
    for (int i = 0; i < 3; ++i) {
        const float ang = (float)i * (2.0f * PI / 3.0f);
        const Vector3 bot = {cosf(ang) * 0.38f * sc, y, sinf(ang) * 0.38f * sc};
        const Vector3 top = {cosf(ang) * 0.26f * sc, y + 0.62f * sc, sinf(ang) * 0.26f * sc};
        VkPostLocal(origin, cosY, sinY, bot, top, 0.075f * sc, 0.085f * sc, bronzeDark);
    }
    // Flared cast-bronze fire bowl & ringed rim with verdigris collar
    const Vector3 bowlPos = VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.56f * sc, 0.0f});
    VillageBake_EmitCylinder(bowlPos, 0.58f * sc, 0.34f * sc, 0.36f * sc, 12, VkTint(bronzeMid));
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.88f * sc, 0.0f}),
                             0.64f * sc, 0.58f * sc, 0.09f * sc, 12, VkTint(bronzeHi));
    for (int s = -1; s <= 1; s += 2) {
        VkPostLocal(origin, cosY, sinY,
                    (Vector3){(float)s * 0.54f * sc, y + 0.72f * sc, 0.0f},
                    (Vector3){(float)s * 0.66f * sc, y + 1.06f * sc, 0.0f},
                    0.048f * sc, 0.042f * sc, bronzeHi);
    }
    // Dark charcoal bed & subtle ember glow
    const Color coal = {36, 34, 34, 255};
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.90f * sc, 0.0f}),
                             0.48f * sc, 0.48f * sc, 0.08f * sc, 10, VkTint(coal));
    if (lit) {
        const Color ember = ColorLerp((Color){212, 92, 34, 255}, (Color){255, 168, 68, 255},
                                      Clamp(0.45f + s_ctx.nightFactor * 0.55f, 0.0f, 1.0f));
        VillageBake_EmitSphereEx(VkLocalToWorld(origin, cosY, sinY, (Vector3){0.0f, y + 0.98f * sc, 0.0f}),
                                 0.22f * sc, 5, 7, VkTint(ember));
    }
}

void VillageKit_DrawSlagAndMoldHeap(Vector3 origin, float yawDeg, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const Color slagDark = {52, 54, 56, 255};
    const Color slagMid  = {76, 74, 70, 255};
    const Color bronzeIngot = {148, 134, 92, 255};
    // Low mound of smelted bronze slag & clinker
    for (int i = 0; i < 6; ++i) {
        const float a = (float)i * 1.05f + VkHash01(seed + (unsigned int)i * 17u) * 0.8f;
        const float r = 0.25f + 0.55f * VkHash01(seed + 41u + (unsigned int)i * 13u);
        const float sx = cosf(a) * r - 0.55f;
        const float sz = sinf(a) * r - 0.15f;
        const float sr = 0.26f + 0.20f * VkHash01(seed + 83u + (unsigned int)i * 19u);
        VillageBake_EmitSphereEx(VkLocalToWorld(origin, cosY, sinY, (Vector3){sx, sr * 0.35f, sz}),
                                 sr, 5, 7, VkTint((i & 1) ? slagDark : slagMid));
    }
    // Stacked cracked stone bivalve casting molds (khuôn đá 2-3 mảnh)
    VkBoxTex(origin, cosY, sinY, 0.55f, -0.02f, -0.35f, 0.58f, 0.22f, 0.44f,
             VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    VkBoxTex(origin, cosY, sinY, 0.52f, 0.20f, -0.32f, 0.52f, 0.20f, 0.40f,
             VK_TEX_STONE, VkStoneTint(VK_TINT_BASE));
    VkBoxTex(origin, cosY, sinY, 0.98f, -0.02f, 0.12f, 0.46f, 0.28f, 0.36f,
             VK_TEX_STONE, VkStoneTint(VK_TINT_BLEACHED));
    // Pyramid of cast bronze ingots (thỏi đồng)
    for (int row = 0; row < 3; ++row) {
        VkBoxTex(origin, cosY, sinY, 0.28f + (float)row * 0.22f, 0.0f, 0.48f,
                 0.18f, 0.12f, 0.42f, VK_TEX_BRONZE_PATINA, bronzeIngot);
    }
    for (int row = 0; row < 2; ++row) {
        VkBoxTex(origin, cosY, sinY, 0.39f + (float)row * 0.22f, 0.12f, 0.48f,
                 0.18f, 0.12f, 0.42f, VK_TEX_BRONZE_PATINA, bronzeIngot);
    }
    // Charcoal basket
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.98f, 0.0f, 0.55f}),
                             0.34f, 0.26f, 0.44f, 8, VkTint((Color){124, 106, 78, 255}));
    VillageBake_EmitCylinder(VkLocalToWorld(origin, cosY, sinY, (Vector3){-0.98f, 0.40f, 0.55f}),
                             0.28f, 0.28f, 0.08f, 8, VkTint(slagDark));
}

void VillageKit_DrawOreCart(Vector3 origin, float yawDeg, bool loaded, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    (void)seed;
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const Color wheelRim = {72, 74, 72, 255};
    // Axle + two iron-rimmed timber spoked wheels
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.78f, 0.46f, 0.0f}, (Vector3){0.78f, 0.46f, 0.0f},
                0.055f, 0.055f, kVkWoodDark);
    for (int side = -1; side <= 1; side += 2) {
        const float wx = (float)side * 0.72f;
        for (int s = 0; s < 10; ++s) {
            const float a0 = (float)s * (2.0f * PI / 10.0f);
            const float a1 = (float)(s + 1) * (2.0f * PI / 10.0f);
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){wx, 0.46f + sinf(a0) * 0.44f, cosf(a0) * 0.44f},
                        (Vector3){wx, 0.46f + sinf(a1) * 0.44f, cosf(a1) * 0.44f},
                        0.048f, 0.048f, wheelRim);
        }
        for (int sp = 0; sp < 4; ++sp) {
            const float a = (float)sp * (PI * 0.25f);
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){wx, 0.46f - sinf(a) * 0.42f, -cosf(a) * 0.42f},
                        (Vector3){wx, 0.46f + sinf(a) * 0.42f,  cosf(a) * 0.42f},
                        0.032f, 0.032f, kVkWood);
        }
    }
    // Planked wagon bed, slatted sideboards & front draft shafts
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.50f, 0.0f, 1.24f, 0.10f, 2.05f, VK_TEX_PLANK, kVkWoodDark);
    for (int side = -1; side <= 1; side += 2) {
        VkBoxTex(origin, cosY, sinY, (float)side * 0.58f, 0.60f, 0.0f, 0.08f, 0.42f, 2.02f, VK_TEX_PLANK, kVkWood);
        VkPostLocal(origin, cosY, sinY,
                    (Vector3){(float)side * 0.46f, 0.52f, 1.00f},
                    (Vector3){(float)side * 0.42f, 0.28f, 2.25f},
                    0.05f, 0.045f, kVkWoodDark);
    }
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.60f, -0.97f, 1.16f, 0.42f, 0.08f, VK_TEX_PLANK, kVkWood);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.60f,  0.97f, 1.16f, 0.42f, 0.08f, VK_TEX_PLANK, kVkWood);
    if (loaded) {
        // Dark metallic ore chunks + cast bronze ingots
        for (int i = 0; i < 4; ++i) {
            const float ox = (i % 2 == 0) ? -0.26f : 0.22f;
            const float oz = (i < 2) ? -0.35f : 0.20f;
            VillageBake_EmitSphereEx(VkLocalToWorld(origin, cosY, sinY, (Vector3){ox, 0.78f, oz}),
                                     0.28f, 5, 6, VkTint((Color){64, 66, 68, 255}));
        }
        VkBoxTex(origin, cosY, sinY, -0.18f, 0.62f, 0.58f, 0.22f, 0.14f, 0.46f,
                 VK_TEX_BRONZE_PATINA, (Color){164, 144, 96, 255});
        VkBoxTex(origin, cosY, sinY,  0.14f, 0.62f, 0.58f, 0.22f, 0.14f, 0.46f,
                 VK_TEX_BRONZE_PATINA, (Color){164, 144, 96, 255});
    }
}

void VillageKit_DrawHarborHoist(Vector3 origin, float yawDeg, float height, unsigned int seed)
{
    if (!s_ready) VillageKit_Init();
    (void)seed;
    const float h = fmaxf(height, 4.2f);
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    const Color bronzeWheel = {152, 138, 92, 255};
    // Dressed stone ballast plinth anchoring the A-frame hoist
    VkBoxTex(origin, cosY, sinY, 0.0f, -0.08f, -0.65f, 3.2f, 0.34f, 2.2f,
             VK_TEX_STONE, VkStoneTint(VK_TINT_DARK));
    // Rear anchor struts & forward-leaning A-frame boom reaching toward +Z
    const Vector3 apex = {0.0f, h, 1.85f};
    for (int side = -1; side <= 1; side += 2) {
        const float sx = (float)side * 1.25f;
        VkPostLocal(origin, cosY, sinY, (Vector3){sx, 0.22f, -0.15f}, apex, 0.13f, 0.095f, kVkWoodDark);
        VkPostLocal(origin, cosY, sinY, (Vector3){sx, 0.22f, -1.45f},
                    (Vector3){sx * 0.25f, h * 0.80f, 1.15f}, 0.095f, 0.08f, kVkWood);
    }
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.85f, h * 0.36f, 0.48f},
                (Vector3){ 0.85f, h * 0.36f, 0.48f}, 0.08f, 0.08f, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.46f, h * 0.68f, 1.14f},
                (Vector3){ 0.46f, h * 0.68f, 1.14f}, 0.07f, 0.07f, kVkWood);
    // Winch drum with bronze end caps at rear base
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.15f, 0.92f, -0.85f},
                (Vector3){ 1.15f, 0.92f, -0.85f}, 0.16f, 0.16f, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.18f, 0.92f, -0.85f},
                (Vector3){-1.08f, 0.92f, -0.85f}, 0.24f, 0.24f, bronzeWheel);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 1.08f, 0.92f, -0.85f},
                (Vector3){ 1.18f, 0.92f, -0.85f}, 0.24f, 0.24f, bronzeWheel);
    // Cast-bronze pulley wheel at apex + rope line + suspended cargo crate
    VkPostLocal(origin, cosY, sinY, (Vector3){-0.08f, h - 0.18f, 1.85f},
                (Vector3){ 0.08f, h - 0.18f, 1.85f}, 0.28f, 0.28f, bronzeWheel);
    VkPostLocal(origin, cosY, sinY, (Vector3){0.0f, 1.04f, -0.85f},
                (Vector3){0.0f, h - 0.18f, 1.85f}, 0.025f, 0.025f, kVkRopeDark);
    const float crateY = h * 0.36f;
    VkPostLocal(origin, cosY, sinY, (Vector3){0.0f, h - 0.18f, 1.85f},
                (Vector3){0.0f, crateY + 0.85f, 1.85f}, 0.025f, 0.025f, kVkRopeDark);
    VkBoxTex(origin, cosY, sinY, 0.0f, crateY, 1.85f, 1.05f, 0.82f, 1.05f, VK_TEX_PLANK, kVkWoodLight);
    VkBoxTex(origin, cosY, sinY, 0.0f, crateY + 0.82f, 1.85f, 0.92f, 0.06f, 0.92f, VK_TEX_BRONZE_PATINA, bronzeWheel);
}

// -----------------------------------------------------------------------------
// Shared Texture Accessors & Low-Level Architectural Primitives
// -----------------------------------------------------------------------------

Texture2D VillageKit_GetTexture(VillageKitTexId id)
{
    if (!s_ready) VillageKit_Init();
    if (id < 0 || id >= VK_TEX_COUNT) return (Texture2D){0};
    return s_tex[id];
}

float VillageKit_GetArchTexMeters(VillageKitTexId id)
{
    if (id < 0 || id >= VK_TEX_COUNT) return 1.0f;
    return kVkArchTexMeters[id];
}

static const Color kVkArchWood    = { 93,  65,  49, 255 };
static const Color kVkArchWoodCut = {141, 106,  72, 255 };
static const Color kVkArchWattle  = {153, 126,  86, 255 };
static const Color kVkArchThatch  = {118, 115,  71, 255 };
static const Color kVkArchStone   = {107, 111,  97, 255 };
static const Color kVkArchBamboo  = {108, 128,  63, 255 };

static float VkArchUnitHash(uint32_t value)
{
    value ^= value >> 16;
    value *= 0x7feb352du;
    value ^= value >> 15;
    value *= 0x846ca68bu;
    value ^= value >> 16;
    return (float)(value & 0xffffffu) / 16777216.0f;
}

static Color VkArchFaceTint(Color tint, Vector3 normal)
{
    return VkShadeFace(tint, normal);
}

Color VillageKit_FaceTint(Color tint, Vector3 normal)
{
    return VkArchFaceTint(tint, normal);
}

static void VkArchTexVert(Vector3 p, int axis, float inv, float offset)
{
    const float u = (axis == 1 ? p.z : p.x) * inv;
    const float v = (axis == 2 ? p.z : p.y) * inv;
    rlTexCoord2f(u + offset, v);
    rlVertex3f(p.x, p.y, p.z);
}

void VillageKit_DrawTexBox(VillageKitTexId tex, float x, float y, float z, float w, float h, float d, Color tint)
{
    if (!s_ready) VillageKit_Init();
    if (tex < 0 || tex >= VK_TEX_COUNT || !(w > 0 && h > 0 && d > 0)) return;
    const float x0 = x - w * 0.5f, x1 = x + w * 0.5f, y0 = y, y1 = y + h, z0 = z - d * 0.5f, z1 = z + d * 0.5f;
    const float inv = 1.0f / kVkArchTexMeters[tex];
    const float offset = (tex == VK_TEX_WALL) ? 0.71f * sinf(x * 2.14f + z * 3.29f) : 0.0f;
    const Vector3 f[5][4] = {
        {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}},
        {{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}},
        {{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}},
        {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}},
        {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}},
    };
    static const int axes[5] = {0, 0, 1, 1, 2};
    static const Vector3 normals[5] = {{0, 0, 1}, {0, 0, -1}, {1, 0, 0}, {-1, 0, 0}, {0, 1, 0}};
    if (VillageBake_IsActive()) {
        const Texture2D texObj = s_ctx.shadowPass ? (Texture2D){0} : s_tex[tex];
        for (int i = 0; i < 5; ++i) {
            Color c0 = WHITE, c1 = WHITE;
            if (!s_ctx.shadowPass) {
                const Color face = VkArchFaceTint(tint, normals[i]);
                c1 = face;
                c0 = (tex == VK_TEX_WALL && i != 4) ? ColorBrightness(face, -0.09f) : face;
            }
            const int axis = axes[i];
            Vector2 uv[4];
            for (int k = 0; k < 4; ++k) {
                uv[k] = (Vector2){
                    (axis == 1 ? f[i][k].z : f[i][k].x) * inv + offset,
                    (axis == 2 ? f[i][k].z : f[i][k].y) * inv,
                };
            }
            VillageBake_EmitQuad(texObj, c1.a < 255,
                                 f[i][0], uv[0], c0, f[i][1], uv[1], c0,
                                 f[i][2], uv[2], c1, f[i][3], uv[3], c1);
        }
        return;
    }
    rlCheckRenderBatchLimit(20);
    rlSetTexture(s_ctx.shadowPass ? 0u : s_tex[tex].id);
    rlBegin(RL_QUADS);
    if (s_ctx.shadowPass) {
        rlColor4ub(255,255,255,255);
        for (int i = 0; i < 5; ++i)
            for (int k = 0; k < 4; ++k)
                rlVertex3f(f[i][k].x, f[i][k].y, f[i][k].z);
    } else {
        for (int i = 0; i < 5; ++i) {
            const Color face = VkArchFaceTint(tint, normals[i]);
            for (int k = 0; k < 4; ++k) {
                const Color tone = (tex == VK_TEX_WALL && k < 2 && i != 4) ? ColorBrightness(face, -0.09f) : face;
                rlColor4ub(tone.r, tone.g, tone.b, tone.a);
                VkArchTexVert(f[i][k], axes[i], inv, offset);
            }
        }
    }
    rlEnd();
    if (!s_ctx.shadowPass) rlSetTexture(0);
}

static void VkArchBox(float x, float y, float z, float w, float h, float d, Color color)
{
    int tex = -1;
    if (ColorIsEqual(color, kVkArchWattle)) tex = VK_TEX_WALL;
    else if (ColorIsEqual(color, kVkArchWood) || ColorIsEqual(color, kVkArchWoodCut)) tex = VK_TEX_PLANK;
    if (tex >= 0 && s_tex[tex].id != 0) {
        const Color base = (tex == VK_TEX_WALL) ? (Color){212, 206, 196, 255}
                         : ColorIsEqual(color, kVkArchWoodCut) ? (Color){184, 158, 128, 255}
                         : (Color){142, 112, 88, 255};
        VillageKit_DrawTexBox((VillageKitTexId)tex, x, y, z, w, h, d, VkTint(base));
        return;
    }
    VillageBake_EmitCube((Vector3){x, y + h * 0.5f, z}, w, h, d, VkTint(color));
}

static void VkArchPost(Vector3 a, Vector3 b, float bottom, float top, Color color)
{
    VillageBake_EmitCylinderEx(a, b, bottom, top, 7, VkTint(color));
}

void VillageKit_DrawFinishBox(VillageKitTexId tex, float x, float y, float z, float w, float h, float d,
                              Color tint, Color fallback)
{
    if (!s_ready) VillageKit_Init();
    if (tex >= 0 && tex < VK_TEX_COUNT && s_tex[tex].id)
        VillageKit_DrawTexBox(tex, x, y, z, w, h, d, VkTint(tint));
    else
        VkArchBox(x, y, z, w, h, d, fallback);
}

void VillageKit_DrawStoneRun(float x0, float z0, float x1, float z1, float groundY)
{
    if (!s_ready) VillageKit_Init();
    const float len = hypotf(x1 - x0, z1 - z0);
    if (len < 0.2f) return;
    const int n = (int)ceilf(len / 0.55f);
    for (int i = 0; i < n; ++i) {
        const float t = (i + 0.5f) / n;
        const unsigned h = (unsigned)(i * 2654435761u + (uint32_t)(int32_t)(x0 * 31.0f) * 97u + (uint32_t)(int32_t)(z0 * 17.0f) * 193u);
        const float jit = (float)(h % 100u) / 100.0f;
        const float height = 0.22f + 0.12f * jit;
        const float cell = len / n;
        const bool alongX = fabsf(x1 - x0) > fabsf(z1 - z0);
        const float cx = x0 + (x1 - x0) * t, cz = z0 + (z1 - z0) * t;
        const float tone = -0.18f + 0.30f * (float)((h >> 8) % 100u) / 100.0f;
        VkArchBox(cx, groundY - 0.04f, cz, alongX ? cell * 0.96f : 0.30f + 0.04f * jit, height + 0.04f,
                  alongX ? 0.30f + 0.04f * jit : cell * 0.96f, ColorBrightness(kVkArchStone, tone));
    }
}

void VillageKit_DrawPlinthRing(float x, float z, float w, float d, float groundY, float doorLeft, float doorRight)
{
    const float xm = x - w * 0.5f - 0.04f, xp = x + w * 0.5f + 0.04f;
    const float zm = z - d * 0.5f - 0.04f, zp = z + d * 0.5f + 0.04f;
    VillageKit_DrawStoneRun(xm, zm, xp, zm, groundY);
    VillageKit_DrawStoneRun(xm, zm, xm, zp, groundY);
    VillageKit_DrawStoneRun(xp, zm, xp, zp, groundY);
    if (doorRight > doorLeft) {
        VillageKit_DrawStoneRun(xm, zp, doorLeft, zp, groundY);
        VillageKit_DrawStoneRun(doorRight, zp, xp, zp, groundY);
    } else {
        VillageKit_DrawStoneRun(xm, zp, xp, zp, groundY);
    }
}

void VillageKit_DrawCornerPosts(float x, float z, float w, float d, float h, float groundY)
{
    if (!s_ready) VillageKit_Init();
    const float xs[2] = {x - w * 0.5f, x + w * 0.5f}, zs[2] = {z - d * 0.5f, z + d * 0.5f};
    for (int i = 0; i < 2; ++i) {
        for (int j = 0; j < 2; ++j) {
            VkArchBox(xs[i], groundY, zs[j], 0.24f, h + 0.14f, 0.24f, kVkArchWood);
            VkArchBox(xs[i], groundY + h + 0.14f, zs[j], 0.30f, 0.07f, 0.30f, kVkArchWoodCut);
        }
    }
}

void VillageKit_DrawWattleWall(float x, float z, float w, float d, float h, float groundY, MapSolidColliderSet *solids)
{
    if (!(w > 0 && d > 0 && h > 0)) return;
    if (solids) {
        MapProp_AddSolidCollider(solids, x, z, w * 0.5f, d * 0.5f, groundY + h, false);
        return;
    }
    if (!s_ready) VillageKit_Init();

    const bool alongX = w >= d;
    const float span = alongX ? w : d;
    const float thickness = alongX ? d : w;
    const int bays = (int)ceilf(span / 2.65f);
    const float bay = span / bays;
    const float base = fminf(h * 0.25f, 0.27f);
    const float head = fminf(h * 0.18f, 0.18f);
    for (int i = 0; i < bays; ++i) {
        const float offset = (i + 0.5f) * bay - span * 0.5f;
        const float px = x + (alongX ? offset : 0.0f);
        const float pz = z + (alongX ? 0.0f : offset);
        const float variation = VkArchUnitHash((uint32_t)(int32_t)(x * 17.0f + z * 29.0f) + 31u * (uint32_t)i);
        const Color clay = ColorLerp((Color){168, 164, 156, 255}, (Color){194, 190, 180, 255}, variation);
        const float pw = alongX ? bay : thickness;
        const float pd = alongX ? thickness : bay;
        VillageKit_DrawFinishBox(VK_TEX_WALL, px, groundY + base, pz, pw, h - base - head, pd, clay, kVkArchWattle);
    }
    const float lower = thickness + 0.055f;
    VkArchBox(x, groundY, z, alongX ? w : lower, base, alongX ? lower : d, kVkArchWood);
    VkArchBox(x, groundY + h - head, z, alongX ? w : lower, head, alongX ? lower : d, kVkArchWoodCut);
    for (int i = 0; i <= bays; ++i) {
        const float t = bay * i - span * 0.5f;
        const float post = (i == 0 || i == bays) ? 0.12f : 0.16f;
        VkArchBox(x + (alongX ? t : 0.0f), groundY + base, z + (alongX ? 0.0f : t),
                  alongX ? post : lower + 0.018f, h - base, alongX ? lower + 0.018f : post, kVkArchWood);
    }
}

void VillageKit_DrawUtilityWalls(float x, float z, float w, float d, float h, float groundY)
{
    VillageKit_DrawWattleWall(x, z - d * 0.5f, w, 0.18f, h, groundY, NULL);
    VillageKit_DrawWattleWall(x, z + d * 0.5f, w, 0.18f, h, groundY, NULL);
    VillageKit_DrawWattleWall(x - w * 0.5f, z, 0.18f, d, h, groundY, NULL);
    VillageKit_DrawWattleWall(x + w * 0.5f, z, 0.18f, d, h, groundY, NULL);
    VillageKit_DrawPlinthRing(x, z, w, d, groundY, 0.0f, 0.0f);
    VillageKit_DrawCornerPosts(x, z, w, d, h, groundY);
}

void VillageKit_DrawTimberColumn(float x, float base, float z, float top, float radius)
{
    if (!s_ready) VillageKit_Init();
    const float pad = radius * 2.6f;
    VillageKit_DrawFinishBox(VK_TEX_STONE, x, base, z, pad, 0.13f, pad, (Color){159, 157, 144, 255}, kVkArchStone);

    const int sides = 12;
    const float low = base + 0.12f, high = top - 0.10f;
    const float circumference = 2.0f * PI * radius;
    const Color timber = VkTint(s_tex[VK_TEX_PLANK].id ? (Color){168, 138, 111, 255} : kVkArchWood);
    const float scale = 1.0f / kVkArchTexMeters[VK_TEX_PLANK];
    const float lower = (high - low) * scale;
    if (VillageBake_IsActive()) {
        const Texture2D texObj = s_ctx.shadowPass ? (Texture2D){0} : s_tex[VK_TEX_PLANK];
        for (int i = 0; i < sides; ++i) {
            const float u0 = (float)i / sides, u1 = (float)(i + 1) / sides;
            const Vector2 a = {cosf(2.0f * PI * u0), sinf(2.0f * PI * u0)};
            const Vector2 b = {cosf(2.0f * PI * u1), sinf(2.0f * PI * u1)};
            const Vector3 normal = Vector3Normalize((Vector3){a.x + b.x, 0, a.y + b.y});
            const Color face = VkArchFaceTint(timber, normal);
            const Color foot = ColorBrightness(face, -0.08f);
            const float start = u0 * circumference * scale, end = u1 * circumference * scale;
            VillageBake_EmitQuad(
                texObj, false,
                (Vector3){x + radius * a.x, low, z + radius * a.y}, (Vector2){start, lower}, foot,
                (Vector3){x + radius * 0.81f * a.x, high, z + radius * 0.81f * a.y}, (Vector2){start, 0.0f}, face,
                (Vector3){x + radius * 0.81f * b.x, high, z + radius * 0.81f * b.y}, (Vector2){end, 0.0f}, face,
                (Vector3){x + radius * b.x, low, z + radius * b.y}, (Vector2){end, lower}, foot);
        }
        VkArchBox(x, top - 0.20f, z, pad * 0.92f, 0.16f, pad * 0.85f, kVkArchWoodCut);
        return;
    }
    rlCheckRenderBatchLimit(4 * sides);
    if (!s_ctx.shadowPass) rlSetTexture(s_tex[VK_TEX_PLANK].id);
    rlBegin(RL_QUADS);
    for (int i = 0; i < sides; ++i) {
        const float u0 = (float)i / sides, u1 = (float)(i + 1) / sides;
        const Vector2 a = {cosf(2.0f * PI * u0), sinf(2.0f * PI * u0)};
        const Vector2 b = {cosf(2.0f * PI * u1), sinf(2.0f * PI * u1)};
        const Vector3 normal = Vector3Normalize((Vector3){a.x + b.x, 0, a.y + b.y});
        const Color face = VkArchFaceTint(timber, normal);
        const float start = u0 * circumference * scale, end = u1 * circumference * scale;
        const Color foot = ColorBrightness(face, -0.08f);
        rlColor4ub(foot.r, foot.g, foot.b, foot.a);
        rlTexCoord2f(start, lower);
        rlVertex3f(x + radius * a.x, low, z + radius * a.y);
        rlColor4ub(face.r, face.g, face.b, face.a);
        rlTexCoord2f(start, 0.0f);
        rlVertex3f(x + radius * 0.81f * a.x, high, z + radius * 0.81f * a.y);
        rlTexCoord2f(end, 0.0f);
        rlVertex3f(x + radius * 0.81f * b.x, high, z + radius * 0.81f * b.y);
        rlColor4ub(foot.r, foot.g, foot.b, foot.a);
        rlTexCoord2f(end, lower);
        rlVertex3f(x + radius * b.x, low, z + radius * b.y);
    }
    rlEnd();
    if (!s_ctx.shadowPass) rlSetTexture(0);
    VkArchBox(x, top - 0.20f, z, pad * 0.92f, 0.16f, pad * 0.85f, kVkArchWoodCut);
}

static Vector3 VkRoofPoint(VkRoofPatch patch, float u, float t, float lap)
{
    const Vector3 eave = Vector3Lerp(patch.a, patch.b, u);
    const Vector3 ridge = Vector3Lerp(patch.topA, patch.topB, u);
    Vector3 point = Vector3Lerp(eave, ridge, t);
    const float end = 1.0f - 4.0f * u * (1.0f - u);
    point.y += patch.pitchCurve * patch.rise * (t * t - t);
    point.y += patch.cornerLift * end * end * (1.0f - t) * (1.0f - t);
    point.y += lap * patch.courseDepth * (0.35f + 0.65f * 4.0f * u * (1.0f - u));
    return point;
}

static int VkRoofCols(VkRoofPatch patch, bool near)
{
    // The surface is curved across U only at the lifted corners. Texture supplies
    // the fine courses; geometry samples the actual silhouette instead.
    if (!near) return patch.cornerLift > 0.12f ? 4 : 2;
    return patch.cornerLift > 0.12f ? 6 : (patch.courseDepth == 0.0f ? 2 : 4);
}

static void VkRoofFace(VkRoofPatch patch, VillageKitTexId tex, Color tint, bool near, float underside)
{
    const float width = Vector3Distance(patch.a, patch.b);
    if (!(width > 1e-5f)) return;
    const float inv = 1.0f / kVkArchTexMeters[tex];
    const Vector3 axis=Vector3Scale(Vector3Subtract(patch.b,patch.a),1.0f/width);
    const float slope = Vector3Distance(Vector3Lerp(patch.a,patch.b,0.5f),Vector3Lerp(patch.topA,patch.topB,0.5f));
    const int cols = VkRoofCols(patch,near);
    const int rows = (int)Clamp((float)patch.rows,1.0f,24.0f);
    const bool shadow = s_ctx.shadowPass;
    const Texture2D texture = shadow ? (Texture2D){0} : s_tex[tex];
    Vector3 grid[2][7]; Vector2 uv[2][7];
    for (int row=0; row<=rows; ++row) {
        int cur=row&1, prev=cur^1;
        float t=(float)row/rows;
        float lap=(row==0 || row==rows) ? 0.0f : (row%2==0?0.35f:1.0f);
        for (int col=0; col<=cols; ++col) {
            float u=(float)col/cols;
            grid[cur][col]=VkRoofPoint(patch,u,t,lap*4.0f*u*(1.0f-u));
            grid[cur][col].y-=underside;
            // Project the roof width onto the eave axis to avoid a stretched hip apex.
            uv[cur][col]=(Vector2){Vector3DotProduct(Vector3Subtract(grid[cur][col],patch.a),axis)*inv,(1.0f-t)*slope*inv};
        }
        if (!row) continue;
        // Layered thatch bundle shading: darker weathered underside under each overlapping lap
        // and aged patina along the lower drip edge + ridge crest.
        const bool isThatchCourses = (tex == VK_TEX_THATCH && patch.courseDepth > 0.01f && underside <= 0.0f);
        const float lapCrease = isThatchCourses ? ((row % 2 == 0) ? -0.10f : 0.04f) : 0.0f;
        const float dripPatina = isThatchCourses ? ((row == 1) ? -0.12f : (row == rows ? -0.07f : 0.0f)) : 0.0f;
        Color tone=shadow?WHITE:ColorBrightness(tint,(VkArchUnitHash((uint32_t)row+430u)-0.5f)*(near?0.075f:0.030f)+lapCrease+dripPatina);
        Color toneLow = (isThatchCourses && !shadow) ? ColorBrightness(tone, -0.12f) : tone;
        if (!s_bake.active) { rlCheckRenderBatchLimit(cols*6); rlSetTexture(texture.id); rlBegin(RL_TRIANGLES); rlColor4ub(tone.r,tone.g,tone.b,tone.a); }
        for (int col=0;col<cols;++col) {
            Vector3 a=grid[prev][col], b=grid[prev][col+1], c=grid[cur][col+1], d=grid[cur][col];
            Vector2 ta=uv[prev][col], tb=uv[prev][col+1], tc=uv[cur][col+1], td=uv[cur][col];
            Color ca=toneLow, cb=toneLow, cc=tone, cd=tone;
            if (underside>0) { Vector3 tmp=a;a=d;d=tmp;tmp=b;b=c;c=tmp; Vector2 v=ta;ta=td;td=v;v=tb;tb=tc;tc=v; ca=tone; cb=tone; cc=tone; cd=tone; }
            const bool first=Vector3DistanceSqr(a,b)>=1e-10f, second=Vector3DistanceSqr(c,d)>=1e-10f;
            if (s_bake.active) {
                if(first && second) VillageBake_EmitQuad(texture,false,a,ta,ca,b,tb,cb,c,tc,cc,d,td,cd);
                else if(first) VillageBake_EmitTri(texture,false,a,ta,ca,b,tb,cb,c,tc,cc);
                else if(second) VillageBake_EmitTri(texture,false,a,ta,ca,c,tc,cc,d,td,cd);
            } else {
                const Vector3 pts[6]={a,b,c,a,c,d}; const Vector2 uvv[6]={ta,tb,tc,ta,tc,td};
                Vector3 normal=Vector3Normalize(Vector3CrossProduct(Vector3Subtract(first?b:c,a),Vector3Subtract(first?c:d,a)));
                rlNormal3f(normal.x,normal.y,normal.z);
                for(int k=0;k<6;++k){ if((k<3&&!first)||(k>=3&&!second)) continue; rlTexCoord2f(uvv[k].x,uvv[k].y); rlVertex3f(pts[k].x,pts[k].y,pts[k].z); }
            }
        }
        if(!s_bake.active){rlEnd();rlSetTexture(0);}
    }
}

static void VkRoofEave(VkRoofPatch patch, VillageKitTexId tex, float thickness, Color tint, bool near)
{
    const float width = Vector3Distance(patch.a, patch.b);
    if (!(width > 1e-5f) || !(thickness > 0)) return;
    const bool shaggyThatch = (tex == VK_TEX_THATCH && near);
    const int count = shaggyThatch ? (int)Clamp(ceilf(width / 0.55f), 4.0f, 22.0f) : VkRoofCols(patch, near);
    const float scale = 1.0f / kVkArchTexMeters[tex];
    const uint32_t eaveSeed = (uint32_t)(int32_t)(patch.a.x * 37.0f + patch.a.z * 71.0f);
    if (VillageBake_IsActive()) {
        const Texture2D texObj = s_ctx.shadowPass ? (Texture2D){0} : s_tex[tex];
        for (int i = 0; i < count; ++i) {
            const float u = (float)i / count, next = (float)(i + 1) / count;
            Vector3 a = VkRoofPoint(patch, u, 0.0f, 0.0f);
            Vector3 b = VkRoofPoint(patch, next, 0.0f, 0.0f);
            const float tA = shaggyThatch ? thickness * (0.86f + 0.30f * VkArchUnitHash(eaveSeed + (uint32_t)i * 19u)) : thickness;
            const float tB = shaggyThatch ? thickness * (0.86f + 0.30f * VkArchUnitHash(eaveSeed + (uint32_t)(i + 1) * 19u)) : thickness;
            Vector3 aLow = {a.x, a.y - tA, a.z};
            Vector3 bLow = {b.x, b.y - tB, b.z};
            Color eaveBot = s_ctx.shadowPass ? tint : ColorBrightness(tint, shaggyThatch ? -0.16f : 0.0f);
            VillageBake_EmitQuad(
                texObj, false,
                b, (Vector2){next * width * scale, 0.0f}, tint,
                a, (Vector2){u * width * scale, 0.0f}, tint,
                aLow, (Vector2){u * width * scale, tA * scale}, eaveBot,
                bLow, (Vector2){next * width * scale, tB * scale}, eaveBot);
        }
        return;
    }
    rlCheckRenderBatchLimit(4 * count);
    if (!s_ctx.shadowPass) rlSetTexture(s_tex[tex].id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);
    for (int i = 0; i < count; ++i) {
        const float u = (float)i / count, next = (float)(i + 1) / count;
        Vector3 a = VkRoofPoint(patch, u, 0.0f, 0.0f);
        Vector3 b = VkRoofPoint(patch, next, 0.0f, 0.0f);
        rlTexCoord2f(next * width * scale, 0.0f); rlVertex3f(b.x, b.y, b.z);
        rlTexCoord2f(u * width * scale, 0.0f);    rlVertex3f(a.x, a.y, a.z);
        a.y -= thickness;
        b.y -= thickness;
        rlTexCoord2f(u * width * scale, thickness * scale);    rlVertex3f(a.x, a.y, a.z);
        rlTexCoord2f(next * width * scale, thickness * scale); rlVertex3f(b.x, b.y, b.z);
    }
    rlEnd();
    if (!s_ctx.shadowPass) rlSetTexture(0);
}

void VillageKit_DrawHippedRoof(float x, float y, float z, float w, float d, float rise,
                               VillageHipRoofStyle style, Vector3 eye)
{
    if (!s_ready) VillageKit_Init();
    if (!(w > 0 && d > 0 && rise > 0)) return;
    const bool near = VillageBake_IsActive() ? true
                    : (Vector3DistanceSqr(eye, (Vector3){x, y, z}) < 95.0f * 95.0f);
    const bool home = (style == VK_HIP_ROOF_HOME);
    const bool thatch = (style == VK_HIP_ROOF_THATCH || home);
    const VillageKitTexId tex = thatch ? VK_TEX_THATCH :
        (s_tex[VK_TEX_TILE_NOSE].id ? VK_TEX_TILE_NOSE : VK_TEX_TILE);
    const Color base = thatch ? (Color){194, 186, 172, 255} : (Color){214, 208, 200, 255};
    const Color ridgeColor = thatch ? (Color){114, 96, 68, 255} : (Color){76, 68, 60, 255};
    const float hip = w * (style == VK_HIP_ROOF_DINH ? 0.36f : home ? 0.45f : 0.39f);
    const float lift = style == VK_HIP_ROOF_DINH ? 0.46f : thatch ? 0.035f : 0.10f;
    const float curve = style == VK_HIP_ROOF_DINH ? 0.50f : home ? -0.46f : thatch ? -0.22f : 0.24f;
    const float thickness = home ? 0.29f : thatch ? 0.23f : 0.13f;
    const Vector3 ridgeL = {x - hip, y + rise, z}, ridgeR = {x + hip, y + rise, z};
    const Vector3 corners[] = {
        {x - w * 0.5f, y, z + d * 0.5f}, {x + w * 0.5f, y, z + d * 0.5f},
        {x + w * 0.5f, y, z - d * 0.5f}, {x - w * 0.5f, y, z - d * 0.5f},
    };
    const Vector3 ridges[] = {ridgeL, ridgeR, ridgeR, ridgeL};
    for (int side = 0; side < 4; ++side) {
        const int next = (side + 1) % 4;
        const VkRoofPatch patch = {corners[side], corners[next], ridges[side], ridges[next],
                                   rise, lift, curve, near ? (thatch ? 0.065f : 0.028f) : 0.0f, near ? 12 : 5};
        const Color surface = s_tex[tex].id ? base : thatch ? kVkArchThatch : ridgeColor;
        const float shade = 0.0f;
        VkRoofFace(patch, tex, VkTint(ColorBrightness(surface, shade)), near, 0.0f);
        if (!s_ctx.shadowPass && (VillageBake_IsActive() || eye.y <= y + rise) && near)
            VkRoofFace(patch, VK_TEX_PLANK, VkTint((Color){118, 97, 78, 255}), near, thickness);
        VkRoofEave(patch, tex, thickness, VkTint(ColorBrightness(surface, shade - 0.21f)), near);
        if (style == VK_HIP_ROOF_DINH) {
            Vector3 a = VkRoofPoint(patch, 0.0f, 0.0f, 0.0f);
            for (int i = 1; i <= patch.rows; ++i) {
                const Vector3 b = VkRoofPoint(patch, 0.0f, (float)i / patch.rows, 0.0f);
                VkArchPost(a, b, 0.080f, 0.075f, ridgeColor);
                a = b;
            }
        }
        if (near && (side == 0 || side == 2)) {
            const int rafters = (int)Clamp(ceilf(w / 0.76f),1.0f,48.0f);
            for (int i = 1; i < rafters; ++i) {
                Vector3 tail = VkRoofPoint(patch, (float)i / rafters, 0.035f, 0.0f);
                VkArchBox(tail.x, tail.y - thickness - 0.13f, tail.z, 0.10f, 0.14f, 0.44f, kVkArchWoodCut);
            }
        }
    }
    const int caps = !thatch && near ? (int)Clamp(ceilf(2.0f * hip / 1.25f),1.0f,24.0f) : 1;
    for (int i = 0; i < caps; ++i) {
        Vector3 a = Vector3Lerp(ridgeL, ridgeR, (float)i / caps);
        Vector3 b = Vector3Lerp(ridgeL, ridgeR, (float)(i + 1) / caps);
        b.x += i + 1 < caps ? 0.018f : 0.0f;
        VkArchPost(a, b, thatch ? 0.12f : 0.13f, thatch ? 0.12f : 0.11f, ridgeColor);
    }
    if (style == VK_HIP_ROOF_DINH) {
        for (int side = -1; side <= 1; side += 2) {
            const float end = x + side * hip;
            const Vector3 a = {end, y + rise, z};
            const Vector3 b = {end + side * 0.28f, y + rise + 0.04f, z};
            const Vector3 c = {end + side * 0.48f, y + rise + 0.19f, z};
            VkArchPost(a, b, 0.15f, 0.11f, ridgeColor);
            VkArchPost(b, c, 0.11f, 0.055f, ridgeColor);
        }
    }
}

void VillageKit_DrawRoofAwning(Vector3 eaveLeft, Vector3 eaveRight, Vector3 ridgeLeft, Vector3 ridgeRight,
                               float cornerLift, float pitchCurve, float courseDepth, int rows,
                               VillageKitTexId tex, float thickness, Color surfaceTint, Color fallbackColor,
                               Vector3 eye)
{
    if (!s_ready) VillageKit_Init();
    if (tex < 0 || tex >= VK_TEX_COUNT) tex = VK_TEX_TILE;
    const Vector3 mid = Vector3Lerp(eaveLeft, eaveRight, 0.5f);
    const float rise = ridgeLeft.y - eaveLeft.y;
    const VkRoofPatch patch = {eaveLeft, eaveRight, ridgeLeft, ridgeRight,
                               rise, cornerLift, pitchCurve, courseDepth, rows > 0 ? rows : 7};
    const bool near = VillageBake_IsActive() ? true : (Vector3DistanceSqr(eye, mid) < 95.0f * 95.0f);
    const Color surface = s_tex[tex].id ? surfaceTint : fallbackColor;
    VkRoofFace(patch, tex, VkTint(surface), near, 0.0f);
    VkRoofEave(patch, tex, thickness, VkTint(ColorBrightness(surface, -0.20f)), near);
    if (!s_ctx.shadowPass && (VillageBake_IsActive() || eye.y < eaveLeft.y + 0.43f))
        VkRoofFace(patch, VK_TEX_PLANK, VkTint((Color){108, 91, 73, 255}), near, thickness);
}

bool VillageKit_PointInsideHall(const VillageHallSpec *hall, Vector3 pos)
{
    if (!hall) return false;
    return fabsf(pos.x - hall->x) < hall->width * 0.5f + 0.9f &&
           fabsf(pos.z - hall->z) < hall->depth * 0.5f + 1.0f;
}

void VillageKit_AddWalkableHallSolids(MapSolidColliderSet *solids, const VillageHallSpec *hall)
{
    if (!solids || !hall) return;
    const float xm = hall->x - hall->width * 0.5f;
    const float xp = hall->x + hall->width * 0.5f;
    const float zm = hall->z - hall->depth * 0.5f;
    const float zp = hall->z + hall->depth * 0.5f;
    const float doorLeft = hall->doorX - hall->doorWidth * 0.5f;
    const float doorRight = hall->doorX + hall->doorWidth * 0.5f;
    VillageKit_DrawWattleWall(xm, hall->z, 0.18f, hall->depth, hall->wallHeight, hall->groundY, solids);
    VillageKit_DrawWattleWall(xp, hall->z, 0.18f, hall->depth, hall->wallHeight, hall->groundY, solids);
    VillageKit_DrawWattleWall((xm + doorLeft) * 0.5f, zp, doorLeft - xm, 0.18f, hall->wallHeight, hall->groundY, solids);
    VillageKit_DrawWattleWall((xp + doorRight) * 0.5f, zp, xp - doorRight, 0.18f, hall->wallHeight, hall->groundY, solids);
    VillageKit_DrawWattleWall(hall->x, zm, hall->width, 0.18f, hall->wallHeight, hall->groundY, solids);
}

void VillageKit_DrawWalkableHall(const VillageHallSpec *hall, bool cutaway, Vector3 eye,
                                 VillageHallOpeningFn openingOverride, void *openingCtx)
{
    if (!hall) return;
    if (!s_ready) VillageKit_Init();
    const float gy = hall->groundY;
    const float xm = hall->x - hall->width * 0.5f;
    const float xp = hall->x + hall->width * 0.5f;
    const float zm = hall->z - hall->depth * 0.5f;
    const float zp = hall->z + hall->depth * 0.5f;
    const float doorLeft = hall->doorX - hall->doorWidth * 0.5f;
    const float doorRight = hall->doorX + hall->doorWidth * 0.5f;
    const bool open = !s_ctx.shadowPass && cutaway;
    const float lowWall = open ? 0.74f : hall->wallHeight;

    VillageKit_DrawFinishBox(VK_TEX_PLANK, hall->x, gy - 0.04f, hall->z, hall->width, 0.08f, hall->depth,
                             (Color){161, 137, 114, 255}, kVkArchWoodCut);
    VillageKit_DrawWattleWall(xm, hall->z, 0.18f, hall->depth, hall->wallHeight, gy, NULL);
    VillageKit_DrawWattleWall(xp, hall->z, 0.18f, hall->depth, lowWall, gy, NULL);
    VillageKit_DrawWattleWall((xm + doorLeft) * 0.5f, zp, doorLeft - xm, 0.18f, lowWall, gy, NULL);
    VillageKit_DrawWattleWall((xp + doorRight) * 0.5f, zp, xp - doorRight, 0.18f, lowWall, gy, NULL);

    if (hall->windowWidth > 0.0f) {
        const float left = hall->windowX - hall->windowWidth * 0.5f;
        const float right = hall->windowX + hall->windowWidth * 0.5f;
        VillageKit_DrawWattleWall((xm + left) * 0.5f, zm, left - xm, 0.18f, hall->wallHeight, gy, NULL);
        VillageKit_DrawWattleWall((xp + right) * 0.5f, zm, xp - right, 0.18f, hall->wallHeight, gy, NULL);
        VillageKit_DrawWattleWall(hall->windowX, zm, hall->windowWidth, 0.18f, 0.94f, gy, NULL);
        VkArchBox(hall->windowX, gy + 1.97f, zm, hall->windowWidth + 0.24f, hall->wallHeight - 1.97f, 0.18f, kVkArchWattle);
        VkArchBox(hall->windowX, gy + 0.94f, zm, hall->windowWidth + 0.23f, 0.10f, 0.42f, kVkArchWood);
        VkArchBox(left - 0.13f, gy + 1.04f, zm - 0.08f, 0.20f, 0.91f, 0.22f, kVkArchWoodCut);
        VkArchBox(right + 0.08f, gy + 0.94f, zm, 0.14f, 1.12f, 0.27f, kVkArchWood);
        VkArchBox(hall->windowX, gy + 1.97f, zm, hall->windowWidth + 0.36f, 0.13f, 0.28f, kVkArchWoodCut);
        const bool drewShutter = !open && openingOverride &&
            openingOverride(true, (Vector3){hall->windowX, gy + 0.94f, zm - 0.04f}, 180.0f,
                            (Vector3){hall->windowWidth / 2.7f, 1.0f, 1.0f}, openingCtx);
        if (!open && !drewShutter) {
            const float hinge = gy + 1.98f;
            if (VillageBake_IsActive()) {
                const Matrix m = MatrixMultiply(MatrixRotateX(59.0f * DEG2RAD),
                                                MatrixTranslate(hall->windowX, hinge, zm - 0.15f));
                VillageBake_SetTransform(m);
                VillageKit_DrawFinishBox(VK_TEX_BAMBOO, 0, -1.0f, 0, hall->windowWidth, 1.0f, 0.055f,
                                         (Color){215, 197, 150, 255}, kVkArchBamboo);
                VkArchBox(0, -1.0f, 0, hall->windowWidth + 0.08f, 0.075f, 0.11f, kVkArchWoodCut);
                VkArchBox(0, -0.075f, 0, hall->windowWidth + 0.08f, 0.075f, 0.11f, kVkArchWoodCut);
                VillageBake_ClearTransform();
            } else {
                rlPushMatrix();
                rlTranslatef(hall->windowX, hinge, zm - 0.15f);
                rlRotatef(59.0f, 1, 0, 0);
                VillageKit_DrawFinishBox(VK_TEX_BAMBOO, 0, -1.0f, 0, hall->windowWidth, 1.0f, 0.055f,
                                         (Color){215, 197, 150, 255}, kVkArchBamboo);
                VkArchBox(0, -1.0f, 0, hall->windowWidth + 0.08f, 0.075f, 0.11f, kVkArchWoodCut);
                VkArchBox(0, -0.075f, 0, hall->windowWidth + 0.08f, 0.075f, 0.11f, kVkArchWoodCut);
                rlPopMatrix();
            }
            VkArchPost((Vector3){right - 0.16f, gy + 1.04f, zm - 0.17f},
                       (Vector3){right - 0.16f, hinge - 0.51f, zm - 0.98f}, 0.027f, 0.027f, kVkArchBamboo);
        }
    } else {
        VillageKit_DrawWattleWall(hall->x, zm, hall->width, 0.18f, hall->wallHeight, gy, NULL);
    }

    VillageKit_DrawPlinthRing(hall->x, hall->z, hall->width, hall->depth, gy, doorLeft, doorRight);
    VillageKit_DrawCornerPosts(hall->x, hall->z, hall->width, hall->depth, hall->wallHeight, gy);
    VkArchBox(doorLeft - 0.07f, gy, zp, 0.16f, 2.15f, 0.24f, kVkArchWood);
    VkArchBox(doorRight + 0.07f, gy, zp, 0.16f, 2.15f, 0.24f, kVkArchWood);
    VkArchBox(hall->doorX, gy + 2.12f, zp, hall->doorWidth + 0.34f, 0.15f, 0.26f, kVkArchWoodCut);
    VkArchBox(hall->doorX, gy - 0.03f, zp + 0.06f, hall->doorWidth + 0.2f, 0.10f, 0.50f, ColorBrightness(kVkArchStone, 0.1f));
    if (!open) {
        const bool drewDoor = openingOverride &&
            openingOverride(false, (Vector3){doorLeft + 0.05f, gy, zp - 0.12f - hall->doorWidth * 0.5f}, 90.0f,
                            (Vector3){hall->doorWidth / 1.65f, 1.0f, 1.0f}, openingCtx);
        if (!drewDoor) {
            const float edge = doorLeft + 0.095f;
            const float center = zp - hall->doorWidth * 0.46f;
            VkArchBox(edge, gy + 0.05f, center, 0.095f, 2.02f, hall->doorWidth * 0.86f, kVkArchWoodCut);
            for (int i = 0; i < 2; ++i)
                VkArchBox(edge + 0.06f, gy + 0.43f + i * 1.13f, center,
                          0.075f, 0.11f, hall->doorWidth * 0.80f, kVkArchWood);
        }
        VkArchBox(hall->doorX, gy + 2.15f, zp, hall->doorWidth + 0.23f, hall->wallHeight - 2.15f, 0.18f, kVkArchWood);
        VillageKit_DrawHippedRoof(hall->x, gy + hall->wallHeight, hall->z, hall->width + 1.4f, hall->depth + 1.6f,
                                  hall->tiled ? 1.84f : 2.13f, hall->tiled ? VK_HIP_ROOF_CLAY : VK_HIP_ROOF_HOME, eye);
    }
}

// -----------------------------------------------------------------------------
// Baked Village Scene Manager
// -----------------------------------------------------------------------------

static bool VkSceneKeyEquals(const VillageSceneBakeKey *a, const VillageSceneBakeKey *b)
{
    return a->phase == b->phase &&
           a->propTint.r == b->propTint.r &&
           a->propTint.g == b->propTint.g &&
           a->propTint.b == b->propTint.b &&
           a->propTint.a == b->propTint.a &&
           a->sunX == b->sunX &&
           a->sunY == b->sunY &&
           a->sunZ == b->sunZ &&
           a->directQ == b->directQ &&
           a->nightQ == b->nightQ &&
           a->variantTag == b->variantTag &&
           a->stoneProfile == b->stoneProfile;
}

bool VillageScene_Init(VillageScene *scene, const VillageSceneGroup *groups, int groupCount)
{
    if (!scene || !groups || groupCount <= 0 ||
        (size_t)groupCount > UINT_MAX / sizeof(VillageBakedGroup) ||
        (size_t)groupCount > UINT_MAX / sizeof(VillageSceneBakeKey)) return false;
    VillageScene_Unload(scene);
    scene->groups = groups;
    scene->groupCount = groupCount;
    scene->baked = (VillageBakedGroup *)MemAlloc((unsigned int)groupCount * sizeof(VillageBakedGroup));
    if (scene->baked) memset(scene->baked,0,(size_t)groupCount*sizeof(*scene->baked));
    scene->keys = (VillageSceneBakeKey *)MemAlloc((unsigned int)groupCount * sizeof(VillageSceneBakeKey));
    scene->visOrder = (int *)MemAlloc((unsigned int)groupCount * sizeof(int));
    scene->visDist = (float *)MemAlloc((unsigned int)groupCount * sizeof(float));
    if (!scene->baked || !scene->keys || !scene->visOrder || !scene->visDist) {
        VillageScene_Unload(scene);
        return false;
    }
    memset(scene->keys,0,(size_t)groupCount*sizeof(*scene->keys));
    scene->lightingRebakeBudget = 2;
    return true;
}

// Top-down interval per texel. RG bounds relative to the water plane preserve
// the opening below a deck. B is the surface value and A is the cast shadow
// projected along the fixed key light. Rasterize indexed or triangle-list meshes.
static void VkReflectMesh(Color *pixels, int size, Vector4 uv, float waterY, const Mesh *mesh,
                          const Vector2 *projection)
{
    if (!mesh || !mesh->vertices || mesh->vertexCount <= 0 || mesh->triangleCount <= 0 ||
        mesh->triangleCount > INT_MAX / 3 || (!mesh->indices && mesh->triangleCount > mesh->vertexCount / 3))
        return;
    for (int tri = 0; tri < mesh->triangleCount; ++tri) {
        Vector3 p[3];
        int index = 0;
        for (int k = 0; k < 3; ++k) {
            index = mesh->indices ? mesh->indices[3*tri+k] : 3*tri+k;
            if (index >= mesh->vertexCount) break;
            const float *v = mesh->vertices + 3u * (size_t)index;
            const float h = v[1] - waterY;
            const float x = v[0] + (projection ? h * projection->x : 0.0f);
            const float z = v[2] + (projection ? h * projection->y : 0.0f);
            p[k] = (Vector3){(x-uv.x)*uv.z*size - 0.5f, h, (z-uv.y)*uv.w*size - 0.5f};
        }
        if (index >= mesh->vertexCount) continue;
        const Vector3 a = p[0], b = Vector3Subtract(p[1],a), c = Vector3Subtract(p[2],a);
        const float det = b.x*c.z - c.x*b.z;
        if (!isfinite(det) || fabsf(det) < 1e-6f ||
            !isfinite(a.y) || !isfinite(b.y) || !isfinite(c.y)) continue;
        const float xmin = fminf(a.x, fminf(p[1].x, p[2].x));
        const float xmax = fmaxf(a.x, fmaxf(p[1].x, p[2].x));
        const float zmin = fminf(a.z, fminf(p[1].z, p[2].z));
        const float zmax = fmaxf(a.z, fmaxf(p[1].z, p[2].z));
        if (xmin > size - 1 || xmax < 0 || zmin > size - 1 || zmax < 0) continue;
        const int x0 = (int)ceilf(fmaxf(0, xmin));
        const int x1 = (int)floorf(fminf(size - 1, xmax));
        const int z0 = (int)ceilf(fmaxf(0, zmin));
        const int z1 = (int)floorf(fminf(size - 1, zmax));
        const unsigned char *col = mesh->colors ? mesh->colors + 4u * (size_t)index : NULL;
        for (int z = z0; z <= z1; ++z) {
            for (int x = x0; x <= x1; ++x) {
                const float u = ((x-a.x)*c.z - (z-a.z)*c.x) / det;
                const float v = ((z-a.z)*b.x - (x-a.x)*b.z) / det;
                if (!(u >= -1e-5f && v >= -1e-5f && u+v <= 1.00001f)) continue;
                const int h = (int)fminf(255.0f, fmaxf(0.0f, (a.y + u*b.y + v*c.y) * 12.0f));
                Color *px = pixels + z*size + x;
                if (projection) {
                    if (h > 0) px->a = 255;
                    continue;
                }
                if (h < px->r) px->r = (unsigned char)h;
                if (h > px->g) {
                    px->g = (unsigned char)h;
                    px->b = col ? (unsigned char)((col[0] + col[1]) / 2) : 110;
                }
            }
        }
    }
}

bool VillageScene_BakeWaterReflections(const VillageScene *scene, MapWaterSurface *water,
                                        Rectangle boundsXZ, float waterY, int resolution)
{
    if (!scene || !scene->baked || !water || !water->ready || water->hydrologyReady ||
        water->config.shape != WATER_SHAPE_TERRAIN || water->config.shoreFieldIsSdf > 0.0f ||
        !isfinite(boundsXZ.x) || !isfinite(boundsXZ.y) || !isfinite(waterY) ||
        !isfinite(boundsXZ.width) || !isfinite(boundsXZ.height) ||
        !(boundsXZ.width > 0 && boundsXZ.height > 0) || resolution < 16 || resolution > 4096)
        return false;
    const Vector4 uv = {boundsXZ.x,boundsXZ.y,1.0f/boundsXZ.width,1.0f/boundsXZ.height};
    if (!isfinite(uv.z) || !isfinite(uv.w)) return false;
    Image field = GenImageColor(resolution,resolution,(Color){255,0,0,0});
    if (!field.data) return false;
    const Vector3 sun = Environment_GetSunDirection();
    const float slope = 1.0f / fmaxf(-sun.y, 0.08f);
    const Vector2 cast = {sun.x*slope, sun.z*slope};
    for (int g = 0; g < scene->groupCount; ++g) {
        const VillageBakedGroup *group = &scene->baked[g];
        for (int i = 0; i < group->bucketCount; ++i) {
            const VillageBakedBucket *bucket = &group->buckets[i];
            if (bucket->alphaBlended) continue;
            VkReflectMesh(field.data,resolution,uv,waterY,&bucket->mesh,NULL);
            if (sun.y < 0.0f)
                VkReflectMesh(field.data,resolution,uv,waterY,&bucket->mesh,&cast);
        }
    }
    Texture2D texture = LoadTextureFromImage(field);
    UnloadImage(field);
    if (!texture.id) return false;
    SetTextureFilter(texture,TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(texture,TEXTURE_WRAP_CLAMP);
    if (water->reflectionField.id) UnloadTexture(water->reflectionField);
    water->reflectionField = texture;
    water->reflectionUV = uv;
    return true;
}

void VillageScene_Unload(VillageScene *scene)
{
    if (!scene) return;
    if (scene->baked) {
        for (int i = 0; i < scene->groupCount; ++i)
            VillageBake_Unload(&scene->baked[i]);
        MemFree(scene->baked);
    }
    if (scene->keys) MemFree(scene->keys);
    if (scene->visOrder) MemFree(scene->visOrder);
    if (scene->visDist) MemFree(scene->visDist);
    memset(scene, 0, sizeof(*scene));
}

void VillageScene_Sync(VillageScene *scene, const MapLightingController *lighting,
                       uint64_t (*variantFn)(int groupIndex, void *ctx), void *variantCtx,
                       void (*beforeGroupBake)(bool shadowPass, void *ctx), void *bakeCtx)
{
    if (!scene || !scene->groups || !scene->baked || !scene->keys || !lighting || scene->groupCount<=0) return;
    const Color tint=lighting->current.propTint;
    const VillageSceneBakeKey baseKey = {
        .phase = lighting->currentPhase,
        .propTint = {tint.r/8,tint.g/8,tint.b/8,tint.a/8},
        .sunX = (int)roundf(Clamp(lighting->current.sunDirection.x,-1,1)*16),
        .sunY = (int)roundf(Clamp(lighting->current.sunDirection.y,-1,1)*16),
        .sunZ = (int)roundf(Clamp(lighting->current.sunDirection.z,-1,1)*16),
        .directQ = (int)roundf(Clamp(lighting->current.direct,0,1)*12),
        // Separate the original lantern switch at night > 0.35.
        .nightQ = (int)roundf(Clamp(lighting->current.night,0,1)*16)*2 + (lighting->current.night>0.35f),
        .variantTag = 0,
        .stoneProfile = (int)s_stoneProfile,
    };
    const int count=scene->groupCount;
    int budget=scene->lightingRebakeBudget;
    const bool unlimited=budget<=0;
    int coldBudget=scene->coldBakeBudget;
    const bool coldUnlimited=coldBudget<=0;
    const int start=scene->rebakeCursor>=0 && scene->rebakeCursor<count ? scene->rebakeCursor : 0;
    int next=(start+1)%count;
    bool touched=false;
    for(int n=0;n<count;++n){
        const int i=(int)(((unsigned int)start+(unsigned int)n)%(unsigned int)count);
        VillageBakedGroup *bg=&scene->baked[i];
        VillageSceneBakeKey want=baseKey;
        if(variantFn) want.variantTag=variantFn(i,variantCtx);
        const bool isCold = !bg->opaqueReady || !bg->shadowReady;
        if (isCold && !coldUnlimited && coldBudget <= 0) continue;
        if(!bg->shadowReady || bg->shadowVariantTag!=want.variantTag){
            if(beforeGroupBake) beforeGroupBake(true,bakeCtx);
            VillageBake_Begin(true);
            if(scene->groups[i].drawStatic) scene->groups[i].drawStatic(scene->groups[i].user);
            if(VkBakeEndChecked(bg)) bg->shadowVariantTag=want.variantTag;
        }
        const bool urgent=!bg->opaqueReady || scene->keys[i].variantTag!=want.variantTag;
        if(!urgent && VkSceneKeyEquals(&want,&scene->keys[i])) continue;
        if(!urgent && !unlimited && budget<=0) continue;
        if(beforeGroupBake) beforeGroupBake(false,bakeCtx);
        VillageBake_Begin(false);
        if(scene->groups[i].drawStatic) scene->groups[i].drawStatic(scene->groups[i].user);
        if(VkBakeEndChecked(bg)) scene->keys[i]=want;
        if (isCold && !coldUnlimited) { --coldBudget; next=(i+1)%count; touched=true; }
        else if(!urgent && !unlimited) { --budget; next=(i+1)%count; touched=true; }
    }
    scene->rebakeCursor=touched?next:(start+1)%count;
}

// Sort an existing pair of arrays without allocating per frame. Break equal
// distances by ascending group index to preserve the original draw order.
static inline bool VkSceneAfter(float lhs, int a, float rhs, int b)
{
    return lhs > rhs || (lhs == rhs && a > b);
}

static void VkSceneSortVisible(int *order, float *dist, int count)
{
    if (count < 2) return;
    if (count <= 32) {
        for (int i = 1; i < count; ++i) {
            const float d = dist[i];
            const int value = order[i];
            int j = i;
            while (j > 0 && dist[j - 1] > d) {
                dist[j] = dist[j - 1]; order[j] = order[j - 1];
                --j;
            }
            dist[j] = d; order[j] = value;
        }
        return;
    }
    // Build a max heap and then pop the farthest group into each tail slot.
    int start = count / 2;
    while (count > 1) {
        int root = start ? --start : 0;
        const int value = order[root];
        const float d = dist[root];
        while (root < count / 2) {
            int child = root * 2 + 1;
            if (child + 1 < count && VkSceneAfter(dist[child+1], order[child+1], dist[child], order[child]))
                ++child;
            if (!VkSceneAfter(dist[child], order[child], d, value)) break;
            order[root] = order[child]; dist[root] = dist[child];
            root = child;
        }
        order[root] = value; dist[root] = d;
        if (!start) {
            --count;
            const int id = order[count];
            const float depth = dist[count];
            order[count] = order[0]; dist[count] = dist[0];
            order[0] = id; dist[0] = depth;
        }
    }
}

void VillageScene_DrawOpaqueEx(VillageScene *scene, Vector3 eye, MapSurfaceShader staticShader,
                               MapSurfaceShader noStoneShader, Texture2D surfaceGrain,
                               const MapSurfaceLightingState *surfaceState, int debugView, bool useBaked)
{
    if (!scene || !scene->groups || !surfaceState) return;
    scene->visCount = 0;
    scene->anyAlphaApron = false;
    scene->anyDynamic = false;
    if (!useBaked || staticShader.shader.id == 0) return;

    for (int i = 0; i < scene->groupCount; ++i) {
        if (!MapProp_IsBoxVisible(scene->groups[i].bounds)) continue;
        const Vector3 c = Vector3Scale(Vector3Add(scene->groups[i].bounds.min, scene->groups[i].bounds.max), 0.5f);
        const float d2 = Vector3DistanceSqr(eye, c);
        const int pos = scene->visCount++;
        scene->visDist[pos] = d2;
        scene->visOrder[pos] = i;
        if (scene->groups[i].drawDynamic) scene->anyDynamic = true;
        // VkBakeEndChecked writes alpha buckets first.
        const VillageBakedGroup *bg = &scene->baked[i];
        if (bg->opaqueReady && bg->bucketCount > 0 && bg->buckets[0].alphaBlended)
            scene->anyAlphaApron = true;
    }

    if (scene->visCount <= 0) return;
    VkSceneSortVisible(scene->visOrder, scene->visDist, scene->visCount);
    const bool useLamp = (surfaceState->night > 0.0f);
    const bool splitNoStone = (noStoneShader.shader.id != 0 && noStoneShader.shader.id != staticShader.shader.id);
    MapSurfaceShader primarySh = splitNoStone ? noStoneShader : staticShader;
    MapSurface_Begin(primarySh, surfaceState, debugView, false);
    if (!useLamp) MapSurface_SetLamp(primarySh, (Vector4){0, 0, 0, 0});
    if (!splitNoStone) MapSurface_SetStoneWeather(primarySh, 0.0f);
    bool stoneBegun = !splitNoStone;
    bool activeIsStone = !splitNoStone;

    MaterialMap maps[12] = {0};
    Material mat = {.shader = primarySh.shader, .maps = maps};
    maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
    MapShadow_AttachMaterial(&mat);
    const Texture2D defaultTex = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    const Texture2D cloudNoise = Environment_GetCloudShadowFrame().noiseTexture;
    maps[MATERIAL_MAP_METALNESS].texture = cloudNoise.id ? cloudNoise : defaultTex;
    maps[MATERIAL_MAP_EMISSION].texture = surfaceGrain.id ? surfaceGrain : defaultTex;
    float prevStoneWeather = -1.0f;
    for (int v = 0; v < scene->visCount; ++v) {
        const int i = scene->visOrder[v];
        if (!scene->baked[i].opaqueReady) continue;
        bool lampSetNoStone = false;
        bool lampSetStone = false;
        const VillageBakedGroup *bg = &scene->baked[i];
        for (int b = 0; b < bg->bucketCount; ++b) {
            if (bg->buckets[b].alphaBlended || !MapProp_IsBoxVisible(bg->buckets[b].bounds)) continue;
            const float stoneWeather = bg->buckets[b].stoneWeather;
            const bool wantStone = !splitNoStone || (stoneWeather > 0.001f);
            MapSurfaceShader curSh = wantStone ? staticShader : noStoneShader;
            if (wantStone && !stoneBegun) {
                MapSurface_Begin(staticShader, surfaceState, debugView, false);
                if (!useLamp) MapSurface_SetLamp(staticShader, (Vector4){0, 0, 0, 0});
                stoneBegun = true;
                activeIsStone = true;
                mat.shader = staticShader.shader;
                prevStoneWeather = -1.0f;
            } else if (wantStone != activeIsStone) {
                rlEnableShader(curSh.shader.id);
                activeIsStone = wantStone;
                mat.shader = curSh.shader;
            }
            bool *lampSet = wantStone ? &lampSetStone : &lampSetNoStone;
            if ((wantStone && stoneWeather != prevStoneWeather) || (useLamp && !(*lampSet))) {
                rlEnableShader(curSh.shader.id);
                if (useLamp && !(*lampSet)) { MapSurface_SetLamp(curSh, scene->groups[i].lamp); *lampSet = true; }
                if (wantStone) {
                    MapSurface_SetStoneWeather(curSh, stoneWeather);
                    prevStoneWeather = stoneWeather;
                }
            }
            maps[MATERIAL_MAP_DIFFUSE].texture = bg->buckets[b].texture.id ? bg->buckets[b].texture : defaultTex;
            DrawMesh(bg->buckets[b].mesh, mat, MatrixIdentity());
        }
    }
    EndShaderMode();
}

void VillageScene_DrawOpaque(VillageScene *scene, Vector3 eye, MapSurfaceShader staticShader,
                             const MapSurfaceLightingState *surfaceState, int debugView, bool useBaked)
{
    VillageScene_DrawOpaqueEx(scene, eye, staticShader, (MapSurfaceShader){0}, (Texture2D){0},
                              surfaceState, debugView, useBaked);
}

void VillageScene_DrawOverlayAndDynamicEx(VillageScene *scene, MapSurfaceShader staticShader,
                                          MapSurfaceShader batchShader, Texture2D surfaceGrain,
                                          const MapSurfaceLightingState *surfaceState,
                                          int debugView, bool useBaked)
{
    if (!scene || !scene->groups || !surfaceState) return;
    if (useBaked && staticShader.shader.id != 0) {
        const bool useLamp = (surfaceState->night > 0.0f);
        if (scene->anyAlphaApron) {
            MapSurface_Begin(staticShader, surfaceState, debugView, false);
            if (!useLamp) MapSurface_SetLamp(staticShader, (Vector4){0, 0, 0, 0});
            MapSurface_SetStoneWeather(staticShader, 0.0f);
            MaterialMap maps[12] = {0};
            Material mat = {.shader = staticShader.shader, .maps = maps};
            maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
            MapShadow_AttachMaterial(&mat);
            const Texture2D defaultTex = {rlGetTextureIdDefault(), 1, 1, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            const Texture2D cloudNoise = Environment_GetCloudShadowFrame().noiseTexture;
            maps[MATERIAL_MAP_METALNESS].texture = cloudNoise.id ? cloudNoise : defaultTex;
            maps[MATERIAL_MAP_EMISSION].texture = surfaceGrain.id ? surfaceGrain : defaultTex;
            for (int v = scene->visCount-1; v >= 0; --v) {
                const int i = scene->visOrder[v];
                if (!scene->baked[i].opaqueReady) continue;
                const VillageBakedGroup *bg = &scene->baked[i];
                bool lampSet=false;
                for (int b = 0; b < bg->bucketCount; ++b) {
                    if (!bg->buckets[b].alphaBlended) break;
                    if (!MapProp_IsBoxVisible(bg->buckets[b].bounds)) continue;
                    if (useLamp && !lampSet) {
                        lampSet=true;
                        rlEnableShader(staticShader.shader.id);
                        MapSurface_SetLamp(staticShader, scene->groups[i].lamp);
                    }
                    maps[MATERIAL_MAP_DIFFUSE].texture = bg->buckets[b].texture.id ? bg->buckets[b].texture : defaultTex;
                    DrawMesh(bg->buckets[b].mesh, mat, MatrixIdentity());
                }
            }
            EndShaderMode();
        }
        if (scene->anyDynamic) {
            MapSurface_Begin(batchShader, surfaceState, debugView, true);
            if (!useLamp) MapSurface_SetLamp(batchShader, (Vector4){0, 0, 0, 0});
            MapSurface_SetStoneWeather(batchShader, 0.0f);
            VillageKit_SetStoneWeatherShader(&batchShader);
            for (int v = 0; v < scene->visCount; ++v) {
                const int i = scene->visOrder[v];
                if (!scene->baked[i].opaqueReady || !scene->groups[i].drawDynamic) continue;
                if (useLamp) { rlDrawRenderBatchActive(); MapSurface_SetLamp(batchShader, scene->groups[i].lamp); }
                scene->groups[i].drawDynamic(scene->groups[i].user);
            }
            VillageKit_SetStoneWeatherShader(NULL);
            if (batchShader.shader.id) EndShaderMode();
        }
        // Allocation failure on the initial bake must not make a village disappear.
        for(int v=0;v<scene->visCount;++v){
            int i=scene->visOrder[v];
            if(scene->baked[i].opaqueReady || !scene->groups[i].drawStatic) continue;
            MapSurface_Begin(batchShader,surfaceState,debugView,true);
            MapSurface_SetLamp(batchShader,scene->groups[i].lamp);
            MapSurface_SetStoneWeather(batchShader, 0.0f);
            VillageKit_SetStoneWeatherShader(&batchShader);
            scene->groups[i].drawStatic(scene->groups[i].user);
            VillageKit_SetStoneWeatherShader(NULL);
            if(batchShader.shader.id) EndShaderMode();
        }
        return;
    }

    for (int i = 0; i < scene->groupCount; ++i) {
        if (!MapProp_IsBoxVisible(scene->groups[i].bounds)) continue;
        MapSurface_Begin(batchShader, surfaceState, debugView, true);
        MapSurface_SetLamp(batchShader, scene->groups[i].lamp);
        MapSurface_SetStoneWeather(batchShader, 0.0f);
        VillageKit_SetStoneWeatherShader(&batchShader);
        if (scene->groups[i].drawStatic) scene->groups[i].drawStatic(scene->groups[i].user);
        VillageKit_SetStoneWeatherShader(NULL);
        if (batchShader.shader.id) EndShaderMode();
    }
}

void VillageScene_DrawOverlayAndDynamic(VillageScene *scene, MapSurfaceShader staticShader,
                                        MapSurfaceShader batchShader,
                                        const MapSurfaceLightingState *surfaceState,
                                        int debugView, bool useBaked)
{
    VillageScene_DrawOverlayAndDynamicEx(scene, staticShader, batchShader, (Texture2D){0},
                                         surfaceState, debugView, useBaked);
}

void VillageScene_DrawShadowCasters(VillageScene *scene, Shader depthShader,
                                    bool staticPass, Matrix lightVP, bool useBaked)
{
    if (!scene || !scene->groups || depthShader.id == 0) return;
    if (useBaked && scene->baked) {
        MaterialMap depthMaps[12] = {0};
        Material depthMat = {.shader = depthShader, .maps = depthMaps};
        bool anyDyn = false, missing = false;
        for (int i = 0; i < scene->groupCount; ++i) {
            const bool inLight = staticPass || MapProp_IsBoxInLight(scene->groups[i].bounds, lightVP);
            if (!inLight) continue;
            if (scene->baked[i].shadowReady && scene->baked[i].shadowMesh.vertexCount > 0 &&
                MapProp_IsBoxInLight(scene->baked[i].shadowBounds, lightVP))
                DrawMesh(scene->baked[i].shadowMesh, depthMat, MatrixIdentity());
            if (scene->groups[i].drawDynamic) anyDyn = true;
            if (!scene->baked[i].shadowReady && scene->groups[i].drawStatic) missing = true;
        }
        if (anyDyn || missing) {
            BeginShaderMode(depthShader);
            for (int i = 0; i < scene->groupCount; ++i) {
                if (!(staticPass || MapProp_IsBoxInLight(scene->groups[i].bounds, lightVP))) continue;
                if(!scene->baked[i].shadowReady && scene->groups[i].drawStatic) scene->groups[i].drawStatic(scene->groups[i].user);
                else if(scene->groups[i].drawDynamic) scene->groups[i].drawDynamic(scene->groups[i].user);
            }
            EndShaderMode();
        }
    } else {
        BeginShaderMode(depthShader);
        for (int i = 0; i < scene->groupCount; ++i) {
            if (staticPass || MapProp_IsBoxInLight(scene->groups[i].bounds, lightVP)) {
                if (scene->groups[i].drawStatic) scene->groups[i].drawStatic(scene->groups[i].user);
            }
        }
        EndShaderMode();
    }
}

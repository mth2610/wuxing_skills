// maps/toolkit/map_village_kit.c
// Reusable, Map-Agnostic Vietnamese / Wuxia Rural Village Architecture & Prop Toolkit.
// Strict C99, backend-agnostic raylib/rlgl, ResourceManager-backed textures.
#include "maps/toolkit/map_village_kit.h"

#include "core/gfx_quality.h"
#include "core/resource_manager.h"
#include "raymath.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

typedef enum {
    VK_TEX_WALL = 0,
    VK_TEX_THATCH,
    VK_TEX_TILE,
    VK_TEX_PLANK,
    VK_TEX_MAT,
    VK_TEX_EARTH,
    VK_TEX_STONE,
    VK_TEX_BAMBOO,
    VK_TEX_COUNT
} VkTexId;

static const char *const kVkTexPaths[VK_TEX_COUNT] = {
    "assets/textures/village/wall_wattle.png",
    "assets/textures/village/roof_thatch.png",
    "assets/textures/village/roof_tile.png",
    "assets/textures/village/wood_plank.png",
    "assets/textures/village/woven_mat.png",
    "assets/textures/village/yard_earth.png",
    "assets/textures/village/foundation_stone.png",
    "assets/textures/village/split_bamboo.png",
};

static const float kVkTexScale[VK_TEX_COUNT] = {
    1.8f, 1.4f, 1.3f, 1.5f, 1.2f, 2.6f, 1.6f, 1.4f
};

static Texture2D         s_tex[VK_TEX_COUNT];
static bool              s_ready = false;
static VillageKitContext s_ctx = {
    .propTint = {255, 255, 255, 255},
    .nightFactor = 0.0f,
    .timeSec = 0.0f,
    .shadowPass = false,
};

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
    bool             hasTransform;
    Matrix           transform;
    VkBakeBucketBuf *buckets;
    int              bucketCount;
    int              bucketCapacity;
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
}

static VkBakeBucketBuf *VkBakeGetBucket(Texture2D tex, bool alphaBlended)
{
    if (s_bake.shadowOnly) {
        tex = (Texture2D){0};
        alphaBlended = false;
    }
    for (int i = 0; i < s_bake.bucketCount; ++i) {
        if (s_bake.buckets[i].texture.id == tex.id &&
            s_bake.buckets[i].alphaBlended == alphaBlended) {
            return &s_bake.buckets[i];
        }
    }
    if (s_bake.bucketCount >= s_bake.bucketCapacity) {
        int newCap = s_bake.bucketCapacity ? s_bake.bucketCapacity * 2 : 12;
        VkBakeBucketBuf *grown = (VkBakeBucketBuf *)MemRealloc(
            s_bake.buckets, (unsigned int)newCap * sizeof(VkBakeBucketBuf));
        if (!grown) return NULL;
        s_bake.buckets = grown;
        s_bake.bucketCapacity = newCap;
    }
    VkBakeBucketBuf *b = &s_bake.buckets[s_bake.bucketCount++];
    memset(b, 0, sizeof(*b));
    b->texture = tex;
    b->alphaBlended = alphaBlended;
    return b;
}

static bool VkBakeReserve(VkBakeBucketBuf *b, int addVerts)
{
    if (!b) return false;
    int needed = b->vertexCount + addVerts;
    if (needed <= b->vertexCapacity) return true;
    int newCap = b->vertexCapacity ? b->vertexCapacity * 2 : 384;
    while (newCap < needed) newCap *= 2;
    float *v = (float *)MemRealloc(b->vertices, (unsigned int)newCap * 3u * sizeof(float));
    if (!v) return false;
    b->vertices = v;
    if (!s_bake.shadowOnly) {
        float *uv = (float *)MemRealloc(b->texcoords, (unsigned int)newCap * 2u * sizeof(float));
        unsigned char *c = (unsigned char *)MemRealloc(b->colors, (unsigned int)newCap * 4u * sizeof(unsigned char));
        if (!uv || !c) return false;
        b->texcoords = uv;
        b->colors = c;
    }
    b->vertexCapacity = newCap;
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
    VkBakeFreeBuffers();
    s_bake.active = true;
    s_bake.shadowOnly = shadowOnly;
    s_bake.hasTransform = false;
    s_bake.transform = MatrixIdentity();
}

void VillageBake_End(VillageBakedGroup *outGroup)
{
    const bool shadowOnly = s_bake.shadowOnly;
    s_bake.active = false;
    s_bake.hasTransform = false;
    if (!outGroup) {
        VkBakeFreeBuffers();
        return;
    }
    if (shadowOnly) {
        if (outGroup->shadowReady) {
            if (outGroup->shadowMesh.vaoId != 0 || outGroup->shadowMesh.vertices != NULL)
                UnloadMesh(outGroup->shadowMesh);
            outGroup->shadowMesh = (Mesh){0};
            outGroup->shadowReady = false;
        }
        if (s_bake.bucketCount > 0 && s_bake.buckets[0].vertexCount >= 3) {
            VkBakeBucketBuf *b = &s_bake.buckets[0];
            Mesh m = {0};
            m.vertexCount = b->vertexCount;
            m.triangleCount = b->vertexCount / 3;
            m.vertices = b->vertices;
            b->vertices = NULL; // ownership transferred to Mesh
            UploadMesh(&m, false);
            outGroup->shadowMesh = m;
        }
        outGroup->shadowReady = true;
    } else {
        if (outGroup->buckets) {
            for (int i = 0; i < outGroup->bucketCount; ++i) UnloadMesh(outGroup->buckets[i].mesh);
            MemFree(outGroup->buckets);
            outGroup->buckets = NULL;
            outGroup->bucketCount = 0;
        }
        int nonEmpty = 0;
        for (int i = 0; i < s_bake.bucketCount; ++i)
            if (s_bake.buckets[i].vertexCount >= 3) nonEmpty++;
        if (nonEmpty > 0) {
            outGroup->buckets = (VillageBakedBucket *)MemAlloc((unsigned int)nonEmpty * sizeof(VillageBakedBucket));
            int out = 0;
            // Alpha-blended ground aprons first, opaque architecture second.
            for (int pass = 0; pass < 2; ++pass) {
                const bool wantAlpha = (pass == 0);
                for (int i = 0; i < s_bake.bucketCount; ++i) {
                    VkBakeBucketBuf *b = &s_bake.buckets[i];
                    if (b->vertexCount < 3 || b->alphaBlended != wantAlpha) continue;
                    Mesh m = {0};
                    m.vertexCount = b->vertexCount;
                    m.triangleCount = b->vertexCount / 3;
                    m.vertices = b->vertices;
                    m.texcoords = b->texcoords;
                    m.colors = b->colors;
                    b->vertices = NULL;
                    b->texcoords = NULL;
                    b->colors = NULL;
                    UploadMesh(&m, false);
                    outGroup->buckets[out++] = (VillageBakedBucket){
                        .mesh = m,
                        .texture = b->texture,
                        .alphaBlended = b->alphaBlended,
                    };
                }
            }
            outGroup->bucketCount = out;
        }
        outGroup->opaqueReady = true;
    }
    VkBakeFreeBuffers();
}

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
    if (!s_bake.active) {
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
    if (!s_bake.active) {
        DrawCylinder(pos, rTop, rBot, height, slices, color);
        return;
    }
    if (slices < 3) slices = 3;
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
    if (!s_bake.active) {
        DrawCylinderEx(start, end, startR, endR, sides, color);
        return;
    }
    Vector3 axis = Vector3Subtract(end, start);
    float len = Vector3Length(axis);
    if (len < 1e-6f) return;
    if (sides < 3) sides = 3;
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
    if (!s_bake.active) {
        DrawSphereEx(center, radius, rings, slices, color);
        return;
    }
    if (rings < 2) rings = 2;
    if (slices < 3) slices = 3;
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

static const Color kVkWood      = { 88,  60,  38, 255 };
static const Color kVkWoodDark  = { 62,  42,  28, 255 };
static const Color kVkWoodLight = {138, 102,  68, 255 };
static const Color kVkBamboo    = {112, 126,  66, 255 };
static const Color kVkStone     = {136, 132, 120, 255 };
static const Color kVkThatch    = {188, 166, 114, 255 };
static const Color kVkClayTile  = {122,  76,  62, 255 };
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
    // Subtle directional sun-key shading matching rural daylight/dusk feel
    float key = n.x * 0.36f + n.y * 0.72f + n.z * 0.32f;
    float mult = Clamp(0.76f + 0.28f * key, 0.56f, 1.08f);
    return (Color){
        (unsigned char)Clamp((float)c.r * mult, 0.0f, 255.0f),
        (unsigned char)Clamp((float)c.g * mult, 0.0f, 255.0f),
        (unsigned char)Clamp((float)c.b * mult, 0.0f, 255.0f),
        c.a
    };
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
static void VkBoxTex(Vector3 origin, float cosY, float sinY,
                     float lx, float yBase, float lz,
                     float w, float h, float d,
                     VkTexId texId, Color tint)
{
    const float hx = w * 0.5f, hz = d * 0.5f;
    const float y0 = yBase, y1 = yBase + h;
    const unsigned int tid = (!s_ctx.shadowPass && texId < VK_TEX_COUNT) ? s_tex[texId].id : 0u;
    const float invScale = (texId < VK_TEX_COUNT && kVkTexScale[texId] > 0.01f) ? (1.0f / kVkTexScale[texId]) : 1.0f;
    const Color base = VkTint(tint);

    static const float faceN[6][3] = {
        { 0,  0,  1}, { 0,  0, -1},
        { 1,  0,  0}, {-1,  0,  0},
        { 0,  1,  0}, { 0, -1,  0}
    };
    // Transform eight shared corners once. Keep the original face winding,
    // UV seams and flat shading when emitting the 24 immediate vertices.
    Vector3 corners[8];
    for (int i = 0; i < 8; ++i) {
        corners[i] = VkLocalToWorld(origin, cosY, sinY, (Vector3){
            (i & 1) ? lx + hx : lx - hx, (i & 2) ? y1 : y0, (i & 4) ? lz + hz : lz - hz
        });
    }
    static const unsigned char faces[6][4] = {
        {4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7},
        {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4},
    };
    const float uvW[6] = { w, w, d, d, w, w };
    const float uvH[6] = { h, h, h, h, d, d };

    if (s_bake.active) {
        const Texture2D texObj = (!s_ctx.shadowPass && texId < VK_TEX_COUNT) ? s_tex[texId] : (Texture2D){0};
        for (int f = 0; f < 6; ++f) {
            Color col = WHITE;
            if (!s_ctx.shadowPass) {
                Vector3 wn = VkRotateNormal(cosY, sinY, (Vector3){faceN[f][0], faceN[f][1], faceN[f][2]});
                col = VkShadeFace(base, wn);
            }
            float u = uvW[f] * invScale;
            float vv = uvH[f] * invScale;
            VillageBake_EmitQuad(
                texObj, col.a < 255,
                corners[faces[f][0]], (Vector2){0.0f, vv}, col,
                corners[faces[f][1]], (Vector2){u, vv}, col,
                corners[faces[f][2]], (Vector2){u, 0.0f}, col,
                corners[faces[f][3]], (Vector2){0.0f, 0.0f}, col);
        }
        return;
    }

    rlCheckRenderBatchLimit(24);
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
            rlTexCoord2f(uCoords[k], vCoords[k]);
            rlVertex3f(wp.x, wp.y, wp.z);
        }
    }
    rlEnd();
    rlSetTexture(0);
}

static void VkBoxColor(Vector3 origin, float cosY, float sinY,
                       float lx, float yBase, float lz,
                       float w, float h, float d, Color col)
{
    VkBoxTex(origin, cosY, sinY, lx, yBase, lz, w, h, d, VK_TEX_COUNT, col);
}

static void VkPost(Vector3 a, Vector3 b, float r0, float r1, Color col)
{
    VillageBake_EmitCylinderEx(a, b, r0, r1, 8, VkTint(col));
}

static void VkPostLocal(Vector3 origin, float cosY, float sinY,
                        Vector3 la, Vector3 lb, float r0, float r1, Color col)
{
    VkPost(VkLocalToWorld(origin, cosY, sinY, la),
           VkLocalToWorld(origin, cosY, sinY, lb), r0, r1, col);
}

// Draws a 4-sided pitched / curved-eave hip roof centered at (lx, yBase, lz).
static void VkRoof(Vector3 origin, float cosY, float sinY,
                   float lx, float yBase, float lz,
                   float w, float d, float rise, VillageKitRoofStyle style)
{
    const bool thatch = (style == VK_ROOF_THATCH);
    const VkTexId tex = thatch ? VK_TEX_THATCH : VK_TEX_TILE;
    const unsigned int tid = (!s_ctx.shadowPass) ? s_tex[tex].id : 0u;
    const float invScale = 1.0f / kVkTexScale[tex];
    const Color surface = tid ? (thatch ? (Color){226, 218, 196, 255} : (Color){228, 222, 214, 255})
                              : (thatch ? kVkThatch : kVkClayTile);
    const Color ridgeCol = thatch ? (Color){138, 114, 72, 255} : (Color){82, 72, 64, 255};
    const float ridgeHalf = w * (style == VK_ROOF_DINH_CURVED ? 0.34f : 0.38f);
    const float hx = w * 0.5f, hz = d * 0.5f;
    const float eaveDrop = (style == VK_ROOF_DINH_CURVED) ? 0.24f : (thatch ? 0.16f : 0.12f);

    const Vector3 corners[4] = {
        {lx - hx, yBase, lz + hz},
        {lx + hx, yBase, lz + hz},
        {lx + hx, yBase, lz - hz},
        {lx - hx, yBase, lz - hz},
    };
    const Vector3 ridgeL = {lx - ridgeHalf, yBase + rise, lz};
    const Vector3 ridgeR = {lx + ridgeHalf, yBase + rise, lz};
    const Vector3 ridges[4] = {ridgeL, ridgeR, ridgeR, ridgeL};

    if (s_bake.active) {
        const Texture2D texObj = (!s_ctx.shadowPass) ? s_tex[tex] : (Texture2D){0};
        for (int side = 0; side < 4; ++side) {
            const int next = (side + 1) % 4;
            Vector3 a = corners[side];
            Vector3 b = corners[next];
            Vector3 t0 = ridges[side];
            Vector3 t1 = ridges[next];
            Vector3 wa = VkLocalToWorld(origin, cosY, sinY, a);
            Vector3 wb = VkLocalToWorld(origin, cosY, sinY, b);
            Vector3 wt0 = VkLocalToWorld(origin, cosY, sinY, t0);
            Vector3 wt1 = VkLocalToWorld(origin, cosY, sinY, t1);
            Color col = WHITE;
            Color eaveCol = WHITE;
            float spanU = 0.0f, spanV = 0.0f;
            if (!s_ctx.shadowPass) {
                Vector3 e1 = Vector3Subtract(wb, wa);
                Vector3 e2 = Vector3Subtract(wt0, wa);
                Vector3 wn = Vector3Normalize(Vector3CrossProduct(e1, e2));
                if (wn.y < 0.0f) wn = Vector3Negate(wn);
                col = VkShadeFace(VkTint(surface), wn);
                eaveCol = ColorBrightness(col, -0.22f);
                spanU = Vector3Distance(a, b) * invScale;
                spanV = Vector3Distance(a, t0) * invScale;
            }
            VillageBake_EmitQuad(
                texObj, false,
                wa, (Vector2){0.0f, spanV}, col,
                wb, (Vector2){spanU, spanV}, col,
                wt1, (Vector2){spanU, 0.0f}, col,
                wt0, (Vector2){0.0f, 0.0f}, col);
            VillageBake_EmitQuad(
                texObj, false,
                wb, (Vector2){spanU, 0.0f}, eaveCol,
                wa, (Vector2){0.0f, 0.0f}, eaveCol,
                (Vector3){wa.x, wa.y - eaveDrop, wa.z}, (Vector2){0.0f, eaveDrop}, eaveCol,
                (Vector3){wb.x, wb.y - eaveDrop, wb.z}, (Vector2){spanU, eaveDrop}, eaveCol);
        }
        VkPostLocal(origin, cosY, sinY,
                    (Vector3){lx - ridgeHalf - 0.14f, yBase + rise + 0.04f, lz},
                    (Vector3){lx + ridgeHalf + 0.14f, yBase + rise + 0.04f, lz},
                    0.085f, 0.085f, ridgeCol);
        return;
    }

    rlCheckRenderBatchLimit(32);
    rlSetTexture(tid);
    rlBegin(RL_QUADS);
    for (int side = 0; side < 4; ++side) {
        const int next = (side + 1) % 4;
        Vector3 a = corners[side];
        Vector3 b = corners[next];
        Vector3 t0 = ridges[side];
        Vector3 t1 = ridges[next];
        Vector3 wa = VkLocalToWorld(origin, cosY, sinY, a);
        Vector3 wb = VkLocalToWorld(origin, cosY, sinY, b);
        Vector3 wt0 = VkLocalToWorld(origin, cosY, sinY, t0);
        Vector3 wt1 = VkLocalToWorld(origin, cosY, sinY, t1);

        if (s_ctx.shadowPass) {
            rlColor4ub(255, 255, 255, 255);
            rlVertex3f(wa.x, wa.y, wa.z);
            rlVertex3f(wb.x, wb.y, wb.z);
            rlVertex3f(wt1.x, wt1.y, wt1.z);
            rlVertex3f(wt0.x, wt0.y, wt0.z);
            rlVertex3f(wb.x, wb.y, wb.z);
            rlVertex3f(wa.x, wa.y, wa.z);
            rlVertex3f(wa.x, wa.y - eaveDrop, wa.z);
            rlVertex3f(wb.x, wb.y - eaveDrop, wb.z);
            continue;
        }
        Vector3 e1 = Vector3Subtract(wb, wa);
        Vector3 e2 = Vector3Subtract(wt0, wa);
        Vector3 wn = Vector3Normalize(Vector3CrossProduct(e1, e2));
        if (wn.y < 0.0f) wn = Vector3Negate(wn);

        Color col = VkShadeFace(VkTint(surface), wn);
        float spanU = Vector3Distance(a, b) * invScale;
        float spanV = Vector3Distance(a, t0) * invScale;

        rlColor4ub(col.r, col.g, col.b, col.a);
        rlNormal3f(wn.x, wn.y, wn.z);
        rlTexCoord2f(0.0f, spanV);  rlVertex3f(wa.x, wa.y, wa.z);
        rlTexCoord2f(spanU, spanV); rlVertex3f(wb.x, wb.y, wb.z);
        rlTexCoord2f(spanU, 0.0f);  rlVertex3f(wt1.x, wt1.y, wt1.z);
        rlTexCoord2f(0.0f, 0.0f);   rlVertex3f(wt0.x, wt0.y, wt0.z);

        // Thick fascia eave band so the roof has real architectural thickness
        Color eaveCol = ColorBrightness(col, -0.22f);
        rlColor4ub(eaveCol.r, eaveCol.g, eaveCol.b, eaveCol.a);
        rlTexCoord2f(spanU, 0.0f);       rlVertex3f(wb.x, wb.y, wb.z);
        rlTexCoord2f(0.0f, 0.0f);        rlVertex3f(wa.x, wa.y, wa.z);
        rlTexCoord2f(0.0f, eaveDrop);    rlVertex3f(wa.x, wa.y - eaveDrop, wa.z);
        rlTexCoord2f(spanU, eaveDrop);   rlVertex3f(wb.x, wb.y - eaveDrop, wb.z);
    }
    rlEnd();
    rlSetTexture(0);

    // Ridge beam cap
    VkPostLocal(origin, cosY, sinY,
                (Vector3){lx - ridgeHalf - 0.14f, yBase + rise + 0.04f, lz},
                (Vector3){lx + ridgeHalf + 0.14f, yBase + rise + 0.04f, lz},
                0.085f, 0.085f, ridgeCol);
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------

void VillageKit_Init(void)
{
    if (s_ready) return;
    const GfxQuality q = GfxQuality_Get();
    const int filter = (q >= GFX_HIGH) ? TEXTURE_FILTER_ANISOTROPIC_8X
                     : (q == GFX_MED)  ? TEXTURE_FILTER_ANISOTROPIC_4X
                                       : TEXTURE_FILTER_TRILINEAR;
    for (int i = 0; i < VK_TEX_COUNT; ++i) {
        if (FileExists(kVkTexPaths[i])) {
            s_tex[i] = ResourceManager_LoadTextureVariant(
                kVkTexPaths[i], true, filter, TEXTURE_WRAP_REPEAT);
            if (s_tex[i].id == 0) {
                s_tex[i] = ResourceManager_LoadTexture(kVkTexPaths[i]);
                if (s_tex[i].id != 0) {
                    SetTextureFilter(s_tex[i], TEXTURE_FILTER_BILINEAR);
                    SetTextureWrap(s_tex[i], TEXTURE_WRAP_REPEAT);
                }
            }
        }
    }
    s_ready = true;
}

void VillageKit_SetContext(const VillageKitContext *ctx)
{
    if (!ctx) return;
    s_ctx = *ctx;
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
    const Color wallCol = (spec->wallStyle == VK_WALL_TIMBER)
                              ? (Color){168, 134, 102, 255}
                              : (Color){218, 204, 174, 255};

    // 1. Courtyard apron: ancient moss-grouted stone paving or swept earth
    if (spec->hasStonePaving && !s_ctx.shadowPass) {
        Vector3 yardCenter = VkLocalToWorld(spec->origin, cosY, sinY, (Vector3){0.0f, 0.0f, d * 0.5f + 2.35f});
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
    const float winOff = w * 0.30f;
    for (int side = -1; side <= 1; side += 2) {
        VkBoxColor(spec->origin, cosY, sinY, side * winOff, 1.18f, fz, 0.92f, 0.72f, 0.08f, winCol);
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
        roofDepth = d + 2.85f;
        roofZ = 0.55f;
    }

    // 6. Main roof
    const float rise = (spec->roofStyle == VK_ROOF_CLAY_TILE) ? 1.55f : 1.85f;
    VkRoof(spec->origin, cosY, sinY, 0.0f, 0.24f + h, roofZ, w + 1.50f, roofDepth, rise, spec->roofStyle);

    // 7. Optional side kitchen annex (+X)
    if (spec->hasKitchenAnnex) {
        const float kx = w * 0.5f + 1.75f;
        const float kw = 3.2f, kd = d * 0.78f, kh = h * 0.80f;
        VkBoxTex(spec->origin, cosY, sinY, kx, -0.10f, -0.15f, kw + 0.3f, 0.30f, kd + 0.3f, VK_TEX_STONE, kVkStone);
        VkBoxTex(spec->origin, cosY, sinY, kx, 0.18f, -0.15f, kw, kh, kd, VK_TEX_WALL, (Color){206, 192, 162, 255});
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
    const float rx = (spec->width * 0.5f + 0.15f) * c + (spec->depth * 0.5f + 0.15f) * s;
    const float rz = (spec->width * 0.5f + 0.15f) * s + (spec->depth * 0.5f + 0.15f) * c;
    MapProp_AddSolidCollider(solids, spec->origin.x, spec->origin.z, rx, rz,
                             spec->origin.y + spec->wallHeight + 0.25f, false);
    if (spec->hasKitchenAnnex) {
        Vector3 kc = VkLocalToWorld(spec->origin, cosf(rad), sinf(rad), (Vector3){spec->width * 0.5f + 1.75f, 0.0f, -0.15f});
        MapProp_AddSolidCollider(solids, kc.x, kc.z, 1.75f, spec->depth * 0.42f,
                                 spec->origin.y + spec->wallHeight * 0.85f, false);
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
    // Inscribed wooden plaque
    VkBoxColor(origin, cosY, sinY, 0.0f, 3.94f, 0.17f, 2.55f, 0.56f, 0.10f, (Color){44, 28, 20, 255});
    VkRoof(origin, cosY, sinY, 0.0f, 4.42f, 0.0f, halfSpan * 2.70f, 2.50f, 1.18f, VK_ROOF_DINH_CURVED);

    // Roadside stone lantern
    VillageKit_DrawStoneLantern(VkLocalToWorld(origin, cosY, sinY, (Vector3){halfSpan + 1.25f, 0.0f, 0.85f}));

    if (withFences) {
        VillageKit_DrawBambooFence(
            VkLocalToWorld(origin, cosY, sinY, (Vector3){-halfSpan - 5.5f, 0.0f, 0.0f}),
            VkLocalToWorld(origin, cosY, sinY, (Vector3){-halfSpan - 0.65f, 0.0f, 0.0f}), 1.26f);
        VillageKit_DrawBambooFence(
            VkLocalToWorld(origin, cosY, sinY, (Vector3){halfSpan + 0.65f, 0.0f, 0.0f}),
            VkLocalToWorld(origin, cosY, sinY, (Vector3){halfSpan + 5.8f, 0.0f, 0.0f}), 1.26f);
    }
}

void VillageKit_DrawMarketStall(Vector3 origin, float yawDeg, int variant)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            const float h = iz < 0 ? 2.38f : 1.98f;
            VkPostLocal(origin, cosY, sinY,
                        (Vector3){ix * 1.65f, 0.0f, iz * 1.15f},
                        (Vector3){ix * 1.65f, h, iz * 1.15f}, 0.068f, 0.056f, kVkBamboo);
        }
    }
    VkRoof(origin, cosY, sinY, 0.0f, 2.02f, 0.0f, 3.85f, 2.85f, 0.56f, VK_ROOF_THATCH);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.62f, 0.35f, 3.10f, 0.10f, 0.95f, VK_TEX_PLANK, kVkWoodLight);
    VkPostLocal(origin, cosY, sinY, (Vector3){-1.25f, 0.0f, 0.35f}, (Vector3){-1.25f, 0.62f, 0.35f}, 0.075f, 0.075f, kVkWood);
    VkPostLocal(origin, cosY, sinY, (Vector3){ 1.25f, 0.0f, 0.35f}, (Vector3){ 1.25f, 0.62f, 0.35f}, 0.075f, 0.075f, kVkWood);
    VkBoxTex(origin, cosY, sinY, 0.0f, 0.72f, 0.35f, 2.75f, 0.03f, 0.80f, VK_TEX_MAT, (Color){228, 208, 160, 255});

    if ((variant & 1) == 0) {
        // Produce baskets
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

void VillageKit_DrawFootbridge(Vector3 start, Vector3 end, float width, float archHeight)
{
    if (!s_ready) VillageKit_Init();
    Vector3 diff = Vector3Subtract(end, start);
    float len = hypotf(diff.x, diff.z);
    if (len < 0.8f) return;
    float yaw = atan2f(diff.x, diff.z);
    float cosY = cosf(yaw), sinY = sinf(yaw);
    Vector3 mid = Vector3Lerp(start, end, 0.5f);

    const int segs = 7;
    const float segLen = len / (float)segs;
    for (int i = 0; i < segs; ++i) {
        float t = ((float)i + 0.5f) / (float)segs;
        float arch = sinf(PI * t) * archHeight;
        float lz = (t - 0.5f) * len;
        VkBoxTex(mid, cosY, sinY, 0.0f, arch, lz, width, 0.12f, segLen * 0.96f, VK_TEX_PLANK, kVkWoodLight);
    }
    // Side handrails & posts
    for (int side = -1; side <= 1; side += 2) {
        float rx = side * (width * 0.5f - 0.08f);
        Vector3 prevTop = {0};
        for (int i = 0; i <= 4; ++i) {
            float t = (float)i / 4.0f;
            float arch = sinf(PI * t) * archHeight;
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

void VillageKit_DrawBambooFence(Vector3 a, Vector3 b, float height)
{
    const float dx = b.x - a.x, dz = b.z - a.z;
    const float len = hypotf(dx, dz);
    if (len < 0.35f) return;
    const int posts = (int)Clamp(ceilf(len / 1.28f), 2.0f, 18.0f);
    for (int i = 0; i <= posts; ++i) {
        float t = (float)i / (float)posts;
        Vector3 p = Vector3Lerp(a, b, t);
        VkPost(p, (Vector3){p.x, p.y + height, p.z}, 0.048f, 0.040f, kVkBamboo);
    }
    VkPost((Vector3){a.x, a.y + height * 0.35f, a.z}, (Vector3){b.x, b.y + height * 0.35f, b.z},
           0.032f, 0.032f, kVkBamboo);
    VkPost((Vector3){a.x, a.y + height * 0.78f, a.z}, (Vector3){b.x, b.y + height * 0.78f, b.z},
           0.034f, 0.034f, kVkBamboo);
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
            VillageBake_EmitCylinder(sp, lr * 0.94f, lr, 0.014f, 8, VkTint(leafCol));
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

void VillageKit_DrawHaystack(Vector3 origin, float radius, float height)
{
    float r = radius > 0.6f ? radius : 1.52f;
    float h = height > 1.2f ? height : 3.15f;
    VkPost(origin, (Vector3){origin.x, origin.y + h + 0.35f, origin.z}, 0.06f, 0.045f, kVkWood);
    VillageBake_EmitCylinder(origin, r * 0.92f, r * 0.96f, h * 0.42f, 16, VkTint((Color){188, 162, 98, 255}));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + h * 0.40f, origin.z},
                             r * 0.66f, r * 1.05f, h * 0.28f, 16, VkTint((Color){206, 180, 110, 255}));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + h * 0.66f, origin.z},
                             0.12f, r * 0.72f, h * 0.34f, 16, VkTint((Color){216, 192, 122, 255}));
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

void VillageKit_DrawStoneWell(Vector3 origin, float yawDeg)
{
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);
    // Stepped ancient mossy stone well coping + stone apron
    if (!s_ctx.shadowPass) {
        VillageBake_EmitCylinder(origin, 1.38f, 1.44f, 0.06f, 16, VkTint((Color){128, 130, 114, 255}));
    }
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.05f, origin.z}, 0.94f, 1.04f, 0.66f, 16, VkTint((Color){132, 134, 120, 255}));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.70f, origin.z}, 1.02f, 0.98f, 0.14f, 16, VkTint((Color){152, 150, 136, 255}));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.82f, origin.z}, 0.72f, 0.72f, 0.025f, 16,
                             VkTint((Color){38, 52, 48, 255}));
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
    float s = scale > 0.1f ? scale : 1.0f;
    VillageBake_EmitCylinder(origin, 0.24f * s, 0.18f * s, 0.26f * s, 14, VkTint(kVkClayPot));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.26f * s, origin.z},
                             0.29f * s, 0.24f * s, 0.22f * s, 14, VkTint(kVkClayPot));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.48f * s, origin.z},
                             0.20f * s, 0.29f * s, 0.18f * s, 14, VkTint(kVkClayPot));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.64f * s, origin.z},
                             0.22f * s, 0.19f * s, 0.06f * s, 14, VkTint(kVkWoodLight));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.62f * s, origin.z},
                             0.16f * s, 0.16f * s, 0.02f * s, 14, VkTint((Color){46, 56, 52, 255}));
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
    const Color mossyStone = (Color){126, 128, 114, 255};
    const Color darkStone = (Color){92, 94, 84, 255};
    VillageBake_EmitCylinder(origin, 0.30f, 0.38f, 0.16f, 6, VkTint(mossyStone));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.16f, origin.z}, 0.20f, 0.26f, 0.10f, 6, VkTint(darkStone));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 0.26f, origin.z}, 0.105f, 0.135f, 0.92f, 6, VkTint(mossyStone));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 1.18f, origin.z}, 0.26f, 0.14f, 0.12f, 6, VkTint(darkStone));
    Color glow = s_ctx.nightFactor > 0.35f ? kVkLantern : VkTint((Color){198, 148, 86, 255});
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 1.32f, origin.z}, 0.10f, 0.11f, 0.24f, 8, glow);
    for (int ix = -1; ix <= 1; ix += 2) {
        for (int iz = -1; iz <= 1; iz += 2) {
            VkPost((Vector3){origin.x + ix * 0.15f, origin.y + 1.30f, origin.z + iz * 0.15f},
                   (Vector3){origin.x + ix * 0.15f, origin.y + 1.60f, origin.z + iz * 0.15f},
                   0.024f, 0.024f, darkStone);
        }
    }
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 1.60f, origin.z}, 0.14f, 0.42f, 0.16f, 6, VkTint(mossyStone));
    VillageBake_EmitCylinder((Vector3){origin.x, origin.y + 1.76f, origin.z}, 0.03f, 0.14f, 0.12f, 6, VkTint(darkStone));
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

void VillageKit_DrawAncientPaving(Vector3 center, float yawDeg, float width, float depth,
                                  VillagePavingStyle style, unsigned int seed)
{
    if (s_ctx.shadowPass) return;
    if (!s_ready) VillageKit_Init();
    const float rad = yawDeg * DEG2RAD;
    const float cosY = cosf(rad), sinY = sinf(rad);

    // Damp mossy earth grout bed slightly recessed under the flagstones
    VkBoxTex(center, cosY, sinY, 0.0f, -0.024f, 0.0f,
             width - 0.18f, 0.032f, depth - 0.18f, VK_TEX_EARTH, (Color){74, 82, 56, 255});

    const bool isDinh = (style == VK_PAVING_DINH_FLAGSTONE);
    const float slabW = isDinh ? 1.04f : 0.66f;
    const float slabD = isDinh ? 0.80f : 0.50f;
    const float gap = isDinh ? 0.065f : 0.048f;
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
            if (edgeMin < 0.5f && h0 < 0.26f) continue;
            if (edgeX < 0.5f && edgeZ < 0.5f && h0 < 0.55f) continue;

            const float h1 = VkHash01(h + 29u);
            const float h2 = VkHash01(h + 53u);
            const float wVar = (stepX - gap) * (0.90f + 0.12f * h1);
            const float dVar = (stepZ - gap) * (0.90f + 0.12f * h2);
            const float yJitter = -0.008f + 0.018f * VkHash01(h + 71u);
            const float thick = 0.048f + 0.016f * h1;

            Color col;
            if (isDinh) {
                col = (h2 < 0.22f) ? (Color){118, 126, 112, 255}      // moss-stained limestone
                    : (h2 < 0.62f) ? (Color){142, 144, 136, 255}      // weathered Thanh Hóa blue-grey
                                   : (Color){156, 150, 136, 255};     // sun-bleached aged slab
            } else {
                col = (h2 < 0.24f) ? (Color){114, 118, 96, 255}       // damp mossy old paver
                    : (h2 < 0.64f) ? (Color){154, 128, 108, 255}      // aged Bát Tràng terracotta-grey
                                   : (Color){142, 136, 122, 255};     // worn courtyard stone
            }
            VkBoxTex(center, cosY, sinY, lx, yJitter, lz, wVar, thick, dVar, VK_TEX_STONE, col);

            if (edgeMin < 1.5f && VkHash01(h + 97u) < 0.20f) {
                Vector3 mp = VkLocalToWorld(center, cosY, sinY, (Vector3){
                    lx + wVar * 0.48f, 0.015f, lz + dVar * 0.44f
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
        Color col = (i % 3 == 0) ? (Color){126, 130, 114, 255} : (Color){148, 144, 132, 255};
        VkBoxTex(p, cosY, sinY, 0.0f, -0.005f, 0.0f, sw, 0.048f, sd, VK_TEX_STONE, col);
    }
}

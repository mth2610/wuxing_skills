// character/modular_character.c
#include "character/modular_character.h"
#include "character/face_morph.h"
#include "character/face_detail.h"
#include "character/garment_fit.h"
#include "core/resource_manager.h"
#include "core/surface_material.h"
#include "core/time_fx.h"
#include "core/motion/motion_fields.h"
#include "core/composition/visual_composer.h"
#include "environment/wind/wind_system.h"
#include "raymath.h"
#include "rlgl.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>

// O(1) power-of-two hash tables for registered items and per-instance render caches.
#define MODULAR_ITEM_HASH_CAP  512u
#define MODULAR_ITEM_HASH_MASK (MODULAR_ITEM_HASH_CAP - 1u)
#define MODULAR_INST_HASH_CAP  64u
#define MODULAR_INST_HASH_MASK (MODULAR_INST_HASH_CAP - 1u)

// 3D spatial hash grid for O(1) exact nearest-point surface queries during runtime refit.
#define REFIT_GRID_BUCKETS 4096u
#define REFIT_GRID_MASK    (REFIT_GRID_BUCKETS - 1u)

#define BODY_REFIT_SLOTS 8

static ModularItemDef s_itemRegistry[MODULAR_MAX_ITEMS];
static int s_itemHash[MODULAR_ITEM_HASH_CAP]; // registry index + 1; 0 means empty
static int s_itemCount = 0;
static bool s_systemInitialized = false;

typedef struct {
    const ModularInstance *owner;
    int    slotSourceIdx[MODULAR_SLOT_COUNT];
    Model  slotClones[MODULAR_SLOT_COUNT];
    const Mesh *slotSources[MODULAR_SLOT_COUNT];
    const Mesh *fallbackSource;
    bool   hasBaseBodyFallback;
    Model  baseBodyFallback;
} ModularInstanceVboCache;

#define HEAD_SKULL_AZ 24
#define HEAD_SKULL_EL 12

typedef struct {
    bool    valid;
    Vector3 center;      // head-bone-LOCAL center of ear pinna
    Vector3 half;        // half-extents (x=thickness, y=half-height, z=half-depth)
    float   rootX;       // |x| where ear emerges from side of cranium
    float   tipX;        // max |x| outer helix tip
} EarRegionInfo;

typedef struct {
    bool    valid;
    Vector3 headBone;    // model-space bind position of mixamorig:Head
    Vector3 center;      // head-bone-LOCAL center of skull
    Vector3 halfExtents; // head-bone-LOCAL half extents (upper cranium X/Z, chin..top Y)
    float   chinY;       // head-bone-LOCAL chin Y
    float   craniumHalfW;// smooth cranium half-width measured above ears
    // Universal spherical cranial dome (ears excluded) for non-rigid multi-head fitting
    bool    hasSkullMap;
    float   skullR[HEAD_SKULL_EL][HEAD_SKULL_AZ];
    // Automatically detected Left (+X) & Right (-X) ear exclusion ellipsoids
    EarRegionInfo earL;
    EarRegionInfo earR;
    // Torso center for waist/back sockets.
    bool    bodyValid;
    float   torsoCenterZ;
} HeadBoundsInfo;

typedef struct {
    const ModularInstance *owner;
    int   bodyIdx;
    int   headIdx;
    uint32_t morphStamp;
    int   itemIdx[BODY_REFIT_SLOTS];
    int   innerItemIdx[BODY_REFIT_SLOTS];
    Model fitted[BODY_REFIT_SLOTS];
    bool  ownsGeometry[BODY_REFIT_SLOTS];
    const Mesh *bodySource;
    const Mesh *headSource;
    const Mesh *itemSources[BODY_REFIT_SLOTS];
} GroomRefitEntry;

typedef struct {
    Model model;
    const Mesh *baseSource;
    int bodyIdx;
    uint32_t morphStamp;
    bool headHidden;
    float *prim0Normals;
    const float *origPrim0Normals;
} FaceMorphCache;

typedef struct {
    Model model;
    const Mesh *bodySource;
    uint32_t fittedSlots;
    uint32_t occupiedSlots;
    uint32_t authoredSlots;
} BodyClearanceCache;

typedef struct {
    Model model;
    const Mesh *trousers;
    const Mesh *robe;
} TrouserLayerCache;

// Render-thread-only cache. Stable node addresses, O(1) hash lookup, no fixed instance limit.
typedef struct InstanceCache {
    ModularInstanceVboCache vbo;
    FaceMorphCache morph;
    FaceMorphCache headMorph;
    GroomRefitEntry groom;
    BodyClearanceCache clearance;
    TrouserLayerCache trouserLayer;
    uint64_t clothFrame, trailFrame;
    bool clothFrameValid, trailFrameValid;
    double trailTime;
    struct InstanceCache *bucketNext;
} InstanceCache;

static InstanceCache *s_instanceBuckets[MODULAR_INST_HASH_CAP];
static InstanceCache *s_lastInstance = NULL;
static bool s_frameValid = false;
static uint64_t s_frameId = 0;
static float s_frameRawDelta = 0.0f;

// -----------------------------------------------------------------------------
// Fast String, Hash & Affine Math Helpers
// -----------------------------------------------------------------------------

static inline void CopyStrBounded(char *dst, size_t dstCap, const char *src)
{
    if (!dst || dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    for (; i + 1 < dstCap && src[i] != '\0'; ++i)
        dst[i] = src[i];
    dst[i] = '\0';
}

static inline uint32_t HashIdStr(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s)
        h = (h ^ (unsigned char)*s++) * 16777619u;
    return h & MODULAR_ITEM_HASH_MASK;
}

static inline uint32_t HashInstancePtr(const ModularInstance *inst)
{
    uintptr_t p = (uintptr_t)inst;
    uint32_t h = (uint32_t)((p >> 5) ^ (p >> 14));
    h *= 2654435761u;
    return (h >> 26) & MODULAR_INST_HASH_MASK;
}

// Fast affine 3x4 multiply matching Raylib's MatrixMultiply(left, right) = right * left.
static inline Matrix AffineMultiply(Matrix left, Matrix right)
{
    Matrix r;
    r.m0  = left.m0 * right.m0  + left.m1 * right.m4  + left.m2 * right.m8;
    r.m1  = left.m0 * right.m1  + left.m1 * right.m5  + left.m2 * right.m9;
    r.m2  = left.m0 * right.m2  + left.m1 * right.m6  + left.m2 * right.m10;
    r.m3  = 0.0f;

    r.m4  = left.m4 * right.m0  + left.m5 * right.m4  + left.m6 * right.m8;
    r.m5  = left.m4 * right.m1  + left.m5 * right.m5  + left.m6 * right.m9;
    r.m6  = left.m4 * right.m2  + left.m5 * right.m6  + left.m6 * right.m10;
    r.m7  = 0.0f;

    r.m8  = left.m8 * right.m0  + left.m9 * right.m4  + left.m10 * right.m8;
    r.m9  = left.m8 * right.m1  + left.m9 * right.m5  + left.m10 * right.m9;
    r.m10 = left.m8 * right.m2  + left.m9 * right.m6  + left.m10 * right.m10;
    r.m11 = 0.0f;

    r.m12 = left.m12 * right.m0 + left.m13 * right.m4 + left.m14 * right.m8  + right.m12;
    r.m13 = left.m12 * right.m1 + left.m13 * right.m5 + left.m14 * right.m9  + right.m13;
    r.m14 = left.m12 * right.m2 + left.m13 * right.m6 + left.m14 * right.m10 + right.m14;
    r.m15 = 1.0f;
    return r;
}

static inline bool ValidSlot(int slot) { return slot >= 0 && slot < MODULAR_SLOT_COUNT; }
static inline bool FiniteVec(Vector3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }
static inline bool ValidWorld(Vector3 p, float yaw, float scale)
{
    return FiniteVec(p) && isfinite(yaw) && isfinite(scale) && scale > 0.0f;
}
static inline bool ValidModel(Model m) { return m.meshCount > 0 && m.meshes != NULL; }

static inline bool VisibleItem(const ModularInstance *inst, int slot)
{
    if (!inst || !ValidSlot(slot)) return false;
    int i = inst->loadout.itemIndices[slot];
    return i >= 0 && i < s_itemCount && (int)s_itemRegistry[i].slot == slot &&
           s_itemRegistry[i].loaded && ValidModel(s_itemRegistry[i].model);
}

static bool ModelHasClothBones(Model m)
{
    if (!m.skeleton.bones || m.skeleton.boneCount <= 0)
        return false;
    for (int b = 0; b < m.skeleton.boneCount; ++b)
    {
        const char *name = m.skeleton.bones[b].name;
        if (memchr(name, 0, sizeof(m.skeleton.bones[b].name)) &&
            strncmp(name, "cloth", 5) == 0)
        {
            return true;
        }
    }
    return false;
}

// -----------------------------------------------------------------------------
// Instance Render Cache (O(1) Pointer Hash Table)
// -----------------------------------------------------------------------------

static InstanceCache *FindInstanceCache(const ModularInstance *inst, bool create)
{
    if (!inst) return NULL;
    if (s_lastInstance && s_lastInstance->vbo.owner == inst)
        return s_lastInstance;

    uint32_t bucket = HashInstancePtr(inst);
    for (InstanceCache *c = s_instanceBuckets[bucket]; c; c = c->bucketNext)
    {
        if (c->vbo.owner == inst)
        {
            s_lastInstance = c;
            return c;
        }
    }
    if (!create) return NULL;

    InstanceCache *c = (InstanceCache *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->vbo.owner = inst;
    c->groom.owner = inst;
    c->groom.bodyIdx = -1;
    c->groom.headIdx = -1;
    c->trailTime = -1.0;
    for (int i = 0; i < MODULAR_SLOT_COUNT; ++i) c->vbo.slotSourceIdx[i] = -1;
    for (int i = 0; i < BODY_REFIT_SLOTS; ++i) c->groom.itemIdx[i] = -1;
    c->bucketNext = s_instanceBuckets[bucket];
    s_instanceBuckets[bucket] = c;
    s_lastInstance = c;
    return c;
}

void ModularSystem_BeginFrame(uint64_t frameId, float rawDelta)
{
    s_frameId = frameId;
    s_frameRawDelta = rawDelta;
    s_frameValid = true;
}

static inline int GroomSlotToIdx(int slot)
{
    switch (slot)
    {
    case MODULAR_SLOT_HAIR:        return 0;
    case MODULAR_SLOT_EYEBROWS:    return 1;
    case MODULAR_SLOT_BEARD:       return 2;
    case MODULAR_SLOT_TORSO:       return 3;
    case MODULAR_SLOT_LEGS:        return 4;
    case MODULAR_SLOT_BOOTS:       return 5;
    case MODULAR_SLOT_BRACERS:     return 6;
    case MODULAR_SLOT_FULL_OUTFIT: return 7;
    default:                       return -1;
    }
}

static bool IsFittedClothing(ModularSlot slot)
{
    return slot == MODULAR_SLOT_TORSO || slot == MODULAR_SLOT_LEGS || slot == MODULAR_SLOT_BOOTS ||
           slot == MODULAR_SLOT_BRACERS || slot == MODULAR_SLOT_FULL_OUTFIT;
}

static void UnloadRefittedModel(Model *model)
{
    for (int m = 0; m < model->meshCount; ++m)
    {
        free(model->meshes[m].vertices);
        model->meshes[m].vertices = NULL;
    }
    CharacterModel_UnloadSkinnedClone(model);
}

static void ClearFaceMorphCache(FaceMorphCache *cache)
{
    if (!cache) return;
    if (cache->model.meshCount > 0 && cache->model.meshes && cache->prim0Normals)
    {
        cache->model.meshes[0].normals = (float *)cache->origPrim0Normals;
    }
    free(cache->prim0Normals);
    UnloadRefittedModel(&cache->model);
    *cache = (FaceMorphCache){ .bodyIdx = -1 };
}

static void ClearBodyClearance(BodyClearanceCache *cache)
{
    UnloadRefittedModel(&cache->model);
    *cache = (BodyClearanceCache){0};
}

static void ClearTrouserLayer(TrouserLayerCache *cache)
{
    UnloadRefittedModel(&cache->model);
    *cache = (TrouserLayerCache){0};
}

static void GroomRefit_UnloadSlot(GroomRefitEntry *e, int gi)
{
    if (!e || gi < 0 || gi >= BODY_REFIT_SLOTS)
        return;
    if (e->fitted[gi].meshCount > 0)
    {
        if (e->ownsGeometry[gi]) GarmentFit_Unload(&e->fitted[gi], e->itemSources[gi]);
        else UnloadRefittedModel(&e->fitted[gi]);
    }
    e->itemIdx[gi] = -1;
    e->innerItemIdx[gi] = -1;
    e->itemSources[gi] = NULL;
    e->ownsGeometry[gi] = false;
}

static void ClearInstanceNode(InstanceCache *c)
{
    ClearTrouserLayer(&c->trouserLayer);
    ClearBodyClearance(&c->clearance);
    for (int g = 0; g < BODY_REFIT_SLOTS; ++g)
        GroomRefit_UnloadSlot(&c->groom, g);
    ClearFaceMorphCache(&c->morph);
    ClearFaceMorphCache(&c->headMorph);
    for (int i = 0; i < MODULAR_SLOT_COUNT; ++i)
        CharacterModel_UnloadSkinnedClone(&c->vbo.slotClones[i]);
    CharacterModel_UnloadSkinnedClone(&c->vbo.baseBodyFallback);
    if (s_lastInstance == c) s_lastInstance = NULL;
    free(c);
}

void ModularInstance_ReleaseRenderCache(ModularInstance *inst)
{
    if (!inst) return;
    uint32_t bucket = HashInstancePtr(inst);
    InstanceCache **link = &s_instanceBuckets[bucket];
    while (*link)
    {
        InstanceCache *c = *link;
        if (c->vbo.owner == inst)
        {
            *link = c->bucketNext;
            ClearInstanceNode(c);
            return;
        }
        link = &c->bucketNext;
    }
}

static void ClearAllInstanceCaches(void)
{
    for (uint32_t b = 0; b < MODULAR_INST_HASH_CAP; ++b)
    {
        while (s_instanceBuckets[b])
        {
            InstanceCache *c = s_instanceBuckets[b];
            s_instanceBuckets[b] = c->bucketNext;
            ClearInstanceNode(c);
        }
    }
    s_lastInstance = NULL;
}

// -----------------------------------------------------------------------------
// Body Measurements & Spatial-Hashed Auto-Fit
// -----------------------------------------------------------------------------

static Vector3 FindHeadBoneBindPos(Model m)
{
    Vector3 hp = { 0.0f, 1.66f, 0.0f };
    if (m.skeleton.bones && m.skeleton.bindPose)
    {
        for (int b = 0; b < m.skeleton.boneCount; b++)
        {
            if (strstr(m.skeleton.bones[b].name, "Head") != NULL)
            {
                hp = m.skeleton.bindPose[b].translation;
                break;
            }
        }
    }
    return hp;
}

static HeadBoundsInfo MeasureBodyHeadBounds(Model bodyModel)
{
    HeadBoundsInfo hb = {0};
    if (bodyModel.meshCount <= 0 || !bodyModel.meshes)
        return hb;

    Vector3 hpos = FindHeadBoneBindPos(bodyModel);
    if (!FiniteVec(hpos))
        return hb;
    hb.headBone = hpos;

    // Single main pass measures head AABB + torso/leg AABB simultaneously and collects
    // local head vertices into a compact buffer so chin/cranium passes never re-scan body verts.
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
    float tMinZ = 1e9f, tMaxZ = -1e9f;
    int headCount = 0, tCnt = 0, lCnt = 0;

    Vector3 headStack[1024];
    Vector3 *headVerts = headStack;
    int headCap = 1024;
    bool headHeap = false;

    for (int mi = 0; mi < bodyModel.meshCount; ++mi)
    {
        const Mesh *bm = &bodyModel.meshes[mi];
        if (!bm->vertices || bm->vertexCount <= 0 || bm->vertexCount > INT_MAX / 3)
            continue;
        const float *verts = bm->vertices;
        const int vc = bm->vertexCount;

        for (int i = 0; i < vc; ++i)
        {
            const float x = verts[i * 3 + 0];
            const float y = verts[i * 3 + 1];
            const float z = verts[i * 3 + 2];
            if (!isfinite(x) || !isfinite(y) || !isfinite(z))
                continue;

            // Head-local check (|lx| <= 0.14m excludes T-pose shoulders/arms)
            const float lx = x - hpos.x;
            const float ly = y - hpos.y;
            const float lz = z - hpos.z;
            if (ly >= -0.125f && fabsf(lx) <= 0.14f)
            {
                if (lx < minX) minX = lx;
                if (lx > maxX) maxX = lx;
                if (ly < minY) minY = ly;
                if (ly > maxY) maxY = ly;
                if (lz < minZ) minZ = lz;
                if (lz > maxZ) maxZ = lz;

                if (headCount == headCap)
                {
                    int newCap = headCap * 2;
                    if ((size_t)newCap <= SIZE_MAX / sizeof(Vector3))
                    {
                        Vector3 *grown = headHeap
                            ? (Vector3 *)realloc(headVerts, (size_t)newCap * sizeof(Vector3))
                            : (Vector3 *)malloc((size_t)newCap * sizeof(Vector3));
                        if (grown)
                        {
                            if (!headHeap)
                                memcpy(grown, headStack, (size_t)headCount * sizeof(Vector3));
                            headVerts = grown;
                            headCap = newCap;
                            headHeap = true;
                        }
                    }
                }
                if (headCount < headCap)
                    headVerts[headCount] = (Vector3){lx, ly, lz};
                ++headCount;
            }

            // Torso & legs check (|x| <= 0.24m)
            if (fabsf(x) <= 0.24f)
            {
                if (y >= 1.00f && y <= 1.32f)
                {
                    if (z < tMinZ) tMinZ = z;
                    if (z > tMaxZ) tMaxZ = z;
                    ++tCnt;
                }
                else if (y >= 0.15f && y <= 0.96f)
                {
                    ++lCnt;
                }
            }
        }
    }

    if (headCount >= 24 && (maxY - minY) >= 0.10f)
    {
        const int storedHead = (headCount < headCap) ? headCount : headCap;
        float chinY = maxY;
        const float midZ = 0.5f * (minZ + maxZ);
        for (int i = 0; i < storedHead; ++i)
        {
            const Vector3 p = headVerts[i];
            if (p.y >= -0.115f && fabsf(p.x) < 0.035f && p.z > midZ + 0.03f && p.y < chinY)
                chinY = p.y;
        }
        if (chinY >= maxY - 0.05f)
            chinY = minY;

        float uMinX = 1e9f, uMaxX = -1e9f, uMinZ = 1e9f, uMaxZ = -1e9f;
        const float upperCut = chinY + 0.50f * (maxY - chinY);
        for (int i = 0; i < storedHead; ++i)
        {
            const Vector3 p = headVerts[i];
            if (p.y < upperCut) continue;
            if (p.x < uMinX) uMinX = p.x;
            if (p.x > uMaxX) uMaxX = p.x;
            if (p.z < uMinZ) uMinZ = p.z;
            if (p.z > uMaxZ) uMaxZ = p.z;
        }
        if (uMaxX <= uMinX) { uMinX = minX; uMaxX = maxX; }
        if (uMaxZ <= uMinZ) { uMinZ = minZ; uMaxZ = maxZ; }

        hb.chinY = chinY;
        hb.center = (Vector3){
            0.5f * (uMinX + uMaxX),
            0.5f * (chinY + maxY),
            0.5f * (uMinZ + uMaxZ)
        };
        hb.halfExtents = (Vector3){
            fmaxf(0.05f, 0.5f * (uMaxX - uMinX)),
            fmaxf(0.08f, 0.5f * (maxY - chinY)),
            fmaxf(0.06f, 0.5f * (uMaxZ - uMinZ))
        };
        hb.valid = true;

        // -----------------------------------------------------------------
        // Universal Anatomical Landmark Detection (works on ANY humanoid head):
        //   1. Smooth cranium half-width above ears (y in 66%..84% of head height)
        //   2. Left (+X) & Right (-X) ear pinna exclusion ellipsoids
        //   3. Ear-excluded spherical cranial dome heightfield skullR[el][az]
        // -----------------------------------------------------------------
        const float headH = fmaxf(0.14f, maxY - chinY);
        float cranMaxX = 0.0f;
        int cranCnt = 0;
        for (int i = 0; i < storedHead; ++i)
        {
            const Vector3 p = headVerts[i];
            if (p.y >= chinY + 0.66f * headH && p.y <= chinY + 0.84f * headH)
            {
                float ax = fabsf(p.x - hb.center.x);
                if (ax > cranMaxX) cranMaxX = ax;
                ++cranCnt;
            }
        }
        float cranHW = (cranCnt >= 8 && cranMaxX > 0.05f) ? cranMaxX : (hb.halfExtents.x * 0.84f);
        hb.craniumHalfW = Clamp(cranHW, 0.055f, 0.125f);

        // Detect Left (+X) and Right (-X) protruding ears in the mid-head lateral band.
        // Using craniumHalfW * 1.00f excludes smooth parietal skull above the ear and isolates
        // only the true protruding ear pinna on both male and female (or custom) heads.
        float eMinX[2] = { 1e9f,  1e9f}, eMaxX[2] = {-1e9f, -1e9f};
        float eMinY[2] = { 1e9f,  1e9f}, eMaxY[2] = {-1e9f, -1e9f};
        float eMinZ[2] = { 1e9f,  1e9f}, eMaxZ[2] = {-1e9f, -1e9f};
        int   eCnt[2]  = {0, 0};
        const float earThreshX = hb.craniumHalfW * 1.00f;
        const float earBandY0  = chinY + 0.28f * headH;
        const float earBandY1  = chinY + 0.64f * headH;
        const float earBandZ0  = hb.center.z - 0.055f;
        const float earBandZ1  = hb.center.z + 0.032f;
        for (int i = 0; i < storedHead; ++i)
        {
            const Vector3 p = headVerts[i];
            float dx = p.x - hb.center.x;
            float ax = fabsf(dx);
            if (ax < earThreshX || p.y < earBandY0 || p.y > earBandY1 ||
                p.z < earBandZ0 || p.z > earBandZ1)
                continue;
            int side = (dx >= 0.0f) ? 0 : 1; // 0 = Left (+X), 1 = Right (-X)
            if (ax < eMinX[side]) eMinX[side] = ax;
            if (ax > eMaxX[side]) eMaxX[side] = ax;
            if (p.y < eMinY[side]) eMinY[side] = p.y;
            if (p.y > eMaxY[side]) eMaxY[side] = p.y;
            if (p.z < eMinZ[side]) eMinZ[side] = p.z;
            if (p.z > eMaxZ[side]) eMaxZ[side] = p.z;
            ++eCnt[side];
        }
        for (int side = 0; side < 2; ++side)
        {
            if (eCnt[side] >= 4 && eMaxX[side] > earThreshX + 0.003f)
            {
                EarRegionInfo *ear = (side == 0) ? &hb.earL : &hb.earR;
                float sgn = (side == 0) ? 1.0f : -1.0f;
                ear->rootX = hb.craniumHalfW * 0.96f;
                ear->tipX  = eMaxX[side];
                ear->center = (Vector3){
                    hb.center.x + sgn * 0.5f * (ear->rootX + ear->tipX),
                    0.5f * (eMinY[side] + eMaxY[side]),
                    0.5f * (eMinZ[side] + eMaxZ[side])
                };
                ear->half = (Vector3){
                    fmaxf(0.007f, 0.5f * (ear->tipX - ear->rootX)),
                    Clamp(0.5f * (eMaxY[side] - eMinY[side]), 0.020f, 0.032f),
                    Clamp(0.5f * (eMaxZ[side] - eMinZ[side]), 0.014f, 0.021f)
                };
                ear->valid = true;
            }
        }

        // Build ear-excluded spherical cranial dome heightfield skullR[el][az]
        for (int el = 0; el < HEAD_SKULL_EL; ++el)
            for (int az = 0; az < HEAD_SKULL_AZ; ++az)
                hb.skullR[el][az] = 0.0f;

        for (int i = 0; i < storedHead; ++i)
        {
            const Vector3 p = headVerts[i];
            float dx = p.x - hb.center.x;
            float ax = fabsf(dx);
            // Exclude protruding ears so the cranial dome stays smooth
            if (ax > hb.craniumHalfW * 0.96f && p.y >= earBandY0 && p.y <= earBandY1)
                continue;
            float rx = dx;
            float ry = p.y - hb.center.y;
            float rz = p.z - hb.center.z;
            float r = sqrtf(rx * rx + ry * ry + rz * rz);
            if (r < 0.03f || r > 0.22f) continue;
            float elAng = asinf(Clamp(ry / r, -1.0f, 1.0f)); // [-pi/2 .. +pi/2]
            float azAng = atan2f(rx, rz);                     // [-pi .. +pi]
            int ie = (int)((elAng / PI + 0.5f) * (float)HEAD_SKULL_EL);
            int ia = (int)((azAng / (2.0f * PI) + 0.5f) * (float)HEAD_SKULL_AZ);
            if (ie < 0) ie = 0;
            if (ie >= HEAD_SKULL_EL) ie = HEAD_SKULL_EL - 1;
            ia = ((ia % HEAD_SKULL_AZ) + HEAD_SKULL_AZ) % HEAD_SKULL_AZ;
            if (r > hb.skullR[ie][ia]) hb.skullR[ie][ia] = r;
        }
        // Fill any sparse/ear-excluded cells from neighbor rings (3 passes)
        for (int pass = 0; pass < 3; ++pass)
        {
            float tmp[HEAD_SKULL_EL][HEAD_SKULL_AZ];
            memcpy(tmp, hb.skullR, sizeof(tmp));
            for (int el = 0; el < HEAD_SKULL_EL; ++el)
            {
                for (int az = 0; az < HEAD_SKULL_AZ; ++az)
                {
                    if (hb.skullR[el][az] > 0.001f) continue;
                    float sum = 0.0f;
                    int cnt = 0;
                    for (int de = -1; de <= 1; ++de)
                    {
                        int ne = el + de;
                        if (ne < 0 || ne >= HEAD_SKULL_EL) continue;
                        for (int da = -1; da <= 1; ++da)
                        {
                            int na = (az + da + HEAD_SKULL_AZ) % HEAD_SKULL_AZ;
                            if (hb.skullR[ne][na] > 0.001f) { sum += hb.skullR[ne][na]; ++cnt; }
                        }
                    }
                    if (cnt > 0) tmp[el][az] = sum / (float)cnt;
                }
            }
            memcpy(hb.skullR, tmp, sizeof(tmp));
        }
        hb.hasSkullMap = true;
    }

    if (headHeap) free(headVerts);

    if (tCnt >= 16 && lCnt >= 16)
    {
        hb.torsoCenterZ = 0.5f * (tMinZ + tMaxZ);
        hb.bodyValid = true;
    }
    return hb;
}

typedef struct {
    const Mesh *meshes;
    const float *vertices;
    int meshCount;
    int vertexCount;
    HeadBoundsInfo bounds;
    bool measured;
} BodyBoundsCache;

static BodyBoundsCache s_bodyBounds[MODULAR_MAX_ITEMS + 1];

static HeadBoundsInfo GetBodyBounds(int bodyIdx, Model body)
{
    if (!ValidModel(body)) return (HeadBoundsInfo){0};
    int i = (bodyIdx >= 0 && bodyIdx < s_itemCount) ? bodyIdx : MODULAR_MAX_ITEMS;
    BodyBoundsCache *c = &s_bodyBounds[i];
    if (!c->measured || c->meshes != body.meshes || c->meshCount != body.meshCount ||
        c->vertices != body.meshes[0].vertices || c->vertexCount != body.meshes[0].vertexCount)
    {
        c->bounds = MeasureBodyHeadBounds(body);
        c->meshes = body.meshes;
        c->meshCount = body.meshCount;
        c->vertices = body.meshes[0].vertices;
        c->vertexCount = body.meshes[0].vertexCount;
        c->measured = true;
    }
    return c->bounds;
}

// Allocate all modified bind vertices before changing any clone pointer. A clone
// borrows immutable vertices from its source; only the new arrays are ours.
static bool AllocateRefitVertices(Model *clone, Model src)
{
    for (int m = 0; m < clone->meshCount; ++m)
    {
        Mesh *mesh = &clone->meshes[m];
        const Mesh *original = &src.meshes[m];
        if (!original->vertices) { mesh->vertices = NULL; continue; }
        if (mesh->vertexCount <= 0 || mesh->vertexCount > INT_MAX / (3 * (int)sizeof(float))) goto fail;
        size_t bytes = (size_t)mesh->vertexCount * 3 * sizeof(float);
        float *v = (float *)malloc(bytes);
        if (!v) goto fail;
        mesh->vertices = v;
    }
    return true;
fail:
    for (int m = 0; m < clone->meshCount; ++m)
    {
        if (clone->meshes[m].vertices != src.meshes[m].vertices)
            free(clone->meshes[m].vertices);
        clone->meshes[m].vertices = src.meshes[m].vertices;
    }
    return false;
}

static void UploadRefitVertices(Model model)
{
    for (int m = 0; m < model.meshCount; ++m)
    {
        Mesh *mesh = &model.meshes[m];
        if (!mesh->vertices || mesh->vertexCount <= 0) continue;
        int bytes = mesh->vertexCount * 3 * (int)sizeof(float);
        if (mesh->animVertices) memcpy(mesh->animVertices, mesh->vertices, (size_t)bytes);
        if (mesh->vboId) UpdateMeshBuffer(*mesh, SHADER_LOC_VERTEX_POSITION, mesh->vertices, bytes, 0);
    }
}

typedef struct {
    Vector3 pos;
    Vector3 normal;
    int order;
} RefitPoint;

typedef struct {
    const RefitPoint *points;
    int *head; // REFIT_GRID_BUCKETS entries
    int *next; // count entries
    int count;
    float invCell;
} RefitGrid;

static inline uint32_t RefitCellHash(int cx, int cy, int cz)
{
    uint32_t ux = (uint32_t)cx * 73856093u;
    uint32_t uy = (uint32_t)cy * 19349663u;
    uint32_t uz = (uint32_t)cz * 83492791u;
    return (ux ^ uy ^ uz) & REFIT_GRID_MASK;
}

static bool RefitGrid_Build(RefitGrid *grid, const RefitPoint *points, int count, float maxRadius)
{
    memset(grid, 0, sizeof(*grid));
    if (!points || count <= 0 || !isfinite(maxRadius) || maxRadius <= 1e-6f)
        return false;

    int *head = (int *)malloc(REFIT_GRID_BUCKETS * sizeof(int));
    int *next = (int *)malloc((size_t)count * sizeof(int));
    if (!head || !next)
    {
        free(head);
        free(next);
        return false;
    }
    memset(head, -1, REFIT_GRID_BUCKETS * sizeof(int));

    const float invCell = 1.0f / (maxRadius * 1.0001f);
    for (int i = 0; i < count; ++i)
    {
        int cx = (int)floorf(points[i].pos.x * invCell);
        int cy = (int)floorf(points[i].pos.y * invCell);
        int cz = (int)floorf(points[i].pos.z * invCell);
        uint32_t b = RefitCellHash(cx, cy, cz);
        next[i] = head[b];
        head[b] = i;
    }

    grid->points = points;
    grid->head = head;
    grid->next = next;
    grid->count = count;
    grid->invCell = invCell;
    return true;
}

static void RefitGrid_Free(RefitGrid *grid)
{
    free(grid->head);
    free(grid->next);
    memset(grid, 0, sizeof(*grid));
}

// Exact nearest-point query within `maxD2` using 3x3x3 cell neighborhood (15-25x faster than
// linear Y-band scan, with identical strict radius and earliest-vertex tie-break).
static const RefitPoint *RefitGrid_Nearest(const RefitGrid *grid, Vector3 p, float maxD2)
{
    if (!grid || !grid->head || grid->count <= 0 || !FiniteVec(p))
        return NULL;

    const int qcx = (int)floorf(p.x * grid->invCell);
    const int qcy = (int)floorf(p.y * grid->invCell);
    const int qcz = (int)floorf(p.z * grid->invCell);
    const RefitPoint *points = grid->points;
    const int *head = grid->head;
    const int *next = grid->next;

    const RefitPoint *best = NULL;
    float bestD2 = maxD2;

    for (int dz = -1; dz <= 1; ++dz)
    {
        for (int dy = -1; dy <= 1; ++dy)
        {
            for (int dx = -1; dx <= 1; ++dx)
            {
                int idx = head[RefitCellHash(qcx + dx, qcy + dy, qcz + dz)];
                while (idx >= 0)
                {
                    const RefitPoint *cand = &points[idx];
                    float rx = p.x - cand->pos.x;
                    float ry = p.y - cand->pos.y;
                    float rz = p.z - cand->pos.z;
                    float d2 = rx * rx + ry * ry + rz * rz;
                    if (d2 < bestD2 || (best && d2 == bestD2 && cand->order < best->order))
                    {
                        bestD2 = d2;
                        best = cand;
                    }
                    idx = next[idx];
                }
            }
        }
    }
    return best;
}

static inline float SmoothstepF(float e0, float e1, float x)
{
    if (fabsf(e1 - e0) < 1e-6f) return (x >= e1) ? 1.0f : 0.0f;
    float t = Clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float SampleHeadSkullR(const HeadBoundsInfo *hb, Vector3 dir)
{
    if (!hb || !hb->hasSkullMap) return 0.0f;
    float len = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1e-6f) return 0.0f;
    float nx = dir.x / len, ny = dir.y / len, nz = dir.z / len;
    float elAng = asinf(Clamp(ny, -1.0f, 1.0f));
    float azAng = atan2f(nx, nz);
    float fe = (elAng / PI + 0.5f) * (float)HEAD_SKULL_EL - 0.5f;
    float fa = (azAng / (2.0f * PI) + 0.5f) * (float)HEAD_SKULL_AZ - 0.5f;
    int e0 = (int)floorf(fe);
    int a0 = (int)floorf(fa);
    float te = fe - (float)e0;
    float ta = fa - (float)a0;
    int e1 = e0 + 1;
    if (e0 < 0) { e0 = 0; te = 0.0f; }
    if (e0 >= HEAD_SKULL_EL) { e0 = HEAD_SKULL_EL - 1; te = 0.0f; }
    if (e1 < 0) e1 = 0;
    if (e1 >= HEAD_SKULL_EL) e1 = HEAD_SKULL_EL - 1;
    int aa0 = ((a0 % HEAD_SKULL_AZ) + HEAD_SKULL_AZ) % HEAD_SKULL_AZ;
    int aa1 = (aa0 + 1) % HEAD_SKULL_AZ;
    float r00 = hb->skullR[e0][aa0];
    float r10 = hb->skullR[e0][aa1];
    float r01 = hb->skullR[e1][aa0];
    float r11 = hb->skullR[e1][aa1];
    float r0 = r00 + (r10 - r00) * ta;
    float r1 = r01 + (r11 - r01) * ta;
    return r0 + (r1 - r0) * te;
}

static Model ModularVboCache_GetSlotModel(const ModularInstance *inst, int slot, int itemIdx, Model srcModel);

static Model GroomRefit_GetModel(const ModularInstance *inst, int slot, int itemIdx,
                                 Model srcModel, int bodyIdx, Model bodyModel,
                                 int innerItemIdx, Model innerLayer)
{
    int gi = GroomSlotToIdx(slot);
    if (gi < 0 || !inst || srcModel.meshCount <= 0 || bodyModel.meshCount <= 0)
        return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);

    // Exact canonical male_body.glb reference measurements (relative to mixamorig:Head bindPos)
    const Vector3 refCenter = { -0.0002f,  0.0583f, 0.0498f };
    const Vector3 refHalf   = {  0.0982f,  0.1218f, 0.1043f };
    const float   refChinY  = -0.0635f;
    const bool isHeadSlot = !IsFittedClothing((ModularSlot)slot);
    HeadBoundsInfo tgt = {0};
    if (isHeadSlot)
    {
        // FaceMorph only deforms facial features (nose/jaw/chin/cheeks), never the upper cranium;
        // measuring morphed face bounds would shift the hair cap off the skull when sliders move.
        bool hasMorphs = (slot != MODULAR_SLOT_HAIR) &&
                         FaceMorph_HasNonZero(inst->faceMorphWeights, MODULAR_FACE_MORPH_COUNT);
        tgt = hasMorphs ? MeasureBodyHeadBounds(bodyModel) : GetBodyBounds(bodyIdx, bodyModel);
        if (!tgt.valid) return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);
        float dCenter = fabsf(tgt.center.x - refCenter.x) + fabsf(tgt.center.y - refCenter.y) + fabsf(tgt.center.z - refCenter.z);
        float dHalf = fabsf(tgt.halfExtents.x - refHalf.x) + fabsf(tgt.halfExtents.y - refHalf.y) + fabsf(tgt.halfExtents.z - refHalf.z);
        bool needHairUniversalFit = (slot == MODULAR_SLOT_HAIR) && (tgt.earL.valid || tgt.earR.valid || tgt.hasSkullMap);
        if (!hasMorphs && !needHairUniversalFit && dCenter < 0.005f && dHalf < 0.005f)
            return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);
    }

    InstanceCache *cache = FindInstanceCache(inst, true);
    if (!cache) return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);
    GroomRefitEntry *e = &cache->groom;
    if (isHeadSlot)
    {
        bool needMorphInvalidation = (slot == MODULAR_SLOT_EYEBROWS || slot == MODULAR_SLOT_BEARD) &&
                                     e->morphStamp != inst->faceMorphStamp;
        if (e->headIdx != bodyIdx || e->headSource != bodyModel.meshes || needMorphInvalidation)
        {
            for (int g = 0; g < 3; ++g) GroomRefit_UnloadSlot(e, g);
            e->headIdx = bodyIdx;
            e->headSource = bodyModel.meshes;
            e->morphStamp = inst->faceMorphStamp;
        }
    }
    else if (e->bodyIdx != bodyIdx || e->bodySource != bodyModel.meshes)
    {
        for (int g = 3; g < BODY_REFIT_SLOTS; ++g) GroomRefit_UnloadSlot(e, g);
        e->bodyIdx = bodyIdx;
        e->bodySource = bodyModel.meshes;
    }
    if (e->itemIdx[gi] == itemIdx && e->innerItemIdx[gi] == innerItemIdx &&
        e->itemSources[gi] == srcModel.meshes && ValidModel(e->fitted[gi]))
        return e->fitted[gi];

    GroomRefit_UnloadSlot(e, gi);
    if (!isHeadSlot)
    {
        int pushed = 0;
        Model fitted = GarmentFit_Create(bodyModel, srcModel, innerLayer, (ModularSlot)slot, &pushed);
        if (!ValidModel(fitted)) return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);
        e->fitted[gi] = fitted;
        e->itemIdx[gi] = itemIdx;
        e->innerItemIdx[gi] = innerItemIdx;
        e->itemSources[gi] = srcModel.meshes;
        e->ownsGeometry[gi] = true;
        TraceLog(LOG_INFO, "MODULAR: Auto-fitted clothing slot %d (item %d) to body %d (%d adjusted vertices)",
                 slot, itemIdx, bodyIdx, pushed);
        return fitted;
    }

    Model clone = CharacterModel_CloneSkinnedModel(srcModel);
    if (!ValidModel(clone)) return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);
    if (!AllocateRefitVertices(&clone, srcModel))
    {
        CharacterModel_UnloadSkinnedClone(&clone);
        return ModularVboCache_GetSlotModel(inst, slot, itemIdx, srcModel);
    }

    // Grooming refit path (HAIR, EYEBROWS, BEARD)
    Vector3 groomHeadBone = FindHeadBoneBindPos(srcModel);
    float sx = Clamp(tgt.halfExtents.x / refHalf.x, 0.72f, 1.32f);
    float sy = Clamp(tgt.halfExtents.y / refHalf.y, 0.72f, 1.32f);
    float sz = Clamp(tgt.halfExtents.z / refHalf.z, 0.72f, 1.32f);
    float sUni = (sx + sy + sz) * (1.0f / 3.0f);
    const float tgtHeadH = fmaxf(0.14f, 2.0f * tgt.halfExtents.y);

    // Pre-classify hair archetype automatically (works on ANY hairstyle):
    // Does this hair hang as a long curtain strictly BELOW the earlobe in the lateral ear zone?
    bool isEarCurtain = false;
    if (slot == MODULAR_SLOT_HAIR && (tgt.earL.valid || tgt.earR.valid))
    {
        const EarRegionInfo *refEar = tgt.earL.valid ? &tgt.earL : &tgt.earR;
        float belowLobeY = (refEar->center.y - refEar->half.y) - 0.035f;
        int curtainVerts = 0;
        for (int m = 0; m < srcModel.meshCount && !isEarCurtain; ++m)
        {
            const Mesh *sm = &srcModel.meshes[m];
            if (!sm->vertices || sm->vertexCount <= 0) continue;
            for (int i = 0; i < sm->vertexCount; ++i)
            {
                float lx = sm->vertices[i * 3 + 0] - groomHeadBone.x;
                float ly = sm->vertices[i * 3 + 1] - groomHeadBone.y;
                float lz = sm->vertices[i * 3 + 2] - groomHeadBone.z;
                float wx = tgt.center.x + (lx - refCenter.x) * sx;
                float wy = (ly < refChinY) ? (tgt.chinY + (ly - refChinY) * sUni)
                                           : (tgt.center.y + (ly - refCenter.y) * sy);
                float wz = tgt.center.z + (lz - refCenter.z) * sz;
                if (wy < belowLobeY && fabsf(wx - tgt.center.x) >= refEar->rootX - 0.005f &&
                    wz >= refEar->center.z - 0.032f && wz <= refEar->center.z + 0.048f)
                {
                    if (++curtainVerts >= 28) { isEarCurtain = true; break; }
                }
            }
        }
    }

    bool doShrinkWrap = (slot == MODULAR_SLOT_EYEBROWS || slot == MODULAR_SLOT_BEARD);
    int faceCount = 0;
    RefitPoint *facePoints = NULL;
    if (doShrinkWrap)
    {
        int totalBodyVerts = 0;
        for (int mi = 0; mi < bodyModel.meshCount; ++mi)
        {
            if (bodyModel.meshes[mi].vertices && bodyModel.meshes[mi].normals && bodyModel.meshes[mi].vertexCount > 0)
                totalBodyVerts += bodyModel.meshes[mi].vertexCount;
        }
        if (totalBodyVerts > 0 && (size_t)totalBodyVerts <= SIZE_MAX / sizeof(RefitPoint))
            facePoints = (RefitPoint *)malloc((size_t)totalBodyVerts * sizeof(RefitPoint));
        if (facePoints)
        {
            int orderCounter = 0;
            for (int mi = 0; mi < bodyModel.meshCount; ++mi)
            {
                const Mesh *bm = &bodyModel.meshes[mi];
                if (!bm->vertices || !bm->normals || bm->vertexCount <= 0) continue;
                for (int i = 0; i < bm->vertexCount; ++i)
                {
                    float lx = bm->vertices[i * 3 + 0] - tgt.headBone.x;
                    float ly = bm->vertices[i * 3 + 1] - tgt.headBone.y;
                    float lz = bm->vertices[i * 3 + 2] - tgt.headBone.z;
                    float nz = bm->normals[i * 3 + 2];
                    if (fabsf(lx) <= 0.14f && ly >= tgt.chinY - 0.03f && lz >= tgt.center.z - 0.02f && nz > -0.20f)
                    {
                        Vector3 p = {lx, ly, lz};
                        Vector3 n = {bm->normals[i * 3 + 0], bm->normals[i * 3 + 1], nz};
                        if (!FiniteVec(p) || !FiniteVec(n)) continue;
                        float nLenSq = n.x * n.x + n.y * n.y + n.z * n.z;
                        if (!isfinite(nLenSq) || nLenSq < 1e-10f) continue;
                        float invN = 1.0f / sqrtf(nLenSq);
                        facePoints[faceCount++] = (RefitPoint){
                            p, (Vector3){n.x * invN, n.y * invN, n.z * invN}, orderCounter++
                        };
                    }
                }
            }
        }
    }

    const float faceSearchRadius = 0.025f; // 2.5 cm
    const float faceSearchD2 = faceSearchRadius * faceSearchRadius;
    RefitGrid faceGrid = {0};
    bool hasFaceGrid = doShrinkWrap && RefitGrid_Build(&faceGrid, facePoints, faceCount, faceSearchRadius);

    int earAdjusted = 0;
    int skullAdjusted = 0;
    for (int m = 0; m < clone.meshCount; m++)
    {
        Mesh *mesh = &clone.meshes[m];
        int vc = mesh->vertexCount;
        if (vc <= 0 || !srcModel.meshes[m].vertices)
            continue;
        float *newV = mesh->vertices;
        const float *srcV = srcModel.meshes[m].vertices;
        for (int i = 0; i < vc; i++)
        {
            float lx = srcV[i * 3 + 0] - groomHeadBone.x;
            float ly = srcV[i * 3 + 1] - groomHeadBone.y;
            float lz = srcV[i * 3 + 2] - groomHeadBone.z;

            // Stage 1: Proportions warp from canonical head-local box to target head-local box.
            // Eyebrows anchor vertically to the cranial top (topY) rather than center.y so a
            // shorter chin on female_body.glb never shifts eyebrows +5mm upward into double brows!
            float wx = tgt.center.x + (lx - refCenter.x) * sx;
            float wy;
            if (slot == MODULAR_SLOT_HAIR && ly < refChinY) {
                wy = tgt.chinY + (ly - refChinY) * sUni;
            } else if (slot == MODULAR_SLOT_EYEBROWS) {
                float refTopY = refCenter.y + refHalf.y;
                float tgtTopY = tgt.center.y + tgt.halfExtents.y;
                wy = tgtTopY + (ly - refTopY) * sy;
            } else {
                wy = tgt.center.y + (ly - refCenter.y) * sy;
            }
            float wz = tgt.center.z + (lz - refCenter.z) * sz;

            // Stage 2 (HAIR): Universal non-rigid spherical cranial dome clearance +
            // automatic Left/Right ear exclusion or curtain vaulting (works on ANY head!)
            if (slot == MODULAR_SLOT_HAIR)
            {
                const EarRegionInfo *ear = (wx >= tgt.center.x) ? &tgt.earL : &tgt.earR;
                bool inEarBand = false;

                if (ear->valid)
                {
                    float dx = wx - tgt.center.x;
                    float sgn = (dx >= 0.0f) ? 1.0f : -1.0f;
                    float ax = fabsf(dx);
                    float padY = isEarCurtain ? 0.008f : 0.0015f;
                    float padZ = isEarCurtain ? 0.009f : 0.0020f;
                    float ry = ear->half.y + padY;
                    float rz = ear->half.z + padZ;
                    float pivY = ear->center.y - 0.002f;
                    float pivZ = ear->center.z - 0.001f;
                    float ny = (wy - pivY) / ry;
                    float nz = (wz - pivZ) / rz;
                    float ell2 = ny * ny + nz * nz;

                    float ellLimit = isEarCurtain ? 1.45f : 1.12f;
                    if (ell2 < ellLimit && ax > ear->rootX - 0.006f)
                    {
                        inEarBand = true;
                        float dist = sqrtf(fmaxf(ell2, 1e-6f));
                        if (!isEarCurtain)
                        {
                            // Ear-exposed style (short/ponytail/bun/braid):
                            // Recess hair strictly inside the ear silhouette behind the ear cartilage
                            // (zero bald halo above the ear, zero dark hair inside the ear bowl!)
                            float tIn = SmoothstepF(1.06f, 0.72f, dist);
                            float targetX = ear->rootX - 0.0015f;
                            if (ax > targetX && tIn > 0.001f)
                            {
                                ax = ax + (targetX - ax) * tIn;
                                wx = tgt.center.x + sgn * ax;
                                ++earAdjusted;
                            }
                            if (dist < 1.00f)
                            {
                                float tSlide = SmoothstepF(1.00f, 0.40f, dist) *
                                               SmoothstepF(ear->rootX - 0.004f, ear->rootX + 0.006f, fabsf(dx));
                                float outDist = 1.02f;
                                float uy = (dist > 0.05f) ? (ny / dist) : 1.0f;
                                float uz = (dist > 0.05f) ? (nz / dist) : 0.0f;
                                float outY = pivY + uy * outDist * ry;
                                float outZ = pivZ + uz * outDist * rz;
                                wy += (outY - wy) * (0.28f * tSlide);
                                wz += (outZ - wz) * (0.28f * tSlide);
                            }
                        }
                        else
                        {
                            // Long flowing curtain: vault smoothly OUTSIDE the outer ear helix so ear tips never poke through
                            float targetTipX = ear->tipX + 0.0065f;
                            if (ax < targetTipX)
                            {
                                float tOut = SmoothstepF(1.45f, 0.45f, dist);
                                ax = ax + (targetTipX - ax) * tOut;
                                wx = tgt.center.x + sgn * ax;
                                ++earAdjusted;
                            }
                        }
                    }
                }

                // Non-rigid spherical cranial dome clearance (outside ear zone) for any head shape
                if (!inEarBand && tgt.hasSkullMap && wy >= tgt.chinY + 0.38f * tgtHeadH)
                {
                    Vector3 rel = { wx - tgt.center.x, wy - tgt.center.y, wz - tgt.center.z };
                    float r = sqrtf(rel.x * rel.x + rel.y * rel.y + rel.z * rel.z);
                    if (r > 0.04f && r < 0.160f)
                    {
                        float rSkull = SampleHeadSkullR(&tgt, rel);
                        float need = (rSkull + 0.0028f) - r;
                        if (need > 0.0f && need < 0.026f)
                        {
                            float invR = 1.0f / r;
                            wx += rel.x * invR * need;
                            wy += rel.y * invR * need;
                            wz += rel.z * invR * need;
                            ++skullAdjusted;
                        }
                    }
                }
            }

            // Stage 2 (EYEBROWS / BEARD): Conformal surface shrink-wrap in head-local space
            if (hasFaceGrid)
            {
                bool freeHangingBeard = (slot == MODULAR_SLOT_BEARD && wy < tgt.chinY - 0.006f);
                if (!freeHangingBeard)
                {
                    const RefitPoint *best = RefitGrid_Nearest(&faceGrid, (Vector3){wx, wy, wz}, faceSearchD2);
                    if (best)
                    {
                        Vector3 pn = best->pos;
                        Vector3 nn = best->normal;
                        float signedD = (wx - pn.x) * nn.x + (wy - pn.y) * nn.y + (wz - pn.z) * nn.z;
                        // Eyebrows: single conformal alpha-card sheet hugs the brow ridge tightly [0.9..2.8 mm].
                        // Beards: keep roots >=0.8 mm proud of any morphed/female face while preserving full
                        // 3D layered hair-card volume up to 26 mm!
                        float minClr = (slot == MODULAR_SLOT_EYEBROWS) ? 0.0009f : 0.0008f;
                        float maxClr = (slot == MODULAR_SLOT_EYEBROWS) ? 0.0028f : 0.0260f;
                        if (signedD < minClr)
                        {
                            float push = minClr - signedD;
                            wx += nn.x * push;
                            wy += nn.y * push;
                            wz += nn.z * push;
                        }
                        else if (signedD > maxClr)
                        {
                            float pull = signedD - maxClr;
                            wx -= nn.x * pull;
                            wy -= nn.y * pull;
                            wz -= nn.z * pull;
                        }
                    }
                }
            }

            newV[i * 3 + 0] = groomHeadBone.x + wx;
            newV[i * 3 + 1] = groomHeadBone.y + wy;
            newV[i * 3 + 2] = groomHeadBone.z + wz;
        }
        if (mesh->animVertices)
            memcpy(mesh->animVertices, newV, (size_t)vc * 3 * sizeof(float));
        if (mesh->vboId != NULL)
            UpdateMeshBuffer(*mesh, SHADER_LOC_VERTEX_POSITION, newV, vc * 3 * (int)sizeof(float), 0);
    }

    RefitGrid_Free(&faceGrid);
    free(facePoints);

    e->fitted[gi] = clone;
    e->itemIdx[gi] = itemIdx;
    e->itemSources[gi] = srcModel.meshes;
    TraceLog(LOG_INFO, "MODULAR: Auto-fitted slot %d (item %d) to head %d (scale %.2fx%.2fx%.2f, ear=%s[%d], skull=%d)",
             slot, itemIdx, bodyIdx, sx, sy, sz, isEarCurtain ? "curtain" : "carve", earAdjusted, skullAdjusted);
    return e->fitted[gi];
}

static Model ModularVboCache_GetSlotModel(const ModularInstance *inst, int slot, int itemIdx, Model srcModel)
{
    if (!ValidModel(srcModel)) return (Model){0};
    if (!inst || !inst->useUniqueGpuBuffers) return srcModel;
    if (slot >= MODULAR_SLOT_COUNT) return (Model){0};
    InstanceCache *cache = FindInstanceCache(inst, true);
    if (!cache) return (Model){0}; // Never silently share a unique mutable VBO.

    ModularInstanceVboCache *c = &cache->vbo;
    if (slot < 0)
    {
        if (c->fallbackSource != srcModel.meshes)
        {
            CharacterModel_UnloadSkinnedClone(&c->baseBodyFallback);
            c->hasBaseBodyFallback = false;
            c->fallbackSource = srcModel.meshes;
        }
        if (!c->hasBaseBodyFallback)
        {
            c->baseBodyFallback = CharacterModel_CloneSkinnedModel(srcModel);
            c->hasBaseBodyFallback = ValidModel(c->baseBodyFallback);
        }
        return c->baseBodyFallback;
    }
    if (c->slotSourceIdx[slot] != itemIdx || c->slotSources[slot] != srcModel.meshes || !ValidModel(c->slotClones[slot]))
    {
        CharacterModel_UnloadSkinnedClone(&c->slotClones[slot]);
        c->slotClones[slot] = CharacterModel_CloneSkinnedModel(srcModel);
        c->slotSourceIdx[slot] = itemIdx;
        c->slotSources[slot] = srcModel.meshes;
    }
    return c->slotClones[slot];
}

// -----------------------------------------------------------------------------
// System Lifecycle & Registry
// -----------------------------------------------------------------------------

void ModularSystem_Init(void)
{
    if (s_systemInitialized)
        return;
    s_itemCount = 0;
    memset(s_itemRegistry, 0, sizeof(s_itemRegistry));
    memset(s_itemHash, 0, sizeof(s_itemHash));
    memset(s_bodyBounds, 0, sizeof(s_bodyBounds));
    s_systemInitialized = true;
    TraceLog(LOG_INFO, "MODULAR_SYSTEM: Initialized modular character management system.");
}

void ModularSystem_Shutdown(void)
{
    FaceDetail_Shutdown();
    FaceMorph_Shutdown();
    WeaponTrail_ReleaseResources();
    ClearAllInstanceCaches();
    memset(s_bodyBounds, 0, sizeof(s_bodyBounds));
    s_frameValid = false;
    s_itemCount = 0;
    memset(s_itemRegistry, 0, sizeof(s_itemRegistry));
    memset(s_itemHash, 0, sizeof(s_itemHash));
    s_systemInitialized = false;
    TraceLog(LOG_INFO, "MODULAR_SYSTEM: Shutdown modular system.");
}

int ModularSystem_FindItem(const char *id)
{
    if (!id || !id[0] || s_itemCount <= 0)
        return -1;
    uint32_t b = HashIdStr(id);
    while (s_itemHash[b])
    {
        int idx = s_itemHash[b] - 1;
        if (strcmp(s_itemRegistry[idx].id, id) == 0)
            return idx;
        b = (b + 1u) & MODULAR_ITEM_HASH_MASK;
    }
    return -1;
}

int ModularSystem_RegisterItem(const char *id, ModularSlot slot, bool isSkinned,
                               const char *boneSocket, Vector3 offsetPos, Vector3 offsetRotEuler,
                               const char *modelGlbPath)
{
    if (!id || !id[0] || !modelGlbPath || !ValidSlot(slot) ||
        strlen(id) >= sizeof(s_itemRegistry[0].id) ||
        (boneSocket && strlen(boneSocket) >= sizeof(s_itemRegistry[0].boneSocket)) ||
        !FiniteVec(offsetPos) || !FiniteVec(offsetRotEuler))
        return -1;

    uint32_t b = HashIdStr(id);
    while (s_itemHash[b])
    {
        int existing = s_itemHash[b] - 1;
        if (strcmp(s_itemRegistry[existing].id, id) == 0)
            return (s_itemRegistry[existing].slot == slot) ? existing : -1;
        b = (b + 1u) & MODULAR_ITEM_HASH_MASK;
    }

    if (s_itemCount >= MODULAR_MAX_ITEMS)
        return -1;

    int idx = s_itemCount++;
    ModularItemDef *item = &s_itemRegistry[idx];
    memset(item, 0, sizeof(ModularItemDef));
    CopyStrBounded(item->id, sizeof(item->id), id);
    item->slot = slot;
    item->isSkinned = isSkinned;
    if (boneSocket && boneSocket[0] != '\0')
        CopyStrBounded(item->boneSocket, sizeof(item->boneSocket), boneSocket);

    // Compute local socket offset matrix (row-vector convention: rotate then translate)
    Matrix rotX = MatrixRotateX(offsetRotEuler.x * DEG2RAD);
    Matrix rotY = MatrixRotateY(offsetRotEuler.y * DEG2RAD);
    Matrix rotZ = MatrixRotateZ(offsetRotEuler.z * DEG2RAD);
    Matrix rot = MatrixMultiply(MatrixMultiply(rotZ, rotY), rotX);
    Matrix trans = MatrixTranslate(offsetPos.x, offsetPos.y, offsetPos.z);
    item->localOffset = MatrixMultiply(rot, trans);

    // Load 3D model if path is valid (do not gate with FileExists: fails on Android APK assets)
    if (modelGlbPath[0] != '\0')
    {
        item->model = ResourceManager_LoadModel(modelGlbPath);
        if (item->model.meshCount > 0 && item->model.meshes != NULL)
        {
            SurfaceMaterial_Apply(&item->model);
            item->loaded = true;
            item->hasClothBones = isSkinned && ModelHasClothBones(item->model);
            TraceLog(LOG_INFO, "MODULAR_SYSTEM: Registered item [%2d] '%s' (slot %d, %s%s, %d meshes)",
                     idx, id, (int)slot,
                     isSkinned ? "SKINNED" : "SOCKET",
                     item->hasClothBones ? "+CLOTH" : "",
                     item->model.meshCount);
        }
        else
        {
            item->model = (Model){0};
            item->loaded = false;
            item->hasClothBones = false;
            TraceLog(LOG_WARNING, "MODULAR_SYSTEM: Failed to load model for item '%s' from '%s'", id, modelGlbPath);
        }
    }
    else
    {
        item->model = (Model){0};
        item->loaded = false;
        item->hasClothBones = false;
    }

    s_itemHash[b] = idx + 1;
    return idx;
}

const ModularItemDef *ModularSystem_GetItem(int index)
{
    if (index < 0 || index >= s_itemCount)
        return NULL;
    return &s_itemRegistry[index];
}

void ModularSystem_SetBodyCoverage(int itemIndex, const ModularBodyCoverage coverage[MODULAR_MAX_BODY_COVERAGE])
{
    if (itemIndex < 0 || itemIndex >= s_itemCount || !coverage) return;
    memcpy(s_itemRegistry[itemIndex].bodyCoverage, coverage, sizeof(s_itemRegistry[itemIndex].bodyCoverage));
}

// -----------------------------------------------------------------------------
// Instance Management & Cloth Lifecycle
// -----------------------------------------------------------------------------

void ModularInstance_Init(ModularInstance *inst, ModularTier tier)
{
    if (!inst)
        return;
    ModularInstance_ReleaseRenderCache(inst);
    memset(inst, 0, sizeof(ModularInstance));
    inst->tier = tier;
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
        inst->loadout.itemIndices[s] = -1;
    CharacterModel_ResetState(&inst->animState);
    SpringBone_Init(&inst->springBones);
    WeaponTrail_Init(&inst->weaponTrail);
    inst->scale = 1.0f;
    inst->tint = WHITE;
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
        inst->slotTints[s] = WHITE;
    inst->faceMorphStamp = 0u;
    inst->faceDetailId = 0;
    inst->lastClothStepTime = -1.0;
    inst->active = true;
}

static inline Color EffectiveSlotTint(Color baseTint, Color slotTint)
{
    if (slotTint.r == 255 && slotTint.g == 255 && slotTint.b == 255 && slotTint.a == 255)
        return baseTint;
    return ColorTint(baseTint, slotTint);
}

void ModularInstance_SetSlotTint(ModularInstance *inst, ModularSlot slot, Color tint)
{
    if (!inst || slot < 0 || slot >= MODULAR_SLOT_COUNT)
        return;
    inst->slotTints[slot] = tint;
}

void ModularInstance_SetFaceMorphWeights(ModularInstance *inst, const float *weights, int count)
{
    if (!inst)
        return;
    bool changed = false;
    for (int i = 0; i < MODULAR_FACE_MORPH_COUNT; ++i)
    {
        float v = (weights && i < count && isfinite(weights[i])) ? Clamp(weights[i], -1.0f, 1.0f) : 0.0f;
        if (fabsf(inst->faceMorphWeights[i] - v) > 1e-4f)
        {
            inst->faceMorphWeights[i] = v;
            changed = true;
        }
    }
    if (changed)
        inst->faceMorphStamp++;
}

void ModularInstance_SetFaceDetail(ModularInstance *inst, int detailId)
{
    if (!inst)
        return;
    inst->faceDetailId = (detailId >= 0) ? detailId : 0;
}

typedef struct {
    float time;
    float dt;
    bool  hasMotion;
} ModularClothWindCtx;

static Vector3 ModularInstance_SampleWind(Vector3 worldPos, void *userData)
{
    const ModularClothWindCtx *ctx = (const ModularClothWindCtx *)userData;
    const float t = ctx ? ctx->time : 0.0f;
    if (!ctx || !ctx->hasMotion)
        return Wind_EvaluateVelocity(worldPos, t);

    Vector3 bgWind = Wind_EvaluateBackgroundVelocity(worldPos, t);
    BodyPhysicalProperties clothBody = {.massKg = 0.35f, .immersionFraction = 1.0f};
    MediumProperties medium = {.densityKgM3 = 1.225f, .velocityMps = bgWind};
    ReceiverConstraints constraints = {.mode = RECEIVER_FREE, .permittedAxes = {1, 1, 1}};
    FieldSample sample = {0};
    MotionFields_SampleBody(worldPos, (Vector3){0}, &clothBody, &medium, &constraints,
                            ctx->dt, MOTION_RECEIVER_CLOTH | MOTION_RECEIVER_FOLIAGE, NULL, &sample);

    Vector3 vel = (sample.mediumIsAbsolute && sample.mediumWeight > 0.0f &&
                   isfinite(sample.mediumVelocityMps.x) && isfinite(sample.mediumVelocityMps.y) && isfinite(sample.mediumVelocityMps.z))
                      ? sample.mediumVelocityMps
                      : bgWind;
    Vector3 forcePush = {
        sample.accelerationMps2.x + sample.forceNewtons.x * 0.65f,
        sample.accelerationMps2.y + sample.forceNewtons.y * 0.65f,
        sample.accelerationMps2.z + sample.forceNewtons.z * 0.65f
    };
    if (isfinite(forcePush.x) && isfinite(forcePush.y) && isfinite(forcePush.z))
    {
        vel.x += forcePush.x * 0.25f;
        vel.y += forcePush.y * 0.25f;
        vel.z += forcePush.z * 0.25f;
    }
    float spdSq = vel.x * vel.x + vel.y * vel.y + vel.z * vel.z;
    if (spdSq > 22.0f * 22.0f)
    {
        float inv = 22.0f / sqrtf(spdSq);
        vel.x *= inv;
        vel.y *= inv;
        vel.z *= inv;
    }
    return vel;
}

static int RegisterSlotClothIfActive(ModularInstance *inst, ModularSlot slot, int *garmentCount)
{
    int idx = inst->loadout.itemIndices[slot];
    if (idx < 0 || idx >= s_itemCount)
        return 0;
    ModularItemDef *item = &s_itemRegistry[idx];
    if (!VisibleItem(inst, slot) || !item->isSkinned || !item->hasClothBones)
        return 0;

    int reg = SpringBone_RegisterModelCloth(&inst->springBones, &item->model);
    if (reg > 0 && garmentCount)
        (*garmentCount)++;
    return reg;
}

// Rebuilds the secondary-motion rig from active worn garments only (ignoring
// base body and slots suppressed by a full outfit).
void ModularInstance_RebuildCloth(ModularInstance *inst)
{
    if (!inst)
        return;

    SpringBone_Init(&inst->springBones);
    inst->lastClothStepTime = -1.0;
    InstanceCache *cache = FindInstanceCache(inst, false);
    if (cache) cache->clothFrameValid = false;

    int registered = 0;
    int garments = 0;
    bool hasFullOutfit = VisibleItem(inst, MODULAR_SLOT_FULL_OUTFIT);

    // 1. Register Full Outfit first so its primary cloth chain dimensions take priority
    if (hasFullOutfit)
        registered += RegisterSlotClothIfActive(inst, MODULAR_SLOT_FULL_OUTFIT, &garments);

    // 2. Register remaining visible skinned slots with cloth bones
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        if (s == MODULAR_SLOT_BASE_BODY || s == MODULAR_SLOT_FULL_OUTFIT)
            continue;
        if (hasFullOutfit && (inst->occupiedSlotsMask & (UINT32_C(1) << s)))
            continue;
        registered += RegisterSlotClothIfActive(inst, (ModularSlot)s, &garments);
    }

    if (registered == 0)
    {
        SpringBone_SetupWuxiaDefaults(&inst->springBones);
    }
    else
    {
        if (VisibleItem(inst, MODULAR_SLOT_LEGS) &&
            !(hasFullOutfit && (inst->occupiedSlotsMask & MODULAR_OCCUPIED_LEGS)))
        {
            const ModularItemDef *trousers = &s_itemRegistry[inst->loadout.itemIndices[MODULAR_SLOT_LEGS]];
            if (trousers->isSkinned) SpringBone_FitTrouserColliders(&inst->springBones, &trousers->model);
        }
        TraceLog(LOG_INFO, "MODULAR: Cloth rig rebuilt with %d simulated segments from %d garment(s).",
                 registered, garments);
    }
}

bool ModularInstance_Equip(ModularInstance *inst, ModularSlot slot, const char *itemId)
{
    if (!inst || slot < 0 || slot >= MODULAR_SLOT_COUNT)
        return false;
    int idx = ModularSystem_FindItem(itemId);
    return idx >= 0 && ModularInstance_EquipIndex(inst, slot, idx);
}

// Commit a complete loadout once; rebuild the cloth solver only when cloth-bearing garments change.
bool ModularInstance_ApplyLoadout(ModularInstance *inst, const ModularLoadout *loadout,
                                  uint32_t occupiedSlotsMask, bool hideBaseBody)
{
    if (!inst || !loadout) return false;
    for (int s = 0; s < MODULAR_SLOT_COUNT; ++s)
    {
        int i = loadout->itemIndices[s];
        if (i < -1 || i >= s_itemCount || (i >= 0 && (int)s_itemRegistry[i].slot != s))
            return false;
    }

    bool clothChanged = (inst->occupiedSlotsMask != occupiedSlotsMask);
    InstanceCache *cache = FindInstanceCache(inst, false);
    if (cache && clothChanged) ClearTrouserLayer(&cache->trouserLayer);

    for (int s = 0; s < MODULAR_SLOT_COUNT; ++s)
    {
        int oldIdx = inst->loadout.itemIndices[s];
        int newIdx = loadout->itemIndices[s];
        if (oldIdx == newIdx) continue;

        if (s != MODULAR_SLOT_BASE_BODY)
        {
            bool oldCloth = (oldIdx >= 0 && oldIdx < s_itemCount && s_itemRegistry[oldIdx].hasClothBones);
            bool newCloth = (newIdx >= 0 && newIdx < s_itemCount && s_itemRegistry[newIdx].hasClothBones);
            if (oldCloth || newCloth)
                clothChanged = true;
        }
        if (s == MODULAR_SLOT_LEGS) clothChanged = true;

        if (!cache) continue;
        if (s == MODULAR_SLOT_BASE_BODY || s == MODULAR_SLOT_TORSO ||
            s == MODULAR_SLOT_FULL_OUTFIT || s == MODULAR_SLOT_LEGS)
            ClearTrouserLayer(&cache->trouserLayer);
        if (s == MODULAR_SLOT_BASE_BODY || IsFittedClothing((ModularSlot)s))
            ClearBodyClearance(&cache->clearance);
        CharacterModel_UnloadSkinnedClone(&cache->vbo.slotClones[s]);
        cache->vbo.slotSourceIdx[s] = -1;
        cache->vbo.slotSources[s] = NULL;
        int g = GroomSlotToIdx(s);
        if (g >= 0) GroomRefit_UnloadSlot(&cache->groom, g);
        if (s == MODULAR_SLOT_BASE_BODY)
        {
            for (int k = 0; k < BODY_REFIT_SLOTS; ++k) GroomRefit_UnloadSlot(&cache->groom, k);
            cache->groom.bodyIdx = -1;
            cache->groom.bodySource = NULL;
            CharacterModel_UnloadSkinnedClone(&cache->vbo.baseBodyFallback);
            cache->vbo.hasBaseBodyFallback = false;
            cache->vbo.fallbackSource = NULL;
        }
    }

    bool weaponChanged = (inst->loadout.itemIndices[MODULAR_SLOT_WEAPON_R] != loadout->itemIndices[MODULAR_SLOT_WEAPON_R]);
    inst->loadout = *loadout;
    inst->occupiedSlotsMask = occupiedSlotsMask;
    inst->hideBaseBody = hideBaseBody;
    if (weaponChanged)
    {
        inst->weaponTrail.count = 0;
        inst->weaponTrail.hasPrev = false;
    }
    if (clothChanged)
        ModularInstance_RebuildCloth(inst);
    return true;
}

bool ModularInstance_EquipIndex(ModularInstance *inst, ModularSlot slot, int itemIndex)
{
    if (!inst || !ValidSlot(slot)) return false;
    ModularLoadout next = inst->loadout;
    next.itemIndices[slot] = itemIndex;
    return ModularInstance_ApplyLoadout(inst, &next, inst->occupiedSlotsMask, inst->hideBaseBody);
}

bool ModularInstance_HasWeapon(const ModularInstance *inst)
{
    if (!inst || !inst->active)
        return false;
    if (inst->occupiedSlotsMask & (UINT32_C(1) << MODULAR_SLOT_WEAPON_R))
        return false;
    return inst->loadout.itemIndices[MODULAR_SLOT_WEAPON_R] >= 0;
}

void ModularInstance_Update(ModularInstance *inst, float dt, bool isMoving)
{
    if (!inst || !inst->active)
        return;
    bool hasWeapon = ModularInstance_HasWeapon(inst);
    CharacterAnimSlot baseSlot = hasWeapon
        ? (isMoving ? CHAR_ANIM_SWORD_WALK : CHAR_ANIM_SWORD_IDLE)
        : (isMoving ? CHAR_ANIM_WALK : CHAR_ANIM_IDLE);
    CharacterModel_UpdateLocomotion(&inst->animState, dt, baseSlot);
    ModularInstance_UpdateCloth(inst, dt);
}

void ModularInstance_UpdateCloth(ModularInstance *inst, float dt)
{
    if (!inst || !inst->active || inst->springBones.boneCount <= 0)
        return;
    if (!isfinite(dt) || dt <= 1.0e-5f || !ValidWorld(inst->position, inst->yaw, inst->scale))
        return;

    // Prevent double-stepping in the same frame when both Update() and Draw() or Shadow+Main run.
    double now = GetTime();
    InstanceCache *cache = s_frameValid ? FindInstanceCache(inst, true) : NULL;
    if (cache)
    {
        if (cache->clothFrameValid && cache->clothFrame == s_frameId) return;
        cache->clothFrame = s_frameId;
        cache->clothFrameValid = true;
    }
    else
    {
        double minWindow = fmin(0.002, (double)dt * 0.5);
        if (inst->lastClothStepTime >= 0.0 && now >= inst->lastClothStepTime &&
            (now - inst->lastClothStepTime) < minWindow)
            return;
    }
    inst->lastClothStepTime = now;

    float safeScale = (inst->scale > 0.0001f) ? inst->scale : 1.0f;
    float elapsed = (float)TimeFX_Elapsed();
    Vector3 mLo = {0}, mHi = {0};
    ModularClothWindCtx windCtx = {
        .time = (elapsed > 0.0f && isfinite(elapsed)) ? elapsed : (float)now,
        .dt = dt,
        .hasMotion = MotionFields_GetAnchoredBounds(MOTION_RECEIVER_CLOTH | MOTION_RECEIVER_FOLIAGE, &mLo, &mHi)
    };

    SpringBone_UpdateWithWind(&inst->springBones, &inst->animState, inst->position, inst->yaw,
                              safeScale, dt, ModularInstance_SampleWind, &windCtx);
}

// -----------------------------------------------------------------------------
// Socket Transforms & Blade Kinematics
// -----------------------------------------------------------------------------

static inline Matrix ComposeModelToWorldMatrix(Vector3 charPos, float charYaw, float charScale)
{
    float c = cosf(charYaw) * charScale;
    float s = sinf(charYaw) * charScale;
    return (Matrix){
        .m0 = c,    .m4 = 0.0f,      .m8  = s,    .m12 = charPos.x,
        .m1 = 0.0f, .m5 = charScale, .m9  = 0.0f, .m13 = charPos.y,
        .m2 = -s,   .m6 = 0.0f,      .m10 = c,    .m14 = charPos.z,
        .m3 = 0.0f, .m7 = 0.0f,      .m11 = 0.0f, .m15 = 1.0f
    };
}

static Matrix ComputeSocketModelMatrix(ModularSlot slot, const char *boneSocket,
                                       const CharacterAnimState *animState, Matrix localOffset)
{
    Matrix socketModelMat = MatrixIdentity();
    bool trackedBone = false;

    if (boneSocket && boneSocket[0] != '\0')
        trackedBone = CharacterModel_GetBoneTransform(boneSocket, animState, &socketModelMat);

    if (!trackedBone)
    {
        Vector3 anchorPos = {0.0f, 0.0f, 0.0f};
        switch (slot)
        {
        case MODULAR_SLOT_HEADGEAR: anchorPos = (Vector3){ 0.00f, 1.74f,  0.00f}; break;
        case MODULAR_SLOT_MASK:     anchorPos = (Vector3){ 0.00f, 1.68f,  0.08f}; break;
        case MODULAR_SLOT_HAIR:     anchorPos = (Vector3){ 0.00f, 1.72f,  0.00f}; break;
        case MODULAR_SLOT_EYEBROWS: anchorPos = (Vector3){ 0.00f, 1.69f,  0.11f}; break;
        case MODULAR_SLOT_BEARD:    anchorPos = (Vector3){ 0.00f, 1.60f,  0.11f}; break;
        case MODULAR_SLOT_WAIST:    anchorPos = (Vector3){ 0.12f, 0.95f,  0.08f}; break;
        case MODULAR_SLOT_WEAPON_R: anchorPos = (Vector3){ 0.24f, 0.85f,  0.10f}; break;
        case MODULAR_SLOT_WEAPON_L: anchorPos = (Vector3){-0.24f, 0.85f,  0.10f}; break;
        case MODULAR_SLOT_BACK:     anchorPos = (Vector3){ 0.00f, 1.25f, -0.16f}; break;
        default:                    anchorPos = (Vector3){ 0.00f, 0.00f,  0.00f}; break;
        }
        socketModelMat = MatrixTranslate(anchorPos.x, anchorPos.y, anchorPos.z);
    }

    return AffineMultiply(localOffset, socketModelMat);
}

void ModularInstance_SetWeaponTrailElement(ModularInstance *inst, int element)
{
    if (!inst) return;
    static const Color kGlow[6] = {
        {  65, 195, 255, 255 }, // Water
        {  75, 225, 130, 255 }, // Wood
        { 255, 110,  45, 255 }, // Fire
        { 235, 155,  55, 255 }, // Earth
        { 160, 220, 255, 255 }, // Metal
        { 190, 125, 255, 255 }  // Taiji
    };
    static const Color kCore[6] = {
        { 235, 252, 255, 255 },
        { 235, 255, 235, 255 },
        { 255, 245, 200, 255 },
        { 255, 240, 200, 255 },
        { 255, 255, 255, 255 },
        { 250, 235, 255, 255 }
    };
    static const VFX_SlashPreset kPreset[6] = {
        VFX_SLASH_PRESET_WATER_CAUSTICS, // Water
        VFX_SLASH_PRESET_JADE_WIND,      // Wood
        VFX_SLASH_PRESET_FLAME_PLASMA,   // Fire
        VFX_SLASH_PRESET_CRACKED_MAGMA,  // Earth
        VFX_SLASH_PRESET_AIR_MACH,       // Metal (Vô Ảnh)
        VFX_SLASH_PRESET_SUMIE_INK       // Taiji
    };
    int idx = (element >= 0 && element < 6) ? element : 4;
    WeaponTrail_SetColors(&inst->weaponTrail, kGlow[idx], kCore[idx]);
    WeaponTrail_SetPreset(&inst->weaponTrail, (int)kPreset[idx]);
}

void ModularInstance_SetWeaponTrailPreset(ModularInstance *inst, int slashPreset)
{
    if (!inst) return;
    WeaponTrail_SetPreset(&inst->weaponTrail, slashPreset);
}

void ModularInstance_PushWeaponTrailOverride(ModularInstance *inst, int slashPreset,
                                             float widthScale, float glowScale, float duration)
{
    if (!inst) return;
    WeaponTrail_PushSkillOverride(&inst->weaponTrail, slashPreset, widthScale, glowScale, duration);
}

bool ModularInstance_GetBladeKinematics(const ModularInstance *inst,
                                        Vector3 *outWorldBase, Vector3 *outWorldTip,
                                        Vector3 *outSwingDir, Vector3 *outPlaneNormal)
{
    if (!inst) return false;
    int itemIdx = inst->loadout.itemIndices[MODULAR_SLOT_WEAPON_R];
    const char *boneSocket = "mixamorig:RightHand";
    Matrix localOffset = MatrixIdentity();
    if (itemIdx >= 0 && itemIdx < s_itemCount &&
        s_itemRegistry[itemIdx].slot == MODULAR_SLOT_WEAPON_R &&
        s_itemRegistry[itemIdx].loaded)
    {
        if (s_itemRegistry[itemIdx].boneSocket[0] != '\0')
            boneSocket = s_itemRegistry[itemIdx].boneSocket;
        localOffset = s_itemRegistry[itemIdx].localOffset;
    }

    Matrix weaponWorldMat;
    if (!ModularSystem_GetSocketMatrixEx(inst->position, inst->yaw, inst->scale,
                                         MODULAR_SLOT_WEAPON_R, boneSocket,
                                         &inst->animState, localOffset, &weaponWorldMat))
    {
        return false;
    }

    Vector3 worldBase = Vector3Transform((Vector3){0.0f, 0.10f, 0.0f}, weaponWorldMat);
    Vector3 worldTip  = Vector3Transform((Vector3){0.0f, 0.85f, 0.0f}, weaponWorldMat);
    if (outWorldBase) *outWorldBase = worldBase;
    if (outWorldTip)  *outWorldTip  = worldTip;

    if (outSwingDir || outPlaneNormal)
    {
        Vector3 bladeVec = Vector3Subtract(worldTip, worldBase);
        Vector3 swingDir = {0};
        Vector3 planeNormal = (Vector3){0.0f, 1.0f, 0.0f};
        bool computed = false;

        Vector3 tipDelta = {0};
        if (inst->weaponTrail.count >= 2)
        {
            tipDelta = Vector3Subtract(worldTip, inst->weaponTrail.points[1].tip);
            computed = true;
        }
        else if (inst->weaponTrail.hasPrev)
        {
            tipDelta = Vector3Subtract(worldTip, inst->weaponTrail.prevTip);
            computed = true;
        }

        float deltaLenSq = computed ? Vector3LengthSqr(tipDelta) : 0.0f;
        if (computed && isfinite(deltaLenSq) && deltaLenSq > 1e-5f)
        {
            swingDir = Vector3Scale(tipDelta, 1.0f / sqrtf(deltaLenSq));
            Vector3 crossN = Vector3CrossProduct(bladeVec, tipDelta);
            float cnSq = Vector3LengthSqr(crossN);
            if (isfinite(cnSq) && cnSq > 1e-5f)
                planeNormal = Vector3Scale(crossN, 1.0f / sqrtf(cnSq));
        }
        else
        {
            swingDir = (Vector3){sinf(inst->yaw), 0.0f, cosf(inst->yaw)};
        }

        if (outSwingDir)    *outSwingDir    = swingDir;
        if (outPlaneNormal) *outPlaneNormal = planeNormal;
    }
    return true;
}

bool ModularSystem_GetSocketMatrixEx(Vector3 charPos, float charYaw, float charScale,
                                     ModularSlot slot, const char *boneSocket,
                                     const CharacterAnimState *animState,
                                     Matrix localOffset, Matrix *outMatrix)
{
    if (!outMatrix || !ValidSlot(slot) || !ValidWorld(charPos, charYaw, charScale))
        return false;

    Matrix localToModel = ComputeSocketModelMatrix(slot, boneSocket, animState, localOffset);
    Matrix modelToWorld = ComposeModelToWorldMatrix(charPos, charYaw, charScale);
    *outMatrix = AffineMultiply(localToModel, modelToWorld);
    return true;
}

bool ModularSystem_GetSocketMatrix(Vector3 charPos, float charYaw, float charScale,
                                   ModularSlot slot, Matrix localOffset, Matrix *outMatrix)
{
    return ModularSystem_GetSocketMatrixEx(charPos, charYaw, charScale, slot, NULL, NULL, localOffset, outMatrix);
}

// -----------------------------------------------------------------------------
// Rendering (Hero / Boss / Clustered Minion Batch)
// -----------------------------------------------------------------------------

extern bool EnvShadow_IsCapturing(void);
extern Shader EnvShadow_GetDepthShader(void);

static void DrawSocketMeshesRaw(Model model, Matrix world, bool shadow, Shader depth)
{
    if (!ValidModel(model) || model.materialCount <= 0 || !model.materials) return;
    for (int m = 0; m < model.meshCount; ++m)
    {
        int mat = model.meshMaterial ? model.meshMaterial[m] : 0;
        if (mat < 0 || mat >= model.materialCount) mat = 0;
        Material material = model.materials[mat];
        if (shadow) material.shader = depth;
        DrawMesh(model.meshes[m], material, world);
    }
}

static void DrawSocketMeshes(Model model, Matrix world, bool shadow, Shader depth)
{
    if (!ValidModel(model) || model.materialCount <= 0 || !model.materials) return;
    if (shadow) rlDisableBackfaceCulling();
    DrawSocketMeshesRaw(model, world, shadow, depth);
    if (shadow) rlEnableBackfaceCulling();
}

static inline void DrawBatchBody(Model model, const ModularMinionBatchItem *item)
{
    DrawModelEx(model, item->position, (Vector3){0.0f, 1.0f, 0.0f}, item->yaw * RAD2DEG,
                (Vector3){item->scale, item->scale, item->scale}, item->tint);
}

typedef struct {
    int bodyIndex;
    Model body;
    uint32_t hiddenBodyMeshes;
    uint32_t coveredSlots;
    bool fullOutfit, torso, deflateTorso, deflateLegs;
} ModularRenderLoadout;

static bool RenderShowItem(const ModularInstance *inst, ModularSlot slot, bool fullOutfit)
{
    return VisibleItem(inst, slot) &&
        (!fullOutfit || slot == MODULAR_SLOT_FULL_OUTFIT ||
         !(inst->occupiedSlotsMask & (UINT32_C(1) << slot)));
}

static void ApplyBodyCoverage(const ModularInstance *inst, ModularRenderLoadout *loadout,
                              uint32_t coveredSlots)
{
    const ModularSlot outerTorso = loadout->fullOutfit ? MODULAR_SLOT_FULL_OUTFIT : MODULAR_SLOT_TORSO;
    loadout->deflateTorso = loadout->torso && !(coveredSlots & (UINT32_C(1) << outerTorso));
    loadout->deflateLegs = loadout->deflateTorso ||
        (RenderShowItem(inst, MODULAR_SLOT_LEGS, loadout->fullOutfit) && !(coveredSlots & MODULAR_OCCUPIED_LEGS));
}

static Model ResolveMorphedMesh(FaceMorphCache *mc, const ModularInstance *inst,
                                int itemIdx, Model srcModel, bool hideHeadAboveNeck)
{
    if (!mc || !inst || itemIdx < 0 || !ValidModel(srcModel)) return srcModel;
    const char *itemId = s_itemRegistry[itemIdx].id;
    const bool hasMorphWeights = FaceMorph_HasNonZero(inst->faceMorphWeights, MODULAR_FACE_MORPH_COUNT);
    const bool hasBank = hasMorphWeights && FaceMorph_EnsureLoaded(itemId);
    if (!hasBank && !hideHeadAboveNeck) return srcModel;

    if (mc->bodyIdx == itemIdx && mc->baseSource == srcModel.meshes &&
        mc->morphStamp == inst->faceMorphStamp && mc->headHidden == hideHeadAboveNeck &&
        ValidModel(mc->model))
    {
        return mc->model;
    }

    ClearFaceMorphCache(mc);
    Model cloned = CharacterModel_CloneSkinnedModel(srcModel);
    if (!ValidModel(cloned)) return srcModel;
    if (!AllocateRefitVertices(&cloned, srcModel))
    {
        CharacterModel_UnloadSkinnedClone(&cloned);
        return srcModel;
    }
    const bool isFemale = (strstr(itemId, "female") != NULL);
    const float neckCutY = isFemale ? 1.5650f : 1.5450f;
    for (int m = 0; m < cloned.meshCount; ++m)
    {
        Mesh *dst = &cloned.meshes[m];
        const Mesh *src = &srcModel.meshes[m];
        if (!dst->vertices || !src->vertices || dst->vertexCount <= 0) continue;
        if (m == 0)
        {
            if (hasBank)
            {
                FaceMorph_ApplyToBindBuffer(itemId, 0, src->vertices, dst->vertices,
                                            dst->vertexCount, inst->faceMorphWeights, MODULAR_FACE_MORPH_COUNT);
            }
            else
            {
                memcpy(dst->vertices, src->vertices, (size_t)dst->vertexCount * 3u * sizeof(float));
            }
            if (hideHeadAboveNeck)
            {
                float maxY = -1e9f;
                for (int v = 0; v < dst->vertexCount; ++v)
                    if (dst->vertices[v * 3 + 1] > maxY) maxY = dst->vertices[v * 3 + 1];
                if (maxY > 1.62f)
                {
                    // Collapse built-in head inside the neck so modular HEAD replaces it cleanly
                    // even on full-body male_body.glb / female_body.glb without re-rigging.
                    for (int v = 0; v < dst->vertexCount; ++v)
                    {
                        if (dst->vertices[v * 3 + 1] > neckCutY)
                        {
                            dst->vertices[v * 3 + 0] = 0.0f;
                            dst->vertices[v * 3 + 1] = neckCutY - 0.015f;
                            dst->vertices[v * 3 + 2] = 0.04f;
                        }
                    }
                }
            }
            if (hasBank && src->normals)
            {
                size_t nb = (size_t)dst->vertexCount * 3u * sizeof(float);
                float *nBuf = (float *)malloc(nb);
                if (nBuf)
                {
                    FaceMorph_RecomputeNormals(itemId, 0, dst->vertices, src->indices,
                                               src->triangleCount, src->normals, nBuf, dst->vertexCount);
                    mc->origPrim0Normals = src->normals;
                    mc->prim0Normals = nBuf;
                    dst->normals = nBuf;
                    if (dst->animNormals) memcpy(dst->animNormals, nBuf, nb);
                    if (dst->vboId) UpdateMeshBuffer(*dst, SHADER_LOC_VERTEX_NORMAL, nBuf, (int)nb, 0);
                }
            }
        }
        else
        {
            memcpy(dst->vertices, src->vertices, (size_t)dst->vertexCount * 3u * sizeof(float));
        }
    }
    UploadRefitVertices(cloned);
    mc->model = cloned;
    mc->baseSource = srcModel.meshes;
    mc->bodyIdx = itemIdx;
    mc->morphStamp = inst->faceMorphStamp;
    mc->headHidden = hideHeadAboveNeck;
    return mc->model;
}

static Model ResolveMorphedBody(const ModularInstance *inst, int bodyIndex, Model baseBody, bool hideHead)
{
    InstanceCache *ic = FindInstanceCache(inst, true);
    if (!ic) return baseBody;
    return ResolveMorphedMesh(&ic->morph, inst, bodyIndex, baseBody, hideHead);
}

static Model ResolveMorphedHead(const ModularInstance *inst, int headIndex, Model headModel)
{
    InstanceCache *ic = FindInstanceCache(inst, true);
    if (!ic) return headModel;
    return ResolveMorphedMesh(&ic->headMorph, inst, headIndex, headModel, false);
}

static ModularRenderLoadout GetRenderLoadout(const ModularInstance *inst)
{
    int bodyIndex = VisibleItem(inst, MODULAR_SLOT_BASE_BODY)
        ? inst->loadout.itemIndices[MODULAR_SLOT_BASE_BODY] : -1;
    bool hasModularHead = VisibleItem(inst, MODULAR_SLOT_HEAD) &&
                          ValidModel(s_itemRegistry[inst->loadout.itemIndices[MODULAR_SLOT_HEAD]].model);
    Model body = (bodyIndex >= 0) ? s_itemRegistry[bodyIndex].model : CharacterModel_GetModel();
    body = ResolveMorphedBody(inst, bodyIndex, body, hasModularHead);
    bool fullOutfit = VisibleItem(inst, MODULAR_SLOT_FULL_OUTFIT);
    bool torso = fullOutfit || VisibleItem(inst, MODULAR_SLOT_TORSO);
    bool legs = VisibleItem(inst, MODULAR_SLOT_LEGS);
    ModularRenderLoadout result = {
        .bodyIndex = bodyIndex, .body = body, .fullOutfit = fullOutfit, .torso = torso,
        .deflateTorso = torso, .deflateLegs = torso || legs
    };
    if (bodyIndex < 0 || body.meshCount < 2 || body.meshCount > 32) return result;

    const uint32_t allMeshes = UINT32_MAX >> (32 - body.meshCount);
    const char *bodyId = s_itemRegistry[bodyIndex].id;
    uint32_t coveredSlots = 0;
    uint32_t hiddenMeshes = 0;
    for (int s = MODULAR_SLOT_BASE_BODY + 1; s < MODULAR_SLOT_COUNT; ++s)
    {
        if (!RenderShowItem(inst, (ModularSlot)s, fullOutfit)) continue;
        const ModularItemDef *item = &s_itemRegistry[inst->loadout.itemIndices[s]];
        for (int i = 0; i < MODULAR_MAX_BODY_COVERAGE; ++i)
        {
            const ModularBodyCoverage *coverage = &item->bodyCoverage[i];
            if (!coverage->hiddenMeshes || (coverage->hiddenMeshes & ~allMeshes) ||
                strcmp(coverage->bodyId, bodyId) != 0) continue;
            hiddenMeshes |= coverage->hiddenMeshes;
            coveredSlots |= UINT32_C(1) << s;
        }
    }
    if (hiddenMeshes == 0 || hiddenMeshes == allMeshes) return result;

    result.hiddenBodyMeshes = hiddenMeshes;
    result.coveredSlots = coveredSlots;
    ApplyBodyCoverage(inst, &result, coveredSlots);
    return result;
}

static Model ResolveSkinnedItem(const ModularInstance *inst, ModularSlot slot,
                                const ModularRenderLoadout *loadout)
{
    int itemIndex = inst->loadout.itemIndices[slot];
    Model model = s_itemRegistry[itemIndex].model;
    if (GroomSlotToIdx(slot) < 0 || (loadout->coveredSlots & (UINT32_C(1) << slot)))
        return ModularVboCache_GetSlotModel(inst, slot, itemIndex, model);

    int innerIndex = -1;
    Model innerLayer = {0};
    if ((slot == MODULAR_SLOT_TORSO || slot == MODULAR_SLOT_FULL_OUTFIT || slot == MODULAR_SLOT_BOOTS) &&
        RenderShowItem(inst, MODULAR_SLOT_LEGS, loadout->fullOutfit))
    {
        innerIndex = inst->loadout.itemIndices[MODULAR_SLOT_LEGS];
        if (s_itemRegistry[innerIndex].isSkinned)
            innerLayer = ResolveSkinnedItem(inst, MODULAR_SLOT_LEGS, loadout);
    }
    // For head grooming slots (HAIR, EYEBROWS, BEARD), target the active MODULAR_SLOT_HEAD
    // whenever a custom modular head is equipped so hair fits ANY face/head automatically!
    int targetIdx = loadout->bodyIndex;
    Model targetModel = loadout->body;
    if (!IsFittedClothing(slot) && VisibleItem(inst, MODULAR_SLOT_HEAD))
    {
        int headIdx = inst->loadout.itemIndices[MODULAR_SLOT_HEAD];
        if (headIdx >= 0 && headIdx < s_itemCount && ValidModel(s_itemRegistry[headIdx].model))
        {
            targetIdx = headIdx;
            targetModel = s_itemRegistry[headIdx].model;
        }
    }
    return GroomRefit_GetModel(inst, slot, itemIndex, model, targetIdx, targetModel, innerIndex, innerLayer);
}

static Model ResolveWornTrousers(const ModularInstance *inst, const ModularRenderLoadout *loadout, bool *tucked)
{
    Model trousers = ResolveSkinnedItem(inst, MODULAR_SLOT_LEGS, loadout);
    ModularSlot outer = loadout->fullOutfit ? MODULAR_SLOT_FULL_OUTFIT : MODULAR_SLOT_TORSO;
    if (!ValidModel(trousers) || !ValidModel(loadout->body) || !RenderShowItem(inst, outer, loadout->fullOutfit))
        return trousers;
    const ModularItemDef *item = &s_itemRegistry[inst->loadout.itemIndices[outer]];
    if (!item->isSkinned && outer != MODULAR_SLOT_FULL_OUTFIT) return trousers;

    Model robe = ResolveSkinnedItem(inst, outer, loadout);
    if (!ValidModel(robe)) return trousers;
    InstanceCache *instanceCache = FindInstanceCache(inst, true);
    if (!instanceCache) return trousers;
    TrouserLayerCache *cache = &instanceCache->trouserLayer;
    if (cache->trousers != trousers.meshes || cache->robe != robe.meshes)
    {
        ClearTrouserLayer(cache);
        cache->trousers = trousers.meshes;
        cache->robe = robe.meshes;
        int adjusted = 0;
        cache->model = GarmentFit_CreateTuckedTrousers(loadout->body, trousers, robe, &adjusted);
        if (ValidModel(cache->model))
            TraceLog(LOG_INFO, "MODULAR: Tucked clothing layer under '%s' (%d adjusted vertices)", item->id, adjusted);
    }
    if (!ValidModel(cache->model)) return trousers;
    if (tucked) *tucked = true;
    return cache->model;
}

static void BuildBodyClearance(const ModularInstance *inst, const ModularRenderLoadout *loadout,
                               BodyClearanceCache *cache)
{
    Model body = loadout->body;
    uint32_t candidates = 0;
    for (int s = MODULAR_SLOT_TORSO; s < MODULAR_SLOT_COUNT; ++s)
    {
        if (!IsFittedClothing((ModularSlot)s) || (loadout->coveredSlots & (UINT32_C(1) << s)) ||
            !RenderShowItem(inst, (ModularSlot)s, loadout->fullOutfit)) continue;
        const ModularItemDef *item = &s_itemRegistry[inst->loadout.itemIndices[s]];
        if (item->isSkinned || s == MODULAR_SLOT_FULL_OUTFIT) candidates |= UINT32_C(1) << s;
    }
    if (!candidates || !ValidModel(body)) return;

    float **clearance = calloc((size_t)body.meshCount, sizeof(*clearance));
    if (!clearance) return;
    uint32_t fittedSlots = 0;
    for (int m = 0; m < body.meshCount; ++m)
    {
        const Mesh *mesh = &body.meshes[m];
        if (!mesh->vertices || !mesh->normals || mesh->vertexCount <= 0 ||
            (m < 32 && (loadout->hiddenBodyMeshes & (UINT32_C(1) << m)))) continue;
        if (mesh->vertexCount > INT_MAX / (3 * (int)sizeof(float))) goto done;
        clearance[m] = calloc((size_t)mesh->vertexCount, sizeof(*clearance[m]));
        if (!clearance[m]) goto done;
    }

    for (int s = MODULAR_SLOT_TORSO; s < MODULAR_SLOT_COUNT; ++s)
    {
        if (!(candidates & (UINT32_C(1) << s))) continue;
        Model garment = s == MODULAR_SLOT_LEGS ? ResolveWornTrousers(inst, loadout, NULL) :
            ResolveSkinnedItem(inst, (ModularSlot)s, loadout);
        if (!ValidModel(garment)) continue;
        bool layers = (s == MODULAR_SLOT_TORSO || s == MODULAR_SLOT_FULL_OUTFIT) &&
            RenderShowItem(inst, MODULAR_SLOT_LEGS, loadout->fullOutfit);
        bool measured = layers ? GarmentFit_AccumulateRobeClearance(body, garment, clearance) :
            GarmentFit_AccumulateClearance(body, garment, clearance);
        if (measured) fittedSlots |= UINT32_C(1) << s;
    }
    if (!fittedSlots) goto done;

    int adjusted = 0;
    for (int m = 0; m < body.meshCount; ++m)
    {
        if (!clearance[m]) continue;
        for (int i = 0; i < body.meshes[m].vertexCount; ++i)
            adjusted += clearance[m][i] > 0.0f;
    }
    if (!adjusted) goto done;

    Model fitted = CharacterModel_CloneSkinnedModel(body);
    if (!ValidModel(fitted)) goto done;
    if (!AllocateRefitVertices(&fitted, body))
    {
        CharacterModel_UnloadSkinnedClone(&fitted);
        goto done;
    }

    for (int m = 0; m < fitted.meshCount; ++m)
    {
        Mesh *mesh = &fitted.meshes[m];
        if (!mesh->vertices) continue;
        const Mesh *source = &body.meshes[m];
        size_t bytes = (size_t)mesh->vertexCount * 3 * sizeof(float);
        memcpy(mesh->vertices, source->vertices, bytes);
        if (!clearance[m]) continue;
        for (int i = 0; i < mesh->vertexCount; ++i)
        {
            float distance = clearance[m][i];
            if (distance <= 0.0f) continue;
            for (int axis = 0; axis < 3; ++axis)
                mesh->vertices[3*i + axis] -= source->normals[3*i + axis] * distance;
        }
    }
    UploadRefitVertices(fitted);
    cache->model = fitted;
    cache->fittedSlots = fittedSlots;
    TraceLog(LOG_INFO, "MODULAR: Auto-fitted body clearance for body %d (%d covered vertices)",
             loadout->bodyIndex, adjusted);

done:
    for (int m = 0; m < body.meshCount; ++m) free(clearance[m]);
    free(clearance);
}

static Model ResolveRenderableBody(const ModularInstance *inst, ModularRenderLoadout *loadout)
{
    InstanceCache *instanceCache = FindInstanceCache(inst, true);
    if (instanceCache)
    {
        BodyClearanceCache *cache = &instanceCache->clearance;
        if (cache->bodySource != loadout->body.meshes || cache->occupiedSlots != inst->occupiedSlotsMask ||
            cache->authoredSlots != loadout->coveredSlots)
        {
            ClearBodyClearance(cache);
            cache->bodySource = loadout->body.meshes;
            cache->occupiedSlots = inst->occupiedSlotsMask;
            cache->authoredSlots = loadout->coveredSlots;
            BuildBodyClearance(inst, loadout, cache);
        }
        if (ValidModel(cache->model))
        {
            ApplyBodyCoverage(inst, loadout, loadout->coveredSlots | cache->fittedSlots);
            return cache->model;
        }
    }
    return ModularVboCache_GetSlotModel(inst, loadout->bodyIndex >= 0 ? MODULAR_SLOT_BASE_BODY : -1,
                                        loadout->bodyIndex, loadout->body);
}

static void VisitPreparedMeshes(Model model, bool socket, uint32_t hiddenMeshes,
                                ModularPreparedMeshFn visit, void *userData)
{
    if (!visit || !ValidModel(model) || model.materialCount <= 0 || !model.materials) return;
    const bool useSkinnedShader = !socket &&
                                  model.skeleton.boneCount > 0 &&
                                  model.skeleton.boneCount <= 64 &&
                                  CharacterModel_IsGpuSkinningEnabled();
    const Shader skinnedShader = useSkinnedShader ? SurfaceMaterial_GetSkinnedShader() : (Shader){0};
    for (int index = 0; index < model.meshCount; index++)
    {
        if (index < 32 && (hiddenMeshes & (UINT32_C(1) << index))) continue;
        int material = model.meshMaterial ? model.meshMaterial[index] : 0;
        if (material < 0 || material >= model.materialCount) material = 0;
        Shader sh = useSkinnedShader ? skinnedShader : model.materials[material].shader;
        visit(&model.meshes[index], sh, socket, userData);
    }
}

void ModularInstance_Prewarm(const ModularInstance *inst, ModularPreparedMeshFn visit, void *userData)
{
    if (!inst || !inst->active || !CharacterModel_IsLoaded()) return;

    ModularRenderLoadout loadout = GetRenderLoadout(inst);
    if (!inst->hideBaseBody)
    {
        Model model = ResolveRenderableBody(inst, &loadout);
        CharacterModel_PrewarmSkin(model, &inst->animState, loadout.deflateTorso, loadout.deflateLegs,
                                    inst->useUniqueGpuBuffers);
        VisitPreparedMeshes(model, false, loadout.hiddenBodyMeshes, visit, userData);
    }

    for (int slot = 0; slot < MODULAR_SLOT_COUNT; slot++)
    {
        if (slot == MODULAR_SLOT_BASE_BODY || !RenderShowItem(inst, (ModularSlot)slot, loadout.fullOutfit))
            continue;
        const ModularItemDef *item = &s_itemRegistry[inst->loadout.itemIndices[slot]];
        if (!ValidModel(item->model)) continue;
        if (item->isSkinned || slot == MODULAR_SLOT_FULL_OUTFIT)
        {
            bool tucked = false;
            Model model = slot == MODULAR_SLOT_LEGS ? ResolveWornTrousers(inst, &loadout, &tucked) :
                ResolveSkinnedItem(inst, (ModularSlot)slot, &loadout);
            bool deflateUnderRobe = (slot == MODULAR_SLOT_LEGS) && loadout.torso && !tucked &&
                                    (loadout.coveredSlots & MODULAR_OCCUPIED_LEGS);
            CharacterModel_PrewarmSkin(model, &inst->animState, false, deflateUnderRobe, inst->useUniqueGpuBuffers);
            VisitPreparedMeshes(model, false, 0, visit, userData);
        }
        else
        {
            if (slot == MODULAR_SLOT_HEADGEAR || slot == MODULAR_SLOT_MASK ||
                slot == MODULAR_SLOT_WAIST || slot == MODULAR_SLOT_BACK)
                (void)GetBodyBounds(loadout.bodyIndex, loadout.body);
            VisitPreparedMeshes(item->model, true, 0, visit, userData);
        }
    }
}

void ModularInstance_Draw(ModularInstance *inst)
{
    if (!inst || !inst->active || !ValidWorld(inst->position, inst->yaw, inst->scale))
        return;

    const bool isShadow = EnvShadow_IsCapturing();
    const Shader depthShader = isShadow ? EnvShadow_GetDepthShader() : (Shader){0};

    static int s_clothEnabled = -1;
    if (s_clothEnabled < 0)
    {
        const char *env = getenv("WUXING_CLOTH");
        s_clothEnabled = (env && env[0] == '0') ? 0 : 1;
    }
    const SpringBoneSystem *cloth = (s_clothEnabled && inst->springBones.boneCount > 0)
        ? &inst->springBones
        : NULL;

    ModularRenderLoadout loadout = GetRenderLoadout(inst);
    const bool hasFullOutfit = loadout.fullOutfit;

    // 1. Draw base body with CPU/GPU skinning (only when body is visible)
    if (!inst->hideBaseBody)
    {
        Model masterModel = ResolveRenderableBody(inst, &loadout);

        if (ValidModel(masterModel))
        {
            bool hasModularHead = VisibleItem(inst, MODULAR_SLOT_HEAD) &&
                                  ValidModel(s_itemRegistry[inst->loadout.itemIndices[MODULAR_SLOT_HEAD]].model);
            Color bodyTint = EffectiveSlotTint(inst->tint, inst->slotTints[MODULAR_SLOT_BASE_BODY]);
            CharacterDrawOverrides bodyOvr = {0};
            if (!hasModularHead && inst->faceDetailId > 0 && loadout.bodyIndex >= 0)
            {
                Model baseModel = s_itemRegistry[loadout.bodyIndex].model;
                Texture2D detailTex = FaceDetail_GetCompositeTexture(
                    s_itemRegistry[loadout.bodyIndex].id, baseModel, inst->faceDetailId);
                if (detailTex.id != 0)
                {
                    bodyOvr.diffuseTexOverride = detailTex;
                    bodyOvr.diffuseMatIdx = (baseModel.meshCount > 0 && baseModel.meshMaterial)
                                                ? baseModel.meshMaterial[0] : 0;
                }
            }
            if (!isShadow && !hasModularHead) {
                SurfaceMaterial_SetSpecParams(0.08f, 14.0f);
                SurfaceMaterial_SetSSSExt(0.32f, 2.5f, (Color){ 235, 118, 92, 255 }, 0.35f);
            }
            CharacterModel_DrawModularBodyEx(masterModel, &inst->animState,
                                             inst->position, inst->yaw, inst->scale, bodyTint,
                                             loadout.deflateTorso, loadout.deflateLegs,
                                             loadout.hiddenBodyMeshes, inst->useUniqueGpuBuffers,
                                             bodyOvr.diffuseTexOverride.id != 0 ? &bodyOvr : NULL);
            if (!isShadow && !hasModularHead) {
                SurfaceMaterial_ClearSSS();
                SurfaceMaterial_RestoreSpecDefaults();
            }
        }
    }

    // 2. Full Outfit pass (if equipped)
    if (hasFullOutfit)
    {
        int fullOutfitIdx = inst->loadout.itemIndices[MODULAR_SLOT_FULL_OUTFIT];
        const ModularItemDef *foItem = &s_itemRegistry[fullOutfitIdx];
        if (ValidModel(foItem->model))
        {
            Model foModel = ResolveSkinnedItem(inst, MODULAR_SLOT_FULL_OUTFIT, &loadout);
            // Pass cloth ONLY if this garment actually owns `cloth*` bones so rigid outfits keep SkinCache hits.
            const SpringBoneSystem *itemCloth = foItem->hasClothBones ? cloth : NULL;
            Color foTint = EffectiveSlotTint(inst->tint, inst->slotTints[MODULAR_SLOT_FULL_OUTFIT]);
            CharacterModel_DrawModularPartEx(foModel, &inst->animState,
                                             inst->position, inst->yaw, inst->scale, foTint,
                                             false, false, itemCloth, inst->useUniqueGpuBuffers, NULL);
        }
    }

    float dt = s_frameValid ? s_frameRawDelta : GetFrameTime();
    if (!isfinite(dt) || dt <= 0.0f) dt = 0.0f;
    bool stepTrail = !isShadow && dt > 1.0e-5f &&
                     (VisibleItem(inst, MODULAR_SLOT_WEAPON_R) || inst->weaponTrail.count > 0 || inst->weaponTrail.hasPrev);
    if (stepTrail)
    {
        InstanceCache *cache = FindInstanceCache(inst, true);
        if (cache)
        {
            if (s_frameValid)
            {
                stepTrail = !cache->trailFrameValid || cache->trailFrame != s_frameId;
                cache->trailFrame = s_frameId;
                cache->trailFrameValid = true;
            }
            else
            {
                double now = GetTime();
                double minWindow = fmin(0.002, (double)dt * 0.5);
                stepTrail = (cache->trailTime < 0.0 || now < cache->trailTime || (now - cache->trailTime) >= minWindow);
                if (stepTrail) cache->trailTime = now;
            }
        }
    }

    bool hasModelToWorld = false;
    Matrix modelToWorld = MatrixIdentity();
    bool hasBodyBounds = false;
    HeadBoundsInfo cachedBounds = {0};

    // 3. Draw remaining equipped items (skipping slots suppressed by full outfit)
    bool weaponSampled = false;
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        if (s == MODULAR_SLOT_BASE_BODY || s == MODULAR_SLOT_FULL_OUTFIT)
            continue;
        if (inst->animState.hideWeapons && (s == MODULAR_SLOT_WEAPON_R || s == MODULAR_SLOT_WEAPON_L))
            continue;
        if (isShadow)
        {
            if (s == MODULAR_SLOT_HAIR || s == MODULAR_SLOT_EYEBROWS ||
                s == MODULAR_SLOT_BEARD || s == MODULAR_SLOT_MASK)
                continue;
            if (s == MODULAR_SLOT_LEGS && (loadout.torso || hasFullOutfit))
                continue;
        }
        if (!RenderShowItem(inst, (ModularSlot)s, hasFullOutfit))
            continue;

        int itemIdx = inst->loadout.itemIndices[s];
        const ModularItemDef *item = &s_itemRegistry[itemIdx];
        if (!ValidModel(item->model))
            continue;

        if (item->isSkinned)
        {
            bool tucked = false;
            Model drawModel = (s == MODULAR_SLOT_HEAD) ? ResolveMorphedHead(inst, itemIdx, item->model) :
                              (s == MODULAR_SLOT_LEGS) ? ResolveWornTrousers(inst, &loadout, &tucked) :
                               ResolveSkinnedItem(inst, (ModularSlot)s, &loadout);
            bool deflateUnderRobe = (s == MODULAR_SLOT_LEGS) && loadout.torso && !tucked &&
                                    (loadout.coveredSlots & MODULAR_OCCUPIED_LEGS);
            // Only pass cloth solver for garments with `cloth*` bones (saves full skinning + VBO upload on hair/pants/boots/bracers).
            const SpringBoneSystem *itemCloth = item->hasClothBones ? cloth : NULL;
            CharacterDrawOverrides ovr = {0};
            Color partTint = inst->tint;
            bool useAniso = false;
            if (s == MODULAR_SLOT_HEAD)
            {
                ovr.headMaterialProfile = !isShadow;
                ovr.tintOnlyFirstMat = true;
                ovr.mat0Tint = inst->slotTints[MODULAR_SLOT_BASE_BODY];
                if (!isShadow && inst->faceDetailId > 0)
                {
                    Texture2D detailTex = FaceDetail_GetCompositeTexture(item->id, item->model, inst->faceDetailId);
                    if (detailTex.id != 0)
                    {
                        ovr.diffuseTexOverride = detailTex;
                        ovr.diffuseMatIdx = (item->model.meshCount > 0 && item->model.meshMaterial)
                                                ? item->model.meshMaterial[0] : 0;
                    }
                }
            }
            else if (s == MODULAR_SLOT_HAIR || s == MODULAR_SLOT_EYEBROWS || s == MODULAR_SLOT_BEARD)
            {
                useAniso = !isShadow;
                // Preserve gold crowns (mat[1]) & jade hairpins (mat[2]); tint only mat[0] hair strands.
                // Dark ink hair texture needs a neutral-bright grayscale base for brown/grey/silver tints.
                Color hc = inst->slotTints[s];
                if (hc.r != 255 || hc.g != 255 || hc.b != 255 || hc.a != 255)
                {
                    ovr.tintOnlyFirstMat = true;
                    ovr.mat0Tint = hc;
                    Texture2D neutralHair = FaceDetail_GetNeutralHairTexture(drawModel);
                    if (neutralHair.id != 0)
                    {
                        ovr.diffuseTexOverride = neutralHair;
                        ovr.diffuseMatIdx = (drawModel.meshCount > 0 && drawModel.meshMaterial)
                                                ? drawModel.meshMaterial[0] : 0;
                    }
                }
            }
            else
            {
                partTint = EffectiveSlotTint(inst->tint, inst->slotTints[s]);
            }
            if (useAniso) {
                SurfaceMaterial_SetSpecParams(0.08f, 16.0f);
                // Hair uses 0.35 cutout; inner-to-outer 5-shell beards use 0.10 so fine outer hair
                // tips and cheek borders alpha-blend smoothly without blocky cutout edges;
                // single-sheet eyebrows use 0.06 for silky feathery hair-stroke blending.
                float cutoff = (s == MODULAR_SLOT_HAIR) ? 0.35f :
                               (s == MODULAR_SLOT_EYEBROWS ? 0.06f : 0.10f);
                SurfaceMaterial_SetAlphaCutoff(cutoff);
                rlDisableBackfaceCulling(); // Double-sided alpha hair-cards, eyebrows & beards
            }
            CharacterModel_DrawModularPartEx(drawModel, &inst->animState,
                                             inst->position, inst->yaw, inst->scale, partTint,
                                             false, deflateUnderRobe, itemCloth, inst->useUniqueGpuBuffers,
                                             (ovr.headMaterialProfile || ovr.tintOnlyFirstMat || ovr.diffuseTexOverride.id != 0) ? &ovr : NULL);
            if (useAniso) {
                rlEnableBackfaceCulling();
                SurfaceMaterial_ClearAlphaCutoff();
                SurfaceMaterial_RestoreSpecDefaults();
            }
        }
        else
        {
            if (!hasModelToWorld)
            {
                modelToWorld = ComposeModelToWorldMatrix(inst->position, inst->yaw, inst->scale);
                hasModelToWorld = true;
            }

            // Auto-fit rigid head/waist/back sockets to active body's measured bounds
            Matrix fitLocalOffset = item->localOffset;
            if (s == MODULAR_SLOT_HEADGEAR || s == MODULAR_SLOT_MASK ||
                s == MODULAR_SLOT_WAIST || s == MODULAR_SLOT_BACK)
            {
                if (!hasBodyBounds)
                {
                    cachedBounds = GetBodyBounds(loadout.bodyIndex, loadout.body);
                    hasBodyBounds = true;
                }
                if ((s == MODULAR_SLOT_HEADGEAR || s == MODULAR_SLOT_MASK) && cachedBounds.valid)
                {
                    float sx = Clamp(cachedBounds.halfExtents.x / 0.0800f, 0.78f, 1.28f);
                    float sz = Clamp(cachedBounds.halfExtents.z / 0.1036f, 0.78f, 1.28f);
                    Vector3 dh = { cachedBounds.center.x, cachedBounds.center.y - 0.0107f, cachedBounds.center.z - 0.0244f };
                    if (fabsf(sx - 1.0f) > 0.02f || fabsf(sz - 1.0f) > 0.02f || Vector3LengthSqr(dh) > 0.005f*0.005f)
                    {
                        Matrix adj = MatrixIdentity();
                        adj.m0 = sx; adj.m5 = sx; adj.m10 = sz;
                        adj.m12 = dh.x; adj.m13 = dh.y; adj.m14 = dh.z;
                        fitLocalOffset = AffineMultiply(fitLocalOffset, adj);
                    }
                }
                else if ((s == MODULAR_SLOT_WAIST || s == MODULAR_SLOT_BACK) && cachedBounds.bodyValid)
                {
                    float dz = Clamp(cachedBounds.torsoCenterZ - 0.0170f, -0.045f, 0.045f);
                    if (fabsf(dz) > 0.005f)
                        fitLocalOffset.m14 += dz;
                }
            }

            Matrix localToModel = ComputeSocketModelMatrix((ModularSlot)s, item->boneSocket,
                                                           &inst->animState, fitLocalOffset);
            Matrix finalMat = AffineMultiply(localToModel, modelToWorld);

            DrawSocketMeshes(item->model, finalMat, isShadow, depthShader);

            if (stepTrail && s == MODULAR_SLOT_WEAPON_R)
            {
                CharacterAnimSlot cs = inst->animState.currentSlot;
                bool isAttackAnim = (cs == CHAR_ANIM_SWORD_SLASH ||
                                     cs == CHAR_ANIM_SWORD_THRUST ||
                                     cs == CHAR_ANIM_SWORD_PARRY ||
                                     cs == CHAR_ANIM_SWORD_BLOCK ||
                                     cs == CHAR_ANIM_SWORD_CAST ||
                                     cs == CHAR_ANIM_SWORD_JUMP_SLASH);
                const Vector3 bladeBase = {0.0f, 0.10f, 0.0f};
                const Vector3 bladeTip  = {0.0f, 0.85f, 0.0f};
                WeaponTrail_Sample(&inst->weaponTrail, finalMat, bladeBase, bladeTip, dt, isAttackAnim);
                weaponSampled = true;
            }
        }
    }

    // 4. Fade and draw weapon trail in emission pass (never during shadow capture)
    if (!isShadow)
    {
        if (!weaponSampled && stepTrail)
            WeaponTrail_Fade(&inst->weaponTrail, dt);
        if (inst->animState.hideWeapons)
            WeaponTrail_Reset(&inst->weaponTrail); // don't bridge a cast with a stale blade segment
        else
            WeaponTrail_Draw(&inst->weaponTrail);
    }
}

void ModularInstance_DrawWithState(ModularInstance *inst, const CharacterAnimState *state,
                                   Vector3 position, float yawRadians, float scale, Color tint)
{
    if (!inst || !inst->active || !ValidWorld(position, yawRadians, scale))
        return;
    inst->position = position;
    inst->yaw = yawRadians;
    inst->scale = scale;
    inst->tint = tint;
    if (state)
        inst->animState = *state;
    ModularInstance_UpdateCloth(inst, s_frameValid ? s_frameRawDelta : GetFrameTime());
    ModularInstance_Draw(inst);
}

void ModularSystem_DrawMinionBatch(int baseBodyItemIndex, int weaponItemIndex,
                                   const CharacterAnimState *sharedAnimState,
                                   const ModularMinionBatchItem *items, int itemCount)
{
    if (baseBodyItemIndex < 0 || baseBodyItemIndex >= s_itemCount || !items || itemCount <= 0)
        return;
    ModularItemDef *bodyDef = &s_itemRegistry[baseBodyItemIndex];
    if (!bodyDef->loaded || !ValidModel(bodyDef->model) || bodyDef->model.materialCount <= 0 || !bodyDef->model.materials)
        return;

    const bool shadow = EnvShadow_IsCapturing();
    const Shader depth = shadow ? EnvShadow_GetDepthShader() : (Shader){0};
    Shader stack[16];
    Shader *saved = stack;
    const int nmat = bodyDef->model.materialCount;

    if (shadow)
    {
        if (nmat > 16)
        {
            if ((size_t)nmat > SIZE_MAX / sizeof(*saved)) return;
            saved = (Shader *)malloc((size_t)nmat * sizeof(*saved));
            if (!saved) return;
        }
        for (int m = 0; m < nmat; ++m)
        {
            saved[m] = bodyDef->model.materials[m].shader;
            bodyDef->model.materials[m].shader = depth;
        }
    }

    bool poseReady = false;
    bool canPose = sharedAnimState && CharacterModel_IsLoaded() &&
                   sharedAnimState->activeAnimIndex >= 0 &&
                   sharedAnimState->activeAnimIndex < CharacterModel_GetTotalAnimCount();

    for (int i = 0; i < itemCount; ++i)
    {
        if (!ValidWorld(items[i].position, items[i].yaw, items[i].scale)) continue;
        if (canPose && !poseReady)
        {
            CharacterModel_DrawCustom(bodyDef->model, sharedAnimState, items[i].position,
                                      items[i].yaw, items[i].scale, items[i].tint);
            poseReady = true;
        }
        else
        {
            DrawBatchBody(bodyDef->model, &items[i]);
        }
    }

    if (shadow)
    {
        for (int m = 0; m < nmat; ++m)
            bodyDef->model.materials[m].shader = saved[m];
        if (saved != stack) free(saved);
    }

    // Render socketed weapons tracked to the shared hand bone pose (single backface-cull toggle per batch).
    if (weaponItemIndex >= 0 && weaponItemIndex < s_itemCount)
    {
        const ModularItemDef *wepDef = &s_itemRegistry[weaponItemIndex];
        if (wepDef->loaded && ValidModel(wepDef->model) && wepDef->model.materialCount > 0 && wepDef->model.materials)
        {
            Matrix localToModel = ComputeSocketModelMatrix(MODULAR_SLOT_WEAPON_R, wepDef->boneSocket,
                                                           sharedAnimState, wepDef->localOffset);
            if (shadow) rlDisableBackfaceCulling();
            for (int i = 0; i < itemCount; i++)
            {
                if (!ValidWorld(items[i].position, items[i].yaw, items[i].scale)) continue;
                Matrix modelToWorld = ComposeModelToWorldMatrix(items[i].position, items[i].yaw, items[i].scale);
                Matrix wepWorld = AffineMultiply(localToModel, modelToWorld);
                DrawSocketMeshesRaw(wepDef->model, wepWorld, shadow, depth);
            }
            if (shadow) rlEnableBackfaceCulling();
        }
    }
}

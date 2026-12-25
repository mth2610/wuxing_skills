#include "character/character_model.h"
#include "character/spring_bone.h"
#include "character/wardrobe_system.h"
#include "character/skin_clip_bounds.h"
#include "core/resource_manager.h"
#include "core/surface_material.h"
#include "environment/env_shadow.h"
#include "core/mesh_adjacency.h"
#include "raymath.h"
#include "rlgl.h"
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <math.h>
#include <stdint.h>
#include <limits.h>

#define ANIM_FPS 60.0f
#define CHAR_MAX_TOTAL_ANIMATIONS 1024
#define CHAR_MAX_SKIN_BONES 128

// 4-way set-associative skinning cache: 32 sets x 4 ways = 128 slots (O(1) lookup,
// prevents shadow-pass / main-pass cache thrashing with 20+ modular characters).
#define CHAR_SKIN_CACHE_SETS 32
#define CHAR_SKIN_CACHE_WAYS 4
#define CHAR_SKIN_CACHE_SLOTS (CHAR_SKIN_CACHE_SETS * CHAR_SKIN_CACHE_WAYS)

// Cached static skeleton metadata (topological order, bind/invBind matrices,
// pre-resolved bone name mappings, and deflate flags) keyed by RM-owned pointers.
#define CHAR_SKEL_CACHE_SLOTS 24
#define CHAR_BONE_HASH_SIZE 256

#define DEFLATE_FLAG_TORSO (1u << 0)
#define DEFLATE_FLAG_LEG   (1u << 1)
#define DEFLATE_FLAG_HIPS  (1u << 2)
#define DEFLATE_FLAG_ARM   (1u << 3)

typedef struct
{
    float m0, m1, m2;
    float m4, m5, m6;
    float m8, m9, m10;
    float m12, m13, m14;
} Mat3x4;

typedef struct
{
    float m0, m1, m2;
    float m4, m5, m6;
    float m8, m9, m10;
} Mat3x3;

typedef struct
{
    int16_t index;
    uint32_t hash;
} BoneHashSlot;

// A cache entry describes the actual uploaded pose, not just its integer frame.
// Render-thread only; source models and their immutable buffers remain RM-owned.
typedef struct
{
    const Mesh *meshesPtr;
    const Matrix *boneMatrices;
    const SpringBoneSystem *spring;
    int animIndex, prevAnimIndex, prevFrame;
    float frame, crossAlpha;
    unsigned int deflateMask, clothStamp;
    bool oneShot;
    uint64_t lastUseSeq;
} SkinCacheEntry;

typedef struct
{
    const BoneInfo *bonesPtr;
    const Transform *bindPosePtr;
    int boneCount;
    int animBoneCount;
    bool fromBank;
    int firstParent;
    char firstBoneName[32];
    uint64_t lastUseSeq;

    uint8_t topoOrder[CHAR_MAX_SKIN_BONES];
    int16_t safeParent[CHAR_MAX_SKIN_BONES];
    int16_t animBoneIdx[CHAR_MAX_SKIN_BONES];
    uint8_t bindValid[CHAR_MAX_SKIN_BONES];
    uint8_t bindUnitScale[CHAR_MAX_SKIN_BONES];
    uint8_t deflateFlags[CHAR_MAX_SKIN_BONES];
    float armY[CHAR_MAX_SKIN_BONES];
    float armZ[CHAR_MAX_SKIN_BONES];
    Quaternion bindRotNorm[CHAR_MAX_SKIN_BONES];
    Quaternion invBindRotNorm[CHAR_MAX_SKIN_BONES];
    Matrix bindPoseMat[CHAR_MAX_SKIN_BONES];
    Matrix invBindPoseMat[CHAR_MAX_SKIN_BONES];
} SkeletonCacheEntry;

static SkinCacheEntry s_skinCache[CHAR_SKIN_CACHE_SLOTS];
static uint64_t s_skinCacheSeq = 0;

static SkeletonCacheEntry s_skelCache[CHAR_SKEL_CACHE_SLOTS];
static uint64_t s_skelCacheSeq = 0;

static BoneHashSlot s_bankBoneHash[CHAR_BONE_HASH_SIZE];
static BoneHashSlot s_modelBoneHash[CHAR_BONE_HASH_SIZE];
static bool s_bankBoneHashValid = false;
static bool s_modelBoneHashValid = false;

static Model s_model;
static ModelAnimation s_animPool[CHAR_MAX_TOTAL_ANIMATIONS];
static ModelAnimation *s_animations = s_animPool;
static int s_animCount = 0;
static bool s_animFromBank[CHAR_MAX_TOTAL_ANIMATIONS];
static char s_animLowerNames[CHAR_MAX_TOTAL_ANIMATIONS][64];
static bool s_loaded = false;

static char s_bankBoneNames[CHAR_MAX_SKIN_BONES][32];
static int s_bankBoneCount = 0;

static MeshAdjacency s_charAdjacency;
static bool s_charAdjacencyBuilt = false;

typedef struct
{
    int indices[CHAR_ANIM_MAX_VARIANTS];
    int count;
} SlotVariants;

static SlotVariants s_slots[CHAR_ANIM_COUNT];

static const char *s_slotNames[CHAR_ANIM_COUNT] = {
    [CHAR_ANIM_IDLE] = "IDLE",
    [CHAR_ANIM_WALK] = "WALK",
    [CHAR_ANIM_RUN] = "RUN",
    [CHAR_ANIM_JUMP] = "JUMP",
    [CHAR_ANIM_JUMP_DOWN] = "JUMP_DOWN",
    [CHAR_ANIM_FALL] = "FALL",
    [CHAR_ANIM_DODGE] = "DODGE",
    [CHAR_ANIM_PUNCH] = "PUNCH",
    [CHAR_ANIM_KICK] = "KICK",
    [CHAR_ANIM_PALM] = "PALM",
    [CHAR_ANIM_BLOCK] = "BLOCK",
    [CHAR_ANIM_PARRY] = "PARRY",
    [CHAR_ANIM_SWORD_IDLE] = "SWORD_IDLE",
    [CHAR_ANIM_SWORD_WALK] = "SWORD_WALK",
    [CHAR_ANIM_SWORD_RUN] = "SWORD_RUN",
    [CHAR_ANIM_SWORD_SLASH] = "SWORD_SLASH",
    [CHAR_ANIM_SWORD_THRUST] = "SWORD_THRUST",
    [CHAR_ANIM_SWORD_PARRY] = "SWORD_PARRY",
    [CHAR_ANIM_SWORD_BLOCK] = "SWORD_BLOCK",
    [CHAR_ANIM_SWORD_CAST] = "SWORD_CAST",
    [CHAR_ANIM_SWORD_DODGE] = "SWORD_DODGE",
    [CHAR_ANIM_SWORD_HIT] = "SWORD_HIT",
    [CHAR_ANIM_SWORD_JUMP_SLASH] = "SWORD_JUMP_SLASH",
    [CHAR_ANIM_CAST] = "CAST",
    [CHAR_ANIM_MEDITATE] = "MEDITATE",
    [CHAR_ANIM_HIT] = "HIT",
    [CHAR_ANIM_KNOCKDOWN] = "KNOCKDOWN",
    [CHAR_ANIM_DEATH] = "DEATH",
    [CHAR_ANIM_SWIM] = "SWIM",
    [CHAR_ANIM_TREAD_WATER] = "TREAD_WATER",
    [CHAR_ANIM_KC_TAKEOFF] = "KC_TAKEOFF",
    [CHAR_ANIM_KC_ASCEND] = "KC_ASCEND",
    [CHAR_ANIM_KC_DOUBLE_JUMP] = "KC_DOUBLE_JUMP",
    [CHAR_ANIM_KC_GLIDE] = "KC_GLIDE",
    [CHAR_ANIM_KC_AIR_DASH] = "KC_AIR_DASH",
    [CHAR_ANIM_KC_FALL] = "KC_FALL",
    [CHAR_ANIM_KC_LAND] = "KC_LAND",
    [CHAR_ANIM_KC_SPRINT] = "KC_SPRINT",
    [CHAR_ANIM_KC_STANCE] = "KC_STANCE",
    [CHAR_ANIM_KC_WALL_RUN_L] = "KC_WALL_RUN_L",
    [CHAR_ANIM_KC_WALL_RUN_R] = "KC_WALL_RUN_R",
};

static const char *s_keywords[CHAR_ANIM_COUNT][6] = {
    [CHAR_ANIM_IDLE] = {"idle", NULL},
    [CHAR_ANIM_WALK] = {"walk", "jog", NULL},
    [CHAR_ANIM_RUN] = {"running", "run", NULL},
    [CHAR_ANIM_JUMP] = {"jump", "leap", NULL},
    [CHAR_ANIM_JUMP_DOWN] = {"jumping_down", "jump_down", "jumpdown", "falling_to_landing", "landing", NULL},
    [CHAR_ANIM_FALL] = {"falling_idle", "fall_a_loop", "falling", "fall", NULL},
    [CHAR_ANIM_DODGE] = {"dodge", "evade", "roll", "dash", NULL},
    [CHAR_ANIM_PUNCH] = {"punch", "jab", "cross", "hook", NULL},
    [CHAR_ANIM_KICK] = {"kick", NULL},
    [CHAR_ANIM_PALM] = {"palm", "push", "slap", "magic_attack", NULL},
    [CHAR_ANIM_BLOCK] = {"unarmed_block", "block", "guard", NULL},
    [CHAR_ANIM_PARRY] = {"unarmed_parry", "parry", "deflect", "taiji", NULL},
    [CHAR_ANIM_SWORD_IDLE] = {"wuxia_sword_idle", "loco_idle_sword", "sword_idle", "idle_sword", NULL},
    [CHAR_ANIM_SWORD_WALK] = {"wuxia_sword_walk", "sword_walk", "walk_sword", NULL},
    [CHAR_ANIM_SWORD_RUN] = {"wuxia_sword_run", "sword_run", "run_sword", NULL},
    [CHAR_ANIM_SWORD_SLASH] = {"wuxia_sword_slash", "sword_slash", "slash", "cleave", "whirlwind", NULL},
    [CHAR_ANIM_SWORD_THRUST] = {"wuxia_sword_thrust", "sword_thrust", "thrust", "lunge", NULL},
    [CHAR_ANIM_SWORD_PARRY] = {"wuxia_sword_parry", "sword_parry", NULL},
    [CHAR_ANIM_SWORD_BLOCK] = {"wuxia_sword_block", "sword_block", NULL},
    [CHAR_ANIM_SWORD_CAST] = {"wuxia_sword_cast", "sword_cast", NULL},
    [CHAR_ANIM_SWORD_DODGE] = {"wuxia_sword_dodge", "sword_dodge", NULL},
    [CHAR_ANIM_SWORD_HIT] = {"wuxia_sword_hit", "sword_hit", NULL},
    [CHAR_ANIM_SWORD_JUMP_SLASH] = {"wuxia_sword_jump_slash", "sword_jump_slash", NULL},
    [CHAR_ANIM_CAST] = {"cast", "spell", "flourish", NULL},
    [CHAR_ANIM_MEDITATE] = {"meditate", "meditation", "thiendinh", "charge", NULL},
    [CHAR_ANIM_HIT] = {"hit", "hurt", "damage", NULL},
    [CHAR_ANIM_KNOCKDOWN] = {"knockdown", "down", "fall", NULL},
    [CHAR_ANIM_DEATH] = {"death", "die", "defeat", NULL},
    [CHAR_ANIM_SWIM] = {"swimming", "swim", NULL},
    [CHAR_ANIM_TREAD_WATER] = {"treading_water", "tread_water", "floating", NULL},
    [CHAR_ANIM_KC_TAKEOFF] = {"kc_takeoff", NULL},
    [CHAR_ANIM_KC_ASCEND] = {"kc_ascend_loop", "kc_ascend", NULL},
    [CHAR_ANIM_KC_DOUBLE_JUMP] = {"kc_double_jump", NULL},
    [CHAR_ANIM_KC_GLIDE] = {"kc_glide_loop", "kc_glide", NULL},
    [CHAR_ANIM_KC_AIR_DASH] = {"kc_air_dash", NULL},
    [CHAR_ANIM_KC_FALL] = {"kc_fall_loop", "kc_fall", NULL},
    [CHAR_ANIM_KC_LAND] = {"kc_land", NULL},
    [CHAR_ANIM_KC_SPRINT] = {"kc_grass_sprint_loop", "kc_grass_sprint", NULL},
    [CHAR_ANIM_KC_STANCE] = {"kc_bamboo_stance_loop", "kc_bamboo_stance", NULL},
    [CHAR_ANIM_KC_WALL_RUN_L] = {"kc_wall_run_left_loop", "kc_wall_run_left", NULL},
    [CHAR_ANIM_KC_WALL_RUN_R] = {"kc_wall_run_right_loop", "kc_wall_run_right", NULL},
};

// -----------------------------------------------------------------------------
// Fast math helpers (strictly matching Raylib's column-vector matrix convention)
// -----------------------------------------------------------------------------

static inline Quaternion QuaternionNormalizeSafe(Quaternion q)
{
    float lenSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!isfinite(lenSq) || lenSq < 1e-12f)
        return QuaternionIdentity();
    if (fabsf(lenSq - 1.0f) < 1e-6f)
        return q;
    float inv = 1.0f / sqrtf(lenSq);
    return (Quaternion){q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

static inline Quaternion SafeQuatFromTo(Vector3 from, Vector3 to)
{
    float dot = from.x * to.x + from.y * to.y + from.z * to.z;
    if (dot >= 0.999999f)
        return QuaternionIdentity();
    if (dot <= -0.999999f)
    {
        // Antiparallel: pick a stable orthogonal rotation axis for 180-degree turn.
        Vector3 axis = Vector3CrossProduct((Vector3){1.0f, 0.0f, 0.0f}, from);
        if (Vector3LengthSqr(axis) < 1e-6f)
            axis = Vector3CrossProduct((Vector3){0.0f, 1.0f, 0.0f}, from);
        axis = Vector3Normalize(axis);
        return (Quaternion){axis.x, axis.y, axis.z, 0.0f};
    }
    Vector3 cross = Vector3CrossProduct(from, to);
    return QuaternionNormalizeSafe((Quaternion){cross.x, cross.y, cross.z, 1.0f + dot});
}

// Directly computes MatrixMultiply(MatrixMultiply(Scale(s), QuatToMat(q)), Translate(t))
// = T * R * S in column-vector notation. `q` must be unit-length.
static inline Matrix TrsToMatrix(Vector3 t, Quaternion q, Vector3 s)
{
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

    float r00 = 1.0f - 2.0f * (yy + zz);
    float r10 = 2.0f * (xy + wz);
    float r20 = 2.0f * (xz - wy);

    float r01 = 2.0f * (xy - wz);
    float r11 = 1.0f - 2.0f * (xx + zz);
    float r21 = 2.0f * (yz + wx);

    float r02 = 2.0f * (xz + wy);
    float r12 = 2.0f * (yz - wx);
    float r22 = 1.0f - 2.0f * (xx + yy);

    Matrix m;
    m.m0 = r00 * s.x; m.m4 = r01 * s.y; m.m8  = r02 * s.z; m.m12 = t.x;
    m.m1 = r10 * s.x; m.m5 = r11 * s.y; m.m9  = r12 * s.z; m.m13 = t.y;
    m.m2 = r20 * s.x; m.m6 = r21 * s.y; m.m10 = r22 * s.z; m.m14 = t.z;
    m.m3 = 0.0f;      m.m7 = 0.0f;      m.m11 = 0.0f;      m.m15 = 1.0f;
    return m;
}

// Analytical inverse of T * R * S: (T * R * S)^-1 = S^-1 * R^T * T^-1.
// `q` must be unit-length and s.{x,y,z} must be non-zero finite.
static inline Matrix TrsToInverseMatrix(Vector3 t, Quaternion q, Vector3 s)
{
    float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
    float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
    float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

    float invSx = 1.0f / s.x;
    float invSy = 1.0f / s.y;
    float invSz = 1.0f / s.z;

    // Row 0 = col0(R)^T * invSx, Row 1 = col1(R)^T * invSy, Row 2 = col2(R)^T * invSz
    float a00 = (1.0f - 2.0f * (yy + zz)) * invSx;
    float a01 = (2.0f * (xy + wz)) * invSx;
    float a02 = (2.0f * (xz - wy)) * invSx;

    float a10 = (2.0f * (xy - wz)) * invSy;
    float a11 = (1.0f - 2.0f * (xx + zz)) * invSy;
    float a12 = (2.0f * (yz + wx)) * invSy;

    float a20 = (2.0f * (xz + wy)) * invSz;
    float a21 = (2.0f * (yz - wx)) * invSz;
    float a22 = (1.0f - 2.0f * (xx + yy)) * invSz;

    Matrix m;
    m.m0 = a00; m.m4 = a01; m.m8  = a02; m.m12 = -(a00 * t.x + a01 * t.y + a02 * t.z);
    m.m1 = a10; m.m5 = a11; m.m9  = a12; m.m13 = -(a10 * t.x + a11 * t.y + a12 * t.z);
    m.m2 = a20; m.m6 = a21; m.m10 = a22; m.m14 = -(a20 * t.x + a21 * t.y + a22 * t.z);
    m.m3 = 0.0f; m.m7 = 0.0f; m.m11 = 0.0f; m.m15 = 1.0f;
    return m;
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

static inline bool IsUnitScale(Vector3 s)
{
    return fabsf(s.x - 1.0f) < 1e-4f && fabsf(s.y - 1.0f) < 1e-4f && fabsf(s.z - 1.0f) < 1e-4f;
}

static inline bool IsValidScale(Vector3 s)
{
    return isfinite(s.x) && isfinite(s.y) && isfinite(s.z) &&
           fabsf(s.x) >= 1e-8f && fabsf(s.y) >= 1e-8f && fabsf(s.z) >= 1e-8f;
}

static inline Mat3x4 PackMat3x4(Matrix m)
{
    return (Mat3x4){
        m.m0, m.m1, m.m2,
        m.m4, m.m5, m.m6,
        m.m8, m.m9, m.m10,
        m.m12, m.m13, m.m14
    };
}

static inline Mat3x3 ComputeNormalMat3x3(Matrix bm, bool isOrtho)
{
    if (isOrtho)
    {
        return (Mat3x3){
            bm.m0, bm.m1, bm.m2,
            bm.m4, bm.m5, bm.m6,
            bm.m8, bm.m9, bm.m10
        };
    }

    // Cofactor matrix divided by determinant (inverse-transpose of upper-left 3x3).
    float c0  = bm.m5 * bm.m10 - bm.m9 * bm.m6;
    float c1  = bm.m8 * bm.m6  - bm.m4 * bm.m10;
    float c2  = bm.m4 * bm.m9  - bm.m8 * bm.m5;
    float c4  = bm.m9 * bm.m2  - bm.m1 * bm.m10;
    float c5  = bm.m0 * bm.m10 - bm.m8 * bm.m2;
    float c6  = bm.m8 * bm.m1  - bm.m0 * bm.m9;
    float c8  = bm.m1 * bm.m6  - bm.m5 * bm.m2;
    float c9  = bm.m4 * bm.m2  - bm.m0 * bm.m6;
    float c10 = bm.m0 * bm.m5  - bm.m4 * bm.m1;
    float det = bm.m0 * c0 + bm.m1 * c1 + bm.m2 * c2;
    if (isfinite(det) && fabsf(det) > 1e-12f)
    {
        float inv = 1.0f / det;
        return (Mat3x3){
            c0 * inv, c1 * inv, c2 * inv,
            c4 * inv, c5 * inv, c6 * inv,
            c8 * inv, c9 * inv, c10 * inv
        };
    }
    return (Mat3x3){
        1.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 1.0f
    };
}

// -----------------------------------------------------------------------------
// O(1) Bone-name hash table helpers (FNV-1a)
// -----------------------------------------------------------------------------

static inline uint32_t HashBoneName(const char *name)
{
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
    {
        h ^= (uint32_t)(*p);
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static void BoneHash_Clear(BoneHashSlot table[CHAR_BONE_HASH_SIZE])
{
    for (int i = 0; i < CHAR_BONE_HASH_SIZE; ++i)
    {
        table[i].index = -1;
        table[i].hash = 0;
    }
}

static void BoneHash_Insert(BoneHashSlot table[CHAR_BONE_HASH_SIZE], const char *name, int index)
{
    if (!name || !*name || index < 0 || index >= CHAR_MAX_SKIN_BONES) return;
    uint32_t h = HashBoneName(name);
    uint32_t slot = h & (CHAR_BONE_HASH_SIZE - 1u);
    for (int step = 0; step < CHAR_BONE_HASH_SIZE; ++step)
    {
        uint32_t idx = (slot + (uint32_t)step) & (CHAR_BONE_HASH_SIZE - 1u);
        if (table[idx].index < 0)
        {
            table[idx].index = (int16_t)index;
            table[idx].hash = h;
            return;
        }
    }
}

static int BoneHash_LookupBank(const char *name)
{
    if (!s_bankBoneHashValid || !name || !*name) return -1;
    uint32_t h = HashBoneName(name);
    uint32_t slot = h & (CHAR_BONE_HASH_SIZE - 1u);
    for (int step = 0; step < CHAR_BONE_HASH_SIZE; ++step)
    {
        uint32_t idx = (slot + (uint32_t)step) & (CHAR_BONE_HASH_SIZE - 1u);
        int16_t bi = s_bankBoneHash[idx].index;
        if (bi < 0) return -1;
        if (s_bankBoneHash[idx].hash == h && strcmp(s_bankBoneNames[bi], name) == 0)
            return (int)bi;
    }
    return -1;
}

static int BoneHash_LookupModel(const char *name)
{
    if (!s_modelBoneHashValid || !name || !*name || !s_model.skeleton.bones) return -1;
    uint32_t h = HashBoneName(name);
    uint32_t slot = h & (CHAR_BONE_HASH_SIZE - 1u);
    for (int step = 0; step < CHAR_BONE_HASH_SIZE; ++step)
    {
        uint32_t idx = (slot + (uint32_t)step) & (CHAR_BONE_HASH_SIZE - 1u);
        int16_t bi = s_modelBoneHash[idx].index;
        if (bi < 0) return -1;
        if (s_modelBoneHash[idx].hash == h && strcmp(s_model.skeleton.bones[bi].name, name) == 0)
            return (int)bi;
    }
    return -1;
}

// -----------------------------------------------------------------------------
// Skin cache (4-way set-associative, O(1) hit/store/invalidate)
// -----------------------------------------------------------------------------

static inline int SkinCache_SetBase(const Mesh *meshes)
{
    uintptr_t ptr = (uintptr_t)meshes;
    uint32_t h = (uint32_t)((ptr >> 6) ^ (ptr >> 13));
    h *= 2654435761u;
    return (int)((h >> 27) & (CHAR_SKIN_CACHE_SETS - 1u)) * CHAR_SKIN_CACHE_WAYS;
}

static void DeflatedMeshCache_Clear(const Mesh *owner);
static void BindBoundsCache_Clear(const Mesh *owner);

static void SkinCache_InvalidateAll(void)
{
    DeflatedMeshCache_Clear(NULL);
    BindBoundsCache_Clear(NULL);
    memset(s_skinCache, 0, sizeof(s_skinCache));
    s_skinCacheSeq = 0;
}

static void SkeletonCache_InvalidateAll(void)
{
    memset(s_skelCache, 0, sizeof(s_skelCache));
    s_skelCacheSeq = 0;
}

static void SkinCache_InvalidateMesh(const Mesh *meshes)
{
    if (!meshes) return;
    int base = SkinCache_SetBase(meshes);
    for (int w = 0; w < CHAR_SKIN_CACHE_WAYS; ++w)
    {
        if (s_skinCache[base + w].meshesPtr == meshes)
            s_skinCache[base + w] = (SkinCacheEntry){0};
    }
}

static bool SkinCache_IsHit(const SkinCacheEntry *key)
{
    if (!key->meshesPtr) return false;
    int base = SkinCache_SetBase(key->meshesPtr);
    for (int w = 0; w < CHAR_SKIN_CACHE_WAYS; ++w)
    {
        SkinCacheEntry *e = &s_skinCache[base + w];
        if (e->meshesPtr != key->meshesPtr) continue;
        if (e->boneMatrices == key->boneMatrices && e->spring == key->spring &&
            e->animIndex == key->animIndex && e->frame == key->frame &&
            e->prevAnimIndex == key->prevAnimIndex && e->prevFrame == key->prevFrame &&
            e->crossAlpha == key->crossAlpha && e->oneShot == key->oneShot &&
            e->deflateMask == key->deflateMask && e->clothStamp == key->clothStamp)
        {
            e->lastUseSeq = ++s_skinCacheSeq;
            return true;
        }
        return false;
    }
    return false;
}

static void SkinCache_Store(const SkinCacheEntry *key)
{
    if (!key->meshesPtr) return;
    int base = SkinCache_SetBase(key->meshesPtr);
    int target = base;
    int empty = -1;
    for (int w = 0; w < CHAR_SKIN_CACHE_WAYS; ++w)
    {
        int i = base + w;
        if (s_skinCache[i].meshesPtr == key->meshesPtr)
        {
            target = i;
            empty = -1;
            break;
        }
        if (!s_skinCache[i].meshesPtr && empty < 0) empty = i;
        if (s_skinCache[i].lastUseSeq < s_skinCache[target].lastUseSeq) target = i;
    }
    if (empty >= 0) target = empty;
    s_skinCache[target] = *key;
    s_skinCache[target].lastUseSeq = ++s_skinCacheSeq;
}

// -----------------------------------------------------------------------------
// String & JSON utilities
// -----------------------------------------------------------------------------

static void ToLowerCopy(char *dst, const char *src, int maxLen)
{
    int i = 0;
    if (!dst || maxLen <= 0) return;
    if (!src) { dst[0] = '\0'; return; }
    for (; i < maxLen - 1 && src[i] != '\0'; i++)
    {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

static bool EqualsIgnoreCaseN(const char *a, size_t aLen, const char *b)
{
    size_t i = 0;
    for (; i < aLen && b[i] != '\0'; ++i)
    {
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i]))
            return false;
    }
    return i == aLen && b[i] == '\0';
}

static bool SlotContainsAnim(CharacterAnimSlot slot, int animIdx)
{
    for (int i = 0; i < s_slots[slot].count; i++)
    {
        if (s_slots[slot].indices[i] == animIdx)
            return true;
    }
    return false;
}

static bool AddSlotIndex(CharacterAnimSlot slot, int animIdx)
{
    if (slot < 0 || slot >= CHAR_ANIM_COUNT)
        return false;
    if (animIdx < 0 || animIdx >= s_animCount)
        return false;
    if (SlotContainsAnim(slot, animIdx))
        return true;
    if (s_slots[slot].count < CHAR_ANIM_MAX_VARIANTS)
    {
        s_slots[slot].indices[s_slots[slot].count++] = animIdx;
        return true;
    }
    return false;
}

// Small bounded JSON reader used during loading. Never reads beyond `end`.
static const char *JsonSpace(const char *p, const char *end)
{
    while (p < end && isspace((unsigned char)*p)) ++p;
    return p;
}

static const char *JsonStringEnd(const char *p, const char *end)
{
    if (p >= end || *p++ != '"') return NULL;
    while (p < end)
    {
        unsigned char c = (unsigned char)*p++;
        if (c == '"') return p;
        if (c < 0x20) return NULL;
        if (c == '\\') { if (p >= end) return NULL; ++p; }
    }
    return NULL;
}

static const char *JsonSkip(const char *p, const char *end, unsigned depth)
{
    p = JsonSpace(p, end);
    if (p >= end || depth > 64) return NULL;
    if (*p == '"') return JsonStringEnd(p, end);
    if (*p == '{' || *p == '[')
    {
        bool object = *p == '{';
        char close = object ? '}' : ']';
        p = JsonSpace(p + 1, end);
        if (p < end && *p == close) return p + 1;
        for (;;)
        {
            if (object)
            {
                p = JsonStringEnd(p, end);
                if (!p) return NULL;
                p = JsonSpace(p, end);
                if (p >= end || *p++ != ':') return NULL;
            }
            p = JsonSkip(p, end, depth + 1);
            if (!p) return NULL;
            p = JsonSpace(p, end);
            if (p >= end) return NULL;
            if (*p == close) return p + 1;
            if (*p++ != ',') return NULL;
            p = JsonSpace(p, end);
        }
    }
    const char *start = p;
    while (p < end && !isspace((unsigned char)*p) && *p != ',' && *p != ']' && *p != '}') ++p;
    return p != start ? p : NULL;
}

static const char *JsonMember(const char *p, const char *end, const char *name)
{
    if (!p) return NULL;
    p = JsonSpace(p, end);
    if (p >= end || *p++ != '{') return NULL;
    size_t len = strlen(name);
    for (;;)
    {
        p = JsonSpace(p, end);
        const char *keyEnd = JsonStringEnd(p, end);
        if (!keyEnd) return NULL;
        bool match = (size_t)(keyEnd - p) == len + 2 && memcmp(p + 1, name, len) == 0;
        p = JsonSpace(keyEnd, end);
        if (p >= end || *p++ != ':') return NULL;
        p = JsonSpace(p, end);
        if (match) return p < end ? p : NULL;
        p = JsonSkip(p, end, 0);
        if (!p) return NULL;
        p = JsonSpace(p, end);
        if (p >= end || *p++ != ',') return NULL;
    }
}

static void ManifestAddClipFromToken(CharacterAnimSlot slot, bool *slotCleared,
                                     const char *strStart, const char *strEnd)
{
    if (!strStart || !strEnd || strEnd <= strStart + 2) return;
    size_t len = (size_t)(strEnd - strStart - 2);
    if (len == 0 || len >= 64) return;

    char clipName[64];
    memcpy(clipName, strStart + 1, len);
    clipName[len] = '\0';

    int idx = CharacterModel_FindAnimIndex(clipName);
    if (idx >= 0)
    {
        if (!(*slotCleared))
        {
            CharacterModel_ClearSlotVariants(slot);
            *slotCleared = true;
        }
        CharacterModel_AddSlotVariant(slot, idx);
        TraceLog(LOG_INFO, "CHARACTER_MODEL: Manifest mapped slot %s variant %d -> \"%s\" (clip %d)",
                 s_slotNames[slot], s_slots[slot].count - 1, s_animations[idx].name, idx);
    }
}

static const char *ParseManifestSlotMap(const char *p, const char *end)
{
    p = JsonSpace(p, end);
    if (p >= end || *p++ != '{') return p;
    p = JsonSpace(p, end);
    while (p < end && *p != '}')
    {
        const char *keyStart = p;
        const char *keyEnd = JsonStringEnd(p, end);
        if (!keyEnd) break;
        p = JsonSpace(keyEnd, end);
        if (p >= end || *p++ != ':') break;
        p = JsonSpace(p, end);
        if (p >= end) break;

        size_t keyLen = (size_t)(keyEnd - keyStart - 2);
        if (EqualsIgnoreCaseN(keyStart + 1, keyLen, "slots") && *p == '{')
        {
            p = ParseManifestSlotMap(p, end);
            if (!p) break;
        }
        else
        {
            int matchedSlot = -1;
            for (int slot = 0; slot < CHAR_ANIM_COUNT; ++slot)
            {
                if (EqualsIgnoreCaseN(keyStart + 1, keyLen, s_slotNames[slot]))
                {
                    matchedSlot = slot;
                    break;
                }
            }

            if (matchedSlot >= 0 && *p == '[')
            {
                bool slotCleared = false;
                p = JsonSpace(p + 1, end);
                while (p < end && *p != ']')
                {
                    if (*p == '"')
                    {
                        const char *strEnd = JsonStringEnd(p, end);
                        if (!strEnd) { p = end; break; }
                        ManifestAddClipFromToken((CharacterAnimSlot)matchedSlot, &slotCleared, p, strEnd);
                        p = strEnd;
                    }
                    else
                    {
                        p = JsonSkip(p, end, 0);
                        if (!p) { p = end; break; }
                    }
                    p = JsonSpace(p, end);
                    if (p < end && *p == ',')
                        p = JsonSpace(p + 1, end);
                    else if (p < end && *p != ']')
                        { p = end; break; }
                }
                if (p < end && *p == ']') ++p;
            }
            else if (matchedSlot >= 0 && *p == '"')
            {
                const char *strEnd = JsonStringEnd(p, end);
                if (!strEnd) break;
                bool slotCleared = false;
                ManifestAddClipFromToken((CharacterAnimSlot)matchedSlot, &slotCleared, p, strEnd);
                p = strEnd;
            }
            else
            {
                p = JsonSkip(p, end, 0);
                if (!p) break;
            }
        }

        p = JsonSpace(p, end);
        if (p < end && *p == ',')
            p = JsonSpace(p + 1, end);
        else
            break;
    }
    if (p < end && *p == '}') ++p;
    return p;
}

// Structured JSON manifest parser for assets/characters/player_anims.json.
// Supports both top-level slot keys and a nested "slots": { ... } object.
static void LoadAnimManifest(const char *manifestPath)
{
    if (!manifestPath || !manifestPath[0])
        return;
    char *text = LoadFileText(manifestPath);
    if (!text)
        return;

    size_t textSize = strlen(text);
    const char *p = text;
    const char *end = text + textSize;
    p = JsonSpace(p, end);
    if (p < end && *p == '{')
    {
        TraceLog(LOG_INFO, "CHARACTER_MODEL: Loading animation manifest from %s", manifestPath);
        ParseManifestSlotMap(p, end);
    }

    UnloadFileText(text);
}

static uint32_t ReadLE32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int LoadGlbSkinBoneNames(const char *glbPath, char outNames[CHAR_MAX_SKIN_BONES][32])
{
    if (!glbPath || !*glbPath) return 0;
    int fileSize = 0, count = 0;
    unsigned char *raw = LoadFileData(glbPath, &fileSize);
    if (!raw) return 0;
    if (fileSize < 20 || ReadLE32(raw) != 0x46546C67u || ReadLE32(raw + 4) != 2u ||
        ReadLE32(raw + 8) != (uint32_t)fileSize || ReadLE32(raw + 16) != 0x4E4F534Au ||
        ReadLE32(raw + 12) > (uint32_t)(fileSize - 20)) goto done;

    const char *js = (const char *)(raw + 20), *end = js + ReadLE32(raw + 12);
    const char *skins = JsonMember(js, end, "skins");
    const char *nodes = JsonMember(js, end, "nodes");
    if (!skins || !nodes || *skins != '[' || *nodes != '[') goto done;
    const char *joints = JsonMember(skins + 1, end, "joints");
    if (!joints || *joints++ != '[') goto done;

    // Store only the joint indices: nodes outside the skin can be arbitrarily numerous.
    int ids[CHAR_MAX_SKIN_BONES];
    int n = 0;
    const char *q = JsonSpace(joints, end);
    while (q < end && *q != ']')
    {
        if (n >= CHAR_MAX_SKIN_BONES || *q < '0' || *q > '9') goto done;
        int id = 0;
        while (q < end && *q >= '0' && *q <= '9')
        {
            int digit = *q++ - '0';
            if (id > (INT_MAX - digit) / 10) goto done;
            id = id * 10 + digit;
        }
        ids[n++] = id;
        q = JsonSpace(q, end);
        if (q >= end) goto done;
        if (*q == ']') break;
        if (*q++ != ',') goto done;
        q = JsonSpace(q, end);
        if (q >= end || *q == ']') goto done;
    }
    if (q >= end || n == 0) goto done;
    memset(outNames, 0, CHAR_MAX_SKIN_BONES * sizeof(outNames[0]));
    int nodeId = 0, found = 0;
    q = JsonSpace(nodes + 1, end);
    while (q < end && *q != ']' && found < n)
    {
        const char *nodeEnd = JsonSkip(q, end, 0);
        if (!nodeEnd || *q != '{') goto done;
        for (int i = 0; i < n; ++i)
        {
            if (ids[i] != nodeId) continue;
            const char *name = JsonMember(q, nodeEnd, "name");
            const char *nameEnd = name ? JsonStringEnd(name, nodeEnd) : NULL;
            if (!nameEnd) goto done;
            // Engine bone names are fixed-size, ordinary UTF-8 strings. Do not guess
            // escaped or truncated names (which could alias a different bone).
            size_t len = (size_t)(nameEnd - name - 2);
            if (len == 0 || len >= sizeof(outNames[i]) || memchr(name + 1, '\\', len)) goto done;
            memcpy(outNames[i], name + 1, len);
            ++found;
        }
        q = JsonSpace(nodeEnd, end);
        if (q >= end || *q == ']') break;
        if (*q++ != ',' || nodeId == INT_MAX) goto done;
        q = JsonSpace(q, end);
        ++nodeId;
    }
    if (found == n) count = n;
done:
    UnloadFileData(raw);
    return count;
}

static bool AnimIsUsable(const ModelAnimation *a)
{
    if (!a || a->boneCount <= 0 || a->keyframeCount <= 0 || !a->keyframePoses) return false;
    for (int i = 0; i < a->keyframeCount; ++i)
        if (!a->keyframePoses[i]) return false;
    return true;
}

static void RegisterAnimation(const ModelAnimation *a, bool fromBank)
{
    if (s_animCount >= CHAR_MAX_TOTAL_ANIMATIONS || !AnimIsUsable(a)) return;
    s_animPool[s_animCount] = *a;
    s_animFromBank[s_animCount] = fromBank;
    ToLowerCopy(s_animLowerNames[s_animCount], a->name, sizeof(s_animLowerNames[0]));
    ++s_animCount;
}

static bool IsUnarmedAutoMatchSlot(CharacterAnimSlot slot)
{
    switch (slot)
    {
        case CHAR_ANIM_IDLE:
        case CHAR_ANIM_WALK:
        case CHAR_ANIM_RUN:
        case CHAR_ANIM_JUMP:
        case CHAR_ANIM_DODGE:
        case CHAR_ANIM_PUNCH:
        case CHAR_ANIM_KICK:
        case CHAR_ANIM_PALM:
        case CHAR_ANIM_BLOCK:
        case CHAR_ANIM_PARRY:
        case CHAR_ANIM_CAST:
        case CHAR_ANIM_MEDITATE:
        case CHAR_ANIM_HIT:
            return true;
        default:
            return false;
    }
}

static bool ShouldExcludeClipForSlot(CharacterAnimSlot slot, const char *lowerName)
{
    if (IsUnarmedAutoMatchSlot(slot) && strstr(lowerName, "sword") != NULL)
        return true;

    if (slot == CHAR_ANIM_IDLE)
    {
        if (strstr(lowerName, "falling") != NULL)
            return true;
    }
    else if (slot == CHAR_ANIM_RUN || slot == CHAR_ANIM_SWORD_RUN || slot == CHAR_ANIM_SWORD_WALK)
    {
        if (strstr(lowerName, "flip") != NULL ||
            strstr(lowerName, "jump") != NULL ||
            strstr(lowerName, "slam") != NULL ||
            strstr(lowerName, "slash") != NULL)
            return true;
    }
    else if (slot == CHAR_ANIM_FALL)
    {
        if (strstr(lowerName, "landing") != NULL)
            return true;
    }
    else if (slot == CHAR_ANIM_JUMP)
    {
        if (strstr(lowerName, "jump_down") != NULL ||
            strstr(lowerName, "jumping_down") != NULL ||
            strstr(lowerName, "jumpdown") != NULL ||
            strstr(lowerName, "jump_slash") != NULL)
            return true;
    }
    else if (slot == CHAR_ANIM_KNOCKDOWN)
    {
        if (strstr(lowerName, "sword") != NULL ||
            strstr(lowerName, "jump_down") != NULL ||
            strstr(lowerName, "jumping_down") != NULL ||
            strstr(lowerName, "jumpdown") != NULL ||
            strstr(lowerName, "falling_idle") != NULL ||
            strstr(lowerName, "fall_a_loop") != NULL)
            return true;
    }
    return false;
}

bool CharacterModel_LoadEx(const char *meshPath, const char *animBankPath)
{
    s_loaded = false;
    SkinCache_InvalidateAll();
    SkeletonCache_InvalidateAll();
    BoneHash_Clear(s_bankBoneHash);
    BoneHash_Clear(s_modelBoneHash);
    s_bankBoneHashValid = false;
    s_modelBoneHashValid = false;
    s_animCount = 0;
    s_bankBoneCount = 0;
    s_charAdjacencyBuilt = false;
    s_model = (Model){0};

    for (int i = 0; i < CHAR_ANIM_COUNT; i++)
    {
        s_slots[i].count = 0;
        for (int v = 0; v < CHAR_ANIM_MAX_VARIANTS; v++)
        {
            s_slots[i].indices[v] = -1;
        }
    }

    if (!meshPath || !*meshPath) return false;
    s_model = ResourceManager_LoadModel(meshPath);
    if (s_model.meshCount <= 0 || !s_model.meshes)
    {
        s_model = (Model){0};
        return false;
    }

    SurfaceMaterial_Apply(&s_model);

    if (s_model.skeleton.bones != NULL && s_model.skeleton.boneCount > 0 &&
        s_model.skeleton.boneCount <= CHAR_MAX_SKIN_BONES)
    {
        for (int b = 0; b < s_model.skeleton.boneCount; ++b)
            BoneHash_Insert(s_modelBoneHash, s_model.skeleton.bones[b].name, b);
        s_modelBoneHashValid = true;
    }

    // 1. Check embedded animations in meshPath
    int embCount = 0;
    ModelAnimation *embAnims = ResourceManager_LoadModelAnimations(meshPath, &embCount);
    if (embAnims && embCount > 0)
    {
        for (int i = 0; i < embCount && s_animCount < CHAR_MAX_TOTAL_ANIMATIONS; i++)
        {
            RegisterAnimation(&embAnims[i], false);
        }
    }

    // 2. Check external animation bank path
    if (animBankPath && animBankPath[0] != '\0' && strcmp(meshPath, animBankPath) != 0)
    {
        s_bankBoneCount = LoadGlbSkinBoneNames(animBankPath, s_bankBoneNames);
        if (s_bankBoneCount > 0)
        {
            for (int b = 0; b < s_bankBoneCount; ++b)
                BoneHash_Insert(s_bankBoneHash, s_bankBoneNames[b], b);
            s_bankBoneHashValid = true;
            TraceLog(LOG_INFO, "CHARACTER_MODEL: Parsed %d joint names from animation bank %s ([0]=%s, [1]=%s, [2]=%s)",
                     s_bankBoneCount, animBankPath,
                     s_bankBoneNames[0],
                     (s_bankBoneCount > 1) ? s_bankBoneNames[1] : "-",
                     (s_bankBoneCount > 2) ? s_bankBoneNames[2] : "-");
        }
        else
        {
            TraceLog(LOG_WARNING, "CHARACTER_MODEL: Bank joint names unavailable; using legacy model-order fallback");
        }

        int bankCount = 0;
        ModelAnimation *bankAnims = ResourceManager_LoadModelAnimations(animBankPath, &bankCount);
        if (bankAnims && bankCount > 0)
        {
            for (int i = 0; i < bankCount && s_animCount < CHAR_MAX_TOTAL_ANIMATIONS; i++)
            {
                bool exists = false;
                for (int j = 0; j < s_animCount; j++)
                {
                    if (strcmp(s_animPool[j].name, bankAnims[i].name) == 0)
                    {
                        exists = true;
                        break;
                    }
                }
                if (!exists)
                {
                    if (s_bankBoneCount > 0 && bankAnims[i].boneCount != s_bankBoneCount)
                    {
                        TraceLog(LOG_WARNING, "CHARACTER_MODEL: Skip bank clip %s: joint count differs from parsed skin", bankAnims[i].name);
                        continue;
                    }
                    RegisterAnimation(&bankAnims[i], true);
                }
            }
        }
    }

    if (s_animCount == 0)
    {
        TraceLog(LOG_WARNING, "CHARACTER_MODEL: %s has no animations and bank (%s) returned none",
                 meshPath, animBankPath ? animBankPath : "NULL");
        s_model = (Model){0};
        return false;
    }

    s_animations = s_animPool;

    TraceLog(LOG_INFO, "CHARACTER_MODEL: Loaded %s with %d skeletal animation clips (bank: %s):",
             meshPath, s_animCount, animBankPath ? animBankPath : "none");
    for (int a = 0; a < s_animCount; a++)
    {
        TraceLog(LOG_INFO, "  [%2d] \"%s\" (%d frames, %.2fs)",
                 a, s_animations[a].name, s_animations[a].keyframeCount,
                 (float)s_animations[a].keyframeCount / ANIM_FPS);
    }

    // Auto-match slots based on keywords (filtering cross-category false positives such as
    // sword clips polluting unarmed slots or jump_down polluting jump/knockdown).
    for (int slot = 0; slot < CHAR_ANIM_COUNT; slot++)
    {
        CharacterAnimSlot s = (CharacterAnimSlot)slot;
        for (int a = 0; a < s_animCount; a++)
        {
            const char *lowerName = s_animLowerNames[a];
            if (ShouldExcludeClipForSlot(s, lowerName))
                continue;

            for (int k = 0; k < 6 && s_keywords[slot][k] != NULL; k++)
            {
                if (strstr(lowerName, s_keywords[slot][k]) != NULL)
                {
                    AddSlotIndex(s, a);
                    break;
                }
            }
        }
    }

    // Fallbacks for unassigned slots
    if (s_slots[CHAR_ANIM_IDLE].count == 0)
    {
        if (s_slots[CHAR_ANIM_SWORD_IDLE].count > 0)
            AddSlotIndex(CHAR_ANIM_IDLE, s_slots[CHAR_ANIM_SWORD_IDLE].indices[0]);
        else
            AddSlotIndex(CHAR_ANIM_IDLE, 0);
    }
    if (s_slots[CHAR_ANIM_RUN].count == 0 && s_slots[CHAR_ANIM_WALK].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_RUN, s_slots[CHAR_ANIM_WALK].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_IDLE].count == 0 && s_slots[CHAR_ANIM_IDLE].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_IDLE, s_slots[CHAR_ANIM_IDLE].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_WALK].count == 0 && s_slots[CHAR_ANIM_WALK].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_WALK, s_slots[CHAR_ANIM_WALK].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_RUN].count == 0 && s_slots[CHAR_ANIM_RUN].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_RUN, s_slots[CHAR_ANIM_RUN].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_SLASH].count == 0 && s_slots[CHAR_ANIM_PUNCH].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_SLASH, s_slots[CHAR_ANIM_PUNCH].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_THRUST].count == 0 && s_slots[CHAR_ANIM_SWORD_SLASH].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_THRUST, s_slots[CHAR_ANIM_SWORD_SLASH].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_BLOCK].count == 0 && s_slots[CHAR_ANIM_PALM].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_BLOCK, s_slots[CHAR_ANIM_PALM].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_PARRY].count == 0)
    {
        if (s_slots[CHAR_ANIM_SWORD_BLOCK].count > 0)
            AddSlotIndex(CHAR_ANIM_SWORD_PARRY, s_slots[CHAR_ANIM_SWORD_BLOCK].indices[0]);
        else if (s_slots[CHAR_ANIM_PALM].count > 0)
            AddSlotIndex(CHAR_ANIM_SWORD_PARRY, s_slots[CHAR_ANIM_PALM].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_CAST].count == 0 && s_slots[CHAR_ANIM_CAST].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_CAST, s_slots[CHAR_ANIM_CAST].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_DODGE].count == 0 && s_slots[CHAR_ANIM_DODGE].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_DODGE, s_slots[CHAR_ANIM_DODGE].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_HIT].count == 0 && s_slots[CHAR_ANIM_HIT].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_HIT, s_slots[CHAR_ANIM_HIT].indices[0]);
    }
    if (s_slots[CHAR_ANIM_SWORD_JUMP_SLASH].count == 0 && s_slots[CHAR_ANIM_SWORD_SLASH].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_SWORD_JUMP_SLASH, s_slots[CHAR_ANIM_SWORD_SLASH].indices[0]);
    }
    if (s_slots[CHAR_ANIM_JUMP_DOWN].count == 0 && s_slots[CHAR_ANIM_JUMP].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_JUMP_DOWN, s_slots[CHAR_ANIM_JUMP].indices[0]);
    }
    if (s_slots[CHAR_ANIM_FALL].count == 0 && s_slots[CHAR_ANIM_JUMP_DOWN].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_FALL, s_slots[CHAR_ANIM_JUMP_DOWN].indices[0]);
    }
    if (s_slots[CHAR_ANIM_DODGE].count == 0)
    {
        if (s_slots[CHAR_ANIM_RUN].count > 0)
            AddSlotIndex(CHAR_ANIM_DODGE, s_slots[CHAR_ANIM_RUN].indices[0]);
        else if (s_slots[CHAR_ANIM_WALK].count > 0)
            AddSlotIndex(CHAR_ANIM_DODGE, s_slots[CHAR_ANIM_WALK].indices[0]);
    }
    if (s_slots[CHAR_ANIM_KC_TAKEOFF].count == 0 && s_slots[CHAR_ANIM_JUMP].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_TAKEOFF, s_slots[CHAR_ANIM_JUMP].indices[0]);
    if (s_slots[CHAR_ANIM_KC_ASCEND].count == 0 && s_slots[CHAR_ANIM_JUMP].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_ASCEND, s_slots[CHAR_ANIM_JUMP].indices[0]);
    if (s_slots[CHAR_ANIM_KC_DOUBLE_JUMP].count == 0 && s_slots[CHAR_ANIM_DODGE].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_DOUBLE_JUMP, s_slots[CHAR_ANIM_DODGE].indices[0]);
    if (s_slots[CHAR_ANIM_KC_GLIDE].count == 0 && s_slots[CHAR_ANIM_FALL].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_GLIDE, s_slots[CHAR_ANIM_FALL].indices[0]);
    if (s_slots[CHAR_ANIM_KC_AIR_DASH].count == 0 && s_slots[CHAR_ANIM_DODGE].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_AIR_DASH, s_slots[CHAR_ANIM_DODGE].indices[0]);
    if (s_slots[CHAR_ANIM_KC_FALL].count == 0 && s_slots[CHAR_ANIM_FALL].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_FALL, s_slots[CHAR_ANIM_FALL].indices[0]);
    if (s_slots[CHAR_ANIM_KC_LAND].count == 0 && s_slots[CHAR_ANIM_JUMP_DOWN].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_LAND, s_slots[CHAR_ANIM_JUMP_DOWN].indices[0]);
    if (s_slots[CHAR_ANIM_KC_SPRINT].count == 0 && s_slots[CHAR_ANIM_RUN].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_SPRINT, s_slots[CHAR_ANIM_RUN].indices[0]);
    if (s_slots[CHAR_ANIM_KC_STANCE].count == 0 && s_slots[CHAR_ANIM_IDLE].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_STANCE, s_slots[CHAR_ANIM_IDLE].indices[0]);
    if (s_slots[CHAR_ANIM_KC_WALL_RUN_L].count == 0 && s_slots[CHAR_ANIM_RUN].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_WALL_RUN_L, s_slots[CHAR_ANIM_RUN].indices[0]);
    if (s_slots[CHAR_ANIM_KC_WALL_RUN_R].count == 0 && s_slots[CHAR_ANIM_RUN].count > 0)
        AddSlotIndex(CHAR_ANIM_KC_WALL_RUN_R, s_slots[CHAR_ANIM_RUN].indices[0]);
    if (s_slots[CHAR_ANIM_HIT].count == 0 && s_slots[CHAR_ANIM_IDLE].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_HIT, s_slots[CHAR_ANIM_IDLE].indices[0]);
    }
    if (s_slots[CHAR_ANIM_BLOCK].count == 0 && s_slots[CHAR_ANIM_PALM].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_BLOCK, s_slots[CHAR_ANIM_PALM].indices[0]);
    }
    if (s_slots[CHAR_ANIM_PARRY].count == 0)
    {
        if (s_slots[CHAR_ANIM_BLOCK].count > 0)
            AddSlotIndex(CHAR_ANIM_PARRY, s_slots[CHAR_ANIM_BLOCK].indices[0]);
        else if (s_slots[CHAR_ANIM_PALM].count > 0)
            AddSlotIndex(CHAR_ANIM_PARRY, s_slots[CHAR_ANIM_PALM].indices[0]);
    }
    if (s_slots[CHAR_ANIM_MEDITATE].count == 0 && s_slots[CHAR_ANIM_IDLE].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_MEDITATE, s_slots[CHAR_ANIM_IDLE].indices[0]);
    }
    if (s_slots[CHAR_ANIM_KNOCKDOWN].count == 0 && s_slots[CHAR_ANIM_HIT].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_KNOCKDOWN, s_slots[CHAR_ANIM_HIT].indices[0]);
    }
    if (s_slots[CHAR_ANIM_DEATH].count == 0 && s_slots[CHAR_ANIM_KNOCKDOWN].count > 0)
    {
        AddSlotIndex(CHAR_ANIM_DEATH, s_slots[CHAR_ANIM_KNOCKDOWN].indices[0]);
    }

    // Optional JSON manifest override
    LoadAnimManifest("assets/characters/player_anims.json");

    CharacterModel_PrintInfo();

    SkinCache_InvalidateAll();
    SkeletonCache_InvalidateAll();
    s_loaded = true;
    return true;
}

bool CharacterModel_Load(const char *filePath)
{
    const char *defaultAnimBank = "assets/characters/animations/humanoid_anims.glb";
    return CharacterModel_LoadEx(filePath, defaultAnimBank);
}

bool CharacterModel_IsLoaded(void)
{
    return s_loaded;
}

void CharacterModel_ResetState(CharacterAnimState *state)
{
    if (!state)
        return;
    state->frame = 0;
    state->frameTimer = 0.0f;
    state->currentSlot = CHAR_ANIM_IDLE;
    state->activeVariant = 0;
    state->activeAnimIndex = (s_slots[CHAR_ANIM_IDLE].count > 0) ? s_slots[CHAR_ANIM_IDLE].indices[0] : -1;
    state->oneShotActive = false;
    state->oneShotSpeed = 1.0f;
    state->prevAnimIndex = -1;
    state->prevFrame = 0;
    state->prevFrameTimer = 0.0f;
    state->prevSpeed = 1.0f;
    state->blendTimer = 0.0f;
    state->blendDuration = 0.0f;
    state->hideWeapons = false;
}

static void CharacterModel_BeginBlend(CharacterAnimState *state, int oldAnimIdx, int oldFrame, float blendSecs)
{
    if (!state || oldAnimIdx < 0 || oldAnimIdx >= s_animCount || !isfinite(blendSecs) || blendSecs <= 0.001f)
    {
        if (state)
        {
            state->prevAnimIndex = -1;
            state->prevFrame = 0;
            state->prevFrameTimer = 0.0f;
            state->prevSpeed = 1.0f;
            state->blendTimer = 0.0f;
            state->blendDuration = 0.0f;
        }
        return;
    }
    int maxFrame = s_animations[oldAnimIdx].keyframeCount - 1;
    if (oldFrame < 0) oldFrame = 0;
    if (oldFrame > maxFrame) oldFrame = maxFrame;
    state->prevAnimIndex = oldAnimIdx;
    state->prevFrame = oldFrame;
    state->prevFrameTimer = 0.0f;
    state->prevSpeed = (state->oneShotActive && isfinite(state->oneShotSpeed) && state->oneShotSpeed > 0.0f)
                           ? state->oneShotSpeed
                           : 1.0f;
    state->blendTimer = 0.0f;
    state->blendDuration = blendSecs;
}

float CharacterModel_GetOneShotProgress(const CharacterAnimState *state)
{
    if (!state || !s_loaded || !state->oneShotActive) return 1.0f;
    int idx = state->activeAnimIndex;
    if (idx < 0 || idx >= s_animCount) return 1.0f;
    int count = s_animations[idx].keyframeCount;
    if (count <= 1) return 1.0f;
    float p = ((float)state->frame + state->frameTimer) / (float)(count - 1);
    return Clamp(p, 0.0f, 1.0f);
}

static CharacterAnimSlot InferSlotForAnimIndex(int animIdx, CharacterAnimSlot fallback)
{
    static const CharacterAnimSlot kPriorityOrder[] = {
        CHAR_ANIM_SWORD_JUMP_SLASH, CHAR_ANIM_SWORD_SLASH, CHAR_ANIM_SWORD_THRUST,
        CHAR_ANIM_SWORD_PARRY, CHAR_ANIM_SWORD_BLOCK, CHAR_ANIM_SWORD_CAST,
        CHAR_ANIM_SWORD_DODGE, CHAR_ANIM_SWORD_HIT,
        CHAR_ANIM_PUNCH, CHAR_ANIM_KICK, CHAR_ANIM_PALM,
        CHAR_ANIM_PARRY, CHAR_ANIM_BLOCK, CHAR_ANIM_DODGE,
        CHAR_ANIM_HIT, CHAR_ANIM_KNOCKDOWN, CHAR_ANIM_DEATH,
        CHAR_ANIM_CAST, CHAR_ANIM_MEDITATE,
        CHAR_ANIM_JUMP, CHAR_ANIM_JUMP_DOWN, CHAR_ANIM_FALL,
        CHAR_ANIM_KC_TAKEOFF, CHAR_ANIM_KC_DOUBLE_JUMP, CHAR_ANIM_KC_AIR_DASH,
        CHAR_ANIM_KC_GLIDE, CHAR_ANIM_KC_ASCEND, CHAR_ANIM_KC_FALL, CHAR_ANIM_KC_LAND,
        CHAR_ANIM_KC_SPRINT, CHAR_ANIM_KC_WALL_RUN_L, CHAR_ANIM_KC_WALL_RUN_R, CHAR_ANIM_KC_STANCE,
        CHAR_ANIM_SWORD_RUN, CHAR_ANIM_SWORD_WALK, CHAR_ANIM_SWORD_IDLE, CHAR_ANIM_RUN, CHAR_ANIM_WALK, CHAR_ANIM_IDLE};
    for (int i = 0; i < (int)(sizeof(kPriorityOrder) / sizeof(kPriorityOrder[0])); i++)
    {
        CharacterAnimSlot s = kPriorityOrder[i];
        if (SlotContainsAnim(s, animIdx))
            return s;
    }
    return fallback;
}

static void AdvanceLoop(CharacterAnimState *state, int count, double advance)
{
    if (count <= 0) { state->frame = 0; state->frameTimer = 0.0f; return; }
    double phase = fmod(advance, (double)count);
    if (phase < 0.0) phase += (double)count;
    int frame = (int)phase;
    // Guard IEEE-754 edge case where tiny negative phase + count rounds to count.
    if (frame < 0 || frame >= count)
    {
        state->frame = 0;
        state->frameTimer = 0.0f;
        return;
    }
    state->frame = frame;
    state->frameTimer = (float)(phase - (double)frame);
    if (state->frameTimer < 0.0f) state->frameTimer = 0.0f;
    if (state->frameTimer >= 1.0f)
    {
        state->frame = (state->frame + 1) % count;
        state->frameTimer = 0.0f;
    }
}

void CharacterModel_UpdateLocomotion(CharacterAnimState *state, float dt, CharacterAnimSlot baseSlot)
{
    if (!state || !s_loaded || !isfinite(dt) || dt < 0.0f) return;
    if (baseSlot < 0 || baseSlot >= CHAR_ANIM_COUNT) baseSlot = CHAR_ANIM_IDLE;

    if (state->prevAnimIndex >= 0 && state->blendDuration > 0.0f)
    {
        state->blendTimer += dt;
        if (state->blendTimer >= state->blendDuration)
        {
            CharacterModel_BeginBlend(state, -1, 0, 0.0f);
        }
        else if (state->prevAnimIndex < s_animCount)
        {
            // Keep outgoing clip advancing during cross-fade to preserve body momentum
            int pCount = s_animations[state->prevAnimIndex].keyframeCount;
            if (pCount > 1)
            {
                float pSpeed = (isfinite(state->prevSpeed) && state->prevSpeed > 0.0f) ? state->prevSpeed : 1.0f;
                double pNext = (double)state->prevFrame + (double)state->prevFrameTimer + (double)dt * ANIM_FPS * (double)pSpeed;
                if (pNext >= (double)(pCount - 1))
                {
                    state->prevFrame = pCount - 1;
                    state->prevFrameTimer = 0.0f;
                }
                else
                {
                    state->prevFrame = (int)pNext;
                    state->prevFrameTimer = (float)(pNext - (double)state->prevFrame);
                }
            }
        }
    }

    int baseAnim = s_slots[baseSlot].count > 0 ? s_slots[baseSlot].indices[0] : -1;
    if (baseAnim < 0 && s_slots[CHAR_ANIM_IDLE].count > 0)
        baseAnim = s_slots[CHAR_ANIM_IDLE].indices[0];
    if (!state->oneShotActive && (baseSlot != state->currentSlot ||
        state->activeAnimIndex < 0 || state->activeAnimIndex >= s_animCount))
    {
        int old = state->activeAnimIndex;
        if (old != baseAnim)
        {
            CharacterModel_BeginBlend(state, old, state->frame, baseAnim >= 0 ? 0.16f : 0.0f);
            state->frame = 0;
            state->frameTimer = 0.0f;
        }
        state->currentSlot = baseSlot;
        state->activeVariant = 0;
        state->activeAnimIndex = baseAnim;
    }

    int idx = state->activeAnimIndex;
    if (idx < 0 || idx >= s_animCount) return;
    int count = s_animations[idx].keyframeCount;
    if (count <= 0) return;
    if (state->frame < 0 || state->frame >= count) state->frame = 0;
    if (!isfinite(state->frameTimer) || state->frameTimer < 0.0f || state->frameTimer >= 1.0f)
        state->frameTimer = 0.0f;
    double phase = (double)state->frame + state->frameTimer;
    if (!state->oneShotActive)
    {
        AdvanceLoop(state, count, phase + (double)dt * ANIM_FPS);
        return;
    }
    double speed = state->oneShotSpeed;
    if (!isfinite(speed) || speed <= 0.0) speed = 1.0;
    double rate = ANIM_FPS * speed;
    double remaining = ((double)count - phase) / rate;
    if ((double)dt < remaining)
    {
        double next = phase + (double)dt * rate;
        state->frame = next < (double)count ? (int)next : count - 1;
        state->frameTimer = (float)(next - (double)state->frame);
        if (state->frameTimer < 0.0f) state->frameTimer = 0.0f;
        if (state->frameTimer >= 1.0f) state->frameTimer = 0.99999994f;
        return;
    }

    double leftover = (double)dt - remaining;
    CharacterModel_BeginBlend(state, idx, count - 1, baseAnim >= 0 && baseAnim != idx ? 0.18f : 0.0f);
    if (state->prevAnimIndex >= 0)
    {
        if (leftover >= state->blendDuration) CharacterModel_BeginBlend(state, -1, 0, 0.0f);
        else state->blendTimer = (float)leftover;
    }
    state->oneShotActive = false;
    state->oneShotSpeed = 1.0f;
    state->currentSlot = baseSlot;
    state->activeVariant = 0;
    state->activeAnimIndex = baseAnim;
    state->frame = 0;
    state->frameTimer = 0.0f;
    if (baseAnim >= 0 && baseAnim < s_animCount)
        AdvanceLoop(state, s_animations[baseAnim].keyframeCount, leftover * ANIM_FPS);
}

void CharacterModel_Update(CharacterAnimState *state, float dt, bool isMoving)
{
    CharacterModel_UpdateLocomotion(state, dt, isMoving ? CHAR_ANIM_WALK : CHAR_ANIM_IDLE);
}

void CharacterModel_Trigger(CharacterAnimState *state, CharacterAnimSlot slot)
{
    CharacterModel_TriggerVariantTimed(state, slot, 0, 0.0f);
}

void CharacterModel_TriggerTimed(CharacterAnimState *state, CharacterAnimSlot slot, float seconds)
{
    CharacterModel_TriggerVariantTimed(state, slot, 0, seconds);
}

void CharacterModel_TriggerVariant(CharacterAnimState *state, CharacterAnimSlot slot, int variantIndex)
{
    CharacterModel_TriggerVariantTimed(state, slot, variantIndex, 0.0f);
}

void CharacterModel_TriggerVariantTimed(CharacterAnimState *state, CharacterAnimSlot slot, int variantIndex, float seconds)
{
    if (!state || !s_loaded)
        return;
    if (slot < 0 || slot >= CHAR_ANIM_COUNT)
        return;
    if (s_slots[slot].count <= 0)
        return;

    int vIdx = variantIndex;
    if (vIdx < 0)
        vIdx = 0;
    if (vIdx >= s_slots[slot].count)
        vIdx = s_slots[slot].count - 1;

    int animIdx = s_slots[slot].indices[vIdx];
    if (animIdx < 0 || animIdx >= s_animCount)
        return;

    float speed = 1.0f;
    if (isfinite(seconds) && seconds > 0.0f)
    {
        float naturalSeconds = (float)s_animations[animIdx].keyframeCount / ANIM_FPS;
        speed = naturalSeconds / seconds;
        if (speed < 0.50f)
            speed = 0.50f;
        if (speed > 2.25f)
            speed = 2.25f;
    }

    int oldAnim = state->activeAnimIndex;
    int oldFrame = state->frame;
    CharacterModel_BeginBlend(state, oldAnim, oldFrame, (animIdx != oldAnim) ? 0.16f : 0.12f);

    state->currentSlot = slot;
    state->activeVariant = vIdx;
    state->activeAnimIndex = animIdx;
    state->frame = 0;
    state->frameTimer = 0.0f;
    state->oneShotActive = true;
    state->oneShotSpeed = speed;
}

void CharacterModel_TriggerAttack(CharacterAnimState *state, CharacterAnimSlot slot)
{
    CharacterModel_TriggerTimed(state, slot, 0.0f);
}

void CharacterModel_TriggerAttackTimed(CharacterAnimState *state, CharacterAnimSlot slot, float seconds)
{
    CharacterModel_TriggerTimed(state, slot, seconds);
}

bool CharacterModel_TriggerByIndex(CharacterAnimState *state, int animIdx, float seconds)
{
    if (!state || !s_loaded || animIdx < 0 || animIdx >= s_animCount)
        return false;

    float speed = 1.0f;
    if (isfinite(seconds) && seconds > 0.0f)
    {
        float naturalSeconds = (float)s_animations[animIdx].keyframeCount / ANIM_FPS;
        speed = naturalSeconds / seconds;
        if (speed < 0.50f)
            speed = 0.50f;
        if (speed > 2.25f)
            speed = 2.25f;
    }

    int oldAnim = state->activeAnimIndex;
    int oldFrame = state->frame;
    CharacterModel_BeginBlend(state, oldAnim, oldFrame, (animIdx != oldAnim) ? 0.16f : 0.12f);

    state->currentSlot = InferSlotForAnimIndex(animIdx, CHAR_ANIM_CAST);
    state->activeVariant = 0;
    state->activeAnimIndex = animIdx;
    state->frame = 0;
    state->frameTimer = 0.0f;
    state->oneShotActive = true;
    state->oneShotSpeed = speed;
    return true;
}

bool CharacterModel_TriggerByName(CharacterAnimState *state, const char *clipName, float seconds)
{
    if (!state || !s_loaded || !clipName)
        return false;
    int animIdx = CharacterModel_FindAnimIndex(clipName);
    if (animIdx < 0)
        return false;
    TraceLog(LOG_INFO, "CHARACTER_MODEL: TriggerByName \"%s\" -> idx=%d (%.2fs)", clipName, animIdx, seconds);
    return CharacterModel_TriggerByIndex(state, animIdx, seconds);
}

bool CharacterModel_TriggerByNameExact(CharacterAnimState *state, const char *clipName, float seconds)
{
    if (!isfinite(seconds) || seconds < 1.0f / ANIM_FPS ||
        !CharacterModel_TriggerByName(state, clipName, seconds))
        return false;
    // A timed release is measured along this clip, even when its natural
    // duration is several times the length of the attack.
    state->oneShotSpeed = CharacterModel_GetAnimDuration(state->activeAnimIndex) / seconds;
    state->blendDuration = fminf(state->blendDuration, 0.2f * seconds);
    return true;
}

int CharacterModel_GetVariantCount(CharacterAnimSlot slot)
{
    if (slot < 0 || slot >= CHAR_ANIM_COUNT)
        return 0;
    return s_slots[slot].count;
}

int CharacterModel_GetSlotAnimIndex(CharacterAnimSlot slot, int variantIndex)
{
    if (slot < 0 || slot >= CHAR_ANIM_COUNT)
        return -1;
    if (variantIndex < 0 || variantIndex >= s_slots[slot].count)
        return -1;
    return s_slots[slot].indices[variantIndex];
}

bool CharacterModel_SetSlotVariant(CharacterAnimSlot slot, int variantIndex, int animIndex)
{
    if (slot < 0 || slot >= CHAR_ANIM_COUNT)
        return false;
    if (animIndex < 0 || animIndex >= s_animCount)
        return false;
    if (variantIndex < 0 || variantIndex >= CHAR_ANIM_MAX_VARIANTS || variantIndex > s_slots[slot].count)
        return false;

    s_slots[slot].indices[variantIndex] = animIndex;
    if (variantIndex >= s_slots[slot].count)
    {
        s_slots[slot].count = variantIndex + 1;
    }
    return true;
}

bool CharacterModel_AddSlotVariant(CharacterAnimSlot slot, int animIndex)
{
    return AddSlotIndex(slot, animIndex);
}

void CharacterModel_ClearSlotVariants(CharacterAnimSlot slot)
{
    if (slot < 0 || slot >= CHAR_ANIM_COUNT)
        return;
    s_slots[slot].count = 0;
    for (int i = 0; i < CHAR_ANIM_MAX_VARIANTS; i++)
    {
        s_slots[slot].indices[i] = -1;
    }
}

int CharacterModel_GetTotalAnimCount(void)
{
    return s_animCount;
}

int CharacterModel_FindAnimIndex(const char *name)
{
    if (!name || !*name || strlen(name) >= sizeof(s_animLowerNames[0]) || s_animCount == 0)
        return -1;

    static const struct
    {
        const char *alias;
        const char *target;
    } kAliases[] = {
        {"sword_horizontal_cleave", "stable_sword_outward_slash"},
        {"sword_diagonal_backhand", "sword_and_shield_slash_2"},
        {"sword_lunge_thrust", "thrust_slash"},
        {"sword_heavy_cleave", "great_sword_impact"},
        {"sword_parry_guard", "sword_and_shield_casting"},
        {"sword_sheath", "sheath_sword_1"},
        {"palm_twin_thrust", "two_hand_spell_casting"},
        {"dodge_evade_step", "dodging"},
        {"dodge_roll", "au_to_role"},
        {"loco_idle_sword", "withdrawing_sword"},
    };

    char lowerTarget[64];
    ToLowerCopy(lowerTarget, name, sizeof(lowerTarget));

    // 1. Direct exact match
    for (int i = 0; i < s_animCount; ++i)
    {
        if (strcmp(s_animLowerNames[i], lowerTarget) == 0)
            return i;
    }

    // 2. Alias expansion (only re-run exact match if an alias matched)
    bool aliased = false;
    for (int a = 0; a < (int)(sizeof(kAliases) / sizeof(kAliases[0])); a++)
    {
        if (strcmp(lowerTarget, kAliases[a].alias) == 0)
        {
            ToLowerCopy(lowerTarget, kAliases[a].target, sizeof(lowerTarget));
            aliased = true;
            break;
        }
    }
    if (aliased)
    {
        for (int i = 0; i < s_animCount; i++)
        {
            if (strcmp(s_animLowerNames[i], lowerTarget) == 0)
                return i;
        }
    }

    // 3. Substring match
    for (int i = 0; i < s_animCount; i++)
    {
        if (strstr(s_animLowerNames[i], lowerTarget) != NULL)
            return i;
    }
    return -1;
}

const char *CharacterModel_GetAnimName(int animIndex)
{
    if (animIndex < 0 || animIndex >= s_animCount)
        return NULL;
    return s_animations[animIndex].name;
}

float CharacterModel_GetAnimDuration(int animIndex)
{
    if (animIndex < 0 || animIndex >= s_animCount)
        return 0.0f;
    return (float)s_animations[animIndex].keyframeCount / ANIM_FPS;
}

void CharacterModel_PrintInfo(void)
{
    TraceLog(LOG_INFO, "==================== CHARACTER ANIMATION MATRIX ====================");
    for (int slot = 0; slot < CHAR_ANIM_COUNT; slot++)
    {
        int count = s_slots[slot].count;
        if (count == 0)
        {
            TraceLog(LOG_WARNING, "  [%-18s] (0 variants) <UNASSIGNED>", s_slotNames[slot]);
        }
        else
        {
            for (int v = 0; v < count; v++)
            {
                int a = s_slots[slot].indices[v];
                TraceLog(LOG_INFO, "  [%-18s] v%d -> clip #%2d \"%s\" (%.2fs)",
                         s_slotNames[slot], v, a,
                         (a >= 0 && a < s_animCount) ? s_animations[a].name : "invalid",
                         (a >= 0 && a < s_animCount) ? (float)s_animations[a].keyframeCount / ANIM_FPS : 0.0f);
            }
        }
    }
    TraceLog(LOG_INFO, "====================================================================");
}

// -----------------------------------------------------------------------------
// Bone name lookup & Skeleton metadata cache
// -----------------------------------------------------------------------------

static inline bool AnimIsFromBank(const ModelAnimation *anim)
{
    if (!anim) return false;
    if (anim >= s_animPool && anim < s_animPool + s_animCount)
        return s_animFromBank[anim - s_animPool];
    return false;
}

static int FindAnimBoneIndexByNameEx(bool fromBank, int animBoneCount, const char *boneName, int hintIdx)
{
    if (!boneName || !*boneName || animBoneCount <= 0)
        return -1;

    if (fromBank && s_bankBoneCount > 0 && animBoneCount == s_bankBoneCount)
    {
        if (hintIdx >= 0 && hintIdx < s_bankBoneCount &&
            strcmp(boneName, s_bankBoneNames[hintIdx]) == 0)
        {
            return hintIdx;
        }
        return BoneHash_LookupBank(boneName);
    }

    if (s_model.skeleton.bones != NULL)
    {
        if (hintIdx >= 0 && hintIdx < s_model.skeleton.boneCount && hintIdx < animBoneCount &&
            strcmp(boneName, s_model.skeleton.bones[hintIdx].name) == 0)
        {
            return hintIdx;
        }
        if (s_modelBoneHashValid)
        {
            int found = BoneHash_LookupModel(boneName);
            return (found >= 0 && found < animBoneCount) ? found : -1;
        }
        for (int a = 0; a < s_model.skeleton.boneCount && a < animBoneCount; a++)
        {
            if (strcmp(boneName, s_model.skeleton.bones[a].name) == 0)
                return a;
        }
        return -1;
    }

    return (hintIdx >= 0 && hintIdx < animBoneCount) ? hintIdx : -1;
}

static inline int FindAnimBoneIndexByName(const ModelAnimation *anim, const char *boneName, int hintIdx)
{
    if (!anim) return -1;
    return FindAnimBoneIndexByNameEx(AnimIsFromBank(anim), anim->boneCount, boneName, hintIdx);
}

static uint8_t ClassifyDeflateFlags(const char *name)
{
    if (!name) return 0;
    if (strstr(name, "Spine")) return DEFLATE_FLAG_TORSO;
    if (strstr(name, "Shoulder")) return DEFLATE_FLAG_TORSO | DEFLATE_FLAG_ARM;
    if (strstr(name, "UpLeg") || strstr(name, "Leg")) return DEFLATE_FLAG_LEG;
    if (strstr(name, "Hips")) return DEFLATE_FLAG_HIPS;
    if (strstr(name, "Arm")) return DEFLATE_FLAG_ARM;
    return 0;
}

static void TopoVisitBone(const BoneInfo *bones, int boneCount, int b,
                          uint8_t *state, int16_t *safeParent, uint8_t *topoOrder, int *outCount)
{
    if (state[b] != 0) return;
    state[b] = 1; // visiting

    int p = bones[b].parent;
    if (p >= 0 && p < boneCount && p != b)
    {
        if (state[p] == 0)
            TopoVisitBone(bones, boneCount, p, state, safeParent, topoOrder, outCount);
        safeParent[b] = (state[p] == 2) ? (int16_t)p : (int16_t)-1;
    }
    else
    {
        safeParent[b] = -1;
    }

    state[b] = 2; // visited
    topoOrder[(*outCount)++] = (uint8_t)b;
}

static const SkeletonCacheEntry *SkeletonCache_Get(const Model *model, bool fromBank, int animBoneCount)
{
    const int boneCount = model->skeleton.boneCount;
    const BoneInfo *bones = model->skeleton.bones;
    const Transform *bindPose = model->skeleton.bindPose;
    if (boneCount <= 0 || boneCount > CHAR_MAX_SKIN_BONES || !bones || !bindPose)
        return NULL;

    int lruIdx = 0;
    int emptyIdx = -1;
    for (int i = 0; i < CHAR_SKEL_CACHE_SLOTS; ++i)
    {
        SkeletonCacheEntry *e = &s_skelCache[i];
        if (e->bonesPtr == bones && e->bindPosePtr == bindPose &&
            e->boneCount == boneCount && e->animBoneCount == animBoneCount &&
            e->fromBank == fromBank && e->firstParent == bones[0].parent &&
            strncmp(e->firstBoneName, bones[0].name, sizeof(e->firstBoneName)) == 0)
        {
            e->lastUseSeq = ++s_skelCacheSeq;
            return e;
        }
        if (!e->bonesPtr && emptyIdx < 0) emptyIdx = i;
        if (e->lastUseSeq < s_skelCache[lruIdx].lastUseSeq) lruIdx = i;
    }

    int slot = (emptyIdx >= 0) ? emptyIdx : lruIdx;
    SkeletonCacheEntry *e = &s_skelCache[slot];
    e->bonesPtr = bones;
    e->bindPosePtr = bindPose;
    e->boneCount = boneCount;
    e->animBoneCount = animBoneCount;
    e->fromBank = fromBank;
    e->firstParent = bones[0].parent;
    memcpy(e->firstBoneName, bones[0].name, sizeof(e->firstBoneName) - 1);
    e->firstBoneName[sizeof(e->firstBoneName) - 1] = '\0';
    e->lastUseSeq = ++s_skelCacheSeq;

    // Build parent-before-child topological evaluation order once.
    uint8_t visitState[CHAR_MAX_SKIN_BONES] = {0};
    int topoCount = 0;
    for (int b = 0; b < boneCount; ++b)
    {
        if (visitState[b] == 0)
            TopoVisitBone(bones, boneCount, b, visitState, e->safeParent, e->topoOrder, &topoCount);
    }

    // Precompute bind matrices, inverse bind matrices, anim mappings, and deflate flags once.
    for (int b = 0; b < boneCount; ++b)
    {
        const Transform bp = bindPose[b];
        e->animBoneIdx[b] = (int16_t)FindAnimBoneIndexByNameEx(fromBank, animBoneCount, bones[b].name, b);
        e->deflateFlags[b] = ClassifyDeflateFlags(bones[b].name);
        e->armY[b] = bp.translation.y;
        e->armZ[b] = bp.translation.z;

        Quaternion qBind = QuaternionNormalizeSafe(bp.rotation);
        e->bindRotNorm[b] = qBind;
        e->invBindRotNorm[b] = QuaternionInvert(qBind);

        if (IsValidScale(bp.scale) &&
            isfinite(bp.translation.x) && isfinite(bp.translation.y) && isfinite(bp.translation.z))
        {
            e->bindValid[b] = 1;
            e->bindUnitScale[b] = IsUnitScale(bp.scale) ? 1 : 0;
            e->bindPoseMat[b] = TrsToMatrix(bp.translation, qBind, bp.scale);
            e->invBindPoseMat[b] = TrsToInverseMatrix(bp.translation, qBind, bp.scale);
        }
        else
        {
            e->bindValid[b] = 0;
            e->bindUnitScale[b] = 0;
            e->bindPoseMat[b] = MatrixIdentity();
            e->invBindPoseMat[b] = MatrixIdentity();
        }
    }

    return e;
}

static Matrix BindPoseMatrixOf(const Model *model, int boneIndex)
{
    const Transform *bp = &model->skeleton.bindPose[boneIndex];
    return TrsToMatrix(bp->translation, QuaternionNormalizeSafe(bp->rotation), bp->scale);
}

// Extracts pure rotation quaternion from a 4x4 affine matrix (removes scale, shear, and reflection).
static Quaternion MatrixToRotationQuatClean(Matrix m)
{
    float sx = sqrtf(m.m0 * m.m0 + m.m1 * m.m1 + m.m2 * m.m2);
    float sy = sqrtf(m.m4 * m.m4 + m.m5 * m.m5 + m.m6 * m.m6);
    float sz = sqrtf(m.m8 * m.m8 + m.m9 * m.m9 + m.m10 * m.m10);
    if (!isfinite(sx) || !isfinite(sy) || !isfinite(sz) ||
        sx <= 1e-6f || sy <= 1e-6f || sz <= 1e-6f)
    {
        return QuaternionIdentity();
    }
    float invSx = 1.0f / sx;
    float invSy = 1.0f / sy;
    float invSz = 1.0f / sz;
    m.m0 *= invSx; m.m1 *= invSx; m.m2 *= invSx;
    m.m4 *= invSy; m.m5 *= invSy; m.m6 *= invSy;
    m.m8 *= invSz; m.m9 *= invSz; m.m10 *= invSz;

    float det = m.m0 * (m.m5 * m.m10 - m.m9 * m.m6)
              - m.m4 * (m.m1 * m.m10 - m.m9 * m.m2)
              + m.m8 * (m.m1 * m.m6  - m.m5 * m.m2);
    if (det < 0.0f)
    {
        m.m0 = -m.m0; m.m1 = -m.m1; m.m2 = -m.m2;
    }
    m.m12 = m.m13 = m.m14 = 0.0f;
    m.m3 = m.m7 = m.m11 = 0.0f;
    m.m15 = 1.0f;
    return QuaternionNormalizeSafe(QuaternionFromMatrix(m));
}

static bool ApplyClothBonePoseCached(Model *model, int boneIndex, int parentIdx, const char *boneName,
                                     Matrix invBindPoseMat, Quaternion qBind,
                                     Matrix parentBindPoseMat, Quaternion invParentBindRot,
                                     const SpringBoneSystem *spring)
{
    if (!spring)
        return false;

    Vector3 headModel, dirModel, bindHead, bindDir;
    if (!SpringBone_GetBoneModelPose(spring, boneName, &headModel, &dirModel))
        return false;
    if (!SpringBone_GetBindPose(spring, boneName, &bindHead, &bindDir))
        return false;
    float dirLenSq = Vector3LengthSqr(dirModel);
    float bindDirLenSq = Vector3LengthSqr(bindDir);
    if (!isfinite(dirLenSq) || !isfinite(bindDirLenSq) || dirLenSq < 1.0e-6f || bindDirLenSq < 1.0e-6f)
        return false;
    (void)bindHead;

    // 1. Parent rotation delta in model space: qDelta = qPoseParent * inv(qBindParent)
    Quaternion qParentDelta = QuaternionIdentity();
    if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount)
    {
        Matrix poseParentMat = AffineMultiply(parentBindPoseMat, model->boneMatrices[parentIdx]);
        Quaternion qPoseParent = MatrixToRotationQuatClean(poseParentMat);
        qParentDelta = QuaternionMultiply(qPoseParent, invParentBindRot);
    }

    // 2. Rotate bindDir by parent delta -> refDir
    Vector3 bindDirNorm = Vector3Scale(bindDir, 1.0f / sqrtf(bindDirLenSq));
    Vector3 dirModelNorm = Vector3Scale(dirModel, 1.0f / sqrtf(dirLenSq));
    Vector3 refDir = Vector3Normalize(Vector3RotateByQuaternion(bindDirNorm, qParentDelta));

    // 3. Safe swing quaternion from refDir to dirModelNorm (handles 180-degree flips cleanly)
    Quaternion qSwing = SafeQuatFromTo(refDir, dirModelNorm);

    // 4. Combine rotation: qBind -> qParentDelta -> qSwing
    Quaternion qFinal = QuaternionMultiply(qParentDelta, qBind);
    qFinal = QuaternionNormalizeSafe(QuaternionMultiply(qSwing, qFinal));

    // 5. Build Global Pose at headModel and compute skinning matrix
    const Transform bp = model->skeleton.bindPose[boneIndex];
    Matrix pose = TrsToMatrix(headModel, qFinal, bp.scale);
    model->boneMatrices[boneIndex] = AffineMultiply(invBindPoseMat, pose);
    return true;
}

// Fallback recursive evaluator for rare models with > CHAR_MAX_SKIN_BONES bones.
static void EvaluateBoneHierarchyFallback(Model *model, int b, const ModelAnimation *anim,
                                          int currentFrame, int nextFrame, float blend,
                                          const ModelAnimation *prevAnim, int prevFrame, float crossAlpha,
                                          const SpringBoneSystem *spring, unsigned char *evaluated)
{
    if (b < 0 || b >= model->skeleton.boneCount || evaluated[b])
        return;

    evaluated[b] = 1;
    int parentIdx = model->skeleton.bones[b].parent;
    if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount && !evaluated[parentIdx])
    {
        EvaluateBoneHierarchyFallback(model, parentIdx, anim, currentFrame, nextFrame, blend,
                                      prevAnim, prevFrame, crossAlpha, spring, evaluated);
    }
    if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount && evaluated[parentIdx] != 2)
        parentIdx = -1;

    const char *boneName = model->skeleton.bones[b].name;
    const Transform bp = model->skeleton.bindPose[b];
    if (!IsValidScale(bp.scale))
    {
        if (model->currentPose) model->currentPose[b] = bp;
        evaluated[b] = 2;
        return;
    }

    Quaternion qBind = QuaternionNormalizeSafe(bp.rotation);
    Matrix bindPoseMat = TrsToMatrix(bp.translation, qBind, bp.scale);
    Matrix invBindPoseMat = TrsToInverseMatrix(bp.translation, qBind, bp.scale);
    int animBoneIdx = FindAnimBoneIndexByName(anim, boneName, b);

    if (animBoneIdx >= 0 && anim->keyframeCount > 0)
    {
        Transform t = anim->keyframePoses[currentFrame][animBoneIdx];
        if (blend > 0.0f && nextFrame != currentFrame)
        {
            const Transform next = anim->keyframePoses[nextFrame][animBoneIdx];
            t.translation = Vector3Lerp(t.translation, next.translation, blend);
            t.rotation = QuaternionSlerp(t.rotation, next.rotation, blend);
            t.scale = Vector3Lerp(t.scale, next.scale, blend);
        }
        if (prevAnim != NULL && prevAnim->keyframeCount > 0 && crossAlpha < 1.0f)
        {
            int prevBoneIdx = FindAnimBoneIndexByName(prevAnim, boneName, b);
            int pf = (prevFrame >= 0 && prevFrame < prevAnim->keyframeCount) ? prevFrame : 0;
            if (prevBoneIdx >= 0 && prevAnim->keyframePoses && prevAnim->keyframePoses[pf])
            {
                const Transform pt = prevAnim->keyframePoses[pf][prevBoneIdx];
                t.translation = Vector3Lerp(pt.translation, t.translation, crossAlpha);
                t.rotation = QuaternionSlerp(pt.rotation, t.rotation, crossAlpha);
                t.scale = Vector3Lerp(pt.scale, t.scale, crossAlpha);
            }
        }
        t.rotation = QuaternionNormalizeSafe(t.rotation);
        if (model->currentPose) model->currentPose[b] = t;
        Matrix poseMat = TrsToMatrix(t.translation, t.rotation, t.scale);
        model->boneMatrices[b] = AffineMultiply(invBindPoseMat, poseMat);
    }
    else
    {
        Matrix parentBind = (parentIdx >= 0) ? BindPoseMatrixOf(model, parentIdx) : MatrixIdentity();
        Quaternion invParentRot = (parentIdx >= 0)
            ? QuaternionInvert(QuaternionNormalizeSafe(model->skeleton.bindPose[parentIdx].rotation))
            : QuaternionIdentity();
        if (!ApplyClothBonePoseCached(model, b, parentIdx, boneName, invBindPoseMat, qBind,
                                      parentBind, invParentRot, spring))
        {
            model->boneMatrices[b] = (parentIdx >= 0) ? model->boneMatrices[parentIdx] : MatrixIdentity();
        }
        if (model->currentPose)
        {
            Matrix pose = AffineMultiply(bindPoseMat, model->boneMatrices[b]);
            Transform *cp = &model->currentPose[b];
            cp->translation = (Vector3){pose.m12, pose.m13, pose.m14};
            cp->scale = (Vector3){
                Vector3Length((Vector3){pose.m0, pose.m1, pose.m2}),
                Vector3Length((Vector3){pose.m4, pose.m5, pose.m6}),
                Vector3Length((Vector3){pose.m8, pose.m9, pose.m10})
            };
            cp->rotation = MatrixToRotationQuatClean(pose);
        }
    }
    evaluated[b] = 2;
}

// -----------------------------------------------------------------------------
// Specialized CPU vertex skinning inner loops
// -----------------------------------------------------------------------------

static void SkinMeshNoDeflateWithNormals(const Mesh *mesh, int boneCount,
                                         const Mat3x4 * restrict skinMats,
                                         const Mat3x3 * restrict normMats)
{
    const float * restrict srcV = mesh->vertices;
    const float * restrict srcN = mesh->normals;
    float * restrict dstV = mesh->animVertices;
    float * restrict dstN = mesh->animNormals;
    const float * restrict weights = mesh->boneWeights;
    const int vertCount = mesh->vertexCount;

    for (int v = 0; v < vertCount; ++v)
    {
        const int v3 = v * 3;
        const int bc = v * 4;
        const float vx = srcV[v3];
        const float vy = srcV[v3 + 1];
        const float vz = srcV[v3 + 2];
        const float nx = srcN[v3];
        const float ny = srcN[v3 + 1];
        const float nz = srcN[v3 + 2];

        const float w0 = weights[bc];
        const float w1 = weights[bc + 1];
        const float w2 = weights[bc + 2];
        const float w3 = weights[bc + 3];

        // Fast path 1: single-bone rigid vertex (most common on limbs, torso, head, gear)
        if (w1 == 0.0f && w2 == 0.0f && w3 == 0.0f)
        {
            int b0 = mesh->boneIndices[bc];
            if (w0 > 0.0001f && w0 < 1e6f && (unsigned int)b0 < (unsigned int)boneCount)
            {
                const Mat3x4 *bm = &skinMats[b0];
                const Mat3x3 *nm = &normMats[b0];
                dstV[v3]     = bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12;
                dstV[v3 + 1] = bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13;
                dstV[v3 + 2] = bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14;

                float outNx = nm->m0 * nx + nm->m4 * ny + nm->m8  * nz;
                float outNy = nm->m1 * nx + nm->m5 * ny + nm->m9  * nz;
                float outNz = nm->m2 * nx + nm->m6 * ny + nm->m10 * nz;
                float lenSq = outNx * outNx + outNy * outNy + outNz * outNz;
                if (lenSq > 1e-12f && lenSq < 1e12f)
                {
                    if (fabsf(lenSq - 1.0f) > 1e-4f)
                    {
                        float inv = 1.0f / sqrtf(lenSq);
                        outNx *= inv; outNy *= inv; outNz *= inv;
                    }
                    dstN[v3] = outNx; dstN[v3 + 1] = outNy; dstN[v3 + 2] = outNz;
                }
                else
                {
                    dstN[v3] = nx; dstN[v3 + 1] = ny; dstN[v3 + 2] = nz;
                }
            }
            else
            {
                dstV[v3] = vx; dstV[v3 + 1] = vy; dstV[v3 + 2] = vz;
                dstN[v3] = nx; dstN[v3 + 1] = ny; dstN[v3 + 2] = nz;
            }
            continue;
        }

        // Fast path 2: two-bone joint vertex (knees, elbows, shoulders, waist)
        float outVx = 0.0f, outVy = 0.0f, outVz = 0.0f;
        float outNx = 0.0f, outNy = 0.0f, outNz = 0.0f;
        float weightSum = 0.0f;

        if (w2 == 0.0f && w3 == 0.0f)
        {
            int b0 = mesh->boneIndices[bc];
            int b1 = mesh->boneIndices[bc + 1];
            if (w0 > 0.0001f && w0 < 1e6f && (unsigned int)b0 < (unsigned int)boneCount)
            {
                const Mat3x4 *bm = &skinMats[b0];
                const Mat3x3 *nm = &normMats[b0];
                outVx += (bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12) * w0;
                outVy += (bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13) * w0;
                outVz += (bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14) * w0;
                outNx += (nm->m0 * nx + nm->m4 * ny + nm->m8  * nz) * w0;
                outNy += (nm->m1 * nx + nm->m5 * ny + nm->m9  * nz) * w0;
                outNz += (nm->m2 * nx + nm->m6 * ny + nm->m10 * nz) * w0;
                weightSum += w0;
            }
            if (w1 > 0.0001f && w1 < 1e6f && (unsigned int)b1 < (unsigned int)boneCount)
            {
                const Mat3x4 *bm = &skinMats[b1];
                const Mat3x3 *nm = &normMats[b1];
                outVx += (bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12) * w1;
                outVy += (bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13) * w1;
                outVz += (bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14) * w1;
                outNx += (nm->m0 * nx + nm->m4 * ny + nm->m8  * nz) * w1;
                outNy += (nm->m1 * nx + nm->m5 * ny + nm->m9  * nz) * w1;
                outNz += (nm->m2 * nx + nm->m6 * ny + nm->m10 * nz) * w1;
                weightSum += w1;
            }
        }
        else
        {
            const float ws[4] = {w0, w1, w2, w3};
            for (int j = 0; j < 4; ++j)
            {
                float bw = ws[j];
                int bi = mesh->boneIndices[bc + j];
                if (bw > 0.0001f && bw < 1e6f && (unsigned int)bi < (unsigned int)boneCount)
                {
                    const Mat3x4 *bm = &skinMats[bi];
                    const Mat3x3 *nm = &normMats[bi];
                    outVx += (bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12) * bw;
                    outVy += (bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13) * bw;
                    outVz += (bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14) * bw;
                    outNx += (nm->m0 * nx + nm->m4 * ny + nm->m8  * nz) * bw;
                    outNy += (nm->m1 * nx + nm->m5 * ny + nm->m9  * nz) * bw;
                    outNz += (nm->m2 * nx + nm->m6 * ny + nm->m10 * nz) * bw;
                    weightSum += bw;
                }
            }
        }

        if (weightSum > 0.0f && isfinite(weightSum))
        {
            if (fabsf(weightSum - 1.0f) > 1e-6f)
            {
                float inv = 1.0f / weightSum;
                outVx *= inv; outVy *= inv; outVz *= inv;
            }
            dstV[v3] = outVx; dstV[v3 + 1] = outVy; dstV[v3 + 2] = outVz;

            float lenSq = outNx * outNx + outNy * outNy + outNz * outNz;
            if (lenSq > 1e-12f && lenSq < 1e12f)
            {
                if (fabsf(lenSq - 1.0f) > 1e-4f)
                {
                    float inv = 1.0f / sqrtf(lenSq);
                    outNx *= inv; outNy *= inv; outNz *= inv;
                }
                dstN[v3] = outNx; dstN[v3 + 1] = outNy; dstN[v3 + 2] = outNz;
            }
            else
            {
                dstN[v3] = nx; dstN[v3 + 1] = ny; dstN[v3 + 2] = nz;
            }
        }
        else
        {
            dstV[v3] = vx; dstV[v3 + 1] = vy; dstV[v3 + 2] = vz;
            dstN[v3] = nx; dstN[v3 + 1] = ny; dstN[v3 + 2] = nz;
        }
    }
}

static void SkinMeshNoDeflatePosOnly(const Mesh *mesh, int boneCount,
                                     const Mat3x4 * restrict skinMats)
{
    const float * restrict srcV = mesh->vertices;
    float * restrict dstV = mesh->animVertices;
    const float * restrict weights = mesh->boneWeights;
    const int vertCount = mesh->vertexCount;

    for (int v = 0; v < vertCount; ++v)
    {
        const int v3 = v * 3;
        const int bc = v * 4;
        const float vx = srcV[v3];
        const float vy = srcV[v3 + 1];
        const float vz = srcV[v3 + 2];

        const float w0 = weights[bc];
        const float w1 = weights[bc + 1];
        const float w2 = weights[bc + 2];
        const float w3 = weights[bc + 3];

        if (w1 == 0.0f && w2 == 0.0f && w3 == 0.0f)
        {
            int b0 = mesh->boneIndices[bc];
            if (w0 > 0.0001f && w0 < 1e6f && (unsigned int)b0 < (unsigned int)boneCount)
            {
                const Mat3x4 *bm = &skinMats[b0];
                dstV[v3]     = bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12;
                dstV[v3 + 1] = bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13;
                dstV[v3 + 2] = bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14;
            }
            else
            {
                dstV[v3] = vx; dstV[v3 + 1] = vy; dstV[v3 + 2] = vz;
            }
            continue;
        }

        float outVx = 0.0f, outVy = 0.0f, outVz = 0.0f;
        float weightSum = 0.0f;
        const float ws[4] = {w0, w1, w2, w3};
        for (int j = 0; j < 4; ++j)
        {
            float bw = ws[j];
            int bi = mesh->boneIndices[bc + j];
            if (bw > 0.0001f && bw < 1e6f && (unsigned int)bi < (unsigned int)boneCount)
            {
                const Mat3x4 *bm = &skinMats[bi];
                outVx += (bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12) * bw;
                outVy += (bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13) * bw;
                outVz += (bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14) * bw;
                weightSum += bw;
            }
        }

        if (weightSum > 0.0f && isfinite(weightSum))
        {
            if (fabsf(weightSum - 1.0f) > 1e-6f)
            {
                float inv = 1.0f / weightSum;
                outVx *= inv; outVy *= inv; outVz *= inv;
            }
            dstV[v3] = outVx; dstV[v3 + 1] = outVy; dstV[v3 + 2] = outVz;
        }
        else
        {
            dstV[v3] = vx; dstV[v3 + 1] = vy; dstV[v3 + 2] = vz;
        }
    }
}

static Vector3 DeflateBindPosition(Vector3 source, const float *weights,
                                   const unsigned char *indices, int boneCount,
                                   const uint8_t *flagsByBone, const float *armY, const float *armZ,
                                   unsigned int mask)
{
    float vx = source.x, vy = source.y, vz = source.z;
    const bool deflateTorso = (mask & 1u) != 0;
    const bool deflateLegs = (mask & 2u) != 0;
    float torsoWeight = 0.0f;
    float legWeight = 0.0f;
    float armWeight = 0.0f;
    float armCenterYAcc = 0.0f;
    float armCenterZAcc = 0.0f;

    for (int j = 0; j < 4; ++j)
    {
        float bw = weights[j];
        int bi = indices[j];
        if (bw > 0.001f && bw < 1e6f && (unsigned int)bi < (unsigned int)boneCount)
        {
            uint8_t flags = flagsByBone[bi];
            if (flags & DEFLATE_FLAG_TORSO)
                torsoWeight += bw;
            if (flags & DEFLATE_FLAG_ARM)
            {
                armWeight += bw;
                armCenterYAcc += armY[bi] * bw;
                armCenterZAcc += armZ[bi] * bw;
            }
            if ((flags & DEFLATE_FLAG_LEG) || ((flags & DEFLATE_FLAG_HIPS) && vy <= 1.05f))
                legWeight += bw;
        }
    }

    if (deflateTorso && torsoWeight > 0.12f)
    {
        float shrink = 1.0f - (0.16f * torsoWeight);
        if (shrink < 0.82f) shrink = 0.82f;
        vx *= shrink;
        vz *= shrink;
    }
    if (deflateTorso && armWeight > 0.12f)
    {
        // Arms extend along +/-X in T-pose; retract Y/Z radially toward the arm bone axis.
        float shrink = 1.0f - (0.28f * armWeight);
        if (shrink < 0.68f) shrink = 0.68f;
        float invArmW = 1.0f / armWeight;
        float armCY = armCenterYAcc * invArmW;
        float armCZ = armCenterZAcc * invArmW;
        vy = armCY + (vy - armCY) * shrink;
        vz = armCZ + (vz - armCZ) * shrink;
    }
    if (deflateLegs && legWeight > 0.12f)
    {
        float shrink = 1.0f - (0.22f * legWeight);
        if (shrink < 0.75f) shrink = 0.75f;
        float legCenterX = (vx > 0.0f) ? 0.10f : -0.10f;
        if (fabsf(vx) < 0.035f) legCenterX = 0.0f;
        vx = legCenterX + (vx - legCenterX) * shrink;
        vz *= shrink;
    }
    return (Vector3){vx, vy, vz};
}

#define CHAR_DEFLATED_MESH_CACHE_SLOTS 32
#define CHAR_DEFLATED_MESH_MAX_VERTICES 131072
#define CHAR_GPU_SKIN_MAX_BONES 64
#define CHAR_GPU_SKIN_MESH_CACHE_SLOTS 256

typedef struct {
    const Mesh *owner;
    const Mesh *mesh;
    unsigned int vaoId;
    unsigned int boneIdVbo;
    unsigned int boneWtVbo;
} GpuSkinMeshEntry;

static GpuSkinMeshEntry s_gpuSkinMeshCache[CHAR_GPU_SKIN_MESH_CACHE_SLOTS];
static int s_gpuSkinMeshCount = 0;

bool CharacterModel_IsGpuSkinningEnabled(void)
{
    static int s_envEnabled = -1;
    if (s_envEnabled < 0)
    {
        const char *env = getenv("WUXING_GPU_SKIN");
        s_envEnabled = (env && env[0] == '0' && env[1] == '\0') ? 0 : 1;
    }
    return (s_envEnabled != 0) &&
           SurfaceMaterial_HasSkinnedShader() &&
           EnvShadow_HasSkinnedDepthShader();
}

static GpuSkinMeshEntry *GpuSkinMeshCache_Find(const Mesh *mesh, unsigned int vaoId)
{
    if (!mesh || vaoId == 0) return NULL;
    for (int i = 0; i < s_gpuSkinMeshCount; ++i)
    {
        if (s_gpuSkinMeshCache[i].mesh == mesh && s_gpuSkinMeshCache[i].vaoId == vaoId)
            return &s_gpuSkinMeshCache[i];
    }
    return NULL;
}

static void GpuSkinMeshCache_Clear(const Mesh *owner)
{
    int write = 0;
    for (int i = 0; i < s_gpuSkinMeshCount; ++i)
    {
        GpuSkinMeshEntry *e = &s_gpuSkinMeshCache[i];
        if (!owner || e->owner == owner)
        {
            if (e->boneIdVbo > 0) rlUnloadVertexBuffer(e->boneIdVbo);
            if (e->boneWtVbo > 0) rlUnloadVertexBuffer(e->boneWtVbo);
            continue;
        }
        if (write != i) s_gpuSkinMeshCache[write] = *e;
        write++;
    }
    s_gpuSkinMeshCount = write;
}

void CharacterModel_EnsureGpuSkinAttribs(Model *model)
{
    if (!model || !model->meshes || model->meshCount <= 0 || model->skeleton.boneCount <= 0)
        return;
    for (int m = 0; m < model->meshCount; ++m)
    {
        Mesh *mesh = &model->meshes[m];
        if (!mesh->boneIndices || !mesh->boneWeights || mesh->vertexCount <= 0 || mesh->vaoId == 0)
            continue;
        if (GpuSkinMeshCache_Find(mesh, mesh->vaoId) != NULL)
            continue;
        if (s_gpuSkinMeshCount >= CHAR_GPU_SKIN_MESH_CACHE_SLOTS)
            continue;
        if (rlEnableVertexArray(mesh->vaoId))
        {
            unsigned int idVbo = rlLoadVertexBuffer(
                mesh->boneIndices, mesh->vertexCount * 4 * (int)sizeof(unsigned char), false);
            rlSetVertexAttribute(7, 4, RL_UNSIGNED_BYTE, false, 0, 0);
            rlEnableVertexAttribute(7);

            unsigned int wtVbo = rlLoadVertexBuffer(
                mesh->boneWeights, mesh->vertexCount * 4 * (int)sizeof(float), false);
            rlSetVertexAttribute(8, 4, RL_FLOAT, false, 0, 0);
            rlEnableVertexAttribute(8);

            rlDisableVertexArray();
            s_gpuSkinMeshCache[s_gpuSkinMeshCount++] = (GpuSkinMeshEntry){
                .owner = model->meshes,
                .mesh = mesh,
                .vaoId = mesh->vaoId,
                .boneIdVbo = idVbo,
                .boneWtVbo = wtVbo,
            };
        }
    }
}

static struct {
    const Mesh *owner;
    const Transform *bindPose;
    const Mesh *mesh;
    unsigned int mask;
    Vector3 *positions;
    unsigned int vaoId;
    unsigned int posVboId;
} s_deflatedMeshCache[CHAR_DEFLATED_MESH_CACHE_SLOTS];
static unsigned int s_nextDeflatedMesh;

static void DeflatedMeshCache_Clear(const Mesh *owner)
{
    GpuSkinMeshCache_Clear(owner);
    for (int i = 0; i < CHAR_DEFLATED_MESH_CACHE_SLOTS; ++i) {
        if (owner && s_deflatedMeshCache[i].owner != owner) continue;
        if (s_deflatedMeshCache[i].vaoId > 0) rlUnloadVertexArray(s_deflatedMeshCache[i].vaoId);
        if (s_deflatedMeshCache[i].posVboId > 0) rlUnloadVertexBuffer(s_deflatedMeshCache[i].posVboId);
        free(s_deflatedMeshCache[i].positions);
        memset(&s_deflatedMeshCache[i], 0, sizeof(s_deflatedMeshCache[i]));
    }
}

static const Vector3 *DeflatedMeshCache_Get(Model model, const Mesh *mesh,
                                           const uint8_t *flags, const float *armY,
                                           const float *armZ, unsigned int mask)
{
    if (mesh->vertexCount > CHAR_DEFLATED_MESH_MAX_VERTICES) return NULL;
    for (int i = 0; i < CHAR_DEFLATED_MESH_CACHE_SLOTS; ++i) {
        if (s_deflatedMeshCache[i].mesh == mesh &&
            s_deflatedMeshCache[i].bindPose == model.skeleton.bindPose &&
            s_deflatedMeshCache[i].mask == mask)
            return s_deflatedMeshCache[i].positions;
    }

    Vector3 *positions = malloc((size_t)mesh->vertexCount * sizeof(*positions));
    if (!positions) return NULL;
    for (int v = 0; v < mesh->vertexCount; ++v) {
        const float *src = &mesh->vertices[v * 3];
        positions[v] = DeflateBindPosition((Vector3){src[0], src[1], src[2]},
            &mesh->boneWeights[v * 4], &mesh->boneIndices[v * 4],
            model.skeleton.boneCount, flags, armY, armZ, mask);
    }

    const unsigned int slot = s_nextDeflatedMesh++ % CHAR_DEFLATED_MESH_CACHE_SLOTS;
    if (s_deflatedMeshCache[slot].vaoId > 0) rlUnloadVertexArray(s_deflatedMeshCache[slot].vaoId);
    if (s_deflatedMeshCache[slot].posVboId > 0) rlUnloadVertexBuffer(s_deflatedMeshCache[slot].posVboId);
    free(s_deflatedMeshCache[slot].positions);
    s_deflatedMeshCache[slot].owner = model.meshes;
    s_deflatedMeshCache[slot].bindPose = model.skeleton.bindPose;
    s_deflatedMeshCache[slot].mesh = mesh;
    s_deflatedMeshCache[slot].mask = mask;
    s_deflatedMeshCache[slot].positions = positions;
    s_deflatedMeshCache[slot].vaoId = 0;
    s_deflatedMeshCache[slot].posVboId = 0;
    return positions;
}

static unsigned int DeflatedMeshCache_GetGpuVao(Model model, const Mesh *mesh,
                                                const uint8_t *flags, const float *armY,
                                                const float *armZ, unsigned int mask)
{
    if (!mesh || !mesh->vboId || mesh->vertexCount <= 0 || mask == 0) return 0;
    const Vector3 *positions = DeflatedMeshCache_Get(model, mesh, flags, armY, armZ, mask);
    if (!positions) return 0;

    int found = -1;
    for (int i = 0; i < CHAR_DEFLATED_MESH_CACHE_SLOTS; ++i) {
        if (s_deflatedMeshCache[i].mesh == mesh &&
            s_deflatedMeshCache[i].bindPose == model.skeleton.bindPose &&
            s_deflatedMeshCache[i].mask == mask) {
            found = i;
            break;
        }
    }
    if (found < 0) return 0;
    if (s_deflatedMeshCache[found].vaoId > 0)
        return s_deflatedMeshCache[found].vaoId;

    const GpuSkinMeshEntry *skin = GpuSkinMeshCache_Find(mesh, mesh->vaoId);
    if (!skin || skin->boneIdVbo == 0 || skin->boneWtVbo == 0)
        return 0;

    unsigned int posVbo = rlLoadVertexBuffer(
        positions, mesh->vertexCount * 3 * (int)sizeof(float), false);
    if (posVbo == 0) return 0;

    unsigned int vao = rlLoadVertexArray();
    if (vao == 0 || !rlEnableVertexArray(vao))
    {
        if (vao > 0) rlUnloadVertexArray(vao);
        rlUnloadVertexBuffer(posVbo);
        return 0;
    }

    rlEnableVertexBuffer(posVbo);
    rlSetVertexAttribute(0, 3, RL_FLOAT, false, 0, 0);
    rlEnableVertexAttribute(0);

    if (mesh->vboId[1] > 0)
    {
        rlEnableVertexBuffer(mesh->vboId[1]);
        rlSetVertexAttribute(1, 2, RL_FLOAT, false, 0, 0);
        rlEnableVertexAttribute(1);
    }
    if (mesh->vboId[2] > 0)
    {
        rlEnableVertexBuffer(mesh->vboId[2]);
        rlSetVertexAttribute(2, 3, RL_FLOAT, false, 0, 0);
        rlEnableVertexAttribute(2);
    }
    if (mesh->vboId[3] > 0)
    {
        rlEnableVertexBuffer(mesh->vboId[3]);
        rlSetVertexAttribute(3, 4, RL_UNSIGNED_BYTE, true, 0, 0);
        rlEnableVertexAttribute(3);
    }
    rlEnableVertexBuffer(skin->boneIdVbo);
    rlSetVertexAttribute(7, 4, RL_UNSIGNED_BYTE, false, 0, 0);
    rlEnableVertexAttribute(7);

    rlEnableVertexBuffer(skin->boneWtVbo);
    rlSetVertexAttribute(8, 4, RL_FLOAT, false, 0, 0);
    rlEnableVertexAttribute(8);

    if (mesh->indices && mesh->vboId[6] > 0)
        rlEnableVertexBufferElement(mesh->vboId[6]);

    rlDisableVertexArray();
    s_deflatedMeshCache[found].posVboId = posVbo;
    s_deflatedMeshCache[found].vaoId = vao;
    return vao;
}

typedef struct {
    const Mesh *meshes;
    int meshCount;
    BoundingBox bounds;
    bool valid;
} CharacterBindBounds;

static CharacterBindBounds s_bindBounds[CHAR_SKIN_CACHE_SETS * 4];

static void BindBoundsCache_Clear(const Mesh *owner)
{
    if (!owner)
    {
        memset(s_bindBounds, 0, sizeof(s_bindBounds));
        return;
    }
    int base = SkinCache_SetBase(owner);
    for (int way = 0; way < CHAR_SKIN_CACHE_WAYS; way++)
    {
        CharacterBindBounds *entry = &s_bindBounds[base + way];
        if (entry->meshes == owner) *entry = (CharacterBindBounds){0};
    }
}

static bool GetCharacterBindBounds(Model model, bool prepare, BoundingBox *bounds)
{
    int base = SkinCache_SetBase(model.meshes);
    CharacterBindBounds *entry = NULL;
    for (int way = 0; way < CHAR_SKIN_CACHE_WAYS; way++)
    {
        CharacterBindBounds *current = &s_bindBounds[base + way];
        if (current->meshes == model.meshes && current->meshCount == model.meshCount)
        {
            *bounds = current->bounds;
            return current->valid;
        }
        if (!current->meshes && !entry) entry = current;
    }
    // Bounds scans belong to wardrobe preparation. Unknown or evicted bounds
    // simply leave this model on the normal draw path.
    if (!prepare || !entry) return false;
    {
        *entry = (CharacterBindBounds){ .meshes = model.meshes, .meshCount = model.meshCount };
        BoundingBox all = {
            {FLT_MAX, FLT_MAX, FLT_MAX},
            {-FLT_MAX, -FLT_MAX, -FLT_MAX}
        };
        for (int m = 0; m < model.meshCount; m++)
        {
            const Mesh *mesh = &model.meshes[m];
            if (mesh->vertexCount <= 0) continue;
            if (!mesh->vertices || mesh->vertexCount > INT_MAX / 3) return false;
            for (int v = 0; v < mesh->vertexCount; v++)
            {
                const float *p = &mesh->vertices[v * 3];
                if (!isfinite(p[0]) || !isfinite(p[1]) || !isfinite(p[2])) return false;
                all.min.x = fminf(all.min.x, p[0]);
                all.min.y = fminf(all.min.y, p[1]);
                all.min.z = fminf(all.min.z, p[2]);
                all.max.x = fmaxf(all.max.x, p[0]);
                all.max.y = fmaxf(all.max.y, p[1]);
                all.max.z = fmaxf(all.max.z, p[2]);
            }
        }
        entry->valid = all.min.x <= all.max.x;
        entry->bounds = all;
    }
    *bounds = entry->bounds;
    return entry->valid;
}

void CharacterModel_PrewarmSkin(Model model, const CharacterAnimState *state,
                                bool deflateTorso, bool deflateLegs, bool privateBuffers)
{
    if (!s_loaded || !state || !model.meshes || model.meshCount <= 0) return;
    const bool gpuSkin = CharacterModel_IsGpuSkinningEnabled() &&
                         model.skeleton.boneCount > 0 &&
                         model.skeleton.boneCount <= CHAR_GPU_SKIN_MAX_BONES;
    if (gpuSkin)
        CharacterModel_EnsureGpuSkinAttribs(&model);
    if (privateBuffers || gpuSkin)
    {
        BoundingBox bounds;
        (void)GetCharacterBindBounds(model, true, &bounds);
    }
    const unsigned int mask = (deflateTorso ? 1u : 0u) | (deflateLegs ? 2u : 0u);
    if (!mask || state->activeAnimIndex < 0 || state->activeAnimIndex >= s_animCount) return;
    const ModelAnimation *anim = &s_animations[state->activeAnimIndex];
    const SkeletonCacheEntry *skel = SkeletonCache_Get(&model, AnimIsFromBank(anim), anim->boneCount);
    if (!skel) return;

    for (int m = 0; m < model.meshCount; m++)
    {
        const Mesh *mesh = &model.meshes[m];
        if (mesh->vertices && mesh->boneWeights && mesh->boneIndices && mesh->vertexCount > 0)
        {
            if (gpuSkin)
                (void)DeflatedMeshCache_GetGpuVao(model, mesh, skel->deflateFlags, skel->armY, skel->armZ, mask);
            else if (mesh->animVertices)
                (void)DeflatedMeshCache_Get(model, mesh, skel->deflateFlags, skel->armY, skel->armZ, mask);
        }
    }
}

bool CharacterModel_PoseBoneMatrices(Model model, const CharacterAnimState *state)
{
    if (!s_loaded || !state || !model.boneMatrices || !model.skeleton.bones ||
        model.skeleton.boneCount <= 0)
        return false;
    int animIdx = state->activeAnimIndex;
    if (animIdx < 0 || animIdx >= s_animCount) return false;
    const ModelAnimation *anim = &s_animations[animIdx];
    if (!anim->keyframePoses || anim->keyframeCount <= 0) return false;

    const SkeletonCacheEntry *skel = SkeletonCache_Get(&model, AnimIsFromBank(anim), anim->boneCount);
    if (!skel) return false;

    int frame = state->frame;
    if (frame < 0) frame = 0;
    if (frame >= anim->keyframeCount) frame = anim->keyframeCount - 1;
    const Transform *poseArr = anim->keyframePoses[frame];
    if (!poseArr) return false;

    int boneCount = model.skeleton.boneCount;
    for (int oi = 0; oi < boneCount; oi++) {
        int b = skel->topoOrder[oi];
        int parentIdx = skel->safeParent[b];
        int animBoneIdx = (int)skel->animBoneIdx[b];
        if (animBoneIdx >= 0) {
            Transform t = poseArr[animBoneIdx];
            t.rotation = QuaternionNormalizeSafe(t.rotation);
            if (model.currentPose) model.currentPose[b] = t;
            Matrix poseMat = TrsToMatrix(t.translation, t.rotation, t.scale);
            model.boneMatrices[b] = AffineMultiply(skel->invBindPoseMat[b], poseMat);
        } else {
            model.boneMatrices[b] = (parentIdx >= 0)
                ? model.boneMatrices[parentIdx]
                : MatrixIdentity();
        }
    }
    return true;
}

static bool SkinOutsideCurrentPass(Model model, const Matrix *mvp, bool deflateTorso, bool deflateLegs,
                                   const uint8_t *deflateFlags, const float *armY, const float *armZ)
{
    BoundingBox bind;
    if (!mvp || !GetCharacterBindBounds(model, false, &bind)) return false;

    // Deflation is a contraction towards the torso center, leg center, or arm
    // bone axis. Enclose every target, including the weighted arm centers.
    if (deflateTorso)
    {
        bind.min.x = fminf(bind.min.x, 0.0f);
        bind.max.x = fmaxf(bind.max.x, 0.0f);
        bind.min.z = fminf(bind.min.z, 0.0f);
        bind.max.z = fmaxf(bind.max.z, 0.0f);
        for (int b = 0; b < model.skeleton.boneCount; b++)
        {
            if (!(deflateFlags[b] & DEFLATE_FLAG_ARM)) continue;
            if (!isfinite(armY[b]) || !isfinite(armZ[b])) return false;
            bind.min.y = fminf(bind.min.y, armY[b]);
            bind.max.y = fmaxf(bind.max.y, armY[b]);
            bind.min.z = fminf(bind.min.z, armZ[b]);
            bind.max.z = fmaxf(bind.max.z, armZ[b]);
        }
    }
    if (deflateLegs)
    {
        bind.min.x = fminf(bind.min.x, -0.10f);
        bind.max.x = fmaxf(bind.max.x, 0.10f);
        bind.min.z = fminf(bind.min.z, 0.0f);
        bind.max.z = fmaxf(bind.max.z, 0.0f);
    }
    // Inside or intersecting the bind box already prevents any rejection.
    if (!Character_ClipOutside(bind, *mvp)) return false;

    BoundingBox posed = bind;
    for (int b = 0; b < model.skeleton.boneCount; b++)
    {
        if (!Character_IncludeBoneBound(&posed, bind, model.boneMatrices[b])) return false;
    }
    return Character_ClipOutside(posed, *mvp);
}

static void SkinMeshWithDeflate(const Mesh *mesh, int boneCount,
                                const Mat3x4 * restrict skinMats,
                                const Mat3x3 * restrict normMats,
                                const uint8_t * restrict deflateFlags,
                                const float * restrict armY,
                                const float * restrict armZ,
                                unsigned int mask, bool hasNormals, const Vector3 *bindPositions)
{
    const float * restrict srcV = mesh->vertices;
    const float * restrict srcN = hasNormals ? mesh->normals : NULL;
    float * restrict dstV = mesh->animVertices;
    float * restrict dstN = hasNormals ? mesh->animNormals : NULL;
    const float * restrict weights = mesh->boneWeights;
    const int vertCount = mesh->vertexCount;

    for (int v = 0; v < vertCount; ++v)
    {
        const int v3 = v * 3;
        const int bc = v * 4;
        float vx = srcV[v3];
        float vy = srcV[v3 + 1];
        float vz = srcV[v3 + 2];

        // Load all 4 bone indices & weights once and reuse for both deflation and skinning.
        const float ws[4] = {weights[bc], weights[bc + 1], weights[bc + 2], weights[bc + 3]};
        const int bis[4] = {
            (int)mesh->boneIndices[bc],
            (int)mesh->boneIndices[bc + 1],
            (int)mesh->boneIndices[bc + 2],
            (int)mesh->boneIndices[bc + 3]
        };

        const Vector3 vBind = bindPositions ? bindPositions[v] :
            DeflateBindPosition((Vector3){vx, vy, vz}, &weights[bc],
                &mesh->boneIndices[bc], boneCount, deflateFlags, armY, armZ, mask);
        vx = vBind.x; vy = vBind.y; vz = vBind.z;

        float outVx = 0.0f, outVy = 0.0f, outVz = 0.0f;
        float outNx = 0.0f, outNy = 0.0f, outNz = 0.0f;
        float nx = 0.0f, ny = 0.0f, nz = 0.0f;
        if (hasNormals)
        {
            nx = srcN[v3];
            ny = srcN[v3 + 1];
            nz = srcN[v3 + 2];
        }

        float weightSum = 0.0f;
        for (int j = 0; j < 4; ++j)
        {
            float bw = ws[j];
            int bi = bis[j];
            if (bw > 0.0001f && bw < 1e6f && (unsigned int)bi < (unsigned int)boneCount)
            {
                const Mat3x4 *bm = &skinMats[bi];
                outVx += (bm->m0 * vx + bm->m4 * vy + bm->m8  * vz + bm->m12) * bw;
                outVy += (bm->m1 * vx + bm->m5 * vy + bm->m9  * vz + bm->m13) * bw;
                outVz += (bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14) * bw;
                weightSum += bw;
                if (hasNormals)
                {
                    const Mat3x3 *nm = &normMats[bi];
                    outNx += (nm->m0 * nx + nm->m4 * ny + nm->m8  * nz) * bw;
                    outNy += (nm->m1 * nx + nm->m5 * ny + nm->m9  * nz) * bw;
                    outNz += (nm->m2 * nx + nm->m6 * ny + nm->m10 * nz) * bw;
                }
            }
        }

        if (weightSum > 0.0f && isfinite(weightSum))
        {
            if (fabsf(weightSum - 1.0f) > 1e-6f)
            {
                float inv = 1.0f / weightSum;
                outVx *= inv; outVy *= inv; outVz *= inv;
            }
            dstV[v3] = outVx; dstV[v3 + 1] = outVy; dstV[v3 + 2] = outVz;
            if (hasNormals)
            {
                float lenSq = outNx * outNx + outNy * outNy + outNz * outNz;
                if (lenSq > 1e-12f && lenSq < 1e12f)
                {
                    if (fabsf(lenSq - 1.0f) > 1e-4f)
                    {
                        float inv = 1.0f / sqrtf(lenSq);
                        outNx *= inv; outNy *= inv; outNz *= inv;
                    }
                    dstN[v3] = outNx; dstN[v3 + 1] = outNy; dstN[v3 + 2] = outNz;
                }
                else
                {
                    dstN[v3] = nx; dstN[v3 + 1] = ny; dstN[v3 + 2] = nz;
                }
            }
        }
        else
        {
            dstV[v3] = vx; dstV[v3 + 1] = vy; dstV[v3 + 2] = vz;
            if (hasNormals)
            {
                dstN[v3] = nx; dstN[v3 + 1] = ny; dstN[v3 + 2] = nz;
            }
        }
    }
}

typedef enum {
    CHARACTER_SKIN_FAILED,
    CHARACTER_SKIN_UPLOADED,
    CHARACTER_SKIN_OUTSIDE_PASS
} CharacterSkinResult;

static CharacterSkinResult CharacterModel_UpdateSkinnedMeshWithCloth(Model model, const ModelAnimation *anim, float frame, bool oneShot,
                                                      const ModelAnimation *prevAnim, int prevFrame, float crossAlpha,
                                                      bool deflateTorso, bool deflateLegs,
                                                      const SpringBoneSystem *spring, const Matrix *mvp, bool shadow,
                                                      bool gpuSkinOnly)
{
    if (!model.boneMatrices || !model.skeleton.bones || !model.skeleton.bindPose ||
        !model.meshes || model.meshCount <= 0 || model.skeleton.boneCount <= 0 ||
        !anim || !anim->keyframePoses || anim->keyframeCount <= 0 || !isfinite(frame))
        return false;

    static int s_profileOn = -1;
    static double s_clothMs = 0.0, s_rigidMs = 0.0;
    static int s_clothCalls = 0, s_rigidCalls = 0;
    static long s_clothVerts = 0, s_rigidVerts = 0;
    static long s_clothVertsMax = 0;
    static double s_clothLoopMs = 0.0, s_clothUploadMs = 0.0;
    static int s_clothUploadCalls = 0;
    static unsigned int s_colorCulls = 0, s_shadowCulls = 0;
    if (s_profileOn < 0)
        s_profileOn = (getenv("WUXING_SKIN_PROFILE") != NULL) ? 1 : 0;
    const double skinStart = s_profileOn ? GetTime() : 0.0;

    const int boneCount = model.skeleton.boneCount;
    const bool needDeflate = deflateTorso || deflateLegs;
    double phase = fmax(0.0, (double)frame);
    if (oneShot) phase = fmin(phase, (double)(anim->keyframeCount - 1));
    else phase = fmod(phase, (double)anim->keyframeCount);
    int currentFrame = (int)phase;
    if (currentFrame < 0) currentFrame = 0;
    if (currentFrame >= anim->keyframeCount) currentFrame = anim->keyframeCount - 1;
    int nextFrame = currentFrame + 1;
    if (nextFrame >= anim->keyframeCount) nextFrame = oneShot ? currentFrame : 0;
    float blend = (float)(phase - (double)currentFrame);
    if (blend < 0.0f) blend = 0.0f;
    if (blend > 1.0f) blend = 1.0f;
    if (!anim->keyframePoses[currentFrame] || !anim->keyframePoses[nextFrame]) return false;

    bool needNormals = false;
    for (int m = 0; m < model.meshCount; ++m)
    {
        if (model.meshes[m].normals && model.meshes[m].animNormals)
        {
            needNormals = true;
            break;
        }
    }

    Mat3x4 skinMatsStack[CHAR_MAX_SKIN_BONES];
    Mat3x3 normMatsStack[CHAR_MAX_SKIN_BONES];
    uint8_t deflateFlagsStack[CHAR_MAX_SKIN_BONES];
    float armYStack[CHAR_MAX_SKIN_BONES];
    float armZStack[CHAR_MAX_SKIN_BONES];

    Mat3x4 *skinMats = skinMatsStack;
    Mat3x3 *normMats = normMatsStack;
    const uint8_t *deflateFlags = deflateFlagsStack;
    const float *armY = armYStack;
    const float *armZ = armZStack;

    uint8_t *dynDeflateFlags = NULL;
    float *dynArmY = NULL;
    float *dynArmZ = NULL;

    const bool useCrossFade = (prevAnim != NULL && prevAnim->keyframeCount > 0 &&
                               crossAlpha < 1.0f && prevAnim->keyframePoses != NULL);
    const int safePrevFrame = useCrossFade
        ? ((prevFrame >= 0 && prevFrame < prevAnim->keyframeCount) ? prevFrame : 0)
        : 0;
    const Transform *prevPoseArr = (useCrossFade && prevAnim->keyframePoses[safePrevFrame])
        ? prevAnim->keyframePoses[safePrevFrame]
        : NULL;
    const Transform *currPoseArr = anim->keyframePoses[currentFrame];
    const Transform *nextPoseArr = anim->keyframePoses[nextFrame];

    const bool animFromBank = AnimIsFromBank(anim);
    const SkeletonCacheEntry *skel = (boneCount <= CHAR_MAX_SKIN_BONES)
        ? SkeletonCache_Get(&model, animFromBank, anim->boneCount)
        : NULL;

    if (skel != NULL)
    {
        // Fast cached path: iterative topological order, zero strcmp, zero strstr, zero MatrixInvert.
        const SkeletonCacheEntry *prevSkel = NULL;
        if (prevPoseArr != NULL)
        {
            bool prevFromBank = AnimIsFromBank(prevAnim);
            if (prevFromBank == animFromBank && prevAnim->boneCount == anim->boneCount)
                prevSkel = skel;
            else
                prevSkel = SkeletonCache_Get(&model, prevFromBank, prevAnim->boneCount);
        }

        uint8_t boneIsOrtho[CHAR_MAX_SKIN_BONES];

        for (int oi = 0; oi < boneCount; ++oi)
        {
            const int b = (int)skel->topoOrder[oi];
            if (!skel->bindValid[b])
            {
                model.boneMatrices[b] = MatrixIdentity();
                if (model.currentPose) model.currentPose[b] = model.skeleton.bindPose[b];
                boneIsOrtho[b] = 1;
                skinMats[b] = PackMat3x4(model.boneMatrices[b]);
                if (needNormals) normMats[b] = ComputeNormalMat3x3(model.boneMatrices[b], true);
                continue;
            }

            const int animBoneIdx = (int)skel->animBoneIdx[b];
            const int parentIdx = (int)skel->safeParent[b];

            if (animBoneIdx >= 0)
            {
                Transform t = currPoseArr[animBoneIdx];
                if (blend > 0.0f && nextFrame != currentFrame)
                {
                    const Transform next = nextPoseArr[animBoneIdx];
                    t.translation = Vector3Lerp(t.translation, next.translation, blend);
                    t.rotation = QuaternionSlerp(t.rotation, next.rotation, blend);
                    t.scale = Vector3Lerp(t.scale, next.scale, blend);
                }

                if (prevPoseArr != NULL && prevSkel != NULL)
                {
                    int prevBoneIdx = (int)prevSkel->animBoneIdx[b];
                    if (prevBoneIdx >= 0)
                    {
                        const Transform pt = prevPoseArr[prevBoneIdx];
                        t.translation = Vector3Lerp(pt.translation, t.translation, crossAlpha);
                        t.rotation = QuaternionSlerp(pt.rotation, t.rotation, crossAlpha);
                        t.scale = Vector3Lerp(pt.scale, t.scale, crossAlpha);
                    }
                }

                t.rotation = QuaternionNormalizeSafe(t.rotation);
                if (model.currentPose) model.currentPose[b] = t;

                Matrix poseMat = TrsToMatrix(t.translation, t.rotation, t.scale);
                model.boneMatrices[b] = AffineMultiply(skel->invBindPoseMat[b], poseMat);
                boneIsOrtho[b] = (skel->bindUnitScale[b] && IsUnitScale(t.scale)) ? 1 : 0;
            }
            else
            {
                Matrix parentBind = (parentIdx >= 0) ? skel->bindPoseMat[parentIdx] : MatrixIdentity();
                Quaternion invParentRot = (parentIdx >= 0) ? skel->invBindRotNorm[parentIdx] : QuaternionIdentity();
                if (ApplyClothBonePoseCached(&model, b, parentIdx, model.skeleton.bones[b].name,
                                             skel->invBindPoseMat[b], skel->bindRotNorm[b],
                                             parentBind, invParentRot, spring))
                {
                    boneIsOrtho[b] = skel->bindUnitScale[b];
                }
                else if (parentIdx >= 0)
                {
                    model.boneMatrices[b] = model.boneMatrices[parentIdx];
                    boneIsOrtho[b] = boneIsOrtho[parentIdx];
                }
                else
                {
                    model.boneMatrices[b] = MatrixIdentity();
                    boneIsOrtho[b] = 1;
                }

                if (model.currentPose)
                {
                    Matrix pose = AffineMultiply(skel->bindPoseMat[b], model.boneMatrices[b]);
                    Transform *cp = &model.currentPose[b];
                    cp->translation = (Vector3){pose.m12, pose.m13, pose.m14};
                    cp->scale = (Vector3){
                        Vector3Length((Vector3){pose.m0, pose.m1, pose.m2}),
                        Vector3Length((Vector3){pose.m4, pose.m5, pose.m6}),
                        Vector3Length((Vector3){pose.m8, pose.m9, pose.m10})
                    };
                    cp->rotation = MatrixToRotationQuatClean(pose);
                }
            }

            skinMats[b] = PackMat3x4(model.boneMatrices[b]);
            if (needNormals)
                normMats[b] = ComputeNormalMat3x3(model.boneMatrices[b], boneIsOrtho[b] != 0);
        }

        deflateFlags = skel->deflateFlags;
        armY = skel->armY;
        armZ = skel->armZ;
    }
    else
    {
        // Dynamic fallback path for unusually large skeletons (> CHAR_MAX_SKIN_BONES).
        if ((size_t)boneCount > SIZE_MAX / sizeof(Mat3x4)) return false;
        skinMats = (Mat3x4 *)malloc((size_t)boneCount * sizeof(Mat3x4));
        normMats = needNormals ? (Mat3x3 *)malloc((size_t)boneCount * sizeof(Mat3x3)) : NULL;
        unsigned char *evaluated = (unsigned char *)calloc((size_t)boneCount, sizeof(unsigned char));
        if (needDeflate)
        {
            dynDeflateFlags = (uint8_t *)malloc((size_t)boneCount * sizeof(uint8_t));
            dynArmY = (float *)malloc((size_t)boneCount * sizeof(float));
            dynArmZ = (float *)malloc((size_t)boneCount * sizeof(float));
        }
        if (!skinMats || (needNormals && !normMats) || !evaluated ||
            (needDeflate && (!dynDeflateFlags || !dynArmY || !dynArmZ)))
        {
            free(skinMats);
            free(normMats);
            free(evaluated);
            free(dynDeflateFlags);
            free(dynArmY);
            free(dynArmZ);
            return false;
        }

        for (int b = 0; b < boneCount; ++b) model.boneMatrices[b] = MatrixIdentity();
        for (int b = 0; b < boneCount; ++b)
        {
            EvaluateBoneHierarchyFallback(&model, b, anim, currentFrame, nextFrame, blend,
                                          prevAnim, prevFrame, crossAlpha, spring, evaluated);
            skinMats[b] = PackMat3x4(model.boneMatrices[b]);
            if (needNormals)
                normMats[b] = ComputeNormalMat3x3(model.boneMatrices[b], false);
            if (needDeflate)
            {
                dynDeflateFlags[b] = ClassifyDeflateFlags(model.skeleton.bones[b].name);
                dynArmY[b] = model.skeleton.bindPose[b].translation.y;
                dynArmZ[b] = model.skeleton.bindPose[b].translation.z;
            }
        }
        free(evaluated);
        deflateFlags = dynDeflateFlags;
        armY = dynArmY;
        armZ = dynArmZ;
    }

    // Pose data is already current for socket/gameplay consumers. An invisible
    // model can now skip its vertex skinning and GPU uploads for this pass.
    const bool culled = SkinOutsideCurrentPass(model, mvp, deflateTorso, deflateLegs,
                                               deflateFlags, armY, armZ);
    double loopMs = 0.0, uploadMs = 0.0;
    int uploadCalls = 0;
    for (int m = 0; !culled && !gpuSkinOnly && m < model.meshCount; m++)
    {
        const double meshStart = s_profileOn ? GetTime() : 0.0;
        const Mesh *mesh = &model.meshes[m];
        if (mesh->boneWeights == NULL || mesh->boneIndices == NULL ||
            mesh->animVertices == NULL || mesh->vertices == NULL || mesh->vertexCount <= 0 ||
            mesh->vertexCount > INT_MAX / (4 * (int)sizeof(float)))
            continue;

        const bool hasNormals = (mesh->normals != NULL && mesh->animNormals != NULL);
        if (!needDeflate)
        {
            if (hasNormals)
                SkinMeshNoDeflateWithNormals(mesh, boneCount, skinMats, normMats);
            else
                SkinMeshNoDeflatePosOnly(mesh, boneCount, skinMats);
        }
        else
        {
            const unsigned int mask = (deflateTorso ? 1u : 0u) | (deflateLegs ? 2u : 0u);
            const Vector3 *bindPositions = DeflatedMeshCache_Get(model, mesh, deflateFlags,
                                                                armY, armZ, mask);
            SkinMeshWithDeflate(mesh, boneCount, skinMats, normMats, deflateFlags,
                                armY, armZ, mask, hasNormals, bindPositions);
        }

        if (s_profileOn)
            loopMs += GetTime() - meshStart;

        if (mesh->vboId != NULL)
        {
            const double upStart = s_profileOn ? GetTime() : 0.0;
            UpdateMeshBuffer(*mesh, SHADER_LOC_VERTEX_POSITION, mesh->animVertices,
                             mesh->vertexCount * 3 * (int)sizeof(float), 0);
            if (hasNormals)
            {
                UpdateMeshBuffer(*mesh, SHADER_LOC_VERTEX_NORMAL, mesh->animNormals,
                                 mesh->vertexCount * 3 * (int)sizeof(float), 0);
            }
            if (s_profileOn)
            {
                uploadCalls++;
                uploadMs += GetTime() - upStart;
            }
        }
    }

    if (skinMats != skinMatsStack)
    {
        free(skinMats);
        free(normMats);
        free(dynDeflateFlags);
        free(dynArmY);
        free(dynArmZ);
    }

    if (culled)
    {
        if (s_profileOn)
        {
            if (shadow) s_shadowCulls++;
            else s_colorCulls++;
        }
        return CHARACTER_SKIN_OUTSIDE_PASS;
    }

    if (s_profileOn)
    {
        long modelVerts = 0;
        for (int m = 0; m < model.meshCount; m++)
        {
            if (model.meshes[m].boneWeights != NULL)
                modelVerts += model.meshes[m].vertexCount;
        }
        double ms = (GetTime() - skinStart) * 1000.0;
        if (spring)
        {
            s_clothMs += ms;
            s_clothVerts += modelVerts;
            s_clothCalls++;
            if (modelVerts > s_clothVertsMax)
                s_clothVertsMax = modelVerts;
            s_clothLoopMs += loopMs * 1000.0;
            s_clothUploadMs += uploadMs * 1000.0;
            s_clothUploadCalls += uploadCalls;
        }
        else
        {
            s_rigidMs += ms;
            s_rigidVerts += modelVerts;
            s_rigidCalls++;
        }
        if (s_clothCalls + s_rigidCalls >= 120)
        {
            if (s_colorCulls || s_shadowCulls)
                TraceLog(LOG_INFO, "[SKIN PROFILE] offscreen skips color=%u shadow=%u",
                         s_colorCulls, s_shadowCulls);
            s_colorCulls = s_shadowCulls = 0;
            if (s_clothCalls > 0)
            {
                TraceLog(LOG_INFO, "[SKIN PROFILE] cloth %.2f ms/frame (loop %.2f, upload %.2f in %.1f calls) over %d frames (%ld verts/frame, max %ld)",
                         s_clothMs / (double)s_clothCalls, s_clothLoopMs / (double)s_clothCalls,
                         s_clothUploadMs / (double)s_clothCalls,
                         (double)s_clothUploadCalls / (double)s_clothCalls, s_clothCalls,
                         s_clothVerts / s_clothCalls, s_clothVertsMax);
            }
            if (s_rigidCalls > 0)
            {
                TraceLog(LOG_INFO, "[SKIN PROFILE] rigid %.2f ms/frame over %d frames (%ld verts/frame)",
                         s_rigidMs / (double)s_rigidCalls, s_rigidCalls, s_rigidVerts / s_rigidCalls);
            }
            s_clothMs = s_rigidMs = 0.0;
            s_clothCalls = s_rigidCalls = 0;
            s_clothVerts = s_rigidVerts = 0;
            s_clothVertsMax = 0;
            s_clothLoopMs = s_clothUploadMs = 0.0;
            s_clothUploadCalls = 0;
        }
    }
    return CHARACTER_SKIN_UPLOADED;
}

static void BoneDebugDump(Model m, const ModelAnimation *anim, const char *tag, int frame)
{
    static int s_debugOn = -1;
    static int s_dumps = 0;
    if (s_debugOn < 0)
        s_debugOn = (getenv("WUXING_BONE_DEBUG") != NULL) ? 1 : 0;
    if (!s_debugOn || s_dumps >= 3)
        return;
    if (!m.skeleton.bones || !m.skeleton.bindPose || !anim || !anim->keyframePoses ||
        frame < 0 || frame >= anim->keyframeCount || !anim->keyframePoses[frame]) return;
    s_dumps++;
    TraceLog(LOG_INFO, "[BONEDUMP %s] bones=%d animBones=%d frames=%d", tag, m.skeleton.boneCount, anim->boneCount, anim->keyframeCount);
    for (int b = 0; b < m.skeleton.boneCount; b++)
    {
        const char *n = m.skeleton.bones[b].name;
        if (strcmp(n, "mixamorig:Hips") != 0 && strcmp(n, "mixamorig:Spine") != 0 && strcmp(n, "mixamorig:LeftForeArm") != 0)
            continue;
        int ai = FindAnimBoneIndexByName(anim, n, b);
        Transform bp = m.skeleton.bindPose[b];
        TraceLog(LOG_INFO, "[BONEDUMP %s] %s b=%d animIdx=%d bindT=(%.3f,%.3f,%.3f) bindR=(%.3f,%.3f,%.3f,%.3f) poseT=(%.3f,%.3f,%.3f) poseR=(%.3f,%.3f,%.3f,%.3f)",
                 tag, n, b, ai,
                 bp.translation.x, bp.translation.y, bp.translation.z,
                 bp.rotation.x, bp.rotation.y, bp.rotation.z, bp.rotation.w,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].translation.x : -999.0f,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].translation.y : -999.0f,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].translation.z : -999.0f,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].rotation.x : -999.0f,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].rotation.y : -999.0f,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].rotation.z : -999.0f,
                 (ai >= 0) ? anim->keyframePoses[frame][ai].rotation.w : -999.0f);
    }
}

extern bool EnvShadow_IsCapturing(void);
extern Shader EnvShadow_GetDepthShader(void);

static bool CharacterClipMatrix(Model model, Vector3 position, float yawDegrees, float scale,
                                bool shadow, Matrix *mvp)
{
#if defined(WUXING_USE_VULKAN) && !defined(__ANDROID__)
    static int enabled = -1;
    if (enabled < 0)
    {
        const char *setting = getenv("WUXING_DISABLE_CHARACTER_CULL");
        enabled = !(setting && setting[0] == '1');
    }
    if (!enabled || rlIsStereoRenderEnabled() || !model.materials || model.materialCount <= 0)
        return false;

    if (!shadow)
    {
        // These stock vertex shaders only transform the CPU-posed geometry.
        // Arbitrary vertex-displacing custom shaders need their own bounds.
        unsigned int surface = SurfaceMaterial_GetShader().id;
        unsigned int fallback = rlGetShaderIdDefault();
        for (int i = 0; i < model.materialCount; i++)
        {
            unsigned int shader = model.materials[i].shader.id;
            if (!shader || (shader != surface && shader != fallback)) return false;
        }
    }

    // Use the DrawModelEx and DrawMesh multiplication order. The rlvk color
    // pass's pushed view is in the transform. Shadow may use modelview too.
    Matrix scaleMatrix = MatrixScale(scale, scale, scale);
    Matrix rotation = MatrixRotate((Vector3){0.0f, 1.0f, 0.0f}, yawDegrees * DEG2RAD);
    Matrix translation = MatrixTranslate(position.x, position.y, position.z);
    Matrix world = MatrixMultiply(model.transform,
        MatrixMultiply(MatrixMultiply(scaleMatrix, rotation), translation));
    Matrix modelMatrix = MatrixMultiply(world, rlGetMatrixTransform());
    Matrix modelView = MatrixMultiply(modelMatrix, rlGetMatrixModelview());
    *mvp = MatrixMultiply(modelView, rlGetMatrixProjection());
    return true;
#else
    (void)model; (void)position; (void)yawDegrees; (void)scale; (void)shadow; (void)mvp;
    return false;
#endif
}

static float s_bodyPitchRad = 0.0f;
static float s_bodyRollRad  = 0.0f;
static float s_bodyPivotY   = 0.0f;

void CharacterModel_SetBodyTilt(float pitchRadians, float rollRadians, float pivotY)
{
    s_bodyPitchRad = isfinite(pitchRadians) ? pitchRadians : 0.0f;
    s_bodyRollRad  = isfinite(rollRadians)  ? rollRadians  : 0.0f;
    s_bodyPivotY   = isfinite(pivotY)       ? pivotY       : 0.0f;
}

static void DrawVisibleModelMeshesEx(Model model, Vector3 position, float yawDegrees, float scale,
                                     Color tint, uint32_t hiddenMeshes,
                                     const CharacterDrawOverrides *overrides)
{
    const Vector3 axis = {0.0f, 1.0f, 0.0f};
    const Vector3 size = {scale, scale, scale};
    const bool hasTilt = (fabsf(s_bodyPitchRad) > 1e-4f || fabsf(s_bodyRollRad) > 1e-4f);
    if (hasTilt)
    {
        rlPushMatrix();
        rlTranslatef(position.x, position.y + s_bodyPivotY * scale, position.z);
        rlRotatef(yawDegrees, 0.0f, 1.0f, 0.0f);
        rlRotatef(s_bodyPitchRad * RAD2DEG, 1.0f, 0.0f, 0.0f);
        rlRotatef(s_bodyRollRad * RAD2DEG, 0.0f, 0.0f, 1.0f);
        rlTranslatef(0.0f, -s_bodyPivotY * scale, 0.0f);
        position = (Vector3){0.0f, 0.0f, 0.0f};
        yawDegrees = 0.0f;
    }
    const bool hasOvr = (overrides != NULL) &&
                        (overrides->tintOnlyFirstMat || overrides->diffuseTexOverride.id != 0);
    if (!hiddenMeshes && !hasOvr)
    {
        DrawModelEx(model, position, axis, yawDegrees, size, tint);
        if (hasTilt) rlPopMatrix();
        return;
    }

    // Draw one mesh at a time after skinning, keeping stable source mesh addresses in the skin cache.
    const int firstMatIdx = (model.meshCount > 0 && model.meshMaterial) ? model.meshMaterial[0] : 0;
    Model part = model;
    part.meshCount = 1;
    int defaultMaterial = 0;
    for (int m = 0; m < model.meshCount; ++m)
    {
        if (m < 32 && (hiddenMeshes & (UINT32_C(1) << m))) continue;
        part.meshes = &model.meshes[m];
        part.meshMaterial = model.meshMaterial ? &model.meshMaterial[m] : &defaultMaterial;
        int matIdx = model.meshMaterial ? model.meshMaterial[m] : 0;
        Color drawTint = tint;
        Material tempMat;
        MaterialMap tempMaps[12];
        Material *savedMats = part.materials;
        const bool isHeadProf = hasOvr && overrides->headMaterialProfile;
        if (hasOvr && matIdx >= 0 && matIdx < model.materialCount && model.materials)
        {
            if (isHeadProf)
            {
                if (matIdx == firstMatIdx) {
                    drawTint = ColorTint(tint, overrides->tintOnlyFirstMat ? overrides->mat0Tint : WHITE);
                    SurfaceMaterial_SetSpecParams(0.14f, 22.0f);
                    SurfaceMaterial_SetSSSExt(0.52f, 2.4f, (Color){ 235, 118, 92, 255 }, 0.35f);
                    SurfaceMaterial_ClearAlphaCutoff();
                } else if (matIdx == firstMatIdx + 1) {
                    drawTint = WHITE;
                    SurfaceMaterial_SetSpecParams(0.95f, 180.0f);
                    SurfaceMaterial_ClearSSS();
                    SurfaceMaterial_ClearAlphaCutoff();
                } else {
                    drawTint = WHITE;
                    SurfaceMaterial_SetSpecParams(0.10f, 18.0f);
                    SurfaceMaterial_ClearSSS();
                    SurfaceMaterial_SetAlphaCutoff(0.45f);
                }
            }
            else if (overrides->tintOnlyFirstMat && matIdx == firstMatIdx)
            {
                drawTint = ColorTint(tint, overrides->mat0Tint);
            }
            if (overrides->diffuseTexOverride.id != 0 &&
                (overrides->diffuseMatIdx < 0 || overrides->diffuseMatIdx == matIdx))
            {
                tempMat = model.materials[matIdx];
                memcpy(tempMaps, tempMat.maps, sizeof(tempMaps));
                tempMaps[MATERIAL_MAP_DIFFUSE].texture = overrides->diffuseTexOverride;
                tempMat.maps = tempMaps;
                part.materials = &tempMat;
                int zeroMat = 0;
                part.meshMaterial = &zeroMat;
                DrawModelEx(part, position, axis, yawDegrees, size, drawTint);
                part.materials = savedMats;
                continue;
            }
        }
        DrawModelEx(part, position, axis, yawDegrees, size, drawTint);
    }
    if (hasOvr && overrides->headMaterialProfile)
    {
        SurfaceMaterial_ClearSSS();
        SurfaceMaterial_ClearAlphaCutoff();
        SurfaceMaterial_RestoreSpecDefaults();
    }
    if (hasTilt) rlPopMatrix();
}

static void CharacterModel_DrawCustomInternal(Model customModel, const CharacterAnimState *state, Vector3 position,
                                              float yawRadians, float scale, Color tint,
                                              bool deflateTorso, bool deflateLegs,
                                              const SpringBoneSystem *spring, bool privateBuffers,
                                              uint32_t hiddenMeshes,
                                              const CharacterDrawOverrides *overrides)
{
    if (!state || !s_loaded || customModel.meshCount <= 0 || !customModel.meshes)
        return;

    const bool shadow = EnvShadow_IsCapturing();
    const float yawDegrees = yawRadians * RAD2DEG;
    int animIndex = state->activeAnimIndex;
    const bool hasAnimRig = (animIndex >= 0 && animIndex < s_animCount && customModel.skeleton.boneCount > 0);
    const bool gpuSkin = hasAnimRig &&
                         customModel.skeleton.boneCount <= CHAR_GPU_SKIN_MAX_BONES &&
                         customModel.boneMatrices != NULL &&
                         CharacterModel_IsGpuSkinningEnabled();

    if (hasAnimRig)
    {
        if (gpuSkin)
            CharacterModel_EnsureGpuSkinAttribs(&customModel);

        const ModelAnimation *anim = &s_animations[animIndex];
        BoneDebugDump(customModel, anim, "model", state->frame);
        bool isBlending = state->prevAnimIndex >= 0 && state->prevAnimIndex < s_animCount &&
                          state->blendDuration > 0.0f && state->blendTimer < state->blendDuration;
        const ModelAnimation *prevAnim = isBlending ? &s_animations[state->prevAnimIndex] : NULL;
        float u = isBlending ? Clamp(state->blendTimer / state->blendDuration, 0.0f, 1.0f) : 1.0f;
        float crossAlpha = u * u * (3.0f - 2.0f * u); // cubic smoothstep cross-fade
        float fraction = isfinite(state->frameTimer) ? Clamp(state->frameTimer, 0.0f, 1.0f) : 0.0f;
        // Keep the existing integer-frame sampling for rigid meshes. Cloth uses subframes.
        float frameSample = (float)state->frame + (spring ? fraction : 0.0f);
        SkinCacheEntry key = {0};
        key.meshesPtr = customModel.meshes;
        key.boneMatrices = customModel.boneMatrices;
        key.spring = spring;
        key.animIndex = animIndex;
        key.prevAnimIndex = isBlending ? state->prevAnimIndex : -1;
        key.prevFrame = isBlending ? state->prevFrame : 0;
        key.frame = frameSample;
        key.crossAlpha = crossAlpha;
        key.oneShot = state->oneShotActive;
        key.deflateMask = (deflateTorso ? 1u : 0u) | (deflateLegs ? 2u : 0u);
        key.clothStamp = spring ? spring->stamp : 0u;
        if (!SkinCache_IsHit(&key))
        {
            SkinCache_InvalidateMesh(customModel.meshes);
            Matrix mvp;
            const bool cull = (privateBuffers || gpuSkin) &&
                CharacterClipMatrix(customModel, position, yawDegrees, scale, shadow, &mvp);
            CharacterSkinResult result = CharacterModel_UpdateSkinnedMeshWithCloth(customModel,
                anim, frameSample, state->oneShotActive, prevAnim, state->prevFrame, crossAlpha,
                deflateTorso, deflateLegs, spring, cull ? &mvp : NULL, shadow, gpuSkin);
            if (result == CHARACTER_SKIN_OUTSIDE_PASS) return;
            if (result == CHARACTER_SKIN_UPLOADED)
                SkinCache_Store(&key);
        }
        else if (gpuSkin)
        {
            // Even on pose cache hit, cull off-frustum draws in the current pass.
            Matrix mvp;
            if (CharacterClipMatrix(customModel, position, yawDegrees, scale, shadow, &mvp))
            {
                const SkeletonCacheEntry *skel = SkeletonCache_Get(&customModel, AnimIsFromBank(anim), anim->boneCount);
                if (skel && SkinOutsideCurrentPass(customModel, &mvp, deflateTorso, deflateLegs,
                                                   skel->deflateFlags, skel->armY, skel->armZ))
                    return;
            }
        }
    }
    else
    {
        SkinCache_InvalidateMesh(customModel.meshes);
    }

    if (gpuSkin)
    {
        const int boneCount = customModel.skeleton.boneCount;
        Vector4 boneRows[CHAR_GPU_SKIN_MAX_BONES * 3];
        for (int b = 0; b < boneCount; ++b)
        {
            const Matrix bm = customModel.boneMatrices[b];
            boneRows[b * 3 + 0] = (Vector4){ bm.m0, bm.m4, bm.m8,  bm.m12 };
            boneRows[b * 3 + 1] = (Vector4){ bm.m1, bm.m5, bm.m9,  bm.m13 };
            boneRows[b * 3 + 2] = (Vector4){ bm.m2, bm.m6, bm.m10, bm.m14 };
        }

        Shader skinSh = shadow ? EnvShadow_GetSkinnedDepthShader() : SurfaceMaterial_GetSkinnedShader();
        if (shadow)
            EnvShadow_SetSkinnedBoneRows(boneRows, boneCount);
        else
            SurfaceMaterial_SetSkinnedBoneRows(boneRows, boneCount);

        Matrix matScale = MatrixScale(scale, scale, scale);
        Matrix matRotation = MatrixRotate((Vector3){0.0f, 1.0f, 0.0f}, yawRadians);
        if (fabsf(s_bodyPitchRad) > 1e-4f || fabsf(s_bodyRollRad) > 1e-4f)
        {
            Matrix toPivot   = MatrixTranslate(0.0f, -s_bodyPivotY * scale, 0.0f);
            Matrix rotLocal  = MatrixMultiply(MatrixRotateZ(s_bodyRollRad), MatrixRotateX(s_bodyPitchRad));
            Matrix fromPivot = MatrixTranslate(0.0f,  s_bodyPivotY * scale, 0.0f);
            Matrix matTilt   = MatrixMultiply(MatrixMultiply(toPivot, rotLocal), fromPivot);
            matRotation = MatrixMultiply(matTilt, matRotation);
        }
        Matrix matTranslation = MatrixTranslate(position.x, position.y, position.z);
        Matrix matTransform = MatrixMultiply(MatrixMultiply(matScale, matRotation), matTranslation);
        Matrix finalTransform = MatrixMultiply(customModel.transform, matTransform);

        bool pruneSmallShadowSubmeshes = false;
        if (shadow && customModel.meshCount > 4)
        {
            for (int m = 0; m < customModel.meshCount; ++m)
            {
                if (customModel.meshes[m].vertexCount >= 5000)
                {
                    pruneSmallShadowSubmeshes = true;
                    break;
                }
            }
        }

        const unsigned int deflateMask = (deflateTorso ? 1u : 0u) | (deflateLegs ? 2u : 0u);
        const SkeletonCacheEntry *deflateSkel = NULL;
        if (deflateMask != 0)
        {
            const ModelAnimation *anim = &s_animations[animIndex];
            deflateSkel = SkeletonCache_Get(&customModel, AnimIsFromBank(anim), anim->boneCount);
        }

        for (int m = 0; m < customModel.meshCount; ++m)
        {
            if (m < 32 && (hiddenMeshes & (UINT32_C(1) << m))) continue;
            const Mesh *srcMesh = &customModel.meshes[m];
            if (pruneSmallShadowSubmeshes && srcMesh->vertexCount < 5000)
                continue;
            int matIdx = customModel.meshMaterial ? customModel.meshMaterial[m] : 0;
            if (matIdx < 0 || matIdx >= customModel.materialCount || !customModel.materials)
                continue;

            Mesh drawMesh = *srcMesh;
            if (deflateMask != 0 && deflateSkel != NULL &&
                srcMesh->vertices && srcMesh->boneWeights && srcMesh->boneIndices && srcMesh->vertexCount > 0)
            {
                unsigned int deflatedVao = DeflatedMeshCache_GetGpuVao(
                    customModel, srcMesh, deflateSkel->deflateFlags,
                    deflateSkel->armY, deflateSkel->armZ, deflateMask);
                if (deflatedVao > 0)
                    drawMesh.vaoId = deflatedVao;
            }

            Material drawMat = customModel.materials[matIdx];
            drawMat.shader = skinSh;
            if (shadow)
            {
                DrawMesh(drawMesh, drawMat, finalTransform);
            }
            else
            {
                // Material is a shallow copy. The shared maps belong to the
                // original model and may be reused by other tinted characters.
                MaterialMap maps[12];
                memcpy(maps, drawMat.maps, sizeof(maps));
                drawMat.maps = maps;
                Color effTint = tint;
                const int firstMatIdx = (customModel.meshCount > 0 && customModel.meshMaterial)
                                            ? customModel.meshMaterial[0] : 0;
                if (overrides && overrides->headMaterialProfile)
                {
                    if (matIdx == firstMatIdx) {
                        effTint = ColorTint(tint, overrides->tintOnlyFirstMat ? overrides->mat0Tint : WHITE);
                        SurfaceMaterial_SetSpecParams(0.14f, 22.0f);
                        SurfaceMaterial_SetSSSExt(0.52f, 2.4f, (Color){ 235, 118, 92, 255 }, 0.35f);
                        SurfaceMaterial_ClearAlphaCutoff();
                    } else if (matIdx == firstMatIdx + 1) {
                        effTint = WHITE;
                        SurfaceMaterial_SetSpecParams(0.95f, 180.0f);
                        SurfaceMaterial_ClearSSS();
                        SurfaceMaterial_ClearAlphaCutoff();
                    } else {
                        effTint = WHITE;
                        SurfaceMaterial_SetSpecParams(0.10f, 18.0f);
                        SurfaceMaterial_ClearSSS();
                        SurfaceMaterial_SetAlphaCutoff(0.45f);
                    }
                }
                else if (overrides && overrides->tintOnlyFirstMat && matIdx == firstMatIdx)
                {
                    effTint = ColorTint(effTint, overrides->mat0Tint);
                }
                if (overrides && overrides->diffuseTexOverride.id != 0 &&
                    (overrides->diffuseMatIdx < 0 || overrides->diffuseMatIdx == matIdx))
                    maps[MATERIAL_MAP_DIFFUSE].texture = overrides->diffuseTexOverride;
                maps[MATERIAL_MAP_DIFFUSE].color = ColorTint(maps[MATERIAL_MAP_DIFFUSE].color, effTint);
                DrawMesh(drawMesh, drawMat, finalTransform);
            }
        }

        if (!shadow && overrides && overrides->headMaterialProfile)
        {
            SurfaceMaterial_ClearSSS();
            SurfaceMaterial_ClearAlphaCutoff();
            SurfaceMaterial_RestoreSpecDefaults();
        }
        if (shadow)
            rlEnableShader(EnvShadow_GetDepthShader().id);
        return;
    }

    if (shadow && customModel.materialCount > 0 && customModel.materials != NULL)
    {
        Shader depthShader = EnvShadow_GetDepthShader();
        Shader savedStack[16];
        int matCount = customModel.materialCount;
        Shader *savedShaders = savedStack;
        if (matCount > 16)
        {
            if ((size_t)matCount > SIZE_MAX / sizeof(*savedShaders)) return;
            savedShaders = (Shader *)malloc((size_t)matCount * sizeof(*savedShaders));
            if (!savedShaders) return;
        }
        for (int i = 0; i < matCount; i++)
        {
            savedShaders[i] = customModel.materials[i].shader;
            customModel.materials[i].shader = depthShader;
        }
        DrawVisibleModelMeshesEx(customModel, position, yawDegrees, scale, tint, hiddenMeshes, NULL);
        for (int i = 0; i < matCount; i++)
            customModel.materials[i].shader = savedShaders[i];
        if (savedShaders != savedStack) free(savedShaders);
    }
    else
    {
        DrawVisibleModelMeshesEx(customModel, position, yawDegrees, scale, tint, hiddenMeshes, overrides);
    }
}

void CharacterModel_DrawCustomEx(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint, bool deflateTorso, bool deflateLegs)
{
    CharacterModel_DrawCustomInternal(customModel, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, NULL, false, 0, NULL);
}

void CharacterModel_DrawCustomCloth(Model customModel, const CharacterAnimState *state, Vector3 position,
                                    float yawRadians, float scale, Color tint,
                                    const SpringBoneSystem *spring)
{
    CharacterModel_DrawCustomInternal(customModel, state, position, yawRadians, scale, tint,
                                      false, false, spring, false, 0, NULL);
}

void CharacterModel_DrawCustomClothEx(Model customModel, const CharacterAnimState *state, Vector3 position,
                                      float yawRadians, float scale, Color tint,
                                      bool deflateTorso, bool deflateLegs,
                                      const SpringBoneSystem *spring)
{
    CharacterModel_DrawCustomInternal(customModel, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, spring, false, 0, NULL);
}

void CharacterModel_DrawModularPart(Model model, const CharacterAnimState *state, Vector3 position,
                                     float yawRadians, float scale, Color tint, bool deflateTorso,
                                     bool deflateLegs, const SpringBoneSystem *spring, bool privateBuffers)
{
    CharacterModel_DrawCustomInternal(model, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, spring, privateBuffers, 0, NULL);
}

void CharacterModel_DrawModularPartEx(Model model, const CharacterAnimState *state, Vector3 position,
                                       float yawRadians, float scale, Color tint, bool deflateTorso,
                                       bool deflateLegs, const SpringBoneSystem *spring, bool privateBuffers,
                                       const CharacterDrawOverrides *overrides)
{
    CharacterModel_DrawCustomInternal(model, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, spring, privateBuffers, 0, overrides);
}

void CharacterModel_DrawModularBody(Model model, const CharacterAnimState *state, Vector3 position,
                                    float yawRadians, float scale, Color tint, bool deflateTorso,
                                    bool deflateLegs, uint32_t hiddenMeshes, bool privateBuffers)
{
    CharacterModel_DrawCustomInternal(model, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, NULL, privateBuffers, hiddenMeshes, NULL);
}

void CharacterModel_DrawModularBodyEx(Model model, const CharacterAnimState *state, Vector3 position,
                                       float yawRadians, float scale, Color tint, bool deflateTorso,
                                       bool deflateLegs, uint32_t hiddenMeshes, bool privateBuffers,
                                       const CharacterDrawOverrides *overrides)
{
    CharacterModel_DrawCustomInternal(model, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, NULL, privateBuffers, hiddenMeshes, overrides);
}

void CharacterModel_DrawCustom(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint)
{
    CharacterModel_DrawCustomEx(customModel, state, position, yawRadians, scale, tint, false, false);
}

void CharacterModel_Draw(const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint)
{
    ModularInstance *globalInst = Wardrobe_GetGlobalModularInstance();
    if (globalInst && globalInst->active)
    {
        ModularInstance_DrawWithState(globalInst, state, position, yawRadians, scale, tint);
        return;
    }
    CharacterModel_DrawCustom(s_model, state, position, yawRadians, scale, tint);
}

Model CharacterModel_CloneSkinnedModel(Model src)
{
    if (src.meshCount <= 0 || !src.meshes || src.skeleton.boneCount < 0 ||
        (size_t)src.meshCount > SIZE_MAX / sizeof(Mesh)) return (Model){0};

    Model dst = src;
    dst.meshes = (Mesh *)calloc((size_t)src.meshCount, sizeof(Mesh));
    dst.boneMatrices = NULL;
    dst.currentPose = NULL;
    if (!dst.meshes) return (Model){0};
    size_t bones = (size_t)src.skeleton.boneCount;
    if (bones > SIZE_MAX / sizeof(Matrix) || bones > SIZE_MAX / sizeof(Transform)) goto fail;
    if (bones && src.boneMatrices)
    {
        dst.boneMatrices = (Matrix *)malloc(bones * sizeof(Matrix));
        if (!dst.boneMatrices) goto fail;
        memcpy(dst.boneMatrices, src.boneMatrices, bones * sizeof(Matrix));
    }
    if (bones && (src.currentPose || src.skeleton.bindPose))
    {
        dst.currentPose = (Transform *)malloc(bones * sizeof(Transform));
        if (!dst.currentPose) goto fail;
        memcpy(dst.currentPose, src.currentPose ? src.currentPose : src.skeleton.bindPose, bones * sizeof(Transform));
    }
    for (int i = 0; i < src.meshCount; ++i)
    {
        Mesh *m = &dst.meshes[i];
        const Mesh *original = &src.meshes[i];
        *m = *original;
        m->vaoId = 0;
        m->vboId = NULL;
        m->animVertices = NULL;
        m->animNormals = NULL;
        if (m->vertexCount < 0 || (size_t)m->vertexCount > SIZE_MAX / (3 * sizeof(float))) goto fail;
        size_t bytes = (size_t)m->vertexCount * 3 * sizeof(float);
        if (bytes && original->animVertices)
        {
            m->animVertices = (float *)malloc(bytes);
            if (!m->animVertices) goto fail;
            memcpy(m->animVertices, original->vertices ? original->vertices : original->animVertices, bytes);
        }
        if (bytes && original->animNormals)
        {
            m->animNormals = (float *)malloc(bytes);
            if (!m->animNormals) goto fail;
            memcpy(m->animNormals, original->normals ? original->normals : original->animNormals, bytes);
        }
    }
    SkinCache_InvalidateMesh(dst.meshes);
    for (int i = 0; i < src.meshCount; ++i)
    {
        if (dst.meshes[i].vertexCount > 0)
            UploadMesh(&dst.meshes[i], true);
    }
    return dst;
fail:
    // No GPU uploads have happened; only free memory owned by this clone.
    for (int i = 0; i < src.meshCount; ++i)
    {
        free(dst.meshes[i].animVertices);
        free(dst.meshes[i].animNormals);
    }
    free(dst.meshes);
    free(dst.boneMatrices);
    free(dst.currentPose);
    return (Model){0};
}

void CharacterModel_UnloadSkinnedClone(Model *m)
{
    if (!m || m->meshCount <= 0 || !m->meshes) return;
    SkinCache_InvalidateMesh(m->meshes);
    DeflatedMeshCache_Clear(m->meshes);
    BindBoundsCache_Clear(m->meshes);
    for (int i = 0; i < m->meshCount; ++i)
    {
        Mesh *mesh = &m->meshes[i];
        if (mesh->vaoId > 0) rlUnloadVertexArray(mesh->vaoId);
        if (mesh->vboId)
        {
            // Retain the original backend's seven-buffer contract until rlgl is reviewed.
            for (int b = 0; b < 7; ++b)
                if (mesh->vboId[b] > 0) rlUnloadVertexBuffer(mesh->vboId[b]);
            RL_FREE(mesh->vboId);
        }
        free(mesh->animVertices);
        free(mesh->animNormals);
    }
    free(m->meshes);
    free(m->boneMatrices);
    free(m->currentPose);
    *m = (Model){0};
}

Model CharacterModel_GetModel(void)
{
    return s_model;
}

MeshAdjacency *CharacterModel_GetAdjacency(void)
{
    if (!s_charAdjacencyBuilt && s_loaded)
    {
        if (s_model.meshCount > 0 && s_model.meshes != NULL)
        {
            MeshAdjacency_Build(&s_charAdjacency, s_model.meshes[0]);
            s_charAdjacencyBuilt = true;
        }
    }
    return s_charAdjacencyBuilt ? &s_charAdjacency : NULL;
}

bool CharacterModel_EvalSkinnedVertex(Model model, int meshIndex, int vertIndex, Vector3 *outPos)
{
    if (!outPos || !model.meshes || meshIndex < 0 || meshIndex >= model.meshCount)
        return false;
    const Mesh *mesh = &model.meshes[meshIndex];
    if (vertIndex < 0 || vertIndex >= mesh->vertexCount)
        return false;

    if (CharacterModel_IsGpuSkinningEnabled() &&
        model.boneMatrices != NULL && model.skeleton.boneCount > 0 &&
        mesh->vertices != NULL && mesh->boneIndices != NULL && mesh->boneWeights != NULL)
    {
        const float px = mesh->vertices[vertIndex * 3 + 0];
        const float py = mesh->vertices[vertIndex * 3 + 1];
        const float pz = mesh->vertices[vertIndex * 3 + 2];
        const unsigned char *ids = &mesh->boneIndices[vertIndex * 4];
        const float *wts = &mesh->boneWeights[vertIndex * 4];
        const float wSum = wts[0] + wts[1] + wts[2] + wts[3];
        if (wSum > 0.0001f)
        {
            const float invSum = 1.0f / wSum;
            float rx = 0.0f, ry = 0.0f, rz = 0.0f;
            const int maxBone = model.skeleton.boneCount - 1;
            for (int k = 0; k < 4; ++k)
            {
                const float w = wts[k] * invSum;
                if (w <= 0.0f) continue;
                int bi = (int)ids[k];
                if (bi < 0) bi = 0;
                if (bi > maxBone) bi = maxBone;
                const Matrix bm = model.boneMatrices[bi];
                rx += (bm.m0 * px + bm.m4 * py + bm.m8 * pz + bm.m12) * w;
                ry += (bm.m1 * px + bm.m5 * py + bm.m9 * pz + bm.m13) * w;
                rz += (bm.m2 * px + bm.m6 * py + bm.m10 * pz + bm.m14) * w;
            }
            *outPos = (Vector3){rx, ry, rz};
            return true;
        }
        *outPos = (Vector3){px, py, pz};
        return true;
    }

    const float *vBuf = (mesh->animVertices != NULL) ? mesh->animVertices : mesh->vertices;
    if (!vBuf) return false;
    *outPos = (Vector3){vBuf[vertIndex * 3 + 0], vBuf[vertIndex * 3 + 1], vBuf[vertIndex * 3 + 2]};
    return true;
}

bool CharacterModel_SampleSurfacePoint(Vector3 position, float yawRadians, float scale,
                                       Vector3 *outWorldPos, Vector3 *outWorldNormal)
{
    if (!s_loaded || s_model.meshCount <= 0 || !s_model.meshes || (!outWorldPos && !outWorldNormal))
        return false;

    int meshIdx = (s_model.meshCount == 1) ? 0 : GetRandomValue(0, s_model.meshCount - 1);
    Mesh mesh = s_model.meshes[meshIdx];
    if (mesh.vertexCount <= 0 || mesh.vertexCount > INT_MAX / 3)
        return false;

    const float *vBuf = (mesh.animVertices != NULL) ? mesh.animVertices : mesh.vertices;
    const float *nBuf = (mesh.animNormals != NULL) ? mesh.animNormals : mesh.normals;
    if (!vBuf)
        return false;

    Vector3 localPos = {0};
    Vector3 localNorm = (Vector3){0.0f, 1.0f, 0.0f};

    if (mesh.indices != NULL && mesh.triangleCount > 0 && mesh.triangleCount <= INT_MAX / 3)
    {
        int tri = GetRandomValue(0, mesh.triangleCount - 1);
        int i0 = mesh.indices[tri * 3 + 0];
        int i1 = mesh.indices[tri * 3 + 1];
        int i2 = mesh.indices[tri * 3 + 2];
        if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= mesh.vertexCount || i1 >= mesh.vertexCount || i2 >= mesh.vertexCount)
            return false;

        float r1 = (float)GetRandomValue(0, 10000) * 0.0001f;
        float r2 = (float)GetRandomValue(0, 10000) * 0.0001f;
        if (r1 + r2 > 1.0f)
        {
            r1 = 1.0f - r1;
            r2 = 1.0f - r2;
        }
        float r3 = 1.0f - r1 - r2;

        if (outWorldPos)
        {
            Vector3 p0 = {0}, p1 = {0}, p2 = {0};
            if (!CharacterModel_EvalSkinnedVertex(s_model, meshIdx, i0, &p0) ||
                !CharacterModel_EvalSkinnedVertex(s_model, meshIdx, i1, &p1) ||
                !CharacterModel_EvalSkinnedVertex(s_model, meshIdx, i2, &p2))
                return false;
            localPos.x = r1 * p0.x + r2 * p1.x + r3 * p2.x;
            localPos.y = r1 * p0.y + r2 * p1.y + r3 * p2.y;
            localPos.z = r1 * p0.z + r2 * p1.z + r3 * p2.z;
        }

        if (outWorldNormal && nBuf)
        {
            localNorm.x = r1 * nBuf[i0 * 3 + 0] + r2 * nBuf[i1 * 3 + 0] + r3 * nBuf[i2 * 3 + 0];
            localNorm.y = r1 * nBuf[i0 * 3 + 1] + r2 * nBuf[i1 * 3 + 1] + r3 * nBuf[i2 * 3 + 1];
            localNorm.z = r1 * nBuf[i0 * 3 + 2] + r2 * nBuf[i1 * 3 + 2] + r3 * nBuf[i2 * 3 + 2];
        }
    }
    else
    {
        int vIdx = GetRandomValue(0, mesh.vertexCount - 1);
        if (outWorldPos)
        {
            if (!CharacterModel_EvalSkinnedVertex(s_model, meshIdx, vIdx, &localPos))
                return false;
        }
        if (outWorldNormal && nBuf)
        {
            localNorm.x = nBuf[vIdx * 3 + 0];
            localNorm.y = nBuf[vIdx * 3 + 1];
            localNorm.z = nBuf[vIdx * 3 + 2];
        }
    }

    float c = (yawRadians == 0.0f) ? 1.0f : cosf(yawRadians);
    float s = (yawRadians == 0.0f) ? 0.0f : sinf(yawRadians);

    if (outWorldPos)
    {
        float sx = localPos.x * scale;
        float sy = localPos.y * scale;
        float sz = localPos.z * scale;
        outWorldPos->x = sx * c + sz * s + position.x;
        outWorldPos->y = sy + position.y;
        outWorldPos->z = -sx * s + sz * c + position.z;
    }

    if (outWorldNormal)
    {
        Vector3 rotatedNorm = {
            localNorm.x * c + localNorm.z * s,
            localNorm.y,
            -localNorm.x * s + localNorm.z * c
        };
        float rnLenSq = rotatedNorm.x * rotatedNorm.x + rotatedNorm.y * rotatedNorm.y + rotatedNorm.z * rotatedNorm.z;
        if (isfinite(rnLenSq) && rnLenSq > 1e-6f)
        {
            float invLen = 1.0f / sqrtf(rnLenSq);
            rotatedNorm.x *= invLen;
            rotatedNorm.y *= invLen;
            rotatedNorm.z *= invLen;
        }
        else
        {
            rotatedNorm = (Vector3){0.0f, 1.0f, 0.0f};
        }
        *outWorldNormal = rotatedNorm;
    }

    return true;
}

static bool SampleBoneTransformFromState(const CharacterAnimState *state, int animIdx,
                                         const char *boneName, int hintIdx, Transform *outT)
{
    if (animIdx < 0 || animIdx >= s_animCount) return false;
    const ModelAnimation *anim = &s_animations[animIdx];
    if (!anim->keyframePoses || anim->keyframeCount <= 0) return false;

    int frame = state ? state->frame : 0;
    if (frame < 0 || frame >= anim->keyframeCount) return false;

    int animBoneIdx = FindAnimBoneIndexByName(anim, boneName, hintIdx);
    if (animBoneIdx < 0 || !anim->keyframePoses[frame]) return false;

    int nextFrame = frame + 1;
    if (nextFrame >= anim->keyframeCount)
        nextFrame = (state && state->oneShotActive) ? frame : 0;
    if (!anim->keyframePoses[nextFrame])
        nextFrame = frame;

    float blend = state ? state->frameTimer : 0.0f;
    if (!isfinite(blend) || blend < 0.0f) blend = 0.0f;
    if (blend > 1.0f) blend = 1.0f;

    Transform t = anim->keyframePoses[frame][animBoneIdx];
    if (blend > 0.0f && nextFrame != frame)
    {
        const Transform t1 = anim->keyframePoses[nextFrame][animBoneIdx];
        t.translation = Vector3Lerp(t.translation, t1.translation, blend);
        t.rotation = QuaternionSlerp(t.rotation, t1.rotation, blend);
        t.scale = Vector3Lerp(t.scale, t1.scale, blend);
    }

    if (state && state->prevAnimIndex >= 0 && state->prevAnimIndex < s_animCount &&
        state->blendDuration > 0.0f && state->blendTimer < state->blendDuration)
    {
        const ModelAnimation *pa = &s_animations[state->prevAnimIndex];
        int pBoneIdx = FindAnimBoneIndexByName(pa, boneName, hintIdx);
        int pf = (state->prevFrame >= 0 && state->prevFrame < pa->keyframeCount) ? state->prevFrame : 0;
        if (pBoneIdx >= 0 && pa->keyframeCount > 0 && pa->keyframePoses != NULL && pa->keyframePoses[pf])
        {
            float u = Clamp(state->blendTimer / state->blendDuration, 0.0f, 1.0f);
            float crossAlpha = u * u * (3.0f - 2.0f * u); // cubic smoothstep cross-fade
            const Transform tp = pa->keyframePoses[pf][pBoneIdx];
            t.translation = Vector3Lerp(tp.translation, t.translation, crossAlpha);
            t.rotation = QuaternionSlerp(tp.rotation, t.rotation, crossAlpha);
            t.scale = Vector3Lerp(tp.scale, t.scale, crossAlpha);
        }
    }

    t.rotation = QuaternionNormalizeSafe(t.rotation);
    *outT = t;
    return true;
}

bool CharacterModel_GetBoneTransform(const char *boneName, const CharacterAnimState *state, Matrix *outBoneMatrix)
{
    if (!s_loaded || !boneName || !*boneName || !outBoneMatrix ||
        s_model.skeleton.boneCount <= 0 || !s_model.skeleton.bones)
        return false;

    int boneIdx = -1;
    if (s_modelBoneHashValid)
    {
        boneIdx = BoneHash_LookupModel(boneName);
    }
    else
    {
        for (int i = 0; i < s_model.skeleton.boneCount; i++)
        {
            if (strcmp(s_model.skeleton.bones[i].name, boneName) == 0)
            {
                boneIdx = i;
                break;
            }
        }
    }
    if (boneIdx < 0)
        return false;

    int animIdx = state ? state->activeAnimIndex : -1;
    Transform t;
    if (SampleBoneTransformFromState(state, animIdx, boneName, boneIdx, &t))
    {
        *outBoneMatrix = TrsToMatrix(t.translation, t.rotation, t.scale);
        return true;
    }

    // If the queried bone is not directly animated (e.g. finger or weapon socket in a 20-bone clip),
    // rigidly inherit from the nearest animated ancestor instead of reading stale s_model.currentPose.
    if (animIdx >= 0 && animIdx < s_animCount && s_model.skeleton.bindPose != NULL)
    {
        int cur = s_model.skeleton.bones[boneIdx].parent;
        int steps = 0;
        while (cur >= 0 && cur < s_model.skeleton.boneCount && steps < s_model.skeleton.boneCount)
        {
            Transform ancT;
            if (SampleBoneTransformFromState(state, animIdx, s_model.skeleton.bones[cur].name, cur, &ancT))
            {
                Transform ancBind = s_model.skeleton.bindPose[cur];
                if (IsValidScale(ancBind.scale))
                {
                    Matrix ancPose = TrsToMatrix(ancT.translation, ancT.rotation, ancT.scale);
                    Matrix ancInvBind = TrsToInverseMatrix(ancBind.translation,
                                                           QuaternionNormalizeSafe(ancBind.rotation),
                                                           ancBind.scale);
                    Matrix skinMat = AffineMultiply(ancInvBind, ancPose);
                    Matrix childBind = BindPoseMatrixOf(&s_model, boneIdx);
                    *outBoneMatrix = AffineMultiply(childBind, skinMat);
                    return true;
                }
                break;
            }
            int nextParent = s_model.skeleton.bones[cur].parent;
            if (nextParent == cur) break;
            cur = nextParent;
            ++steps;
        }
    }

    if (s_model.skeleton.bindPose != NULL)
    {
        t = s_model.skeleton.bindPose[boneIdx];
    }
    else if (s_model.currentPose != NULL)
    {
        t = s_model.currentPose[boneIdx];
    }
    else
    {
        return false;
    }

    *outBoneMatrix = TrsToMatrix(t.translation, QuaternionNormalizeSafe(t.rotation), t.scale);
    return true;
}

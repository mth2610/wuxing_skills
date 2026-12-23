// character/spring_bone.c
// Lightweight Bone-Driven Secondary Motion / Spring Bone Physics for Wuxia Garments

#include "spring_bone.h"
#include "character_model.h"
#include "raymath.h"
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <limits.h>

#define SPRING_MAX_SKELETON_BONES 128
#define SPRING_MAX_CHAR_SPEED 22.0f

// Render/simulation-thread only, like the character skin cache.
static unsigned int s_poseStamp = 0;

static inline void TouchPose(SpringBoneSystem *sys)
{
    if (++s_poseStamp == 0u)
        ++s_poseStamp;
    sys->stamp = s_poseStamp;
}

static inline bool FiniteVec(Vector3 v)
{
    return isfinite(v.x) && isfinite(v.y) && isfinite(v.z);
}

static inline Vector3 UnitOr(Vector3 v, Vector3 fallback)
{
    float d = v.x * v.x + v.y * v.y + v.z * v.z;
    if (isfinite(d) && d > 1e-12f)
    {
        float inv = 1.0f / sqrtf(d);
        return (Vector3){v.x * inv, v.y * inv, v.z * inv};
    }
    return fallback;
}

static inline bool ValidSystem(const SpringBoneSystem *sys)
{
    return sys && sys->boneCount >= 0 && sys->boneCount <= SPRING_BONE_MAX &&
           sys->colliderCount >= 0 && sys->colliderCount <= SPRING_COLLIDER_MAX;
}

static inline bool ValidName(const char *s, size_t cap)
{
    return s && *s && strlen(s) < cap;
}

static inline void CopyNameBounded(char *dst, size_t dstCap, const char *src)
{
    if (!dst || dstCap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    size_t i = 0;
    for (; i + 1 < dstCap && src[i] != '\0'; ++i)
        dst[i] = src[i];
    dst[i] = '\0';
}

// -----------------------------------------------------------------------------
// Fast FNV-1a Hashing & O(1) Name Lookup
// -----------------------------------------------------------------------------

static inline uint32_t HashName(const char *s)
{
    if (!s || !*s) return 0u;
    uint32_t h = 2166136261u;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p)
    {
        h ^= (uint32_t)(*p);
        h *= 16777619u;
    }
    return h ? h : 1u;
}

static void RebuildNameHash(SpringBoneSystem *sys)
{
    memset(sys->nameHashTable, -1, sizeof(sys->nameHashTable));
    for (int i = 0; i < sys->boneCount; ++i)
    {
        SpringBone *b = &sys->bones[i];
        uint32_t h = HashName(b->name);
        b->nameHash = h;
        b->parentBoneHash = HashName(b->parentBone);
        if (h == 0u) continue;
        uint32_t slot = h & (SPRING_BONE_HASH_SIZE - 1u);
        for (int step = 0; step < SPRING_BONE_HASH_SIZE; ++step)
        {
            uint32_t idx = (slot + (uint32_t)step) & (SPRING_BONE_HASH_SIZE - 1u);
            if (sys->nameHashTable[idx] < 0)
            {
                sys->nameHashTable[idx] = (int8_t)i;
                break;
            }
        }
    }
    sys->hashBuilt = true;
}

static void InsertBoneHash(SpringBoneSystem *sys, int boneIdx)
{
    if (!sys->hashBuilt)
    {
        RebuildNameHash(sys);
        return;
    }
    SpringBone *b = &sys->bones[boneIdx];
    uint32_t h = HashName(b->name);
    b->nameHash = h;
    b->parentBoneHash = HashName(b->parentBone);
    if (h == 0u) return;
    uint32_t slot = h & (SPRING_BONE_HASH_SIZE - 1u);
    for (int step = 0; step < SPRING_BONE_HASH_SIZE; ++step)
    {
        uint32_t idx = (slot + (uint32_t)step) & (SPRING_BONE_HASH_SIZE - 1u);
        if (sys->nameHashTable[idx] < 0)
        {
            sys->nameHashTable[idx] = (int8_t)boneIdx;
            return;
        }
    }
}

static inline int FindBoneIndex(const SpringBoneSystem *sys, const char *boneName)
{
    if (!boneName || !boneName[0] || sys->boneCount <= 0)
        return -1;

    if (sys->hashBuilt)
    {
        uint32_t h = HashName(boneName);
        uint32_t slot = h & (SPRING_BONE_HASH_SIZE - 1u);
        for (int step = 0; step < SPRING_BONE_HASH_SIZE; ++step)
        {
            int8_t bi = sys->nameHashTable[(slot + (uint32_t)step) & (SPRING_BONE_HASH_SIZE - 1u)];
            if (bi < 0) return -1;
            if (bi < sys->boneCount &&
                sys->bones[bi].nameHash == h &&
                strcmp(sys->bones[bi].name, boneName) == 0)
            {
                return (int)bi;
            }
        }
        return -1;
    }

    char c0 = boneName[0];
    for (int i = 0; i < sys->boneCount; ++i)
    {
        if (sys->bones[i].name[0] == c0 && strcmp(sys->bones[i].name, boneName) == 0)
            return i;
    }
    return -1;
}

// -----------------------------------------------------------------------------
// Fast Math Helpers (Column-Vector Convention Matching Raylib)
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
        Vector3 axis = Vector3CrossProduct((Vector3){1.0f, 0.0f, 0.0f}, from);
        if (Vector3LengthSqr(axis) < 1e-6f)
            axis = Vector3CrossProduct((Vector3){0.0f, 1.0f, 0.0f}, from);
        axis = UnitOr(axis, (Vector3){1.0f, 0.0f, 0.0f});
        return (Quaternion){axis.x, axis.y, axis.z, 0.0f};
    }
    Vector3 cross = Vector3CrossProduct(from, to);
    return QuaternionNormalizeSafe((Quaternion){cross.x, cross.y, cross.z, 1.0f + dot});
}

static inline Matrix TrsToMatrix(Vector3 t, Quaternion q, Vector3 s)
{
    q = QuaternionNormalizeSafe(q);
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

static inline Matrix BindWorldMatrix(const Model *model, int boneIndex)
{
    if (!model || !model->skeleton.bones || !model->skeleton.bindPose)
        return MatrixIdentity();
    if (boneIndex < 0 || boneIndex >= model->skeleton.boneCount)
        return MatrixIdentity();
    const Transform bp = model->skeleton.bindPose[boneIndex];
    return TrsToMatrix(bp.translation, bp.rotation, bp.scale);
}

static inline Matrix SafeInvert3x3Linear(Matrix mat)
{
    float c00 =  (mat.m5 * mat.m10 - mat.m9 * mat.m6);
    float c10 = -(mat.m4 * mat.m10 - mat.m8 * mat.m6);
    float c20 =  (mat.m4 * mat.m9  - mat.m8 * mat.m5);

    float c01 = -(mat.m1 * mat.m10 - mat.m9 * mat.m2);
    float c11 =  (mat.m0 * mat.m10 - mat.m8 * mat.m2);
    float c21 = -(mat.m0 * mat.m9  - mat.m8 * mat.m1);

    float c02 =  (mat.m1 * mat.m6  - mat.m5 * mat.m2);
    float c12 = -(mat.m0 * mat.m6  - mat.m4 * mat.m2);
    float c22 =  (mat.m0 * mat.m5  - mat.m4 * mat.m1);

    float det = mat.m0 * c00 + mat.m1 * c10 + mat.m2 * c20;
    if (!isfinite(det) || fabsf(det) < 1e-12f)
        return MatrixIdentity();

    float inv = 1.0f / det;
    Matrix r = MatrixIdentity();
    r.m0 = c00 * inv; r.m4 = c10 * inv; r.m8  = c20 * inv;
    r.m1 = c01 * inv; r.m5 = c11 * inv; r.m9  = c21 * inv;
    r.m2 = c02 * inv; r.m6 = c12 * inv; r.m10 = c22 * inv;
    return r;
}

static inline Matrix BindInverseRotation(const Model *model, int boneIndex)
{
    if (!model || !model->skeleton.bindPose || boneIndex < 0 || boneIndex >= model->skeleton.boneCount)
        return MatrixIdentity();
    const Transform bp = model->skeleton.bindPose[boneIndex];
    if (isfinite(bp.scale.x) && isfinite(bp.scale.y) && isfinite(bp.scale.z) &&
        fabsf(bp.scale.x) >= 1e-8f && fabsf(bp.scale.y) >= 1e-8f && fabsf(bp.scale.z) >= 1e-8f)
    {
        Quaternion q = QuaternionNormalizeSafe(bp.rotation);
        float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;

        float invSx = 1.0f / bp.scale.x;
        float invSy = 1.0f / bp.scale.y;
        float invSz = 1.0f / bp.scale.z;

        Matrix m = MatrixIdentity();
        m.m0 = (1.0f - 2.0f * (yy + zz)) * invSx;
        m.m4 = (2.0f * (xy + wz)) * invSx;
        m.m8 = (2.0f * (xz - wy)) * invSx;

        m.m1 = (2.0f * (xy - wz)) * invSy;
        m.m5 = (1.0f - 2.0f * (xx + zz)) * invSy;
        m.m9 = (2.0f * (yz + wx)) * invSy;

        m.m2  = (2.0f * (xz + wy)) * invSz;
        m.m6  = (2.0f * (yz - wx)) * invSz;
        m.m10 = (1.0f - 2.0f * (xx + yy)) * invSz;
        return m;
    }
    return SafeInvert3x3Linear(BindWorldMatrix(model, boneIndex));
}

// Direction of the bone's local +Y axis (the axis glTF bones and every rig in
// this project point along) expressed in the given matrix' space.
static inline Vector3 MatrixAxisY(Matrix mat)
{
    return UnitOr((Vector3){mat.m4, mat.m5, mat.m6}, (Vector3){0.0f, -1.0f, 0.0f});
}

// Rotates a direction by the upper-left 3x3 linear part of `mat`.
static inline Vector3 RotateDirByMatrix(Vector3 dir, Matrix mat)
{
    Vector3 out = {
        dir.x * mat.m0 + dir.y * mat.m4 + dir.z * mat.m8,
        dir.x * mat.m1 + dir.y * mat.m5 + dir.z * mat.m9,
        dir.x * mat.m2 + dir.y * mat.m6 + dir.z * mat.m10
    };
    return UnitOr(out, dir);
}

static inline bool NameStartsWith(const char *name, const char *prefix)
{
    if (!name || !prefix)
        return false;
    while (*prefix)
    {
        if (*name++ != *prefix++)
            return false;
    }
    return true;
}

static inline void RefreshBoneLimitCache(SpringBone *b)
{
    float deg = isfinite(b->maxAngleDeg) ? Clamp(b->maxAngleDeg, 0.0f, 180.0f) : 48.0f;
    float rad = deg * DEG2RAD;
    b->cachedMaxAngleDeg = b->maxAngleDeg;
    b->cosLimit = cosf(rad);
    b->sinLimit = sinf(rad);
}

static void SpringBone_TopologicalSort(SpringBoneSystem *sys);

static bool IsSkirtPanel(const SpringBone *bone)
{
    return strstr(bone->name, "skirt") || strstr(bone->name, "hem") || strstr(bone->name, "robe");
}

static void TuneByName(SpringBone *b)
{
    if (!b)
        return;
    if (strstr(b->name, "sleeve"))
    {
        b->stiffness = 0.52f;
        b->damping = 0.85f;
        b->gravityFactor = 0.45f;
        b->windInfluence = 0.40f;
        b->maxAngleDeg = 24.0f;
        b->boneRadius = 0.024f;
        b->isSleeve = true;
    }
    else if (strstr(b->name, "ribbon"))
    {
        b->stiffness = 0.13f;
        b->damping = 0.84f;
        b->gravityFactor = 0.60f;
        b->windInfluence = 1.00f;
        b->maxAngleDeg = 62.0f;
        b->boneRadius = 0.014f;
        b->isSleeve = false;
    }
    else if (strstr(b->name, "hair"))
    {
        b->stiffness = 0.56f;
        b->damping = 0.90f;
        b->gravityFactor = 0.38f;
        b->windInfluence = 0.22f;
        b->maxAngleDeg = 16.0f;
        b->boneRadius = 0.018f;
        b->isSleeve = false;
    }
    else if (IsSkirtPanel(b))
    {
        b->stiffness = 0.26f;
        b->damping = 0.88f;
        b->gravityFactor = 0.78f;
        b->windInfluence = 0.65f;
        b->maxAngleDeg = 44.0f;
        b->boneRadius = 0.032f;
        b->isSleeve = false;
    }
    else
    {
        b->stiffness = 0.22f;
        b->damping = 0.86f;
        b->gravityFactor = 0.80f;
        b->windInfluence = 0.60f;
        b->maxAngleDeg = 50.0f;
        b->boneRadius = 0.022f;
        b->isSleeve = false;
    }
    // Segments further down a chain are lighter: less pull, more flutter.
    if (b->parentSpring >= 0)
    {
        b->stiffness *= 0.75f;
        b->damping *= 0.98f;
        b->windInfluence = Clamp(b->windInfluence + 0.20f, 0.0f, 1.0f);
        b->maxAngleDeg += 8.0f;
    }
    RefreshBoneLimitCache(b);
}

// -----------------------------------------------------------------------------
// Lifecycle
// -----------------------------------------------------------------------------

void SpringBone_Init(SpringBoneSystem *sys)
{
    if (!sys)
        return;
    memset(sys, 0, sizeof(SpringBoneSystem));
    memset(sys->nameHashTable, -1, sizeof(sys->nameHashTable));
    sys->hashBuilt = true;
    sys->prevCharScale = 1.0f;
    sys->hasPrevPose = false;
    sys->initialized = false;
    TouchPose(sys);
}

void SpringBone_AddDefaultColliders(SpringBoneSystem *sys)
{
    if (!sys)
        return;
    if (sys->colliderCount > 0)
        return;

    // Hông, Đùi & Đầu gối/Ống chân (Mixamo UpLeg/Leg có +Y hướng xuống dọc theo chân, -Z hướng ra trước)
    SpringBone_AddCollider(sys, "mixamorig:Hips", (Vector3){0.0f, -0.02f, 0.00f}, 0.165f);
    SpringBone_AddCollider(sys, "mixamorig:LeftUpLeg", (Vector3){0.0f, 0.14f, -0.01f}, 0.125f);
    SpringBone_AddCollider(sys, "mixamorig:RightUpLeg", (Vector3){0.0f, 0.14f, -0.01f}, 0.125f);
    SpringBone_AddCollider(sys, "mixamorig:LeftUpLeg", (Vector3){0.0f, 0.30f, -0.01f}, 0.115f);
    SpringBone_AddCollider(sys, "mixamorig:RightUpLeg", (Vector3){0.0f, 0.30f, -0.01f}, 0.115f);
    SpringBone_AddCollider(sys, "mixamorig:LeftLeg", (Vector3){0.0f, 0.14f, 0.00f}, 0.105f);
    SpringBone_AddCollider(sys, "mixamorig:RightLeg", (Vector3){0.0f, 0.14f, 0.00f}, 0.105f);

    // Toàn bộ Cánh tay & Cẳng tay (Mixamo Arm/ForeArm có +Y hướng dọc ra bàn tay)
    SpringBone_AddCollider(sys, "mixamorig:LeftArm", (Vector3){0.0f, 0.13f, 0.00f}, 0.090f);
    SpringBone_AddCollider(sys, "mixamorig:RightArm", (Vector3){0.0f, 0.13f, 0.00f}, 0.090f);
    SpringBone_AddCollider(sys, "mixamorig:LeftForeArm", (Vector3){0.0f, 0.05f, 0.00f}, 0.088f);
    SpringBone_AddCollider(sys, "mixamorig:RightForeArm", (Vector3){0.0f, 0.05f, 0.00f}, 0.088f);
    SpringBone_AddCollider(sys, "mixamorig:LeftForeArm", (Vector3){0.0f, 0.18f, 0.00f}, 0.085f);
    SpringBone_AddCollider(sys, "mixamorig:RightForeArm", (Vector3){0.0f, 0.18f, 0.00f}, 0.085f);

    // Ngực, Thân trên & Cổ (bán kính bám sát lưng áo, không đẩy lệch tóc sang một bên)
    SpringBone_AddCollider(sys, "mixamorig:Spine1", (Vector3){0.0f, 0.04f, 0.00f}, 0.135f);
    SpringBone_AddCollider(sys, "mixamorig:Spine2", (Vector3){0.0f, 0.05f, 0.005f}, 0.138f);
    SpringBone_AddCollider(sys, "mixamorig:Spine2", (Vector3){0.0f, 0.11f, 0.000f}, 0.125f);
    SpringBone_AddCollider(sys, "mixamorig:Neck",   (Vector3){0.0f, 0.01f, 0.005f}, 0.072f);
}

void SpringBone_FitTrouserColliders(SpringBoneSystem *sys, const Model *trousers)
{
    if (!ValidSystem(sys) || !trousers || !trousers->skeleton.bones || !trousers->skeleton.bindPose) return;
    bool hasSkirt = false;
    for (int b = 0; b < sys->boneCount && !hasSkirt; ++b) hasSkirt = IsSkirtPanel(&sys->bones[b]);
    if (!hasSkirt) return;

    for (int c = 0; c < sys->colliderCount; ++c)
    {
        SpringCollider *collider = &sys->colliders[c];
        const char *name = collider->boneName;
        bool left = strstr(name, "Left") != NULL;
        bool thigh = strstr(name, "UpLeg") != NULL;
        if (!thigh && strcmp(name, "mixamorig:LeftLeg") != 0 && strcmp(name, "mixamorig:RightLeg") != 0)
            continue;

        int joint = 0;
        while (joint < trousers->skeleton.boneCount && strcmp(trousers->skeleton.bones[joint].name, name) != 0)
            ++joint;
        if (joint == trousers->skeleton.boneCount) continue;

        Matrix bind = BindWorldMatrix(trousers, joint);
        Matrix toLocal = MatrixInvert(bind);
        const float halfLength = 0.115f;
        float radius = collider->radius;
        for (int m = 0; m < trousers->meshCount; ++m)
        {
            const Mesh *mesh = &trousers->meshes[m];
            if (!mesh->vertices || mesh->vertexCount > INT_MAX/3) continue;
            for (int i = 0; i < mesh->vertexCount; ++i)
            {
                const float *v = &mesh->vertices[3*i];
                if ((left && v[0] < 0.0f) || (!left && v[0] > 0.0f)) continue;
                Vector3 local = Vector3Transform((Vector3){v[0], v[1], v[2]}, toLocal);
                if (!FiniteVec(local) || fabsf(local.y - collider->localOffset.y) > halfLength) continue;
                float x = local.x - collider->localOffset.x;
                float z = local.z - collider->localOffset.z;
                radius = fmaxf(radius, sqrtf(x*x + z*z) + 0.020f);
            }
        }
        collider->radius = fminf(radius, 0.22f);
        collider->halfLength = halfLength;
        collider->type = SPRING_COLLIDER_CAPSULE;
    }
}

void SpringBone_SetupWuxiaDefaults(SpringBoneSystem *sys)
{
    if (!sys)
        return;
    SpringBone_Init(sys);

    // 1. Skirt Tà Áo
    SpringBone_Add(sys, "cloth_skirt_f_l", "mixamorig:Hips",
                   (Vector3){0.12f, -0.92f, 0.14f}, 0.36f, 0.22f, 0.88f, 0.75f);
    SpringBone_Add(sys, "cloth_skirt_f_r", "mixamorig:Hips",
                   (Vector3){-0.12f, -0.92f, 0.14f}, 0.36f, 0.22f, 0.88f, 0.75f);
    SpringBone_Add(sys, "cloth_skirt_b_l", "mixamorig:Hips",
                   (Vector3){0.12f, -0.94f, -0.12f}, 0.38f, 0.20f, 0.88f, 0.75f);
    SpringBone_Add(sys, "cloth_skirt_b_r", "mixamorig:Hips",
                   (Vector3){-0.12f, -0.94f, -0.12f}, 0.38f, 0.20f, 0.88f, 0.75f);

    // 2. Bell Sleeves Tay Áo Thụng
    SpringBone_Add(sys, "cloth_sleeve_l_01", "mixamorig:LeftForeArm",
                   (Vector3){0.0f, -0.95f, -0.18f}, 0.24f, 0.28f, 0.85f, 0.85f);
    SpringBone_Add(sys, "cloth_sleeve_r_01", "mixamorig:RightForeArm",
                   (Vector3){0.0f, -0.95f, -0.18f}, 0.24f, 0.28f, 0.85f, 0.85f);

    // 3. Waist Ribbons Dải Lụa Thắt Lưng
    SpringBone_Add(sys, "cloth_ribbon_l", "mixamorig:Hips",
                   (Vector3){0.04f, -0.96f, 0.16f}, 0.30f, 0.14f, 0.84f, 0.60f);
    SpringBone_Add(sys, "cloth_ribbon_r", "mixamorig:Hips",
                   (Vector3){-0.04f, -0.96f, 0.16f}, 0.30f, 0.14f, 0.84f, 0.60f);

    // 4. Bodily Collision Spheres
    SpringBone_AddDefaultColliders(sys);

    sys->initialized = true;
}

int SpringBone_Add(SpringBoneSystem *sys, const char *name, const char *parentBone,
                   Vector3 localRestDir, float length, float stiffness, float damping, float gravityFactor)
{
    if (!ValidSystem(sys) || !ValidName(name, sizeof(sys->bones[0].name)) ||
        (parentBone && strlen(parentBone) >= sizeof(sys->bones[0].parentBone)) ||
        !FiniteVec(localRestDir) || !isfinite(length) || !isfinite(stiffness) ||
        !isfinite(damping) || !isfinite(gravityFactor) || sys->boneCount >= SPRING_BONE_MAX)
        return -1;

    if (FindBoneIndex(sys, name) >= 0)
        return -1;

    int idx = sys->boneCount++;
    SpringBone *b = &sys->bones[idx];
    memset(b, 0, sizeof(SpringBone));
    CopyNameBounded(b->name, sizeof(b->name), name);
    CopyNameBounded(b->parentBone, sizeof(b->parentBone), parentBone);

    b->parentSpring = -1;
    b->boneIndex = -1;
    b->localHeadOffset = (Vector3){0.0f, 0.0f, 0.0f};
    b->localRestDir = UnitOr(localRestDir, (Vector3){0.0f, -1.0f, 0.0f});
    b->bindHead = (Vector3){0.0f, 0.0f, 0.0f};
    b->bindDir = b->localRestDir;
    b->modelHeadPos = (Vector3){0.0f, 0.0f, 0.0f};
    b->modelDir = b->localRestDir;
    b->length = (length > 0.02f) ? length : 0.30f;
    b->stiffness = Clamp(stiffness, 0.02f, 0.80f);
    b->damping = Clamp(damping, 0.50f, 0.98f);
    b->gravityFactor = Clamp(gravityFactor, 0.0f, 2.0f);
    b->windInfluence = 0.55f;
    b->maxAngleDeg = 48.0f;
    b->boneRadius = 0.025f;
    b->isSleeve = (strstr(b->name, "sleeve") != NULL);
    b->initialized = false;
    RefreshBoneLimitCache(b);

    InsertBoneHash(sys, idx);
    TouchPose(sys);
    return idx;
}

int SpringBone_AddCollider(SpringBoneSystem *sys, const char *boneName, Vector3 offset, float radius)
{
    if (!ValidSystem(sys) || !ValidName(boneName, sizeof(sys->colliders[0].boneName)) ||
        !FiniteVec(offset) || !isfinite(radius) || sys->colliderCount >= SPRING_COLLIDER_MAX)
        return -1;

    int idx = sys->colliderCount++;
    SpringCollider *c = &sys->colliders[idx];
    memset(c, 0, sizeof(*c));
    c->type = SPRING_COLLIDER_SPHERE;
    CopyNameBounded(c->boneName, sizeof(c->boneName), boneName);
    c->boneNameHash = HashName(c->boneName);
    c->localOffset = offset;
    c->radius = (radius > 0.01f) ? radius : 0.10f;
    c->worldRadius = c->radius;
    c->worldPos = (Vector3){0};
    c->isArmCollider = (strstr(c->boneName, "Arm") != NULL || strstr(c->boneName, "Shoulder") != NULL);

    return idx;
}

int SpringBone_RegisterModelCloth(SpringBoneSystem *sys, const Model *model)
{
    if (!ValidSystem(sys) || !model || !model->skeleton.bones || model->skeleton.boneCount <= 0)
        return 0;
    if (!model->skeleton.bindPose)
        return 0;

    const int boneCount = model->skeleton.boneCount;
    int added = 0;

    int stackMap[SPRING_MAX_SKELETON_BONES];
    if ((size_t)boneCount > SIZE_MAX / sizeof(int)) return 0;
    int *springOfBone = (boneCount <= SPRING_MAX_SKELETON_BONES)
        ? stackMap
        : (int *)malloc((size_t)boneCount * sizeof(int));
    if (!springOfBone) return 0;

    bool needsGeometryMeasure[SPRING_BONE_MAX];
    int anchorOfSpring[SPRING_BONE_MAX];
    for (int i = 0; i < boneCount; i++)
        springOfBone[i] = -1;
    for (int i = 0; i < SPRING_BONE_MAX; i++)
    {
        needsGeometryMeasure[i] = false;
        anchorOfSpring[i] = -1;
    }

    // -------------------------------------------------------------------------
    // Pass 1 — register or claim existing unmeasured default entries.
    // -------------------------------------------------------------------------
    for (int i = 0; i < boneCount; i++)
    {
        const char *name = model->skeleton.bones[i].name;
        if (!memchr(name, 0, sizeof(model->skeleton.bones[i].name)) ||
            !NameStartsWith(name, "cloth"))
            continue;

        int existingIdx = FindBoneIndex(sys, name);
        if (existingIdx >= 0)
        {
            springOfBone[i] = existingIdx;
            // If this came from SetupWuxiaDefaults (boneIndex < 0), re-measure from real rig!
            if (sys->bones[existingIdx].boneIndex < 0)
            {
                sys->bones[existingIdx].boneIndex = i;
                sys->bones[existingIdx].length = 0.0f;
                sys->bones[existingIdx].initialized = false;
                needsGeometryMeasure[existingIdx] = true;
                added++;
            }
            continue;
        }

        if (sys->boneCount >= SPRING_BONE_MAX)
            continue;

        int idx = sys->boneCount++;
        SpringBone *b = &sys->bones[idx];
        memset(b, 0, sizeof(SpringBone));
        CopyNameBounded(b->name, sizeof(b->name), name);
        b->parentSpring = -1;
        b->boneIndex = i;
        b->localRestDir = (Vector3){0.0f, -1.0f, 0.0f};
        b->localHeadOffset = (Vector3){0.0f, 0.0f, 0.0f};
        b->length = 0.0f;
        b->initialized = false;
        springOfBone[i] = idx;
        needsGeometryMeasure[idx] = true;
        InsertBoneHash(sys, idx);
        added++;
    }

    if (added == 0)
    {
        if (sys->boneCount > 0)
            sys->initialized = true;
        if (springOfBone != stackMap) free(springOfBone);
        return 0;
    }

    // -------------------------------------------------------------------------
    // Pass 2 — chain topology, anchor frame, bind direction and segment length.
    // -------------------------------------------------------------------------
    for (int i = 0; i < boneCount; i++)
    {
        int si = springOfBone[i];
        if (si < 0 || si >= sys->boneCount || !needsGeometryMeasure[si])
            continue;

        SpringBone *b = &sys->bones[si];
        if (b->boneIndex != i) continue;
        Matrix bindWorld = BindWorldMatrix(model, i);
        Vector3 head = {bindWorld.m12, bindWorld.m13, bindWorld.m14};
        if (!FiniteVec(head)) head = (Vector3){0};
        b->bindHead = head;

        int root = i;
        for (int guard = 0; guard < boneCount; guard++)
        {
            int p = model->skeleton.bones[root].parent;
            if (p < 0 || p >= boneCount)
                break;
            const char *pName = model->skeleton.bones[p].name;
            if (!memchr(pName, 0, sizeof(model->skeleton.bones[p].name)) ||
                !NameStartsWith(pName, "cloth"))
                break;
            root = p;
        }

        int skeletonParent = model->skeleton.bones[i].parent;
        if (root != i && skeletonParent >= 0 && skeletonParent < boneCount)
            b->parentSpring = springOfBone[skeletonParent];
        else
            b->parentSpring = -1;

        int anchor = model->skeleton.bones[root].parent;
        anchorOfSpring[si] = anchor;
        Matrix bindAnchor = MatrixIdentity();
        if (anchor >= 0 && anchor < boneCount)
        {
            const char *anchorName = model->skeleton.bones[anchor].name;
            if (memchr(anchorName, 0, sizeof(model->skeleton.bones[anchor].name)))
                CopyNameBounded(b->parentBone, sizeof(b->parentBone), anchorName);
            bindAnchor = BindWorldMatrix(model, anchor);
        }

        Matrix invBindAnchor = MatrixInvert(bindAnchor);
        Matrix bindLocal = MatrixMultiply(bindWorld, invBindAnchor);
        b->localHeadOffset = (Vector3){bindLocal.m12, bindLocal.m13, bindLocal.m14};
        if (!FiniteVec(b->localHeadOffset)) b->localHeadOffset = (Vector3){0};

        Vector3 dirModel = (Vector3){0.0f, -1.0f, 0.0f};
        bool haveDir = false;
        for (int c = 0; c < boneCount; c++)
        {
            if (model->skeleton.bones[c].parent != i)
                continue;
            const char *cName = model->skeleton.bones[c].name;
            if (!memchr(cName, 0, sizeof(model->skeleton.bones[c].name)) ||
                !NameStartsWith(cName, "cloth"))
                continue;
            Matrix childWorld = BindWorldMatrix(model, c);
            Vector3 childHead = {childWorld.m12, childWorld.m13, childWorld.m14};
            Vector3 delta = Vector3Subtract(childHead, head);
            float d = Vector3Length(delta);
            if (isfinite(d) && d > 0.005f)
            {
                dirModel = Vector3Scale(delta, 1.0f / d);
                b->length = d;
                haveDir = true;
                break;
            }
        }
        if (!haveDir)
        {
            Vector3 axis = MatrixAxisY(bindWorld);
            if (MatrixAxisY(bindLocal).y > 0.25f) axis = Vector3Scale(axis, -1.0f);
            dirModel = axis;
        }
        b->bindDir = UnitOr(dirModel, (Vector3){0.0f, -1.0f, 0.0f});

        Matrix anchorRotInv = BindInverseRotation(model, anchor);
        b->localRestDir = UnitOr(RotateDirByMatrix(b->bindDir, anchorRotInv), b->bindDir);

        TuneByName(b);
        b->initialized = false;
    }

    // -------------------------------------------------------------------------
    // Pass 3a — single-pass mesh scan to accumulate terminal segment direction.
    // -------------------------------------------------------------------------
    Vector3 accDir[SPRING_BONE_MAX];
    int accCount[SPRING_BONE_MAX];
    bool isTerminalMeasure[SPRING_BONE_MAX];
    bool anyTerminalToScan = false;
    for (int i = 0; i < SPRING_BONE_MAX; i++)
    {
        accDir[i] = (Vector3){0};
        accCount[i] = 0;
        isTerminalMeasure[i] = (i < sys->boneCount && needsGeometryMeasure[i] && sys->bones[i].length <= 0.005f);
        if (isTerminalMeasure[i]) anyTerminalToScan = true;
    }

    if (anyTerminalToScan && model->meshes)
    {
        for (int mi = 0; mi < model->meshCount; mi++)
        {
            const Mesh *mesh = &model->meshes[mi];
            if (!mesh->boneWeights || !mesh->boneIndices || !mesh->vertices || mesh->vertexCount <= 0)
                continue;
            const float *verts = mesh->vertices;
            const float *weights = mesh->boneWeights;
            size_t counter = 0;
            for (int v = 0; v < mesh->vertexCount; v++)
            {
                int dominant = -1;
                float best = 0.0f;
                for (int k = 0; k < 4; k++, counter++)
                {
                    float w = weights[counter];
                    if (w > best)
                    {
                        best = w;
                        dominant = (int)mesh->boneIndices[counter];
                    }
                }
                if (best < 0.35f || dominant < 0 || dominant >= boneCount)
                    continue;
                int springIdx = springOfBone[dominant];
                if (springIdx < 0 || springIdx >= sys->boneCount || !isTerminalMeasure[springIdx])
                    continue;

                const SpringBone *b = &sys->bones[springIdx];
                size_t v3 = (size_t)v * 3;
                Vector3 delta = {
                    verts[v3 + 0] - b->bindHead.x,
                    verts[v3 + 1] - b->bindHead.y,
                    verts[v3 + 2] - b->bindHead.z
                };
                float dLenSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
                if (!isfinite(dLenSq) || dLenSq < 0.0001f)
                    continue;
                float invD = 1.0f / sqrtf(dLenSq);
                accDir[springIdx].x += delta.x * invD;
                accDir[springIdx].y += delta.y * invD;
                accDir[springIdx].z += delta.z * invD;
                accCount[springIdx]++;
            }
        }
    }

    bool anyTerminalValid = false;
    for (int si = 0; si < sys->boneCount; si++)
    {
        if (!isTerminalMeasure[si])
            continue;
        if (accCount[si] < 8)
        {
            isTerminalMeasure[si] = false;
            continue;
        }
        float avgLen = Vector3Length(accDir[si]);
        if (!isfinite(avgLen) || avgLen < 0.05f)
        {
            isTerminalMeasure[si] = false;
            continue;
        }
        sys->bones[si].bindDir = Vector3Scale(accDir[si], 1.0f / avgLen);
        anyTerminalValid = true;
    }

    // -------------------------------------------------------------------------
    // Pass 3b — single-pass mesh scan to measure max projection (hem reach)
    // across all terminal bones simultaneously (O(V) instead of O(B * V)).
    // -------------------------------------------------------------------------
    if (anyTerminalValid && model->meshes)
    {
        float maxProj[SPRING_BONE_MAX];
        for (int i = 0; i < SPRING_BONE_MAX; i++)
            maxProj[i] = 0.0f;

        for (int mi = 0; mi < model->meshCount; mi++)
        {
            const Mesh *mesh = &model->meshes[mi];
            if (!mesh->boneWeights || !mesh->boneIndices || !mesh->vertices || mesh->vertexCount <= 0)
                continue;
            const float *verts = mesh->vertices;
            const float *weights = mesh->boneWeights;
            size_t counter = 0;
            for (int v = 0; v < mesh->vertexCount; v++)
            {
                int dominant = -1;
                float best = 0.0f;
                for (int k = 0; k < 4; k++, counter++)
                {
                    float w = weights[counter];
                    if (w > best)
                    {
                        best = w;
                        dominant = (int)mesh->boneIndices[counter];
                    }
                }
                if (best < 0.35f || dominant < 0 || dominant >= boneCount)
                    continue;
                int si = springOfBone[dominant];
                if (si < 0 || si >= sys->boneCount || !isTerminalMeasure[si])
                    continue;

                const SpringBone *b = &sys->bones[si];
                size_t v3 = (size_t)v * 3;
                float proj = (verts[v3 + 0] - b->bindHead.x) * b->bindDir.x +
                             (verts[v3 + 1] - b->bindHead.y) * b->bindDir.y +
                             (verts[v3 + 2] - b->bindHead.z) * b->bindDir.z;
                if (isfinite(proj) && proj > maxProj[si])
                    maxProj[si] = proj;
            }
        }

        for (int si = 0; si < sys->boneCount; si++)
        {
            if (!isTerminalMeasure[si])
                continue;
            SpringBone *b = &sys->bones[si];
            if (maxProj[si] > 0.02f)
                b->length = maxProj[si];

            Matrix anchorRotInv = BindInverseRotation(model, anchorOfSpring[si]);
            b->localRestDir = UnitOr(RotateDirByMatrix(b->bindDir, anchorRotInv), b->bindDir);
        }
    }

    for (int i = 0; i < sys->boneCount; i++)
    {
        if (!needsGeometryMeasure[i])
            continue;
        if (!isfinite(sys->bones[i].length) || sys->bones[i].length < 0.02f)
            sys->bones[i].length = 0.18f;
        sys->bones[i].length = Clamp(sys->bones[i].length, 0.04f, 1.20f);
        sys->bones[i].initialized = false;
    }

    if (springOfBone != stackMap) free(springOfBone);
    SpringBone_AddDefaultColliders(sys);
    SpringBone_TopologicalSort(sys);
    RebuildNameHash(sys);
    TouchPose(sys);
    sys->initialized = true;
    return added;
}

// -----------------------------------------------------------------------------
// Simulation (Precomputed trig, hashed anchor memoization, active collider compaction)
// -----------------------------------------------------------------------------

static inline Vector3 TransformPointFast(Vector3 localPt, const Matrix *m,
                                         Vector3 charPos, float cosY, float sinY, float charScale)
{
    float mx = (m->m0 * localPt.x + m->m4 * localPt.y + m->m8  * localPt.z + m->m12) * charScale;
    float my = (m->m1 * localPt.x + m->m5 * localPt.y + m->m9  * localPt.z + m->m13) * charScale;
    float mz = (m->m2 * localPt.x + m->m6 * localPt.y + m->m10 * localPt.z + m->m14) * charScale;
    return (Vector3){
        mx * cosY + mz * sinY + charPos.x,
        my + charPos.y,
        -mx * sinY + mz * cosY + charPos.z
    };
}

static inline Vector3 TransformDirFast(Vector3 localDir, const Matrix *m, float cosY, float sinY)
{
    float mx = localDir.x * m->m0 + localDir.y * m->m4 + localDir.z * m->m8;
    float my = localDir.x * m->m1 + localDir.y * m->m5 + localDir.z * m->m9;
    float mz = localDir.x * m->m2 + localDir.y * m->m6 + localDir.z * m->m10;
    float lenSq = mx * mx + my * my + mz * mz;
    if (isfinite(lenSq) && lenSq > 1e-10f)
    {
        float invLen = 1.0f / sqrtf(lenSq);
        mx *= invLen;
        my *= invLen;
        mz *= invLen;
    }
    else
    {
        return (Vector3){0.0f, -1.0f, 0.0f};
    }
    return (Vector3){
        mx * cosY + mz * sinY,
        my,
        -mx * sinY + mz * cosY
    };
}

static inline Vector3 WorldToModelPointFast(Vector3 world, Vector3 charPos, float cosY, float sinY, float invScale)
{
    float px = world.x - charPos.x;
    float py = world.y - charPos.y;
    float pz = world.z - charPos.z;
    return (Vector3){
        (px * cosY - pz * sinY) * invScale,
        py * invScale,
        (px * sinY + pz * cosY) * invScale
    };
}

static inline Vector3 WorldToModelDirFast(Vector3 dir, float cosY, float sinY)
{
    // Inverse yaw around +Y preserves unit length of `dir`.
    return (Vector3){
        dir.x * cosY - dir.z * sinY,
        dir.y,
        dir.x * sinY + dir.z * cosY
    };
}

static void SpringBone_TopologicalSort(SpringBoneSystem *sys)
{
    int n = sys->boneCount;
    if (n <= 0 || n > SPRING_BONE_MAX)
        return;

    bool done[SPRING_BONE_MAX];
    int mapOldToNew[SPRING_BONE_MAX];
    int oldOfNew[SPRING_BONE_MAX];
    for (int i = 0; i < n; i++)
    {
        done[i] = false;
        mapOldToNew[i] = -1;
    }

    int written = 0;
    bool progress = true;
    while (written < n && progress)
    {
        progress = false;
        for (int i = 0; i < n; i++)
        {
            if (done[i])
                continue;
            int ps = sys->bones[i].parentSpring;
            if (ps >= 0 && ps < n && mapOldToNew[ps] < 0)
                continue;
            mapOldToNew[i] = written;
            oldOfNew[written] = i;
            done[i] = true;
            written++;
            progress = true;
        }
    }
    for (int i = 0; i < n; i++)
    {
        if (done[i])
            continue;
        mapOldToNew[i] = written;
        oldOfNew[written] = i;
        done[i] = true;
        written++;
    }

    SpringBone sorted[SPRING_BONE_MAX];
    for (int i = 0; i < n; i++)
    {
        SpringBone src = sys->bones[oldOfNew[i]];
        int ps = src.parentSpring;
        src.parentSpring = (ps >= 0 && ps < n && mapOldToNew[ps] < i) ? mapOldToNew[ps] : -1;
        sorted[i] = src;
    }
    memcpy(sys->bones, sorted, sizeof(SpringBone) * (size_t)n);
}

// Memoize collider and chain-anchor queries together using FNV-1a hashes first.
// Missing anchors never masquerade as a collider at the character's pelvis.
typedef struct
{
    const char *name;
    uint32_t hash;
    Matrix mat;
    bool valid;
} AnchorMemo;

static AnchorMemo *GetAnchor(AnchorMemo *memo, int *count, const char *name, uint32_t hash,
                             const struct CharacterAnimState *animState)
{
    if (hash == 0u && name && name[0])
        hash = HashName(name);
    for (int i = 0; i < *count; ++i)
    {
        if (memo[i].hash == hash && strcmp(memo[i].name, name) == 0)
            return &memo[i];
    }
    AnchorMemo *a = &memo[(*count)++];
    a->name = name;
    a->hash = hash;
    a->valid = (name && name[0]) && CharacterModel_GetBoneTransform(name, animState, &a->mat);
    if (!a->valid)
        a->mat = MatrixIdentity();
    return a;
}

static inline Vector3 Perpendicular(Vector3 v)
{
    Vector3 axis = (fabsf(v.x) < 0.8f) ? (Vector3){1.0f, 0.0f, 0.0f} : (Vector3){0.0f, 1.0f, 0.0f};
    return UnitOr(Vector3CrossProduct(v, axis), (Vector3){0.0f, 0.0f, 1.0f});
}

typedef struct
{
    Vector3 worldPos;
    Vector3 axis;
    float radius;
    float halfLength;
    bool isArm;
} ActiveCollider;

static void SpringBone_Simulate(SpringBoneSystem *sys, const struct CharacterAnimState *animState,
                                Vector3 charPos, float charYaw, float charScale, float dt,
                                Vector3 windVelocity, SpringWindFn windFn, void *windUser)
{
    if (!ValidSystem(sys) || sys->boneCount == 0 || !isfinite(dt) || dt < 1e-6f ||
        !FiniteVec(charPos) || !isfinite(charYaw) || !isfinite(charScale) || charScale <= 0.0001f)
        return;

    // Bounded variable substeps. Long stalls / teleports / scale changes reseat cleanly.
    const float maxFrameDt = 8.0f / 60.0f;
    const float safeDt = fminf(dt, maxFrameDt);
    int subSteps = (int)fminf(8.0f, fmaxf(1.0f, ceilf(safeDt * 60.0f)));
    const float cosY = cosf(charYaw);
    const float sinY = sinf(charYaw);
    const float invScale = 1.0f / charScale;

    Vector3 charVel = {0};
    if (sys->hasPrevPose && sys->bones[0].initialized)
    {
        Vector3 delta = Vector3Subtract(charPos, sys->prevCharPos);
        float scaleDiff = fabsf(sys->prevCharScale - charScale);
        if (!FiniteVec(delta) || Vector3LengthSqr(delta) > 4.0f || dt > maxFrameDt ||
            !isfinite(sys->prevCharScale) || scaleDiff > fmaxf(1e-4f, charScale * 0.01f))
        {
            SpringBone_Reset(sys);
            subSteps = 1;
        }
        else
        {
            charVel = Vector3Scale(delta, 1.0f / safeDt);
            float speedSq = Vector3LengthSqr(charVel);
            if (speedSq > SPRING_MAX_CHAR_SPEED * SPRING_MAX_CHAR_SPEED)
                charVel = Vector3Scale(charVel, SPRING_MAX_CHAR_SPEED / sqrtf(speedSq));
        }
    }
    else if (!sys->hasPrevPose)
    {
        subSteps = 1;
    }

    const float subDt = safeDt / (float)subSteps;
    const float subDtSq = subDt * subDt;
    const float timeRatio = subDt * 60.0f;
    const float invTimeRatio = 1.0f / timeRatio;
    const bool unitTimeRatio = (fabsf(timeRatio - 1.0f) < 1e-4f);

    if (!FiniteVec(windVelocity))
        windVelocity = (Vector3){0};
    const Vector3 charDragVel = Vector3Scale(charVel, 0.55f);

    // Resolve and compact active colliders once per frame.
    AnchorMemo memo[SPRING_BONE_MAX + SPRING_COLLIDER_MAX];
    int memoCount = 0;

    ActiveCollider activeCols[SPRING_COLLIDER_MAX];
    int activeColCount = 0;
    for (int c = 0; c < sys->colliderCount; ++c)
    {
        SpringCollider *col = &sys->colliders[c];
        if (col->boneNameHash == 0u && col->boneName[0])
        {
            col->boneNameHash = HashName(col->boneName);
            col->isArmCollider = (strstr(col->boneName, "Arm") != NULL);
        }
        AnchorMemo *a = GetAnchor(memo, &memoCount, col->boneName, col->boneNameHash, animState);
        col->worldPos = TransformPointFast(col->localOffset, &a->mat, charPos, cosY, sinY, charScale);
        col->worldRadius = col->radius * charScale;
        if (a->valid &&
            FiniteVec(col->worldPos) && isfinite(col->worldRadius) && col->worldRadius > 0.0f)
        {
            activeCols[activeColCount++] = (ActiveCollider){
                .worldPos = col->worldPos,
                .axis = col->type == SPRING_COLLIDER_CAPSULE ?
                    TransformDirFast((Vector3){0, 1, 0}, &a->mat, cosY, sinY) : (Vector3){0},
                .radius = col->worldRadius,
                .halfLength = (col->type == SPRING_COLLIDER_CAPSULE) ? col->halfLength * charScale : 0.0f,
                .isArm = col->isArmCollider
            };
        }
    }

    // Prepare per-bone frame constants (skip root head transform for chained child segments).
    Vector3 heads[SPRING_BONE_MAX];
    Vector3 oldHeads[SPRING_BONE_MAX];
    Vector3 dirs[SPRING_BONE_MAX];
    Vector3 panelNormals[SPRING_BONE_MAX] = {0};
    Vector3 windAccel[SPRING_BONE_MAX];
    float lengths[SPRING_BONE_MAX];
    float dampingStep[SPRING_BONE_MAX];
    float boneWorldRad[SPRING_BONE_MAX];

    const int boneCount = sys->boneCount;
    for (int b = 0; b < boneCount; ++b)
    {
        SpringBone *bone = &sys->bones[b];
        if (bone->parentBoneHash == 0u && bone->parentBone[0])
            bone->parentBoneHash = HashName(bone->parentBone);
        if (bone->maxAngleDeg != bone->cachedMaxAngleDeg ||
            (bone->cosLimit == 0.0f && bone->sinLimit == 0.0f))
            RefreshBoneLimitCache(bone);

        AnchorMemo *a = GetAnchor(memo, &memoCount, bone->parentBone, bone->parentBoneHash, animState);
        dirs[b] = TransformDirFast(bone->localRestDir, &a->mat, cosY, sinY);

        if (IsSkirtPanel(bone))
        {
            int parent = bone->parentSpring;
            if (parent >= 0 && parent < b)
                panelNormals[b] = panelNormals[parent];
            else
            {
                Vector3 radial = TransformDirFast(bone->localHeadOffset, &a->mat, cosY, sinY);
                radial = Vector3Subtract(radial, Vector3Scale(dirs[b], Vector3DotProduct(radial, dirs[b])));
                panelNormals[b] = Vector3Normalize(radial);
            }
        }

        if (bone->parentSpring < 0 || bone->parentSpring >= b)
        {
            heads[b] = TransformPointFast(bone->localHeadOffset, &a->mat, charPos, cosY, sinY, charScale);
            if (!FiniteVec(heads[b])) heads[b] = charPos;
            oldHeads[b] = (bone->initialized && FiniteVec(bone->headWorldPos)) ? bone->headWorldPos : heads[b];
        }
        else
        {
            heads[b] = (bone->initialized && FiniteVec(bone->headWorldPos))
                ? bone->headWorldPos
                : sys->bones[bone->parentSpring].currentPos;
            oldHeads[b] = heads[b];
        }

        lengths[b] = (isfinite(bone->length) && bone->length > 0.0f ? bone->length : 0.18f) * charScale;
        float damp = isfinite(bone->damping) ? Clamp(bone->damping, 0.0f, 0.999f) : 0.86f;
        dampingStep[b] = (unitTimeRatio ? damp : powf(damp, timeRatio)) * timeRatio;
        boneWorldRad[b] = fmaxf(0.0f, bone->boneRadius) * charScale;

        // Sample spatial wind once per bone per frame (avoids subSteps multiplication on lag spikes).
        Vector3 wind = windFn ? windFn(heads[b], windUser) : windVelocity;
        if (!FiniteVec(wind)) wind = (Vector3){0};
        float wScale = bone->windInfluence * 1.8f;
        Vector3 extAccel = {
            (wind.x - charDragVel.x) * wScale,
            (wind.y - charDragVel.y) * wScale,
            (wind.z - charDragVel.z) * wScale
        };
        float extMagSq = extAccel.x * extAccel.x + extAccel.y * extAccel.y + extAccel.z * extAccel.z;
        if (extMagSq > 35.0f * 35.0f)
        {
            float inv = 35.0f / sqrtf(extMagSq);
            extAccel.x *= inv;
            extAccel.y *= inv;
            extAccel.z *= inv;
        }
        windAccel[b] = (Vector3){
            extAccel.x,
            extAccel.y - 9.81f * bone->gravityFactor,
            extAccel.z
        };
        if (!FiniteVec(windAccel[b]))
            windAccel[b] = (Vector3){0.0f, -9.81f * bone->gravityFactor, 0.0f};
    }

    const float invSubSteps = 1.0f / (float)subSteps;
    for (int step = 0; step < subSteps; ++step)
    {
        const float fraction = (float)(step + 1) * invSubSteps;
        const bool isLastStep = (step == subSteps - 1);

        for (int b = 0; b < boneCount; ++b)
        {
            SpringBone *bone = &sys->bones[b];
            const int parent = bone->parentSpring;
            const Vector3 head = (parent >= 0 && parent < b)
                ? sys->bones[parent].currentPos
                : (isLastStep ? heads[b] : Vector3Lerp(oldHeads[b], heads[b], fraction));

            const Vector3 restDir = dirs[b];
            const float length = lengths[b];
            const Vector3 rest = {
                head.x + restDir.x * length,
                head.y + restDir.y * length,
                head.z + restDir.z * length
            };

            const bool fresh = !bone->initialized || !FiniteVec(bone->currentPos) || !FiniteVec(bone->prevPos);
            bone->headWorldPos = head;
            bone->restPosWorld = rest;
            bone->restDirWorld = restDir;

            Vector3 old;
            Vector3 dir;
            Vector3 next;

            if (fresh)
            {
                bone->initialized = true;
                old = rest;
                dir = restDir;
                next = rest;
            }
            else
            {
                old = bone->currentPos;
                const float kStiff = bone->stiffness * 80.0f;
                const Vector3 wa = windAccel[b];
                const float ax = (rest.x - old.x) * kStiff + wa.x;
                const float ay = (rest.y - old.y) * kStiff + wa.y;
                const float az = (rest.z - old.z) * kStiff + wa.z;

                const float dStep = dampingStep[b];
                next.x = old.x + (old.x - bone->prevPos.x) * dStep + ax * subDtSq;
                next.y = old.y + (old.y - bone->prevPos.y) * dStep + ay * subDtSq;
                next.z = old.z + (old.z - bone->prevPos.z) * dStep + az * subDtSq;

                dir = UnitOr((Vector3){next.x - head.x, next.y - head.y, next.z - head.z}, restDir);
                const float dot = restDir.x * dir.x + restDir.y * dir.y + restDir.z * dir.z;
                if (dot < bone->cosLimit)
                {
                    Vector3 perp = UnitOr((Vector3){
                        dir.x - restDir.x * dot,
                        dir.y - restDir.y * dot,
                        dir.z - restDir.z * dot
                    }, Perpendicular(restDir));
                    dir = UnitOr((Vector3){
                        restDir.x * bone->cosLimit + perp.x * bone->sinLimit,
                        restDir.y * bone->cosLimit + perp.y * bone->sinLimit,
                        restDir.z * bone->cosLimit + perp.z * bone->sinLimit
                    }, restDir);
                }

                next.x = head.x + dir.x * length;
                next.y = head.y + dir.y * length;
                next.z = head.z + dir.z * length;
            }

            // One collision sweep, preserving segment length.
            const float lenSq = length * length;
            if (activeColCount > 0 && lenSq >= 1e-10f)
            {
                const float invLenSq = 1.0f / lenSq;
                const float bRad = boneWorldRad[b];
                const bool skipArm = bone->isSleeve;
                Vector3 seg = {dir.x * length, dir.y * length, dir.z * length};

                for (int c = 0; c < activeColCount; ++c)
                {
                    if (skipArm && activeCols[c].isArm)
                        continue;
                    Vector3 relative = Vector3Subtract(activeCols[c].worldPos, head);
                    const float radius = activeCols[c].radius + bRad;
                    float halfLength = activeCols[c].halfLength;
                    bool skirtCapsule = halfLength > 0.0f && Vector3LengthSqr(panelNormals[b]) > 0.5f;
                    const float reach = length + radius + halfLength;
                    if (Vector3LengthSqr(relative) >= reach * reach)
                        continue;

                    float minT = skirtCapsule ? 0.15f : 0.25f;
                    float t = Clamp(Vector3DotProduct(relative, seg) * invLenSq, minT, 1.0f);
                    if (skirtCapsule)
                    {
                        // Find contact along both segments, including the gaps between the old thigh spheres.
                        Vector3 axis = activeCols[c].axis;
                        Vector3 fromCenter = Vector3Subtract(Vector3Scale(seg, t), relative);
                        float along = Clamp(Vector3DotProduct(fromCenter, axis), -halfLength, halfLength);
                        Vector3 closest = Vector3Add(relative, Vector3Scale(axis, along));
                        t = Clamp(Vector3DotProduct(closest, seg) * invLenSq, minT, 1.0f);
                        fromCenter = Vector3Subtract(Vector3Scale(seg, t), relative);
                        along = Clamp(Vector3DotProduct(fromCenter, axis), -halfLength, halfLength);
                        relative = Vector3Add(relative, Vector3Scale(axis, along));
                    }

                    Vector3 delta = Vector3Subtract(Vector3Scale(seg, t), relative);
                    float d2 = Vector3LengthSqr(delta);
                    float side = Vector3DotProduct(delta, panelNormals[b]);
                    float lateral2 = fmaxf(0.0f, d2 - side * side);
                    bool crossedPanel = skirtCapsule && side < 0.0f && side > -0.11f * charScale &&
                                        lateral2 < radius * radius;
                    if (d2 < radius * radius || crossedPanel)
                    {
                        const float d = sqrtf(fmaxf(0.0f, d2));
                        Vector3 push;
                        float distance = radius - d;
                        if (skirtCapsule && side < 0.0f)
                        {
                            // A leg that crosses a panel must push it toward its authored outer side.
                            push = panelNormals[b];
                            distance = sqrtf(fmaxf(0.0f, radius * radius - lateral2)) - side;
                        }
                        else if (d > 1e-6f)
                        {
                            push = Vector3Scale(delta, 1.0f / d);
                        }
                        else
                        {
                            // Segment passed through sphere center: bias outward toward restDir.
                            float rd = restDir.x * dir.x + restDir.y * dir.y + restDir.z * dir.z;
                            Vector3 outBias = {
                                restDir.x - dir.x * rd,
                                restDir.y - dir.y * rd,
                                restDir.z - dir.z * rd
                            };
                            push = UnitOr(outBias, Perpendicular(dir));
                        }
                        const float corr = skirtCapsule ? fminf(distance / t, length) : distance / t;
                        dir = UnitOr((Vector3){
                            seg.x + push.x * corr,
                            seg.y + push.y * corr,
                            seg.z + push.z * corr
                        }, dir);
                        seg.x = dir.x * length;
                        seg.y = dir.y * length;
                        seg.z = dir.z * length;
                        next.x = head.x + seg.x;
                        next.y = head.y + seg.y;
                        next.z = head.z + seg.z;
                    }
                }
            }

            bone->currentPos = next;
            if (fresh)
            {
                bone->prevPos = next;
            }
            else
            {
                bone->prevPos.x = next.x - (next.x - old.x) * invTimeRatio;
                bone->prevPos.y = next.y - (next.y - old.y) * invTimeRatio;
                bone->prevPos.z = next.z - (next.z - old.z) * invTimeRatio;
                if (!FiniteVec(bone->prevPos))
                    bone->prevPos = next;
            }

            if (isLastStep)
            {
                bone->modelHeadPos = WorldToModelPointFast(head, charPos, cosY, sinY, invScale);
                bone->modelDir = WorldToModelDirFast(dir, cosY, sinY);
            }
        }
    }

    sys->prevCharPos = charPos;
    sys->prevCharYaw = charYaw;
    sys->prevCharScale = charScale;
    sys->hasPrevPose = true;
    sys->initialized = true;
    TouchPose(sys);
}

void SpringBone_Update(SpringBoneSystem *sys, const struct CharacterAnimState *animState,
                       Vector3 charPos, float charYaw, float charScale, float dt, Vector3 windVelocity)
{
    SpringBone_Simulate(sys, animState, charPos, charYaw, charScale, dt, windVelocity, NULL, NULL);
}

void SpringBone_UpdateWithWind(SpringBoneSystem *sys, const struct CharacterAnimState *animState,
                               Vector3 charPos, float charYaw, float charScale, float dt,
                               SpringWindFn windFn, void *userData)
{
    SpringBone_Simulate(sys, animState, charPos, charYaw, charScale, dt,
                        (Vector3){0.0f, 0.0f, 0.0f}, windFn, userData);
}

// -----------------------------------------------------------------------------
// O(1) Pose Queries
// -----------------------------------------------------------------------------

bool SpringBone_GetBoneWorldPos(const SpringBoneSystem *sys, const char *boneName, Vector3 *outHead, Vector3 *outTip)
{
    if (!ValidSystem(sys)) return false;
    int idx = FindBoneIndex(sys, boneName);
    if (idx < 0 || !sys->bones[idx].initialized) return false;
    if (outHead) *outHead = sys->bones[idx].headWorldPos;
    if (outTip)  *outTip  = sys->bones[idx].currentPos;
    return true;
}

bool SpringBone_GetBoneModelPose(const SpringBoneSystem *sys, const char *boneName, Vector3 *outHead, Vector3 *outDir)
{
    if (!ValidSystem(sys)) return false;
    int idx = FindBoneIndex(sys, boneName);
    if (idx < 0 || !sys->bones[idx].initialized) return false;
    if (outHead) *outHead = sys->bones[idx].modelHeadPos;
    if (outDir)  *outDir  = sys->bones[idx].modelDir;
    return true;
}

bool SpringBone_GetBindPose(const SpringBoneSystem *sys, const char *boneName, Vector3 *outHead, Vector3 *outDir)
{
    if (!ValidSystem(sys)) return false;
    int idx = FindBoneIndex(sys, boneName);
    if (idx < 0) return false;
    if (outHead) *outHead = sys->bones[idx].bindHead;
    if (outDir)  *outDir  = sys->bones[idx].bindDir;
    return true;
}

bool SpringBone_GetSkinData(const SpringBoneSystem *sys, const char *boneName,
                            Vector3 *outHead, Vector3 *outDir,
                            Vector3 *outBindHead, Vector3 *outBindDir)
{
    if (!ValidSystem(sys)) return false;
    int idx = FindBoneIndex(sys, boneName);
    if (idx < 0 || !sys->bones[idx].initialized) return false;
    const SpringBone *b = &sys->bones[idx];
    if (outHead)     *outHead     = b->modelHeadPos;
    if (outDir)      *outDir      = b->modelDir;
    if (outBindHead) *outBindHead = b->bindHead;
    if (outBindDir)  *outBindDir  = b->bindDir;
    return true;
}

bool SpringBone_GetBoneMatrix(const SpringBoneSystem *sys, const char *boneName, Matrix *outMatrix)
{
    if (!ValidSystem(sys) || !outMatrix) return false;
    int idx = FindBoneIndex(sys, boneName);
    if (idx < 0 || !sys->bones[idx].initialized) return false;

    const SpringBone *b = &sys->bones[idx];
    Vector3 dir = Vector3Subtract(b->currentPos, b->headWorldPos);
    float lenSq = Vector3LengthSqr(dir);
    if (!isfinite(lenSq) || lenSq < 1e-8f)
    {
        *outMatrix = MatrixTranslate(b->headWorldPos.x, b->headWorldPos.y, b->headWorldPos.z);
        return true;
    }

    Vector3 normDir = Vector3Scale(dir, 1.0f / sqrtf(lenSq));
    Quaternion q = SafeQuatFromTo((Vector3){0.0f, -1.0f, 0.0f}, normDir);
    *outMatrix = TrsToMatrix(b->headWorldPos, q, (Vector3){1.0f, 1.0f, 1.0f});
    return true;
}

void SpringBone_Reset(SpringBoneSystem *sys)
{
    if (!ValidSystem(sys)) return;
    for (int i = 0; i < sys->boneCount; i++)
        sys->bones[i].initialized = false;
    sys->hasPrevPose = false;
    TouchPose(sys);
}

void SpringBone_DrawDebug(const SpringBoneSystem *sys)
{
    if (!ValidSystem(sys) || sys->boneCount <= 0)
        return;

    const float scale = (isfinite(sys->prevCharScale) && sys->prevCharScale > 0.0001f) ? sys->prevCharScale : 1.0f;

    for (int c = 0; c < sys->colliderCount; c++)
    {
        const SpringCollider *col = &sys->colliders[c];
        float r = (col->worldRadius > 0.0f) ? col->worldRadius : col->radius * scale;
        DrawSphereWires(col->worldPos, r, 8, 8, (Color){70, 200, 240, 120});
    }

    for (int b = 0; b < sys->boneCount; b++)
    {
        const SpringBone *sb = &sys->bones[b];
        if (!sb->initialized)
            continue;

        float br = sb->boneRadius * scale;
        DrawLine3D(sb->headWorldPos, sb->restPosWorld, (Color){255, 230, 100, 80});
        DrawLine3D(sb->headWorldPos, sb->currentPos, (Color){40, 230, 120, 240});
        DrawSphere(sb->currentPos, br, (Color){255, 80, 70, 220});
        DrawSphereWires(sb->currentPos, br * 1.2f, 6, 6, WHITE);
    }
}

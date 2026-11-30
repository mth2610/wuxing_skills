#include "character/character_model.h"
#include "character/spring_bone.h"
#include "character/wardrobe_system.h"
#include "core/resource_manager.h"
#include "core/surface_material.h"
#include "core/mesh_adjacency.h"
#include "raymath.h"
#include "rlgl.h"
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <stdint.h>
#include <limits.h>

#define ANIM_FPS 60.0f
#define CHAR_MAX_TOTAL_ANIMATIONS 256
#define CHAR_MAX_SKIN_BONES 128
#define CHAR_SKIN_CACHE_SLOTS 32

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

static SkinCacheEntry s_skinCache[CHAR_SKIN_CACHE_SLOTS];
static uint64_t s_skinCacheSeq;

static void SkinCache_InvalidateAll(void)
{
    memset(s_skinCache, 0, sizeof(s_skinCache));
    s_skinCacheSeq = 0;
}

static void SkinCache_InvalidateMesh(const Mesh *meshes)
{
    if (!meshes) return;
    for (int i = 0; i < CHAR_SKIN_CACHE_SLOTS; ++i)
        if (s_skinCache[i].meshesPtr == meshes)
            s_skinCache[i] = (SkinCacheEntry){0};
}

static bool SkinCache_IsHit(const SkinCacheEntry *key)
{
    if (!key->meshesPtr) return false;
    for (int i = 0; i < CHAR_SKIN_CACHE_SLOTS; ++i)
    {
        SkinCacheEntry *e = &s_skinCache[i];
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
    int target = 0, empty = -1;
    for (int i = 0; i < CHAR_SKIN_CACHE_SLOTS; ++i)
    {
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

static Model s_model;
static ModelAnimation s_animPool[CHAR_MAX_TOTAL_ANIMATIONS];
static ModelAnimation *s_animations = s_animPool;
static int s_animCount = 0;
static bool s_animFromBank[CHAR_MAX_TOTAL_ANIMATIONS];
static char s_animLowerNames[CHAR_MAX_TOTAL_ANIMATIONS][64];
static bool s_loaded = false;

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
};

static const char *s_keywords[CHAR_ANIM_COUNT][6] = {
    [CHAR_ANIM_IDLE] = {"idle", "stand", NULL},
    [CHAR_ANIM_WALK] = {"walk", "jog", NULL},
    [CHAR_ANIM_RUN] = {"run", "running", NULL},
    [CHAR_ANIM_JUMP] = {"jump", "leap", NULL},
    [CHAR_ANIM_JUMP_DOWN] = {"jumping_down", "jump_down", "jumpdown", "landing", NULL},
    [CHAR_ANIM_FALL] = {"fall_a_loop", "fall", "falling", NULL},
    [CHAR_ANIM_DODGE] = {"dodge", "evade", "roll", "dash", NULL},
    [CHAR_ANIM_PUNCH] = {"punch", "jab", "cross", "hook", NULL},
    [CHAR_ANIM_KICK] = {"kick", NULL},
    [CHAR_ANIM_PALM] = {"palm", "push", "slap", NULL},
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
    [CHAR_ANIM_KNOCKDOWN] = {"down", "fall", "knockdown", NULL},
    [CHAR_ANIM_DEATH] = {"death", "die", "defeat", NULL},
};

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

// Lightweight JSON manifest parser for assets/characters/player_anims.json
static void LoadAnimManifest(const char *manifestPath)
{
    if (!manifestPath || !manifestPath[0])
        return;
    char *text = LoadFileText(manifestPath);
    if (!text)
        return;

    size_t textSize = strlen(text);
    if (textSize >= INT_MAX) { UnloadFileText(text); return; }
    int textLen = (int)textSize;
    char *lowerText = (char *)malloc((size_t)textLen + 1);
    if (!lowerText)
    {
        UnloadFileText(text);
        return;
    }
    ToLowerCopy(lowerText, text, textLen + 1);

    TraceLog(LOG_INFO, "CHARACTER_MODEL: Loading animation manifest from %s", manifestPath);

    for (int slot = 0; slot < CHAR_ANIM_COUNT; slot++)
    {
        char slotKey[64];
        char quotedKey[72];
        ToLowerCopy(slotKey, s_slotNames[slot], sizeof(slotKey));
        snprintf(quotedKey, sizeof(quotedKey), "\"%s\"", slotKey);

        char *pos = strstr(lowerText, quotedKey);
        if (pos)
        {
            size_t offset = (size_t)(pos - lowerText);
            char *colon = strchr(text + offset, ':');
            if (colon)
            {
                char *arrStart = strchr(colon, '[');
                char *arrEnd = arrStart ? strchr(arrStart, ']') : strchr(colon, '\n');
                if (!arrEnd)
                    arrEnd = colon + strlen(colon);

                int len = (int)(arrEnd - colon);
                char lineBuf[1024];
                if (len >= (int)sizeof(lineBuf))
                    len = sizeof(lineBuf) - 1;
                strncpy(lineBuf, colon, len);
                lineBuf[len] = '\0';

                // Extract quoted clip names
                char *p = lineBuf;
                bool slotCleared = false;
                while ((p = strchr(p, '\"')) != NULL)
                {
                    p++; // skip opening quote
                    char *closeQ = strchr(p, '\"');
                    if (!closeQ)
                        break;
                    *closeQ = '\0';

                    int idx = CharacterModel_FindAnimIndex(p);
                    if (idx >= 0)
                    {
                        if (!slotCleared)
                        {
                            CharacterModel_ClearSlotVariants((CharacterAnimSlot)slot);
                            slotCleared = true;
                        }
                        CharacterModel_AddSlotVariant((CharacterAnimSlot)slot, idx);
                        TraceLog(LOG_INFO, "CHARACTER_MODEL: Manifest mapped slot %s variant %d -> \"%s\" (clip %d)",
                                 s_slotNames[slot], s_slots[slot].count - 1, s_animations[idx].name, idx);
                    }
                    p = closeQ + 1;
                }
            }
        }
    }

    free(lowerText);
    UnloadFileText(text);
}

static char s_bankBoneNames[CHAR_MAX_SKIN_BONES][32];
static int s_bankBoneCount = 0;

// Small bounded JSON reader used only during loading. No reads beyond the GLB chunk.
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

bool CharacterModel_LoadEx(const char *meshPath, const char *animBankPath)
{
    s_loaded = false;
    SkinCache_InvalidateAll();
    s_animCount = 0;
    s_bankBoneCount = 0;
    s_charAdjacencyBuilt = false;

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
        return false;
    }

    SurfaceMaterial_Apply(&s_model);

    s_animCount = 0;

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
    s_bankBoneCount = 0;
    if (animBankPath && animBankPath[0] != '\0' && strcmp(meshPath, animBankPath) != 0)
    {
        s_bankBoneCount = LoadGlbSkinBoneNames(animBankPath, s_bankBoneNames);
        if (s_bankBoneCount > 0)
        {
            TraceLog(LOG_INFO, "CHARACTER_MODEL: Parsed %d joint names from animation bank %s ([0]=%s, [1]=%s, [2]=%s)",
                     s_bankBoneCount, animBankPath,
                     s_bankBoneNames[0],
                     (s_bankBoneCount > 1) ? s_bankBoneNames[1] : "-",
                     (s_bankBoneCount > 2) ? s_bankBoneNames[2] : "-");
        }
        if (s_bankBoneCount == 0)
            TraceLog(LOG_WARNING, "CHARACTER_MODEL: Bank joint names unavailable; using legacy model-order fallback");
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

    // Auto-match slots based on keywords
    for (int slot = 0; slot < CHAR_ANIM_COUNT; slot++)
    {
        for (int a = 0; a < s_animCount; a++)
        {
            const char *lowerName = s_animLowerNames[a];

            for (int k = 0; k < 6 && s_keywords[slot][k] != NULL; k++)
            {
                if (strstr(lowerName, s_keywords[slot][k]) != NULL)
                {
                    AddSlotIndex((CharacterAnimSlot)slot, a);
                    break;
                }
            }
        }
    }

    // Fallbacks for unassigned slots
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
    state->blendTimer = 0.0f;
    state->blendDuration = 0.0f;
}

static void CharacterModel_BeginBlend(CharacterAnimState *state, int oldAnimIdx, int oldFrame, float blendSecs)
{
    if (!state || oldAnimIdx < 0 || oldAnimIdx >= s_animCount || blendSecs <= 0.001f)
    {
        if (state)
        {
            state->prevAnimIndex = -1;
            state->blendTimer = 0.0f;
            state->blendDuration = 0.0f;
        }
        return;
    }
    state->prevAnimIndex = oldAnimIdx;
    state->prevFrame = oldFrame;
    state->blendTimer = 0.0f;
    state->blendDuration = blendSecs;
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
    if (phase < 0.0) phase += count;
    state->frame = (int)phase;
    state->frameTimer = (float)(phase - state->frame);
    // A float rounding to 1 must not leave the state outside its invariant.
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
            CharacterModel_BeginBlend(state, -1, 0, 0.0f);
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
            CharacterModel_BeginBlend(state, old, state->frame, baseAnim >= 0 ? 0.10f : 0.0f);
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
    double remaining = (count - phase) / rate;
    if ((double)dt < remaining)
    {
        double next = phase + (double)dt * rate;
        state->frame = next < count ? (int)next : count - 1;
        state->frameTimer = (float)(next - state->frame);
        if (state->frameTimer >= 1.0f) state->frameTimer = 0.99999994f;
        return;
    }

    double leftover = (double)dt - remaining;
    CharacterModel_BeginBlend(state, idx, count - 1, baseAnim >= 0 && baseAnim != idx ? 0.11f : 0.0f);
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
        if (speed < 0.25f)
            speed = 0.25f;
        if (speed > 20.0f)
            speed = 20.0f;
    }

    int oldAnim = state->activeAnimIndex;
    int oldFrame = state->frame;
    CharacterModel_BeginBlend(state, oldAnim, oldFrame, (animIdx != oldAnim) ? 0.07f : 0.0f);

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
        if (speed < 0.25f)
            speed = 0.25f;
        if (speed > 20.0f)
            speed = 20.0f;
    }

    int oldAnim = state->activeAnimIndex;
    int oldFrame = state->frame;
    CharacterModel_BeginBlend(state, oldAnim, oldFrame, (animIdx != oldAnim) ? 0.07f : 0.0f);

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
    for (int i = 0; i < s_animCount; ++i)
        if (strcmp(s_animLowerNames[i], lowerTarget) == 0) return i;
    for (int a = 0; a < (int)(sizeof(kAliases) / sizeof(kAliases[0])); a++)
    {
        if (strcmp(lowerTarget, kAliases[a].alias) == 0)
        {
            ToLowerCopy(lowerTarget, kAliases[a].target, sizeof(lowerTarget));
            break;
        }
    }

    // 1. Exact match
    for (int i = 0; i < s_animCount; i++)
    {
        const char *lowerClip = s_animLowerNames[i];
        if (strcmp(lowerClip, lowerTarget) == 0)
            return i;
    }
    // 2. Substring match
    for (int i = 0; i < s_animCount; i++)
    {
        const char *lowerClip = s_animLowerNames[i];
        if (strstr(lowerClip, lowerTarget) != NULL)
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

#define DEFLATE_FLAG_TORSO (1u << 0)
#define DEFLATE_FLAG_LEG (1u << 1)
#define DEFLATE_FLAG_HIPS (1u << 2)
#define DEFLATE_FLAG_ARM (1u << 3)



static Matrix BindPoseMatrixOf(const Model *model, int boneIndex)
{
    Transform *bp = &model->skeleton.bindPose[boneIndex];
    return MatrixMultiply(MatrixMultiply(MatrixScale(bp->scale.x, bp->scale.y, bp->scale.z),
                                         QuaternionToMatrix(bp->rotation)),
                          MatrixTranslate(bp->translation.x, bp->translation.y, bp->translation.z));
}

// Lookup bone index by name in the animation bank's own skins[0].joints table first
// (immune to joint-order differences between player.glb, body GLBs, and humanoid_anims.glb).
static int FindAnimBoneIndexByName(const ModelAnimation *anim, const char *boneName, int hintIdx)
{
    if (!anim || !boneName || !*boneName || anim->boneCount <= 0)
        return -1;

    if (s_animFromBank[anim - s_animations] && s_bankBoneCount > 0 && anim->boneCount == s_bankBoneCount)
    {
        if (hintIdx >= 0 && hintIdx < s_bankBoneCount &&
            strcmp(boneName, s_bankBoneNames[hintIdx]) == 0)
        {
            return hintIdx;
        }
        for (int a = 0; a < s_bankBoneCount; a++)
        {
            if (strcmp(boneName, s_bankBoneNames[a]) == 0)
            {
                return a;
            }
        }
        return -1;
    }

    if (s_model.skeleton.bones != NULL)
    {
        if (hintIdx >= 0 && hintIdx < s_model.skeleton.boneCount && hintIdx < anim->boneCount &&
            strcmp(boneName, s_model.skeleton.bones[hintIdx].name) == 0)
        {
            return hintIdx;
        }
        for (int a = 0; a < s_model.skeleton.boneCount && a < anim->boneCount; a++)
        {
            if (strcmp(boneName, s_model.skeleton.bones[a].name) == 0)
            {
                return a;
            }
        }
        return -1;
    }

    return (hintIdx >= 0 && hintIdx < anim->boneCount) ? hintIdx : -1;
}

// Trích xuất Quaternion xoay thuần túy từ ma trận biến đổi 4x4 (loại bỏ scale & translation)
static Quaternion MatrixToRotationQuatClean(Matrix m)
{
    Vector3 col0 = {m.m0, m.m1, m.m2};
    Vector3 col1 = {m.m4, m.m5, m.m6};
    Vector3 col2 = {m.m8, m.m9, m.m10};
    float sx = Vector3Length(col0);
    float sy = Vector3Length(col1);
    float sz = Vector3Length(col2);
    if (sx > 1e-6f)
    {
        m.m0 /= sx;
        m.m1 /= sx;
        m.m2 /= sx;
    }
    if (sy > 1e-6f)
    {
        m.m4 /= sy;
        m.m5 /= sy;
        m.m6 /= sy;
    }
    if (sz > 1e-6f)
    {
        m.m8 /= sz;
        m.m9 /= sz;
        m.m10 /= sz;
    }
    m.m12 = m.m13 = m.m14 = 0.0f;
    m.m3 = m.m7 = m.m11 = 0.0f;
    m.m15 = 1.0f;
    return QuaternionFromMatrix(m);
}

static bool ApplyClothBonePose(Model *model, int boneIndex, const char *boneName,
                               Matrix bindPoseMatrix, const SpringBoneSystem *spring)
{
    if (!spring)
        return false;

    Vector3 headModel, dirModel, bindHead, bindDir;
    if (!SpringBone_GetBoneModelPose(spring, boneName, &headModel, &dirModel))
        return false;
    if (!SpringBone_GetBindPose(spring, boneName, &bindHead, &bindDir))
        return false;
    if (Vector3LengthSqr(dirModel) < 1.0e-6f || Vector3LengthSqr(bindDir) < 1.0e-6f)
        return false;
    (void)bindHead;

    Transform bp = model->skeleton.bindPose[boneIndex];
    Quaternion qBind = QuaternionNormalize(bp.rotation);

    // 1. Tính Quaternion xoay delta của xương cha trong không gian Model:
    //    qPoseParent = qBindParent * qDelta  =>  qDelta = inv(qBindParent) * qPoseParent
    Quaternion qParentDelta = QuaternionIdentity();
    int parentIdx = model->skeleton.bones[boneIndex].parent;
    if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount)
    {
        Quaternion qBindParent = QuaternionNormalize(model->skeleton.bindPose[parentIdx].rotation);
        Matrix poseParentMat = MatrixMultiply(BindPoseMatrixOf(model, parentIdx), model->boneMatrices[parentIdx]);
        Quaternion qPoseParent = QuaternionNormalize(MatrixToRotationQuatClean(poseParentMat));
        // Trong quy ước row-vector của Raylib, xoay tuần tự q1 rồi q2 là QuaternionMultiply(q2, q1)
        qParentDelta = QuaternionMultiply(qPoseParent, QuaternionInvert(qBindParent));
    }

    // 2. Xoay bindDir theo xương cha trước -> refDir
    Vector3 refDir = Vector3Normalize(Vector3RotateByQuaternion(bindDir, qParentDelta));

    // 3. Tính Quaternion xoay dư (swing) từ refDir sang dirModel của SpringBone
    Quaternion qSwing = QuaternionFromVector3ToVector3(refDir, Vector3Normalize(dirModel));

    // 4. Tổng hợp xoay: qBind -> qParentDelta -> qSwing
    Quaternion qFinal = QuaternionMultiply(qParentDelta, qBind);
    qFinal = QuaternionMultiply(qSwing, qFinal);
    qFinal = QuaternionNormalize(qFinal);

    // 5. Dựng ma trận Global Pose tại vị trí headModel mới
    Matrix pose = MatrixMultiply(
        MatrixMultiply(MatrixScale(bp.scale.x, bp.scale.y, bp.scale.z), QuaternionToMatrix(qFinal)),
        MatrixTranslate(headModel.x, headModel.y, headModel.z));

    model->boneMatrices[boneIndex] = MatrixMultiply(MatrixInvert(bindPoseMatrix), pose);
    return true;
}

// Evaluates bone `b` after ensuring its parent has already been evaluated.
// Fixes glTF post-order joint arrays where child bones precede parent bones.
static void EvaluateBoneHierarchyRecursive(Model *model, int b, const ModelAnimation *anim,
                                           int currentFrame, int nextFrame, float blend,
                                           const ModelAnimation *prevAnim, int prevFrame, float crossAlpha,
                                           const SpringBoneSystem *spring, unsigned char *evaluated)
{
    if (b < 0 || b >= model->skeleton.boneCount || evaluated[b])
        return;

    evaluated[b] = 1; // visiting: prevents cycles from recursing forever
    int parentIdx = model->skeleton.bones[b].parent;
    if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount && !evaluated[parentIdx])
    {
        EvaluateBoneHierarchyRecursive(model, parentIdx, anim, currentFrame, nextFrame, blend,
                                       prevAnim, prevFrame, crossAlpha, spring, evaluated);
    }

    if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount && evaluated[parentIdx] != 2)
        parentIdx = -1;
    const char *boneName = model->skeleton.bones[b].name;
    int animBoneIdx = FindAnimBoneIndexByName(anim, boneName, b);
    Matrix bindPoseMatrix = BindPoseMatrixOf(model, b);
    Vector3 bindScale = model->skeleton.bindPose[b].scale;
    if (!isfinite(bindScale.x) || !isfinite(bindScale.y) || !isfinite(bindScale.z) ||
        fabsf(bindScale.x) < 1e-8f || fabsf(bindScale.y) < 1e-8f || fabsf(bindScale.z) < 1e-8f)
    {
        if (model->currentPose) model->currentPose[b] = model->skeleton.bindPose[b];
        evaluated[b] = 2;
        return;
    }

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
        Vector3 tr = t.translation, scl = t.scale;
        Quaternion rot = t.rotation;

        if (prevAnim != NULL && prevAnim->keyframeCount > 0 && crossAlpha < 1.0f)
        {
            int prevBoneIdx = FindAnimBoneIndexByName(prevAnim, boneName, b);
            int pf = (prevFrame >= 0 && prevFrame < prevAnim->keyframeCount) ? prevFrame : 0;
            if (prevBoneIdx >= 0 && prevAnim->keyframePoses && prevAnim->keyframePoses[pf])
            {
                tr = Vector3Lerp(prevAnim->keyframePoses[pf][prevBoneIdx].translation, tr, crossAlpha);
                rot = QuaternionSlerp(prevAnim->keyframePoses[pf][prevBoneIdx].rotation, rot, crossAlpha);
                scl = Vector3Lerp(prevAnim->keyframePoses[pf][prevBoneIdx].scale, scl, crossAlpha);
            }
        }

        Transform sampled = {0};
        sampled.translation = tr; sampled.rotation = rot; sampled.scale = scl;
        if (model->currentPose) model->currentPose[b] = sampled;
        Transform *cp = &sampled;
        Matrix currentPoseMatrix = MatrixMultiply(
            MatrixMultiply(MatrixScale(cp->scale.x, cp->scale.y, cp->scale.z),
                           QuaternionToMatrix(cp->rotation)),
            MatrixTranslate(cp->translation.x, cp->translation.y, cp->translation.z));

        model->boneMatrices[b] = MatrixMultiply(MatrixInvert(bindPoseMatrix), currentPoseMatrix);
    }
    else if (!ApplyClothBonePose(model, b, boneName, bindPoseMatrix, spring))
    {
        if (parentIdx >= 0 && parentIdx < model->skeleton.boneCount)
        {
            // Rigidly inherit parent skinning transform so un-animated child bones
            // (e.g. 5-finger / toe bones during legacy 20-bone clips) stay glued to Hand/Foot.
            model->boneMatrices[b] = model->boneMatrices[parentIdx];
        }
        else
        {
            model->boneMatrices[b] = MatrixIdentity();
        }
    }
    if (animBoneIdx < 0 && model->currentPose)
    {
        Matrix pose = MatrixMultiply(bindPoseMatrix, model->boneMatrices[b]);
        Transform *cp = &model->currentPose[b];
        cp->translation = (Vector3){pose.m12, pose.m13, pose.m14};
        cp->scale = (Vector3){Vector3Length((Vector3){pose.m0, pose.m1, pose.m2}),
                              Vector3Length((Vector3){pose.m4, pose.m5, pose.m6}),
                              Vector3Length((Vector3){pose.m8, pose.m9, pose.m10})};
        cp->rotation = QuaternionNormalize(MatrixToRotationQuatClean(pose));
    }
    evaluated[b] = 2;
}

static bool CharacterModel_UpdateSkinnedMeshWithCloth(Model model, const ModelAnimation *anim, float frame, bool oneShot,
                                                      const ModelAnimation *prevAnim, int prevFrame, float crossAlpha,
                                                      bool deflateTorso, bool deflateLegs,
                                                      const SpringBoneSystem *spring)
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
    static int s_uploadCalls = 0, s_clothUploadCalls = 0;
    if (s_profileOn < 0)
        s_profileOn = (getenv("WUXING_SKIN_PROFILE") != NULL) ? 1 : 0;
    const double skinStart = s_profileOn ? GetTime() : 0.0;

    const int boneCount = model.skeleton.boneCount;
    const bool needDeflate = deflateTorso || deflateLegs;
    double phase = fmax(0.0, (double)frame);
    if (oneShot) phase = fmin(phase, (double)(anim->keyframeCount - 1));
    else phase = fmod(phase, (double)anim->keyframeCount);
    int currentFrame = (int)phase;
    int nextFrame = currentFrame + 1;
    if (nextFrame >= anim->keyframeCount) nextFrame = oneShot ? currentFrame : 0;
    float blend = (float)(phase - currentFrame);
    if (!anim->keyframePoses[currentFrame] || !anim->keyframePoses[nextFrame]) return false;

    typedef struct {
        Matrix normal;
        unsigned char flags;
        float armY, armZ;
    } BoneWork;
    BoneWork stack[CHAR_MAX_SKIN_BONES];
    unsigned char evaluatedStack[CHAR_MAX_SKIN_BONES] = {0};
    BoneWork *work = stack;
    unsigned char *evaluated = evaluatedStack;
    if (boneCount > CHAR_MAX_SKIN_BONES)
    {
        if ((size_t)boneCount > SIZE_MAX / sizeof(*work)) return false;
        work = malloc((size_t)boneCount * sizeof(*work));
        evaluated = calloc((size_t)boneCount, sizeof(*evaluated));
        if (!work || !evaluated) { free(work); free(evaluated); return false; }
    }
    bool needNormals = false;
    for (int m = 0; m < model.meshCount; ++m)
        if (model.meshes[m].normals && model.meshes[m].animNormals) { needNormals = true; break; }

    // Defined fallback even if a malformed hierarchy contains a cycle.
    for (int b = 0; b < boneCount; ++b) model.boneMatrices[b] = MatrixIdentity();
    for (int b = 0; b < boneCount; ++b)
    {
        EvaluateBoneHierarchyRecursive(&model, b, anim, currentFrame, nextFrame, blend,
                                       prevAnim, prevFrame, crossAlpha, spring, evaluated);
        if (needNormals)
        {
            Matrix bm = model.boneMatrices[b];
            // Avoid inverting singular transforms (e.g. zero scale in a bad clip).
            float c0 = bm.m5*bm.m10 - bm.m9*bm.m6;
            float c1 = bm.m8*bm.m6 - bm.m4*bm.m10;
            float c2 = bm.m4*bm.m9 - bm.m8*bm.m5;
            float c4 = bm.m9*bm.m2 - bm.m1*bm.m10;
            float c5 = bm.m0*bm.m10 - bm.m8*bm.m2;
            float c6 = bm.m8*bm.m1 - bm.m0*bm.m9;
            float c8 = bm.m1*bm.m6 - bm.m5*bm.m2;
            float c9 = bm.m4*bm.m2 - bm.m0*bm.m6;
            float c10 = bm.m0*bm.m5 - bm.m4*bm.m1;
            float det = bm.m0*c0 + bm.m1*c1 + bm.m2*c2;
            Matrix nm = MatrixIdentity();
            if (isfinite(det) && fabsf(det) > 1e-12f)
            {
                float inv = 1.0f / det;
                // Cofactor matrix, arranged in raylib's column-major fields.
                nm.m0 = c0*inv; nm.m1 = c1*inv; nm.m2 = c2*inv;
                nm.m4 = c4*inv; nm.m5 = c5*inv; nm.m6 = c6*inv;
                nm.m8 = c8*inv; nm.m9 = c9*inv; nm.m10 = c10*inv;
            }
            work[b].normal = nm;
        }
        work[b].flags = 0;
        if (needDeflate)
        {
            const char *name = model.skeleton.bones[b].name;
            if (strstr(name, "Spine")) work[b].flags = DEFLATE_FLAG_TORSO;
            else if (strstr(name, "Shoulder")) work[b].flags = DEFLATE_FLAG_TORSO | DEFLATE_FLAG_ARM;
            else if (strstr(name, "UpLeg") || strstr(name, "Leg")) work[b].flags = DEFLATE_FLAG_LEG;
            else if (strstr(name, "Hips")) work[b].flags = DEFLATE_FLAG_HIPS;
            else if (strstr(name, "Arm")) work[b].flags = DEFLATE_FLAG_ARM;
            work[b].armY = model.skeleton.bindPose[b].translation.y;
            work[b].armZ = model.skeleton.bindPose[b].translation.z;
        }
    }


    // CPU skinning vertex deformation pass
    double s_loopMs = 0.0, s_uploadMs = 0.0;
    s_uploadCalls = 0;
    for (int m = 0; m < model.meshCount; m++)
    {
        const double meshStart = s_profileOn ? GetTime() : 0.0;
        Mesh mesh = model.meshes[m];
        if (mesh.boneWeights == NULL || mesh.boneIndices == NULL ||
            mesh.animVertices == NULL || mesh.vertices == NULL || mesh.vertexCount <= 0 ||
            mesh.vertexCount > INT_MAX / (4 * (int)sizeof(float)))
            continue;

        const int vertexValuesCount = mesh.vertexCount * 3;
        const bool hasNormals = (mesh.normals != NULL && mesh.animNormals != NULL);
        int boneCounter = 0;


        for (int vCounter = 0; vCounter < vertexValuesCount; vCounter += 3)
        {
            float vx = mesh.vertices[vCounter];
            float vy = mesh.vertices[vCounter + 1];
            float vz = mesh.vertices[vCounter + 2];

            // Automatic body deflation to eliminate clipping through equipped outerwear
            if (needDeflate)
            {
                float torsoWeight = 0.0f;
                float legWeight = 0.0f;
                float armWeight = 0.0f;
                float armCenterYAcc = 0.0f;
                float armCenterZAcc = 0.0f;
                int tempCounter = boneCounter;
                for (int j = 0; j < 4; j++, tempCounter++)
                {
                    float bw = mesh.boneWeights[tempCounter];
                    int bi = mesh.boneIndices[tempCounter];
                    if (isfinite(bw) && bw > 0.001f && bi >= 0 && bi < boneCount)
                    {
                        unsigned char flags = work[bi].flags;
                        if (flags & DEFLATE_FLAG_TORSO)
                        {
                            torsoWeight += bw;
                        }
                        else if ((flags & DEFLATE_FLAG_LEG) || ((flags & DEFLATE_FLAG_HIPS) && vy <= 1.05f))
                        {
                            legWeight += bw;
                        }
                        else if (flags & DEFLATE_FLAG_ARM)
                        {
                            armWeight += bw;
                            armCenterYAcc += work[bi].armY * bw;
                            armCenterZAcc += work[bi].armZ * bw;
                        }
                    }
                }

                // Trong CharacterModel_UpdateSkinnedMeshWithCloth (character_model.c):
                if (deflateTorso && torsoWeight > 0.12f)
                {
                    float shrink = 1.0f - (0.16f * torsoWeight);
                    if (shrink < 0.82f)
                        shrink = 0.82f;
                    vx *= shrink;
                    vz *= shrink;
                }

                if (deflateTorso && armWeight > 0.12f)
                {
                    // Arms extend along ±X in T-pose; retract Y/Z radially toward the arm bone axis.
                    float shrink = 1.0f - (0.28f * armWeight);
                    if (shrink < 0.68f)
                        shrink = 0.68f;
                    float armCY = armCenterYAcc / armWeight;
                    float armCZ = armCenterZAcc / armWeight;
                    vy = armCY + (vy - armCY) * shrink;
                    vz = armCZ + (vz - armCZ) * shrink;
                }

                if (deflateLegs && legWeight > 0.12f)
                {
                    float shrink = 1.0f - (0.22f * legWeight);
                    if (shrink < 0.75f)
                        shrink = 0.75f;
                    float legCenterX = (vx > 0.0f) ? 0.10f : -0.10f;
                    if (fabsf(vx) < 0.035f)
                        legCenterX = 0.0f; // Pelvis center
                    vx = legCenterX + (vx - legCenterX) * shrink;
                    vz *= shrink;
                }
            }

            float outVx = 0.0f, outVy = 0.0f, outVz = 0.0f;
            float outNx = 0.0f, outNy = 0.0f, outNz = 0.0f;
            float nx = 0.0f, ny = 0.0f, nz = 0.0f;
            if (hasNormals)
            {
                nx = mesh.normals[vCounter];
                ny = mesh.normals[vCounter + 1];
                nz = mesh.normals[vCounter + 2];
            }

            float weightSum = 0.0f;
            for (int j = 0; j < 4; j++, boneCounter++)
            {
                float boneWeight = mesh.boneWeights[boneCounter];
                int boneIdx = mesh.boneIndices[boneCounter];

                if (!isfinite(boneWeight) || boneWeight <= 0.0001f || boneIdx < 0 || boneIdx >= boneCount)
                    continue;

                const Matrix *bm = &model.boneMatrices[boneIdx];
                outVx += (bm->m0 * vx + bm->m4 * vy + bm->m8 * vz + bm->m12) * boneWeight;
                outVy += (bm->m1 * vx + bm->m5 * vy + bm->m9 * vz + bm->m13) * boneWeight;
                outVz += (bm->m2 * vx + bm->m6 * vy + bm->m10 * vz + bm->m14) * boneWeight;
                weightSum += boneWeight;

                if (hasNormals)
                {
                    const Matrix *nm = &work[boneIdx].normal;
                    outNx += (nm->m0 * nx + nm->m4 * ny + nm->m8 * nz) * boneWeight;
                    outNy += (nm->m1 * nx + nm->m5 * ny + nm->m9 * nz) * boneWeight;
                    outNz += (nm->m2 * nx + nm->m6 * ny + nm->m10 * nz) * boneWeight;
                }
            }

            if (weightSum > 0.0f && isfinite(weightSum))
            {
                if (fabsf(weightSum - 1.0f) > 1e-6f)
                {
                    float inv = 1.0f / weightSum;
                    outVx *= inv; outVy *= inv; outVz *= inv;
                }
            }
            else { outVx = vx; outVy = vy; outVz = vz; outNx = nx; outNy = ny; outNz = nz; }
            mesh.animVertices[vCounter] = outVx;
            mesh.animVertices[vCounter + 1] = outVy;
            mesh.animVertices[vCounter + 2] = outVz;
            if (hasNormals)
            {
                float lengthSq = outNx*outNx + outNy*outNy + outNz*outNz;
                if (isfinite(lengthSq) && lengthSq > 1e-12f)
                {
                    if (fabsf(lengthSq - 1.0f) > 1e-5f)
                    {
                        float inv = 1.0f / sqrtf(lengthSq);
                        outNx *= inv; outNy *= inv; outNz *= inv;
                    }
                }
                else { outNx = nx; outNy = ny; outNz = nz; }
                mesh.animNormals[vCounter] = outNx;
                mesh.animNormals[vCounter + 1] = outNy;
                mesh.animNormals[vCounter + 2] = outNz;
            }
        }

        if (s_profileOn)
        {
            double nowMs = GetTime();
            s_loopMs += nowMs - meshStart;
        }
        if (mesh.vboId != NULL)
        {
            const double upStart = s_profileOn ? GetTime() : 0.0;
            UpdateMeshBuffer(mesh, SHADER_LOC_VERTEX_POSITION, mesh.animVertices, mesh.vertexCount * 3 * sizeof(float), 0);
            if (hasNormals)
            {
                UpdateMeshBuffer(mesh, SHADER_LOC_VERTEX_NORMAL, mesh.animNormals, mesh.vertexCount * 3 * sizeof(float), 0);
            }
            if (s_profileOn)
            {
                s_uploadCalls++;
                s_uploadMs += GetTime() - upStart;
            }
        }
    }

    if (work != stack) { free(work); free(evaluated); }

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
            s_clothLoopMs += s_loopMs * 1000.0;
            s_clothUploadMs += s_uploadMs * 1000.0;
            s_clothUploadCalls += s_uploadCalls;
        }
        else
        {
            s_rigidMs += ms;
            s_rigidVerts += modelVerts;
            s_rigidCalls++;
        }
        if (s_clothCalls + s_rigidCalls >= 120)
        {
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
    return true;
}

static void BoneDebugDump(Model m, const ModelAnimation *anim, const char *tag, int frame)
{
    static int s_dumps = 0;
    if (s_dumps >= 3 || !getenv("WUXING_BONE_DEBUG"))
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

static void CharacterModel_DrawCustomInternal(Model customModel, const CharacterAnimState *state, Vector3 position,
                                              float yawRadians, float scale, Color tint,
                                              bool deflateTorso, bool deflateLegs,
                                              const SpringBoneSystem *spring)
{
    if (!state || !s_loaded || customModel.meshCount <= 0 || !customModel.meshes)
        return;

    int animIndex = state->activeAnimIndex;
    if (animIndex >= 0 && animIndex < s_animCount && customModel.skeleton.boneCount > 0)
    {
        const ModelAnimation *anim = &s_animations[animIndex];
        BoneDebugDump(customModel, anim, "model", state->frame);
        bool isBlending = state->prevAnimIndex >= 0 && state->prevAnimIndex < s_animCount &&
                          state->blendDuration > 0.0f && state->blendTimer < state->blendDuration;
        const ModelAnimation *prevAnim = isBlending ? &s_animations[state->prevAnimIndex] : NULL;
        float crossAlpha = isBlending ? Clamp(state->blendTimer / state->blendDuration, 0.0f, 1.0f) : 1.0f;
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
            if (CharacterModel_UpdateSkinnedMeshWithCloth(customModel, anim, frameSample,
                    state->oneShotActive, prevAnim, state->prevFrame, crossAlpha,
                    deflateTorso, deflateLegs, spring))
                SkinCache_Store(&key);
        }
    }
    else SkinCache_InvalidateMesh(customModel.meshes);

    float yawDegrees = yawRadians * RAD2DEG;
    if (EnvShadow_IsCapturing() && customModel.materialCount > 0 && customModel.materials != NULL)
    {
        Shader depthShader = EnvShadow_GetDepthShader();
        Shader savedStack[16];
        int matCount = customModel.materialCount;
        Shader *savedShaders = savedStack;
        if (matCount > 16)
        {
            if ((size_t)matCount > SIZE_MAX / sizeof(*savedShaders)) return;
            savedShaders = malloc((size_t)matCount * sizeof(*savedShaders));
            if (!savedShaders) return;
        }
        for (int i = 0; i < matCount; i++)
        {
            savedShaders[i] = customModel.materials[i].shader;
            customModel.materials[i].shader = depthShader;
        }
        DrawModelEx(customModel, position, (Vector3){0.0f, 1.0f, 0.0f}, yawDegrees,
                    (Vector3){scale, scale, scale}, tint);
        for (int i = 0; i < matCount; i++)
            customModel.materials[i].shader = savedShaders[i];
        if (savedShaders != savedStack) free(savedShaders);
    }
    else
    {
        DrawModelEx(customModel, position, (Vector3){0.0f, 1.0f, 0.0f}, yawDegrees,
                    (Vector3){scale, scale, scale}, tint);
    }
}

void CharacterModel_DrawCustomEx(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint, bool deflateTorso, bool deflateLegs)
{
    CharacterModel_DrawCustomInternal(customModel, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, NULL);
}

void CharacterModel_DrawCustomCloth(Model customModel, const CharacterAnimState *state, Vector3 position,
                                    float yawRadians, float scale, Color tint,
                                    const SpringBoneSystem *spring)
{
    CharacterModel_DrawCustomInternal(customModel, state, position, yawRadians, scale, tint,
                                      false, false, spring);
}

void CharacterModel_DrawCustomClothEx(Model customModel, const CharacterAnimState *state, Vector3 position,
                                      float yawRadians, float scale, Color tint,
                                      bool deflateTorso, bool deflateLegs,
                                      const SpringBoneSystem *spring)
{
    CharacterModel_DrawCustomInternal(customModel, state, position, yawRadians, scale, tint,
                                      deflateTorso, deflateLegs, spring);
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
        globalInst->position = position;
        globalInst->yaw = yawRadians;
        globalInst->scale = scale;
        globalInst->tint = tint;
        if (state)
            globalInst->animState = *state;
        ModularInstance_UpdateCloth(globalInst, GetFrameTime());
        ModularInstance_Draw(globalInst);
        return;
    }
    CharacterModel_DrawCustom(s_model, state, position, yawRadians, scale, tint);
}

Model CharacterModel_CloneSkinnedModel(Model src)
{
    if (src.meshCount <= 0 || !src.meshes || src.skeleton.boneCount < 0 ||
        (size_t)src.meshCount > SIZE_MAX / sizeof(Mesh)) return (Model){0};

    Model dst = src;
    dst.meshes = calloc((size_t)src.meshCount, sizeof(Mesh));
    dst.boneMatrices = NULL;
    dst.currentPose = NULL;
    if (!dst.meshes) return (Model){0};
    size_t bones = (size_t)src.skeleton.boneCount;
    if (bones > SIZE_MAX / sizeof(Matrix) || bones > SIZE_MAX / sizeof(Transform)) goto fail;
    if (bones && src.boneMatrices)
    {
        dst.boneMatrices = malloc(bones * sizeof(Matrix));
        if (!dst.boneMatrices) goto fail;
        memcpy(dst.boneMatrices, src.boneMatrices, bones * sizeof(Matrix));
    }
    if (bones && (src.currentPose || src.skeleton.bindPose))
    {
        dst.currentPose = malloc(bones * sizeof(Transform));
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
            m->animVertices = malloc(bytes);
            if (!m->animVertices) goto fail;
            memcpy(m->animVertices, original->vertices ? original->vertices : original->animVertices, bytes);
        }
        if (bytes && original->animNormals)
        {
            m->animNormals = malloc(bytes);
            if (!m->animNormals) goto fail;
            memcpy(m->animNormals, original->normals ? original->normals : original->animNormals, bytes);
        }
    }
    SkinCache_InvalidateMesh(dst.meshes);
    for (int i = 0; i < src.meshCount; ++i) UploadMesh(&dst.meshes[i], true);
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
        if (s_model.meshCount > 0)
        {
            MeshAdjacency_Build(&s_charAdjacency, s_model.meshes[0]);
            s_charAdjacencyBuilt = true;
        }
    }
    return s_charAdjacencyBuilt ? &s_charAdjacency : NULL;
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
        if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= mesh.vertexCount || i1 >= mesh.vertexCount || i2 >= mesh.vertexCount) return false;

        float r1 = (float)GetRandomValue(0, 10000) / 10000.0f;
        float r2 = (float)GetRandomValue(0, 10000) / 10000.0f;
        if (r1 + r2 > 1.0f)
        {
            r1 = 1.0f - r1;
            r2 = 1.0f - r2;
        }
        float r3 = 1.0f - r1 - r2;

        localPos.x = r1 * vBuf[i0 * 3 + 0] + r2 * vBuf[i1 * 3 + 0] + r3 * vBuf[i2 * 3 + 0];
        localPos.y = r1 * vBuf[i0 * 3 + 1] + r2 * vBuf[i1 * 3 + 1] + r3 * vBuf[i2 * 3 + 1];
        localPos.z = r1 * vBuf[i0 * 3 + 2] + r2 * vBuf[i1 * 3 + 2] + r3 * vBuf[i2 * 3 + 2];

        if (nBuf)
        {
            localNorm.x = r1 * nBuf[i0 * 3 + 0] + r2 * nBuf[i1 * 3 + 0] + r3 * nBuf[i2 * 3 + 0];
            localNorm.y = r1 * nBuf[i0 * 3 + 1] + r2 * nBuf[i1 * 3 + 1] + r3 * nBuf[i2 * 3 + 1];
            localNorm.z = r1 * nBuf[i0 * 3 + 2] + r2 * nBuf[i1 * 3 + 2] + r3 * nBuf[i2 * 3 + 2];
            float nLenSq = localNorm.x * localNorm.x + localNorm.y * localNorm.y + localNorm.z * localNorm.z;
            if (nLenSq > 1e-6f)
            {
                float invN = 1.0f / sqrtf(nLenSq);
                localNorm.x *= invN;
                localNorm.y *= invN;
                localNorm.z *= invN;
            }
        }
    }
    else
    {
        int vIdx = GetRandomValue(0, mesh.vertexCount - 1);
        localPos.x = vBuf[vIdx * 3 + 0];
        localPos.y = vBuf[vIdx * 3 + 1];
        localPos.z = vBuf[vIdx * 3 + 2];

        if (nBuf)
        {
            localNorm.x = nBuf[vIdx * 3 + 0];
            localNorm.y = nBuf[vIdx * 3 + 1];
            localNorm.z = nBuf[vIdx * 3 + 2];
        }
    }

    float c = cosf(yawRadians);
    float s = sinf(yawRadians);

    Vector3 scaledPos = (Vector3){localPos.x * scale, localPos.y * scale, localPos.z * scale};
    Vector3 rotatedPos = (Vector3){
        scaledPos.x * c + scaledPos.z * s,
        scaledPos.y,
        -scaledPos.x * s + scaledPos.z * c};

    if (outWorldPos)
    {
        *outWorldPos = Vector3Add(rotatedPos, position);
    }

    if (outWorldNormal)
    {
        Vector3 rotatedNorm = (Vector3){
            localNorm.x * c + localNorm.z * s,
            localNorm.y,
            -localNorm.x * s + localNorm.z * c};
        float rnLenSq = rotatedNorm.x * rotatedNorm.x + rotatedNorm.y * rotatedNorm.y + rotatedNorm.z * rotatedNorm.z;
        if (rnLenSq > 1e-6f)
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

bool CharacterModel_GetBoneTransform(const char *boneName, const CharacterAnimState *state, Matrix *outBoneMatrix)
{
    if (!s_loaded || !boneName || !outBoneMatrix || s_model.skeleton.boneCount <= 0 || !s_model.skeleton.bones)
        return false;

    int boneIdx = -1;
    for (int i = 0; i < s_model.skeleton.boneCount; i++)
    {
        if (strcmp(s_model.skeleton.bones[i].name, boneName) == 0)
        {
            boneIdx = i;
            break;
        }
    }
    if (boneIdx < 0)
        return false;

    int animIdx = (state) ? state->activeAnimIndex : -1;
    int frame = (state) ? state->frame : 0;
    bool hasAnim = (animIdx >= 0 && animIdx < s_animCount && s_animations[animIdx].keyframePoses != NULL);

    Transform t;
    int animBoneIdx = hasAnim ? FindAnimBoneIndexByName(&s_animations[animIdx], boneName, boneIdx) : -1;
    if (hasAnim && animBoneIdx >= 0 && frame >= 0 && frame < s_animations[animIdx].keyframeCount)
    {
        int nextFrame = frame + 1;
        if (nextFrame >= s_animations[animIdx].keyframeCount) nextFrame = state && state->oneShotActive ? frame : 0;
        float blend = (state) ? state->frameTimer : 0.0f;
        if (!isfinite(blend) || blend < 0.0f)
            blend = 0.0f;
        if (blend > 1.0f)
            blend = 1.0f;

        Transform t0 = s_animations[animIdx].keyframePoses[frame][animBoneIdx];
        Transform t1 = s_animations[animIdx].keyframePoses[nextFrame][animBoneIdx];
        t.translation = Vector3Lerp(t0.translation, t1.translation, blend);
        t.rotation = QuaternionSlerp(t0.rotation, t1.rotation, blend);
        t.scale = Vector3Lerp(t0.scale, t1.scale, blend);

        if (state && state->prevAnimIndex >= 0 && state->prevAnimIndex < s_animCount &&
            state->blendDuration > 0.0f && state->blendTimer < state->blendDuration)
        {
            const ModelAnimation *pa = &s_animations[state->prevAnimIndex];
            int pBoneIdx = FindAnimBoneIndexByName(pa, boneName, boneIdx);
            int pf = (state->prevFrame >= 0 && state->prevFrame < pa->keyframeCount) ? state->prevFrame : 0;
            if (pBoneIdx >= 0 && pa->keyframeCount > 0 && pa->keyframePoses != NULL && pa->keyframePoses[pf])
            {
                float crossAlpha = Clamp(state->blendTimer / state->blendDuration, 0.0f, 1.0f);
                Transform tp = pa->keyframePoses[pf][pBoneIdx];
                t.translation = Vector3Lerp(tp.translation, t.translation, crossAlpha);
                t.rotation = QuaternionSlerp(tp.rotation, t.rotation, crossAlpha);
                t.scale = Vector3Lerp(tp.scale, t.scale, crossAlpha);
            }
        }
    }
    else if (hasAnim && s_model.currentPose != NULL)
    {
        t = s_model.currentPose[boneIdx];
    }
    else if (s_model.skeleton.bindPose != NULL)
    {
        t = s_model.skeleton.bindPose[boneIdx];
    }
    else
    {
        return false;
    }

    Matrix localTrans = MatrixTranslate(t.translation.x, t.translation.y, t.translation.z);
    Matrix localRot = QuaternionToMatrix(t.rotation);
    Matrix localScale = MatrixScale(t.scale.x, t.scale.y, t.scale.z);
    Matrix mat = MatrixMultiply(MatrixMultiply(localScale, localRot), localTrans);

    *outBoneMatrix = mat;
    return true;
}
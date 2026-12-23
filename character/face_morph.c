// character/face_morph.c
#include "character/face_morph.h"
#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FACE_MORPH_MAX_BANKS 16
#define FACE_MORPH_MAX_MISSES 32

typedef struct {
    uint32_t vIdx;
    float    dx;
    float    dy;
    float    dz;
} MorphDeltaEntry;

typedef struct {
    uint32_t         count;
    MorphDeltaEntry *entries;
} MorphChannelData;

typedef struct {
    bool             loaded;
    char             bodyId[48];
    uint32_t         primIndex;
    uint32_t         baseVertCount;
    uint32_t         channelCount;
    MorphChannelData channels[FACE_MORPH_COUNT];
    unsigned char   *affectedMask; // 1 byte per vertex (1 if any channel touches it)
} FaceMorphBank;

static FaceMorphBank s_banks[FACE_MORPH_MAX_BANKS];
static char          s_misses[FACE_MORPH_MAX_MISSES][48];
static int           s_missCount = 0;
static bool          s_defaultsTried = false;

static void FreeBank(FaceMorphBank *b) {
    if (!b) return;
    for (int i = 0; i < FACE_MORPH_COUNT; ++i) {
        free(b->channels[i].entries);
        b->channels[i].entries = NULL;
        b->channels[i].count = 0;
    }
    free(b->affectedMask);
    memset(b, 0, sizeof(*b));
}

static uint32_t ReadU32LE(const unsigned char *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static float ReadF32LE(const unsigned char *p) {
    uint32_t bits = ReadU32LE(p);
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

static FaceMorphBank *FindBank(const char *bodyId) {
    if (!bodyId || !bodyId[0]) return NULL;
    if (!s_defaultsTried) FaceMorph_InitDefaults();
    for (int i = 0; i < FACE_MORPH_MAX_BANKS; ++i) {
        if (s_banks[i].loaded && strcmp(s_banks[i].bodyId, bodyId) == 0)
            return &s_banks[i];
    }
    return NULL;
}

void FaceMorph_InitDefaults(void) {
    if (s_defaultsTried) return;
    s_defaultsTried = true;
    FaceMorph_LoadBank("male_body",   "assets/characters/morphs/male_face_morphs.bin");
    FaceMorph_LoadBank("female_body", "assets/characters/morphs/female_face_morphs.bin");
}

bool FaceMorph_LoadBank(const char *bodyId, const char *binPath) {
    if (!bodyId || !bodyId[0] || !binPath || !binPath[0]) return false;

    int slot = -1;
    for (int i = 0; i < FACE_MORPH_MAX_BANKS; ++i) {
        if (s_banks[i].loaded && strcmp(s_banks[i].bodyId, bodyId) == 0) {
            slot = i;
            break;
        }
        if (slot < 0 && !s_banks[i].loaded) slot = i;
    }
    if (slot < 0) return false;

    int dataSize = 0;
    unsigned char *raw = LoadFileData(binPath, &dataSize);
    if (!raw || dataSize < 16) {
        if (raw) UnloadFileData(raw);
        TraceLog(LOG_WARNING, "FACE_MORPH: Could not load '%s' for '%s'", binPath, bodyId);
        return false;
    }

    if (memcmp(raw, "WFM1", 4) != 0) {
        UnloadFileData(raw);
        TraceLog(LOG_WARNING, "FACE_MORPH: Invalid magic in '%s'", binPath);
        return false;
    }

    uint32_t primIndex = ReadU32LE(raw + 4);
    uint32_t baseVertCount = ReadU32LE(raw + 8);
    uint32_t channelCount = ReadU32LE(raw + 12);
    if (baseVertCount == 0 || baseVertCount > 200000u || channelCount == 0 || channelCount > FACE_MORPH_COUNT) {
        UnloadFileData(raw);
        TraceLog(LOG_WARNING, "FACE_MORPH: Invalid header bounds in '%s'", binPath);
        return false;
    }

    FaceMorphBank next;
    memset(&next, 0, sizeof(next));
    strncpy(next.bodyId, bodyId, sizeof(next.bodyId) - 1);
    next.primIndex = primIndex;
    next.baseVertCount = baseVertCount;
    next.channelCount = channelCount;
    next.affectedMask = (unsigned char *)calloc(baseVertCount, 1);
    if (!next.affectedMask) {
        UnloadFileData(raw);
        return false;
    }

    size_t off = 16;
    bool ok = true;
    for (uint32_t c = 0; c < channelCount && ok; ++c) {
        if (off + 4 > (size_t)dataSize) { ok = false; break; }
        uint32_t count = ReadU32LE(raw + off);
        off += 4;
        if (count > baseVertCount) { ok = false; break; }
        size_t need = (size_t)count * 16u;
        if (off + need > (size_t)dataSize) { ok = false; break; }
        if (count > 0) {
            next.channels[c].entries = (MorphDeltaEntry *)malloc((size_t)count * sizeof(MorphDeltaEntry));
            if (!next.channels[c].entries) { ok = false; break; }
            next.channels[c].count = count;
            for (uint32_t k = 0; k < count; ++k) {
                uint32_t vi = ReadU32LE(raw + off);
                float dx = ReadF32LE(raw + off + 4);
                float dy = ReadF32LE(raw + off + 8);
                float dz = ReadF32LE(raw + off + 12);
                off += 16;
                if (vi >= baseVertCount || !isfinite(dx) || !isfinite(dy) || !isfinite(dz)) {
                    ok = false;
                    break;
                }
                next.channels[c].entries[k] = (MorphDeltaEntry){ vi, dx, dy, dz };
                next.affectedMask[vi] = 1u;
            }
        }
    }
    UnloadFileData(raw);

    if (!ok) {
        FreeBank(&next);
        TraceLog(LOG_WARNING, "FACE_MORPH: Corrupt payload in '%s'", binPath);
        return false;
    }

    FreeBank(&s_banks[slot]);
    next.loaded = true;
    s_banks[slot] = next;
    TraceLog(LOG_INFO, "FACE_MORPH: Loaded '%s' (%u verts, %u channels)",
             bodyId, next.baseVertCount, next.channelCount);
    return true;
}

bool FaceMorph_EnsureLoaded(const char *bodyOrHeadId) {
    if (!bodyOrHeadId || !bodyOrHeadId[0]) return false;
    if (FindBank(bodyOrHeadId) != NULL) return true;
    for (int i = 0; i < s_missCount; ++i) {
        if (strcmp(s_misses[i], bodyOrHeadId) == 0) return false;
    }
    char path[160];
    snprintf(path, sizeof(path), "assets/characters/morphs/%s_morphs.bin", bodyOrHeadId);
    if (FaceMorph_LoadBank(bodyOrHeadId, path)) return true;
    if (s_missCount < FACE_MORPH_MAX_MISSES) {
        strncpy(s_misses[s_missCount], bodyOrHeadId, sizeof(s_misses[0]) - 1);
        s_misses[s_missCount][sizeof(s_misses[0]) - 1] = '\0';
        s_missCount++;
    }
    return false;
}

void FaceMorph_Shutdown(void) {
    for (int i = 0; i < FACE_MORPH_MAX_BANKS; ++i)
        FreeBank(&s_banks[i]);
    s_missCount = 0;
    s_defaultsTried = false;
}

bool FaceMorph_HasNonZero(const float *weights, int count) {
    if (!weights || count <= 0) return false;
    int lim = (count < FACE_MORPH_COUNT) ? count : FACE_MORPH_COUNT;
    for (int i = 0; i < lim; ++i) {
        if (isfinite(weights[i]) && fabsf(weights[i]) > 1e-4f) return true;
    }
    return false;
}

bool FaceMorph_HasBank(const char *bodyId) {
    return FindBank(bodyId) != NULL;
}

bool FaceMorph_ApplyToBindBuffer(const char *bodyId, int primIndex,
                                 const float *basePositions, float *outPositions,
                                 int vertCount, const float *weights, int weightCount) {
    if (!basePositions || !outPositions || vertCount <= 0) return false;
    if (outPositions != basePositions)
        memcpy(outPositions, basePositions, (size_t)vertCount * 3u * sizeof(float));

    if (!FaceMorph_HasNonZero(weights, weightCount)) return false;
    const FaceMorphBank *bank = FindBank(bodyId);
    if (!bank || (int)bank->primIndex != primIndex || (int)bank->baseVertCount != vertCount)
        return false;

    bool moved = false;
    uint32_t lim = (weightCount < (int)bank->channelCount) ? (uint32_t)weightCount : bank->channelCount;
    for (uint32_t c = 0; c < lim; ++c) {
        float w = isfinite(weights[c]) ? weights[c] : 0.0f;
        if (w < -1.0f) w = -1.0f;
        if (w >  1.0f) w =  1.0f;
        if (fabsf(w) <= 1e-4f) continue;
        const MorphChannelData *ch = &bank->channels[c];
        for (uint32_t k = 0; k < ch->count; ++k) {
            const MorphDeltaEntry e = ch->entries[k];
            size_t i3 = (size_t)e.vIdx * 3u;
            outPositions[i3 + 0] += e.dx * w;
            outPositions[i3 + 1] += e.dy * w;
            outPositions[i3 + 2] += e.dz * w;
        }
        if (ch->count > 0) moved = true;
    }
    return moved;
}

void FaceMorph_RecomputeNormals(const char *bodyId, int primIndex,
                                const float *positions, const unsigned short *indices,
                                int triangleCount, const float *baseNormals,
                                float *outNormals, int vertCount) {
    if (!positions || !baseNormals || !outNormals || vertCount <= 0) return;
    memcpy(outNormals, baseNormals, (size_t)vertCount * 3u * sizeof(float));
    if (!indices || triangleCount <= 0) return;

    const FaceMorphBank *bank = FindBank(bodyId);
    if (!bank || (int)bank->primIndex != primIndex || (int)bank->baseVertCount != vertCount)
        return;

    float *acc = (float *)calloc((size_t)vertCount * 3u, sizeof(float));
    if (!acc) return;

    for (int t = 0; t < triangleCount; ++t) {
        unsigned short a = indices[t * 3 + 0];
        unsigned short b = indices[t * 3 + 1];
        unsigned short c = indices[t * 3 + 2];
        if (a >= vertCount || b >= vertCount || c >= vertCount) continue;
        if (!bank->affectedMask[a] && !bank->affectedMask[b] && !bank->affectedMask[c]) continue;

        float ax = positions[a * 3 + 0], ay = positions[a * 3 + 1], az = positions[a * 3 + 2];
        float bx = positions[b * 3 + 0], by = positions[b * 3 + 1], bz = positions[b * 3 + 2];
        float cx = positions[c * 3 + 0], cy = positions[c * 3 + 1], cz = positions[c * 3 + 2];
        float ux = bx - ax, uy = by - ay, uz = bz - az;
        float vx = cx - ax, vy = cy - ay, vz = cz - az;
        float nx = uy * vz - uz * vy;
        float ny = uz * vx - ux * vz;
        float nz = ux * vy - uy * vx;

        if (bank->affectedMask[a]) { acc[a*3+0] += nx; acc[a*3+1] += ny; acc[a*3+2] += nz; }
        if (bank->affectedMask[b]) { acc[b*3+0] += nx; acc[b*3+1] += ny; acc[b*3+2] += nz; }
        if (bank->affectedMask[c]) { acc[c*3+0] += nx; acc[c*3+1] += ny; acc[c*3+2] += nz; }
    }

    for (int i = 0; i < vertCount; ++i) {
        if (!bank->affectedMask[i]) continue;
        float nx = acc[i*3+0], ny = acc[i*3+1], nz = acc[i*3+2];
        float lenSq = nx*nx + ny*ny + nz*nz;
        if (lenSq > 1e-12f) {
            float inv = 1.0f / sqrtf(lenSq);
            outNormals[i*3+0] = nx * inv;
            outNormals[i*3+1] = ny * inv;
            outNormals[i*3+2] = nz * inv;
        }
    }
    free(acc);
}

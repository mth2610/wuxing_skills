// character/face_morph.h
// Zero-seam spawn-time sparse face morph engine ("WFM1").
// Applies 11 orthogonal facial displacement deltas into a character's cloned
// base-body bind buffer ONCE on spawn/edit (0 extra draw calls, 0 ms/frame).
#ifndef FACE_MORPH_H
#define FACE_MORPH_H

#include <stdbool.h>
#include <stdint.h>

#define FACE_MORPH_COUNT 11

typedef enum {
    FACE_MORPH_FACE_WIDTH = 0,
    FACE_MORPH_JAW_WIDTH,
    FACE_MORPH_CHIN_LENGTH,
    FACE_MORPH_CHEEKBONE,
    FACE_MORPH_EYE_SIZE,
    FACE_MORPH_EYE_SLANT,
    FACE_MORPH_NOSE_LENGTH,
    FACE_MORPH_NOSE_WIDTH,
    FACE_MORPH_MOUTH_WIDTH,
    FACE_MORPH_BROW_HEIGHT,
    FACE_MORPH_ELDER_GAUNT
} FaceMorphChannel;

typedef struct {
    float weights[FACE_MORPH_COUNT]; // clamped [-1.0f .. +1.0f]
} FaceMorphParams;

void FaceMorph_InitDefaults(void);
bool FaceMorph_LoadBank(const char *bodyId, const char *binPath);
// Auto-loads assets/characters/morphs/<id>_morphs.bin on first use (caches misses).
bool FaceMorph_EnsureLoaded(const char *bodyOrHeadId);
void FaceMorph_Shutdown(void);

bool FaceMorph_HasNonZero(const float *weights, int count);
bool FaceMorph_HasBank(const char *bodyId);

// Applies weighted sparse deltas from `bodyId`'s bank onto `outPositions`
// (starting from `basePositions`). Returns true if any vertex moved.
bool FaceMorph_ApplyToBindBuffer(const char *bodyId, int primIndex,
                                 const float *basePositions, float *outPositions,
                                 int vertCount, const float *weights, int weightCount);

// Recomputes smooth normals for triangles touching vertices moved by `bodyId`'s bank.
void FaceMorph_RecomputeNormals(const char *bodyId, int primIndex,
                                const float *positions, const unsigned short *indices,
                                int triangleCount, const float *baseNormals,
                                float *outNormals, int vertCount);

#endif // FACE_MORPH_H

#ifndef CHARACTER_COMPUTE_SKINNING_H
#define CHARACTER_COMPUTE_SKINNING_H

#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

// AAA Phase 7 — GPU Compute Morph-Target & Linear Blend Skinning Dispatcher.
// Evaluates base mesh + morph deltas + 4-bone LBS entirely on GPU compute into
// double-buffered curr/prev vertex SSBOs, eliminating mid-frame UpdateMeshBuffer()
// render-pass splits (ENGINE_LANDMINES.md §30) and supplying exact previous-frame
// skinned positions for Motion-TAA & Motion Blur.

#define COMPUTE_SKIN_MAX_BONES 64

typedef struct {
    unsigned int baseVertSsbo;     // vec4 pos, vec4 normal, vec4 tangent, uvec4 boneIds, vec4 boneWeights
    unsigned int morphDeltaSsbo;   // optional packed morph target deltas
    unsigned int outVertSsbo[2];   // ping-pong curr/prev deformed vertex buffers
    int          vertexCount;
    int          currSlot;
    bool         ready;
} ComputeSkinMesh;

void ComputeSkinning_Init(void);
void ComputeSkinning_Shutdown(void);
bool ComputeSkinning_IsAvailable(void);

// Dispatch morph + 4-bone skinning compute pass for `mesh`. Swaps curr/prev slots.
void ComputeSkinning_Dispatch(ComputeSkinMesh *mesh, const Vector4 *boneRows, int boneCount,
                              float morphWeight0, float morphWeight1);

#endif // CHARACTER_COMPUTE_SKINNING_H

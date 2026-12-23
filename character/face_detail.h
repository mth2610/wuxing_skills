// character/face_detail.h
// Shared texture-composite cache for UV-aligned facial detail decals
// (elder wrinkles, sword scar, weathered farmer, cheek blush, gaunt hollows).
// Zero extra draw calls, zero extra shader edits, 100% rlvk compatible.
#ifndef FACE_DETAIL_H
#define FACE_DETAIL_H

#include "raylib.h"

typedef enum {
    FACE_DETAIL_NONE = 0,
    FACE_DETAIL_ELDER,     // Crow's feet, forehead & nasolabial wrinkles
    FACE_DETAIL_SCAR,      // Diagonal healed blade scar
    FACE_DETAIL_WEATHERED, // Sun-tanned farmer cheeks/brow
    FACE_DETAIL_BLUSH,     // Gentle rosy cheeks & warm lip tint
    FACE_DETAIL_GAUNT,     // Shadowed temples & age hollows
    FACE_DETAIL_COUNT
} FaceDetailId;

const char *FaceDetail_GetLabelVN(int detailId);

// Returns a cached Texture2D containing `baseModel`'s diffuse map alpha-composited
// with the requested UV-aligned detail PNG, or {0} if detailId == 0 / unavailable.
Texture2D FaceDetail_GetCompositeTexture(const char *bodyId, Model baseModel, int detailId);
// Returns a cached neutral-bright grayscale strand texture derived from a dark
// ink-hair diffuse map so multiplicative tinting can render brown/grey/silver hair.
// Returns {0} if the source texture is already bright or unavailable.
Texture2D FaceDetail_GetNeutralHairTexture(Model hairModel);
void      FaceDetail_Shutdown(void);

#endif // FACE_DETAIL_H

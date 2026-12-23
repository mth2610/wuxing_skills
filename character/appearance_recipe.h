// character/appearance_recipe.h
// Unified appearance palette, morph labels, and preset table shared by
// Player Character Creation (ui_char_create.c) and NPCs (bai_dau_episode.c).
#ifndef APPEARANCE_RECIPE_H
#define APPEARANCE_RECIPE_H

#include "character/face_morph.h"
#include "character/face_detail.h"
#include "character/modular_character.h"
#include "raylib.h"

#define APPEARANCE_SKIN_TONE_COUNT  5
#define APPEARANCE_HAIR_COLOR_COUNT 6
#define APPEARANCE_PRESET_PER_SEX   6
#define APPEARANCE_HEAD_PER_SEX     6

typedef struct {
    const char *labelVN;
    Color       color;
} AppearanceSwatch;

typedef struct {
    const char *id;       // Archetype head item id under assets/characters/equipment/head/<id>.glb
    const char *labelVN;
} AppearanceHeadArchetype;

typedef struct {
    const char     *id;
    const char     *labelVN;
    const char     *headId; // Optional Tier-3 MODULAR_SLOT_HEAD id (graceful fallback if missing)
    const char     *hairId;
    const char     *eyebrowId;
    const char     *beardId;
    int             skinToneIdx;
    int             hairColorIdx;
    int             faceDetailId;
    FaceMorphParams morphs;
} AppearancePresetDef;

const AppearanceSwatch        *Appearance_GetSkinTone(int idx);
const AppearanceSwatch        *Appearance_GetHairColor(int idx);
const AppearancePresetDef     *Appearance_GetPreset(bool isFemale, int idx);
const AppearanceHeadArchetype *Appearance_GetHeadArchetype(bool isFemale, int idx);
const char                    *Appearance_GetMorphLabelVN(int channel);

// Applies skin/hair/brow/beard tints, face morphs, and face detail overlay to a ModularInstance.
void Appearance_ApplyToInstance(ModularInstance *inst, int skinToneIdx, int hairColorIdx,
                                int faceDetailId, const float *morphWeights, int morphCount);

#endif // APPEARANCE_RECIPE_H

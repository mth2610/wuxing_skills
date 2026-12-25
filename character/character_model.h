// character/character_model.h
// Real 3D character model + skeletal animation (raylib Model/ModelAnimation),
// supporting multi-variant martial arts action slots, clip swapping,
// direct-by-name triggers, and Mixamo/BVH animation pipelines.
//
// Separate module from core/ — this is character-specific, not a generic engine
// primitive. Counterpart to entities/'s pure gameplay logic. Callers map their
// own attack-type enum (e.g. entities/entities.h's BasicAttackType) to
// CharacterAnimSlot themselves.
//
// Safe with no asset present: CharacterModel_Load returns false if the file
// doesn't exist (or has too few animation clips) and every other function
// becomes a silent no-op — callers must check CharacterModel_IsLoaded()
// before using this instead of procedural stick-figure fallbacks.

#ifndef CHARACTER_MODEL_H
#define CHARACTER_MODEL_H

#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

#define CHAR_ANIM_MAX_VARIANTS 64

typedef enum {
    // Locomotion
    CHAR_ANIM_IDLE,
    CHAR_ANIM_WALK,
    CHAR_ANIM_RUN,

    // Agility / Airborne / Mobility
    CHAR_ANIM_JUMP,
    CHAR_ANIM_JUMP_DOWN, // Landing / jumping down from height (e.g. Mixamo Jumping Down)
    CHAR_ANIM_FALL,      // Mid-air falling loop (e.g. fall_a_loop)
    CHAR_ANIM_DODGE,

    // Unarmed Martial Arts (Quyền / Cước / Chưởng / Thủ)
    CHAR_ANIM_PUNCH,
    CHAR_ANIM_KICK,
    CHAR_ANIM_PALM,
    CHAR_ANIM_BLOCK,    // unarmed guard / brace
    CHAR_ANIM_PARRY,    // unarmed deflect / Taiji化勁

    // Sword Arts (Kiếm Pháp)
    CHAR_ANIM_SWORD_IDLE,
    CHAR_ANIM_SWORD_WALK,
    CHAR_ANIM_SWORD_RUN,
    CHAR_ANIM_SWORD_SLASH,
    CHAR_ANIM_SWORD_THRUST,
    CHAR_ANIM_SWORD_PARRY,
    CHAR_ANIM_SWORD_BLOCK,
    CHAR_ANIM_SWORD_CAST,
    CHAR_ANIM_SWORD_DODGE,
    CHAR_ANIM_SWORD_HIT,
    CHAR_ANIM_SWORD_JUMP_SLASH,

    // Qi / Skills (Nội Công & Chiêu Thức)
    CHAR_ANIM_CAST,     // skill-cast flourish — triggered on a successful CastSkill
    CHAR_ANIM_MEDITATE, // Thiền Định / Qi gathering / Taiji stance loop

    // Reactions
    CHAR_ANIM_HIT,
    CHAR_ANIM_KNOCKDOWN,
    CHAR_ANIM_DEATH,

    // Water / Swimming
    CHAR_ANIM_SWIM,
    CHAR_ANIM_TREAD_WATER,

    // Khinh Công (Qinggong lightness-skill locomotion & aerial combat)
    CHAR_ANIM_KC_TAKEOFF,
    CHAR_ANIM_KC_ASCEND,
    CHAR_ANIM_KC_DOUBLE_JUMP,
    CHAR_ANIM_KC_GLIDE,
    CHAR_ANIM_KC_AIR_DASH,
    CHAR_ANIM_KC_FALL,
    CHAR_ANIM_KC_LAND,
    CHAR_ANIM_KC_SPRINT,
    CHAR_ANIM_KC_STANCE,
    CHAR_ANIM_KC_WALL_RUN_L,
    CHAR_ANIM_KC_WALL_RUN_R,

    CHAR_ANIM_COUNT
} CharacterAnimSlot;

// Per-character playback state — one of these per character instance (e.g. PlayerEntity.anim).
typedef struct CharacterAnimState {
    int   frame;
    float frameTimer;
    CharacterAnimSlot currentSlot;
    int   activeVariant;    // which variant (0..count-1) of currentSlot is active
    int   activeAnimIndex;  // raw ModelAnimation index currently playing (-1 if none)
    bool  oneShotActive;    // true while an action one-shot is playing
    float oneShotSpeed;     // playback multiplier for the current one-shot (1.0 = clip's natural speed)
    int   prevAnimIndex;    // previous clip index for cross-fade blending (-1 if none)
    int   prevFrame;        // live advancing frame in prevAnimIndex during cross-fade
    float prevFrameTimer;   // fractional frame accumulator for prevAnimIndex
    float prevSpeed;        // playback speed of prevAnimIndex during cross-fade
    float blendTimer;       // elapsed blend time in seconds
    float blendDuration;    // total cross-fade duration in seconds (0 = instant)
    bool  hideWeapons;      // draw this pose bare-handed without touching the loadout
} CharacterAnimState;

// Returns normalized [0..1] progress of the active one-shot clip (1.0 if idle/looping).
float CharacterModel_GetOneShotProgress(const CharacterAnimState *state);

// Loads (once, cached via core/resource_manager.h) the shared character Model + its
// animation clips from filePath (e.g. "assets/characters/player.glb").
// If filePath has no embedded animations, automatically loads from "assets/characters/animations/humanoid_anims.glb".
// Scans clips and matches them to CharacterAnimSlot slots and variants.
// Also reads "assets/characters/player_anims.json" if present to override mappings.
bool CharacterModel_Load(const char *filePath);

// Decoupled loader: loads mesh from meshPath and animation clips from animBankPath.
bool CharacterModel_LoadEx(const char *meshPath, const char *animBankPath);
bool CharacterModel_IsLoaded(void);

void CharacterModel_ResetState(CharacterAnimState *state);

// Advances playback. isMoving picks IDLE vs WALK/RUN when no one-shot is active;
// a one-shot plays through once and then reverts to IDLE/WALK automatically.
void CharacterModel_Update(CharacterAnimState *state, float dt, bool isMoving);
void CharacterModel_UpdateLocomotion(CharacterAnimState *state, float dt, CharacterAnimSlot baseSlot);

// Starts a one-shot animation on a slot (variant 0 by default).
// A new trigger interrupts and replaces any one-shot still playing.
void CharacterModel_Trigger(CharacterAnimState *state, CharacterAnimSlot slot);

// Same, with custom duration scaling so the clip finishes in `seconds`.
// seconds <= 0.0f plays at the clip's natural speed.
void CharacterModel_TriggerTimed(CharacterAnimState *state, CharacterAnimSlot slot, float seconds);

// Starts a specific variant of an action slot (e.g. variant 1 of SWORD_SLASH).
// If variantIndex is out of range, clamps to the closest valid variant.
void CharacterModel_TriggerVariant(CharacterAnimState *state, CharacterAnimSlot slot, int variantIndex);
void CharacterModel_TriggerVariantTimed(CharacterAnimState *state, CharacterAnimSlot slot, int variantIndex, float seconds);

// Backward-compatible wrappers for existing codebase calls:
void CharacterModel_TriggerAttack(CharacterAnimState *state, CharacterAnimSlot slot);
void CharacterModel_TriggerAttackTimed(CharacterAnimState *state, CharacterAnimSlot slot, float seconds);

// Plays ANY loaded animation clip directly by name (case-insensitive substring match).
// E.g. CharacterModel_TriggerByName(state, "jumping_down", 0.0f);
// Returns true if a matching clip was found and triggered, false otherwise.
bool CharacterModel_TriggerByName(CharacterAnimState *state, const char *clipName, float seconds);

// For skills timed to a measured pose. Plays the clip in the requested
// duration (minimum one animation frame) without the usual speed clamp.
bool CharacterModel_TriggerByNameExact(CharacterAnimState *state, const char *clipName, float seconds);

// Directly triggers an animation clip by its raw index (0..CharacterModel_GetTotalAnimCount() - 1).
bool CharacterModel_TriggerByIndex(CharacterAnimState *state, int animIndex, float seconds);

// Slot & Variant configuration & query:
int  CharacterModel_GetVariantCount(CharacterAnimSlot slot);
int  CharacterModel_GetSlotAnimIndex(CharacterAnimSlot slot, int variantIndex);
bool CharacterModel_SetSlotVariant(CharacterAnimSlot slot, int variantIndex, int animIndex);
bool CharacterModel_AddSlotVariant(CharacterAnimSlot slot, int animIndex);
void CharacterModel_ClearSlotVariants(CharacterAnimSlot slot);

// Raw animation introspection:
int         CharacterModel_GetTotalAnimCount(void);
int         CharacterModel_FindAnimIndex(const char *name);
const char* CharacterModel_GetAnimName(int animIndex);
float       CharacterModel_GetAnimDuration(int animIndex);

// Prints a diagnostic table of all loaded animations, slot mappings, and variants to TraceLog.
void CharacterModel_PrintInfo(void);

// Draws the shared Model posed per state at position, facing yawRadians (around +Y),
// scaled by `scale`. No-op if CharacterModel_IsLoaded() is false.
void CharacterModel_Draw(const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint);

// Optional draw-scoped body pitch/roll tilt pivoted around local (0, pivotY, 0).
// +pitchRadians pitches the torso/head forward along facing direction (e.g. headfirst dive).
// Callers must reset to (0, 0, 0) immediately after CharacterModel_Draw.
void CharacterModel_SetBodyTilt(float pitchRadians, float rollRadians, float pivotY);

// Draws an arbitrary humanoid Model (boss, minion, hero) posed per state using
// the shared animation clips loaded by CharacterModel.
void CharacterModel_DrawCustom(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint);

// Draws a humanoid Model with optional selective body deflation to eliminate clipping through outerwear (robes, pants).
void CharacterModel_DrawCustomEx(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint, bool deflateTorso, bool deflateLegs);

// Draws a skinned garment whose secondary `cloth_*` bones are driven by the
// given spring-bone solver instead of the (absent) animation channels, so tà áo,
// tay áo thụng and dải lụa follow both the animation and the wind.
// Pass NULL to fall back to rigid parent-follow.
struct SpringBoneSystem;
void CharacterModel_DrawCustomCloth(Model customModel, const CharacterAnimState *state, Vector3 position,
                                    float yawRadians, float scale, Color tint,
                                    const struct SpringBoneSystem *spring);

// Variant of CharacterModel_DrawCustomCloth with optional torso/leg deflation (e.g. pants worn under a robe).
void CharacterModel_DrawCustomClothEx(Model customModel, const CharacterAnimState *state, Vector3 position,
                                      float yawRadians, float scale, Color tint,
                                      bool deflateTorso, bool deflateLegs,
                                      const struct SpringBoneSystem *spring);

// Render-thread preparation for a modular mesh. Does not step its animation.
void CharacterModel_PrewarmSkin(Model model, const CharacterAnimState *state,
                                bool deflateTorso, bool deflateLegs, bool privateBuffers);
// Evaluates skeletal animation pose into `model.boneMatrices` without drawing,
// so posed clones (e.g. VFX_FrostEcho) snapshot an exact combat frame instead of T-pose.
bool CharacterModel_PoseBoneMatrices(Model model, const CharacterAnimState *state);
// GPU hardware skinning helpers (4-bone LBS in vertex shader via u_boneRows[192]).
bool CharacterModel_IsGpuSkinningEnabled(void);
void CharacterModel_EnsureGpuSkinAttribs(Model *model);
bool CharacterModel_EvalSkinnedVertex(Model model, int meshIndex, int vertIndex, Vector3 *outPos);
// Optional draw-scoped per-material tint & diffuse texture override (used by modular_character
// for skin tones, mat[0]-only hair color keeping gold/jade pins intact, garment dyes, and face details).
typedef struct CharacterDrawOverrides {
    bool      tintOnlyFirstMat;
    Color     mat0Tint;
    Texture2D diffuseTexOverride;
    int       diffuseMatIdx;       // -1 = all materials, >=0 = specific material index
    bool      headMaterialProfile; // True for MODULAR_SLOT_HEAD: prim[0]=skin SSS, prim[1]=glossy eyes, prim[2+]=alpha-cutout lashes
} CharacterDrawOverrides;

// Only exclusively owned modular buffers opt into pass-local skinning culling.
void CharacterModel_DrawModularPart(Model model, const CharacterAnimState *state, Vector3 position,
                                     float yawRadians, float scale, Color tint, bool deflateTorso,
                                     bool deflateLegs, const struct SpringBoneSystem *spring, bool privateBuffers);
void CharacterModel_DrawModularPartEx(Model model, const CharacterAnimState *state, Vector3 position,
                                       float yawRadians, float scale, Color tint, bool deflateTorso,
                                       bool deflateLegs, const struct SpringBoneSystem *spring, bool privateBuffers,
                                       const CharacterDrawOverrides *overrides);
void CharacterModel_DrawModularBody(Model model, const CharacterAnimState *state, Vector3 position,
                                     float yawRadians, float scale, Color tint, bool deflateTorso,
                                     bool deflateLegs, uint32_t hiddenMeshes, bool privateBuffers);
void CharacterModel_DrawModularBodyEx(Model model, const CharacterAnimState *state, Vector3 position,
                                       float yawRadians, float scale, Color tint, bool deflateTorso,
                                       bool deflateLegs, uint32_t hiddenMeshes, bool privateBuffers,
                                       const CharacterDrawOverrides *overrides);

// Clones a skinned Model's GPU VBOs and CPU anim buffers (sharing materials/skeleton/textures)
// so each remote hero has independent GPU vertex buffers on Vulkan (no pose overwrite).
Model CharacterModel_CloneSkinnedModel(Model src);
void  CharacterModel_UnloadSkinnedClone(Model *m);

// Getters for integration with visual composer / skill effects
struct MeshAdjacency;
Model CharacterModel_GetModel(void);
struct MeshAdjacency* CharacterModel_GetAdjacency(void);

// Samples a random point on the character's deformed animated mesh surface in O(1).
// Uses CPU-skinned animVertices so particles follow whatever animation is currently active.
bool CharacterModel_SampleSurfacePoint(Vector3 position, float yawRadians, float scale,
                                      Vector3 *outWorldPos, Vector3 *outWorldNormal);

// Queries bone transform in model space for socket attachments (e.g. right hand weapon, headgear, back scabbard).
// Evaluates active skeletal animation pose if state is provided, otherwise evaluates the bind pose.
// Returns true if bone was found and outBoneMatrix was populated.
bool CharacterModel_GetBoneTransform(const char *boneName, const CharacterAnimState *state, Matrix *outBoneMatrix);

#endif // CHARACTER_MODEL_H

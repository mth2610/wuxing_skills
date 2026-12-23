// character/modular_character.h
// Modular Character Customization & Swarm Minion System for Wuxing Skills.
//
// Features:
// 1. Decoupled Modular Slots: Base body, clothing (torso, legs, boots, bracers),
//    rigid sockets (headgear, mask, hair, waist, back, weapons), and Full Outfits.
// 2. Full Outfit & Body Masking: Full robes occupy multiple slots (occupiedSlotsMask)
//    and suppress underlying modular clothes and base body mesh to eliminate clipping.
// 3. Shared Skeleton & Animation Retargeting: Reuses standard humanoid rig across
//    all characters (hero, boss, minion) without duplicate skeletons or memory bloat.
// 4. Clustered Minion Rendering: Evaluates CPU pose once for a swarm type, then
//    renders 50+ minion instances with custom scale/position/tint at 60+ FPS.

#ifndef MODULAR_CHARACTER_H
#define MODULAR_CHARACTER_H

#include "raylib.h"
#include "character/character_model.h"
#include "character/spring_bone.h"
#include "character/weapon_trail.h"
#include <stdbool.h>
#include <stdint.h>

#define MODULAR_MAX_SKINNED_PARTS  8
#define MODULAR_MAX_SOCKETS        8
#define MODULAR_MAX_ITEMS        256
#define MODULAR_MAX_MINION_BATCH  64
#define MODULAR_MAX_BODY_COVERAGE  4
#define MODULAR_FACE_MORPH_COUNT  11

// Equipment slots (15 granular slots supporting Modular & Full Outfits)
typedef enum {
    MODULAR_SLOT_BASE_BODY = 0, // Thân thể (Master skeleton & naked mesh)
    MODULAR_SLOT_HAIR,          // Mái tóc / Trâm cài (Hair & Hairpins)
    MODULAR_SLOT_EYEBROWS,      // Lông mày & lông mi (Eyebrows & Eyelashes)
    MODULAR_SLOT_BEARD,         // Râu & tóc mai (Beard, Mustache & Sideburns — optional)
    MODULAR_SLOT_HEADGEAR,      // Nón lá, mũ quan, khăn đóng
    MODULAR_SLOT_MASK,          // Mặt nạ, khăn che mặt dạ hành
    MODULAR_SLOT_TORSO,         // Y phục (Áo trong, áo giao lĩnh, giáp ngực)
    MODULAR_SLOT_LEGS,          // Hạ phục (Quần võ hiệp, thường phục)
    MODULAR_SLOT_BOOTS,         // Chiến hài, giày da, hia
    MODULAR_SLOT_BRACERS,       // Hộ uyển, bao tay thép
    MODULAR_SLOT_WAIST,         // Đai lưng, ngọc bội, túi gấm
    MODULAR_SLOT_BACK,          // Phi phong, áo choàng, vỏ kiếm sau lưng
    MODULAR_SLOT_WEAPON_R,      // Binh khí tay phải (Kiếm / Đao / Quyền)
    MODULAR_SLOT_WEAPON_L,      // Binh khí tay trái (Khiên / Đoản kiếm)
    MODULAR_SLOT_FULL_OUTFIT,   // Trang phục nguyên bộ (Trường bào, Đạo bào toàn thân)
    MODULAR_SLOT_HEAD,          // Dedicated high-res modular head (Tier 2/3; hides base body head)
    MODULAR_SLOT_COUNT
} ModularSlot;

// Occupied slot bitmasks for Full Outfits
#define MODULAR_OCCUPIED_TORSO    (UINT32_C(1) << MODULAR_SLOT_TORSO)
#define MODULAR_OCCUPIED_LEGS     (UINT32_C(1) << MODULAR_SLOT_LEGS)
#define MODULAR_OCCUPIED_BOOTS    (UINT32_C(1) << MODULAR_SLOT_BOOTS)
#define MODULAR_OCCUPIED_BRACERS  (UINT32_C(1) << MODULAR_SLOT_BRACERS)
#define MODULAR_OCCUPIED_OUTFIT   (MODULAR_OCCUPIED_TORSO | MODULAR_OCCUPIED_LEGS)

// Entity performance tier
typedef enum {
    MODULAR_TIER_HERO = 0, // Max 4 players: dynamic per-instance deformation + full sockets
    MODULAR_TIER_BOSS,     // Max 2 bosses: high-detail mesh + boss-specific sockets
    MODULAR_TIER_MINION    // Up to 50 swarm units: clustered pose sharing (single skinning pass)
} ModularTier;

// One authored coverage mask for a specific base body's mesh layout.
typedef struct {
    char     bodyId[48];
    uint32_t hiddenMeshes;
} ModularBodyCoverage;

// Registered item in the asset library
typedef struct {
    char        id[48];
    ModularSlot slot;
    bool        isSkinned;      // true = deforming clothing, false = rigid socket attachment
    char        boneSocket[32]; // For sockets: name of parent bone (e.g. "mixamorig:RightHand")
    Matrix      localOffset;    // Local translation/rotation at attachment point
    Model       model;
    bool        loaded;
    bool        hasClothBones;  // Precomputed: true if model skeleton contains any `cloth*` bone
    ModularBodyCoverage bodyCoverage[MODULAR_MAX_BODY_COVERAGE];
} ModularItemDef;

// Active loadout for an entity (what it wears and wields)
typedef struct {
    int itemIndices[MODULAR_SLOT_COUNT]; // index into s_itemRegistry (-1 if empty)
} ModularLoadout;

// Entity instance state
typedef struct {
    ModularTier        tier;
    ModularLoadout     loadout;
    CharacterAnimState animState;
    Vector3            position;
    float              yaw;
    float              scale;
    Color              tint;
    bool               active;
    uint32_t           occupiedSlotsMask; // Bitmask of slots suppressed by Full Outfit
    bool               hideBaseBody;      // Suppress base naked body to eliminate clipping
    SpringBoneSystem   springBones;       // Secondary bone-driven motion for cloth/robes/sleeves
    double             lastClothStepTime; // Guards against stepping the same instance twice a frame
    WeaponTrail        weaponTrail;       // Real-time blade ribbon trail (Sweep slash aesthetic)
    bool               useUniqueGpuBuffers; // True for remote heroes so Vulkan VBOs never collide
    Color              slotTints[MODULAR_SLOT_COUNT]; // Per-slot tint (WHITE = none); HAIR tints mat[0] only
    float              faceMorphWeights[MODULAR_FACE_MORPH_COUNT]; // Spawn-time face morph weights [-1..+1]
    uint32_t           faceMorphStamp;      // Bumped when faceMorphWeights change (invalidates morphed bind buffer)
    int                faceDetailId;        // 0=none, 1=elder, 2=scar, 3=weathered, 4=blush, 5=gaunt
} ModularInstance;

// Clustered minion render item
typedef struct {
    Vector3 position;
    float   yaw;
    float   scale;
    Color   tint;
} ModularMinionBatchItem;

// -----------------------------------------------------------------------------
// System Lifecycle & Asset Registry
// -----------------------------------------------------------------------------

void ModularSystem_Init(void);
// Share one cloth/weapon-trail step across the render passes of this frame.
void ModularSystem_BeginFrame(uint64_t frameId, float rawDelta);
void ModularSystem_Shutdown(void);

// Registers an item (body, clothing, weapon, hat) into the library
int  ModularSystem_RegisterItem(const char *id, ModularSlot slot, bool isSkinned,
                                const char *boneSocket, Vector3 offsetPos, Vector3 offsetRotEuler,
                                const char *modelGlbPath);
void ModularSystem_SetBodyCoverage(int itemIndex, const ModularBodyCoverage coverage[MODULAR_MAX_BODY_COVERAGE]);

// Lookup item by ID (O(1) hash lookup)
int  ModularSystem_FindItem(const char *id);

// Read-only access to a registered item's definition (NULL when the index is
// out of range). Used by tests/tools that need the loaded Model's buffers.
const ModularItemDef* ModularSystem_GetItem(int index);

// -----------------------------------------------------------------------------
// Instance Management
// -----------------------------------------------------------------------------

// Initializes an instance with a default loadout
void ModularInstance_Init(ModularInstance *inst, ModularTier tier);

// Releases per-instance cloned VBOs and auto-refitted vertex buffers.
// Must be called when a ModularInstance (e.g. remote hero / boss) is destroyed.
void ModularInstance_ReleaseRenderCache(ModularInstance *inst);

// Equips an item into a slot
bool ModularInstance_Equip(ModularInstance *inst, ModularSlot slot, const char *itemId);
bool ModularInstance_EquipIndex(ModularInstance *inst, ModularSlot slot, int itemIndex);

// Atomically commits a complete loadout once, rebuilding cloth only if skinned garments changed.
bool ModularInstance_ApplyLoadout(ModularInstance *inst, const ModularLoadout *loadout,
                                  uint32_t occupiedSlotsMask, bool hideBaseBody);

// Returns true if the instance currently has an active weapon equipped in
// MODULAR_SLOT_WEAPON_R (and not suppressed by occupiedSlotsMask).
bool ModularInstance_HasWeapon(const ModularInstance *inst);

// Per-slot tint & face customization (zero extra draw calls / zero per-frame GPU overhead).
// For MODULAR_SLOT_HAIR, only material 0 (hair strands) is tinted so gold/jade pins stay authentic.
void ModularInstance_SetSlotTint(ModularInstance *inst, ModularSlot slot, Color tint);
void ModularInstance_SetFaceMorphWeights(ModularInstance *inst, const float *weights, int count);
void ModularInstance_SetFaceDetail(ModularInstance *inst, int detailId);

// Advances animation playback for an instance (auto-detecting equipped weapon stance)
void ModularInstance_Update(ModularInstance *inst, float dt, bool isMoving);

// Advances ONLY the secondary-motion solver, against the animation pose the
// instance currently holds. Split out of ModularInstance_Update because the
// world owns the animation clock (it steps the shared CharacterAnimState itself
// and then draws through CharacterModel_Draw), yet the cloth still has to be
// simulated against that exact pose. Calling it twice in one frame is a no-op.
void ModularInstance_UpdateCloth(ModularInstance *inst, float dt);

// Rebuilds secondary-motion (spring bone) chains from the equipped skinned
// garments' own `cloth_*` bones. Called automatically when the loadout changes.
void ModularInstance_RebuildCloth(ModularInstance *inst);

// The optional visitor receives each prepared mesh with its color material shader.
// A socket uses the rigid attachment draw path, whose shadow draw disables face culling.
typedef void (*ModularPreparedMeshFn)(const Mesh *mesh, Shader shader, bool socket, void *userData);
// Prepare mesh clones, garment refits and socket bounds on the render thread after
// assigning the loadout. The visitor must not modify the wardrobe or its models.
void ModularInstance_Prewarm(const ModularInstance *inst, ModularPreparedMeshFn visit, void *userData);

// Draws a Hero or Boss instance with all equipped clothing and socketed attachments
void ModularInstance_Draw(ModularInstance *inst);
void ModularInstance_DrawWithState(ModularInstance *inst, const CharacterAnimState *state,
                                   Vector3 position, float yawRadians, float scale, Color tint);

// Queries world-space blade base, blade tip, and instantaneous swing plane normal
// from the equipped right-hand weapon socket and weapon trail history.
bool ModularInstance_GetBladeKinematics(const ModularInstance *inst,
                                        Vector3 *outWorldBase, Vector3 *outWorldTip,
                                        Vector3 *outSwingDir, Vector3 *outPlaneNormal);

// Tints & styles the instance's weapon trail by Wuxing element (0=Water..4=Metal, 5=Taiji).
void ModularInstance_SetWeaponTrailElement(ModularInstance *inst, int element);

// Explicitly sets the GPU VFX_SlashPreset on the instance's weapon trail (-1 = legacy).
void ModularInstance_SetWeaponTrailPreset(ModularInstance *inst, int slashPreset);

// Temporarily overrides the weapon trail style/width/glow during a skill swing.
void ModularInstance_PushWeaponTrailOverride(ModularInstance *inst, int slashPreset,
                                             float widthScale, float glowScale, float duration);

// Calculates world transform for rigid socket attachment (fallback to calibrated socket anchors)
bool ModularSystem_GetSocketMatrix(Vector3 charPos, float charYaw, float charScale,
                                   ModularSlot slot, Matrix localOffset, Matrix *outMatrix);

// Calculates world transform for socket attachment with skeletal bone tracking
bool ModularSystem_GetSocketMatrixEx(Vector3 charPos, float charYaw, float charScale,
                                     ModularSlot slot, const char *boneSocket,
                                     const CharacterAnimState *animState,
                                     Matrix localOffset, Matrix *outMatrix);

// -----------------------------------------------------------------------------
// High-Scale Swarm Minion Batch Rendering (50+ Minions at 60+ FPS)
// -----------------------------------------------------------------------------

void ModularSystem_DrawMinionBatch(int baseBodyItemIndex, int weaponItemIndex,
                                  const CharacterAnimState *sharedAnimState,
                                  const ModularMinionBatchItem *items, int itemCount);

#endif // MODULAR_CHARACTER_H

# Character Module — API Reference

> Pure interface reference for the `character/` module.
> Governed by `DOC_ARCHITECTURE.md` (API archetype: pure signatures, contracts, invariants, no status or debugging logs).
> For runtime traps and lessons learned, see `character/docs/LANDMINES.md`.

---

## 1. Quick Reference

### Character Model & Skeletal Animations (`character/character_model.h`)
```c
bool CharacterModel_Load(const char *filePath);
bool CharacterModel_LoadEx(const char *meshPath, const char *animBankPath);
bool CharacterModel_IsLoaded(void);
void CharacterModel_ResetState(CharacterAnimState *state);
void CharacterModel_Update(CharacterAnimState *state, float dt, bool isMoving);
void CharacterModel_Trigger(CharacterAnimState *state, CharacterAnimSlot slot);
void CharacterModel_TriggerTimed(CharacterAnimState *state, CharacterAnimSlot slot, float seconds);
void CharacterModel_TriggerVariant(CharacterAnimState *state, CharacterAnimSlot slot, int variantIndex);
void CharacterModel_TriggerVariantTimed(CharacterAnimState *state, CharacterAnimSlot slot, int variantIndex, float seconds);
bool CharacterModel_TriggerByName(CharacterAnimState *state, const char *clipName, float seconds);
bool CharacterModel_TriggerByNameExact(CharacterAnimState *state, const char *clipName, float seconds);
bool CharacterModel_TriggerByIndex(CharacterAnimState *state, int animIndex, float seconds);

void CharacterModel_Draw(const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint);
void CharacterModel_DrawCustom(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint);
void CharacterModel_DrawCustomEx(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint, bool deflateTorso, bool deflateLegs);
void CharacterModel_DrawCustomCloth(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint, const struct SpringBoneSystem *spring);
void CharacterModel_DrawCustomClothEx(Model customModel, const CharacterAnimState *state, Vector3 position, float yawRadians, float scale, Color tint, bool deflateTorso, bool deflateLegs, const struct SpringBoneSystem *spring);

bool CharacterModel_GetBoneTransform(const char *boneName, const CharacterAnimState *state, Matrix *outTransform);
bool CharacterModel_SampleSurfacePoint(const CharacterAnimState *state, Vector3 *outPos, Vector3 *outNormal);
```

`CharacterModel_TriggerByNameExact` plays a named clip in the requested time without the normal 0.5–2.25× speed limit. It rejects nonfinite durations and durations below one animation frame. Blend-in takes at most 20% of the requested duration. A draw pose with `CharacterAnimState.hideWeapons` hides both hand weapons and clears the blade trail while preserving equipped items.

### Modular Character System (`character/modular_character.h`)
```c
void ModularSystem_Init(void);
void ModularSystem_Shutdown(void);
int  ModularSystem_RegisterItem(const char *id, ModularSlot slot, bool isSkinned, const char *boneSocket, Vector3 offsetPos, Vector3 offsetRotEuler, const char *modelGlbPath);
int  ModularSystem_FindItem(const char *id);
const ModularItemDef* ModularSystem_GetItem(int index);

void ModularInstance_Init(ModularInstance *inst, ModularTier tier);
bool ModularInstance_Equip(ModularInstance *inst, ModularSlot slot, const char *itemId);
bool ModularInstance_EquipIndex(ModularInstance *inst, ModularSlot slot, int itemIndex);
void ModularInstance_Update(ModularInstance *inst, float dt, bool isMoving);
void ModularInstance_RebuildCloth(ModularInstance *inst);
void ModularInstance_Draw(ModularInstance *inst);

bool ModularSystem_GetSocketMatrix(Vector3 charPos, float charYaw, float charScale, ModularSlot slot, Matrix localOffset, Matrix *outMatrix);
bool ModularSystem_GetSocketMatrixEx(Vector3 charPos, float charYaw, float charScale, ModularSlot slot, const char *boneSocket, const CharacterAnimState *animState, Matrix localOffset, Matrix *outMatrix);

void ModularSystem_DrawMinionBatch(int baseBodyItemIndex, int weaponItemIndex, const CharacterAnimState *sharedAnimState, const ModularMinionBatchItem *items, int itemCount);
```

### Spring Bone Physics (`character/spring_bone.h`)
```c
typedef Vector3 (*SpringWindFn)(Vector3 worldPos, void *userData);

void SpringBone_Init(SpringBoneSystem *sys);
void SpringBone_SetupWuxiaDefaults(SpringBoneSystem *sys);
int  SpringBone_RegisterModelCloth(SpringBoneSystem *sys, const struct Model *model);
int  SpringBone_Add(SpringBoneSystem *sys, const char *name, const char *parentBone, Vector3 localRestDir, float length, float stiffness, float damping, float gravityFactor);
void SpringBone_AddDefaultColliders(SpringBoneSystem *sys);
int  SpringBone_AddCollider(SpringBoneSystem *sys, const char *boneName, Vector3 offset, float radius);
void SpringBone_Update(SpringBoneSystem *sys, const struct CharacterAnimState *animState, Vector3 charPos, float charYaw, float charScale, float dt, Vector3 windVelocity);
void SpringBone_UpdateWithWind(SpringBoneSystem *sys, const struct CharacterAnimState *animState, Vector3 charPos, float charYaw, float charScale, float dt, SpringWindFn windFn, void *userData);
bool SpringBone_GetBoneWorldPos(const SpringBoneSystem *sys, const char *boneName, Vector3 *outHead, Vector3 *outTip);
bool SpringBone_GetBoneModelPose(const SpringBoneSystem *sys, const char *boneName, Vector3 *outHead, Vector3 *outDir);
bool SpringBone_GetBindPose(const SpringBoneSystem *sys, const char *boneName, Vector3 *outHead, Vector3 *outDir);
bool SpringBone_GetBoneMatrix(const SpringBoneSystem *sys, const char *boneName, Matrix *outMatrix);
void SpringBone_Reset(SpringBoneSystem *sys);
void SpringBone_DrawDebug(const SpringBoneSystem *sys);
```

### Weapon Trail System (`character/weapon_trail.h`)
```c
void WeaponTrail_Init(WeaponTrail *trail);
void WeaponTrail_Reset(WeaponTrail *trail);
void WeaponTrail_SetColors(WeaponTrail *trail, Color glowColor, Color coreColor);
void WeaponTrail_Sample(WeaponTrail *trail, Matrix weaponWorldMat, Vector3 localBase, Vector3 localTip, float dt, bool forceEmit);
void WeaponTrail_Fade(WeaponTrail *trail, float dt);
void WeaponTrail_Draw(const WeaponTrail *trail);
```

### Player Wardrobe & Catalog (`character/wardrobe_system.h`)
```c
void             Wardrobe_InitCatalog(void);
void             Wardrobe_ShutdownCatalog(void);
bool             Wardrobe_RegisterItem(const WardrobeCatalogItem *item);
const WardrobeCatalogItem* Wardrobe_GetCatalogItem(const char *id);
const WardrobeCatalogItem* Wardrobe_GetCatalogItemByIndex(int index);
int              Wardrobe_GetCatalogCount(void);
bool             Wardrobe_LoadCatalogFromFile(const char *jsonPath);
int              Wardrobe_ScanEquipmentFolders(const char *equipmentRoot);
bool             Wardrobe_HasModelPath(const char *modelPath);

void             PlayerWardrobe_Init(PlayerWardrobe *pw, const char *playerId);
bool             PlayerWardrobe_UnlockItem(PlayerWardrobe *pw, const char *itemId);
bool             PlayerWardrobe_HasItem(const PlayerWardrobe *pw, const char *itemId);
bool             PlayerWardrobe_Equip(PlayerWardrobe *pw, const char *itemId);
bool             PlayerWardrobe_Unequip(PlayerWardrobe *pw, ModularSlot slot);
void             PlayerWardrobe_CalculateStats(const PlayerWardrobe *pw, WardrobeItemStats *outStats);
CombatStance     PlayerWardrobe_GetCombatStance(const PlayerWardrobe *pw);

bool             PlayerWardrobe_SaveToFile(const PlayerWardrobe *pw, const char *filePath);
bool             PlayerWardrobe_LoadFromFile(PlayerWardrobe *pw, const char *filePath);

void             Wardrobe_InitGlobal(const char *savePath);
PlayerWardrobe*  Wardrobe_GetGlobalPlayer(void);
ModularInstance* Wardrobe_GetGlobalModularInstance(void);
bool             Wardrobe_SaveGlobal(void);
bool             Wardrobe_ApplyGlobal(void);
bool             Wardrobe_EquipGlobal(const char *itemId);
bool             Wardrobe_UnequipGlobal(ModularSlot slot);
```

---

## 2. Core Concepts & Architecture

The `character/` module is the visual and rendering counterpart to `entities/` pure gameplay logic. It provides:
1. **Skeletal Animation Playback**: Multi-variant animation slots driven by Mixamo humanoid rigs.
2. **Modular Wardrobe & Equipping**: Independent modular clothing, rigid socket attachments, and full outfits.
3. **Engine-Level Selective Body Deflation**: Dynamic mesh retraction during CPU skinning to prevent clothing clipping.
4. **Rig-Driven Verlet Cloth**: Secondary motion solved per garment from the asset's own `cloth_*` bones (chains, rest directions and lengths measured from bind pose + skinned mesh — no per-asset table), then exported back into that garment's bone matrices before CPU skinning.
5. **Persistent Wardrobe Collection**: Declarative JSON catalog plus runtime auto-discovery of `assets/characters/equipment/<slot>/*.glb`, save/load progression, and combat stance evaluation.

---

## 3. Data Structures & Enums

### `CharacterAnimSlot`
Defines 17 action slots across locomotion, martial strikes, sword arts, casting, and hit reactions:
```c
typedef enum {
    CHAR_ANIM_IDLE, CHAR_ANIM_WALK, CHAR_ANIM_RUN,
    CHAR_ANIM_JUMP, CHAR_ANIM_JUMP_DOWN, CHAR_ANIM_DODGE,
    CHAR_ANIM_PUNCH, CHAR_ANIM_KICK, CHAR_ANIM_PALM, CHAR_ANIM_BLOCK, CHAR_ANIM_PARRY,
    CHAR_ANIM_SWORD_IDLE, CHAR_ANIM_SWORD_WALK, CHAR_ANIM_SWORD_RUN,
    CHAR_ANIM_SWORD_SLASH, CHAR_ANIM_SWORD_THRUST,
    CHAR_ANIM_SWORD_PARRY, CHAR_ANIM_SWORD_BLOCK, CHAR_ANIM_SWORD_CAST,
    CHAR_ANIM_SWORD_DODGE, CHAR_ANIM_SWORD_HIT, CHAR_ANIM_SWORD_JUMP_SLASH,
    CHAR_ANIM_CAST, CHAR_ANIM_MEDITATE,
    CHAR_ANIM_HIT, CHAR_ANIM_KNOCKDOWN, CHAR_ANIM_DEATH,
    CHAR_ANIM_COUNT
} CharacterAnimSlot;
```

### `ModularSlot`
Defines 13 customizable equipment and socket locations:
```c
typedef enum {
    MODULAR_SLOT_BASE_BODY = 0, // Humanoid base mesh & master rig
    MODULAR_SLOT_HAIR,          // Hair & hairpins
    MODULAR_SLOT_HEADGEAR,      // Conical hats (Nón Lá), helmets
    MODULAR_SLOT_MASK,          // Face veils, masks
    MODULAR_SLOT_TORSO,         // Robes, tunics (Áo Giao Lĩnh)
    MODULAR_SLOT_LEGS,          // Martial pants (Quần Võ Hiệp)
    MODULAR_SLOT_BOOTS,         // Boots, shoes (Chiến Hài)
    MODULAR_SLOT_BRACERS,       // Wrist bracers (Hộ Uyển)
    MODULAR_SLOT_WAIST,         // Belts, jade pendants
    MODULAR_SLOT_BACK,          // Cloaks, back scabbards (Vỏ Kiếm)
    MODULAR_SLOT_WEAPON_R,      // Right hand weapon (Thuận Thiên Kiếm)
    MODULAR_SLOT_WEAPON_L,      // Left hand weapon / shield
    MODULAR_SLOT_FULL_OUTFIT,   // Complete robe suppressing modular torso/legs
    MODULAR_SLOT_COUNT
} ModularSlot;
```

### `CharacterAnimState`
State machine tracker allocated per entity instance:
```c
typedef struct CharacterAnimState {
    int               frame;
    float             frameTimer;
    CharacterAnimSlot currentSlot;
    int               activeVariant;   // Active variant index (0..CHAR_ANIM_MAX_VARIANTS - 1)
    int               activeAnimIndex; // Index in global ModelAnimation array (-1 if none)
    bool              oneShotActive;   // true during one-shot actions
    float             oneShotSpeed;    // Playback multiplier (1.0 = normal)
} CharacterAnimState;
```

---

## 4. Invariants & Calling Contracts

1. **Scale Standard**: `1 unit = 1 meter`. Human base height is strictly **$1.78m$** (skull crown $1.76m$, bun $1.81m$).
2. **Skeleton Invariant**: Base bodies must have exactly **20 Mixamo humanoid bones** matching the engine's animation bank. Garments may carry any number of extra `cloth_*` joints (1..N per chain, at most `SPRING_BONE_MAX` = 48 simulated segments per instance); they are discovered from the loaded rig by `ModularInstance_RebuildCloth()`. Joint arrays are **not** guaranteed to be topologically sorted, so registration resolves parents by name and sorts chains before simulating.
3. **Cloth Override Space**: `skeleton.bindPose` and `keyframePoses` are both **model-space (global)** in raylib, so a bone's skinning matrix is `inv(bindGlobal) * poseGlobal`. Cloth segments are simulated in world space, exported in model space, and re-inserted with the same convention — never swap the multiplication order (see `character/docs/LANDMINES.md` §8).
4. **One Solver Per Instance**: a `SpringBoneSystem` is shared by every equipped garment on that instance, but each segment stores the **bone index of the model it came from**; override matrices are looked up by bone *name*, because two garments on the same rig may index the same joint differently.
5. **Wardrobe Auto-Discovery**: every `.glb` under `assets/characters/equipment/<slot>/` becomes a catalog item with no code or table edit. The subfolder picks the slot; curated `assets/characters/item_catalog.json` entries win by id or model path, and re-scanning is idempotent.
6. **Memory Ownership**: Models and animation clips are managed by `core/resource_manager.h`. Never call `UnloadModel()` or `UnloadModelAnimations()` directly within character state machines.
7. **Graceful Degradation**: Every function safely no-ops if `CharacterModel_IsLoaded()` is false or if an item file is missing. The engine will never crash due to a missing asset.
8. **No Direct `entities.h` Inclusion**: `character/` never includes `entities/entities.h`. The gameplay/sandbox layer maps entity combat intents to character animation slots.

### Equipment body coverage

Compatible skinned shirts, pants, boots, bracers, and full outfits fit against the active body's bind mesh. `garment_fit.c` subdivides long edges on coarse indexed garments, moves close-fitting surfaces outward, and blends body skin weights into those contact areas. Cloth-weighted drape keeps its authored influences. The same fit works across body IDs when the garments share the humanoid T-pose, scale, and bone naming.

`modular_character.c` reuses the fitted meshes between frames and invalidates them on equipment or body changes. The fitted pants supply an inner surface for visible tops, robes, and boots. Automatic body clearance moves skin inward only where nearby garment surfaces cover a set of probes. Openings retain skin geometry. Rigid hats and masks use head bounds for width, depth, and placement.

`garment_fit.c` tucks trousers toward the body where the outer garment covers them, with clearance above the skin and a fade near hems and openings. Long robes gain extra room at the hem when trousers are equipped. `spring_bone.c` measures leg colliders from the equipped trousers and uses capsules to keep skirt panels on the outside as the legs bend. The wardrobe caches the tucked geometry until the relevant equipment changes.

The optional `body_coverage` field in `item_catalog.json` maps base body item IDs to zero-based mesh indices. For example, `{"male_body": [1]}` hides mesh 1 of `male_body` while the item is visible. `wardrobe_system.c` parses up to four bodies per item and accepts indices 0 through 31.

`modular_character.c` combines authored coverage from visible equipment. A valid authored entry uses the garment's baked fit on that body. Mesh indices refer to the base body's loaded mesh order. Keep that order when re-exporting, or update the item entries. Use separate primitives for skin fully covered by the item and leave margins at necklines, cuffs, and hems. Other body IDs use the automatic fit.

## Patch Log

| Date | Editor | Section edited | Based on which source | Tier |
|---|---|---|---|---|
| 2026-12-05 | Codex | Equipment body coverage | `wardrobe_system.c`, `modular_character.c` | Ground-truth |
| 2026-12-05 | Codex | Cross-body fitting and clothing layers | `garment_fit.c`, `modular_character.c` | Ground-truth |
| 2026-12-05 | Codex | Trouser tucking and skirt collision | `garment_fit.c`, `modular_character.c`, `spring_bone.c` | Ground-truth |
| 2026-12-22 | Codex | Timed clips and unarmed poses | `character_model.c`, `modular_character.c` | Ground-truth |

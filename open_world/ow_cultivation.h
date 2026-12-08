// open_world/ow_cultivation.h
// Nội Công (Internal Energy / Cultivation) System for Open World PvE:
//   - 6 Cultivation Realms (Phàm Nhân -> Luyện Khí -> Hậu Thiên -> Tiên Thiên -> Tông Sư -> Thái Cực Cảnh)
//   - 8 Discoverable Nội Công Tâm Pháp (Main + Sub passive slots)
//   - Linh Mạch Meditation (4x Chân Khí gain + visual qi resonance)
//   - Tâm Ma Breakthrough Trials (Shadow mirror duel to advance realm)
//   - Strictly PvE-scoped: PvP modes never invoke OWCultivation_AccumulatePvEBonuses.
#ifndef OW_CULTIVATION_H
#define OW_CULTIVATION_H

#include "character/player_profile.h"
#include "entities/entities.h"
#include "open_world/ow_types.h"
#include "sandbox/sandbox_core.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TP_THANH_TAM_DAN_KHI = 0,   // Thanh Tâm Dẫn Khí Quyết (Starter — Bạch Khê Thôn)
    TP_MOC_SINH_HOI_XUAN,       // Mộc Sinh Hồi Xuân Công (Sông Quao — Wood)
    TP_HAU_THO_BAT_DONG,        // Hậu Thổ Bất Động Tâm Kinh (Ninh Thuận — Earth)
    TP_HAN_DAM_TINH_THUY,       // Hàn Đàm Tĩnh Thủy Quyết (Mẫu Sơn — Water)
    TP_LIET_DUONG_PHAN_HUYET,   // Liệt Dương Phần Huyết Quyết (Lý Sơn — Fire)
    TP_CANH_KIM_DOAN_COT,       // Canh Kim Đoạn Cốt Kinh (Phú Quốc — Metal)
    TP_NGU_HANH_QUY_NGUYEN,     // Ngũ Hành Quy Nguyên Quyết (Lý Sơn Hidden)
    TP_THAI_CUC_HON_NGUYEN,     // Thái Cực Hỗn Nguyên Công (Act V Ultimate)
    TAM_PHAP_COUNT
} TamPhapId;

typedef struct {
    CultivationRealm realm;
    const char      *nameVN;
    const char      *subtitleVN;
    uint32_t         qiRequiredToBreak; // Qi needed to break FROM this realm to next (0 for max)
    float            bonusHp;
    float            bonusMana;
    float            dmgOutBonus;       // Additive fraction (e.g. 0.15f = +15%)
    float            dmgTakenReduction; // Fraction reduced (e.g. 0.10f = -10% taken)
    float            manaRegenBonus;    // Additive fraction
    float            moveSpeedBonus;    // Additive fraction
    float            trialEnemyHp;      // Tâm Ma trial HP when breaking FROM this realm
    int              trialEnemyTier;    // Loadout difficulty tier (0..4)
} CultivationRealmDef;

typedef struct {
    TamPhapId   id;
    const char *nameVN;
    const char *elementLabelVN;
    int         element;          // 0=Water,1=Wood,2=Fire,3=Earth,4=Metal,5=Taiji
    const char *descVN;
    const char *sourceHintVN;
    float       bonusHp;
    float       bonusMana;
    float       dmgOutBonus;
    float       dmgTakenReduction;
    float       manaRegenBonus;
    float       moveSpeedBonus;
    float       qiGainMult;       // Multiplier on Chân Khí earned (e.g. 1.25f)
    float       healOnKill;       // HP restored per enemy defeated in PvE
} TamPhapDef;

// Lifecycle (called from ow_world.c)
void OWCultivation_Init(const OWRealmDef *realm);
void OWCultivation_Update(PlayerEntity *player, float dt);
void OWCultivation_Draw3D(const PlayerEntity *player, Camera3D cam);
void OWCultivation_DrawHUD(const PlayerEntity *player, Camera3D cam);

// Data queries (safe to call from UI & tests without OW_Init)
const CultivationRealmDef *OWCultivation_GetRealmDef(CultivationRealm realm);
const TamPhapDef          *OWCultivation_GetTamPhapDef(int tamPhapId);
int                        OWCultivation_GetTamPhapCount(void);
const char                *OWCultivation_GetRealmName(int realm);
uint32_t                   OWCultivation_GetQiRequiredNext(int realm);
bool                       OWCultivation_CanBreakthrough(void);
bool                       OWCultivation_IsTrialActive(void);
bool                       OWCultivation_IsAtLinhMach(Vector3 pos, int *outIndex);
bool                       OWCultivation_GetNearestLinhMachPos(Vector3 fromPos, Vector3 *outPos, const char **outName);
const char                *OWCultivation_GetNearbyPrompt(Vector3 playerPos);

// Progression actions
void OWCultivation_AddQi(uint32_t baseAmount, Vector3 feedbackPos, bool showFloatingText);
bool OWCultivation_EquipTamPhap(int tamPhapId, bool subSlot);
bool OWCultivation_StartBreakthroughTrial(PlayerEntity *player);
bool OWCultivation_TryInteract(PlayerEntity *player);
void OWCultivation_OnEnemyKilled(int playerAgentId, Vector3 enemyPos, bool isBoss, bool isElite);

// PvE stat integration (called ONLY in PvE/Explore by game_screen.c)
void OWCultivation_AccumulatePvEBonuses(AgentPvEBonuses *inOutBonuses);

#endif // OW_CULTIVATION_H

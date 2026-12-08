// character/player_profile.h
// Persistent player progression profile for Wuxing Skills:
//   - Currencies: Gold (Ngân Lượng), Dã Tẩu Points, 5 Elemental Stones
//   - Dã Tẩu sequential quest streak & tokens
//   - Unlocked martial arts (Võ Học) & PvE mastery levels (Lv.1..10)
//   - Global 5-skill loadout persisted by skill name
//   - PvE vs PvP normalization: PvP always returns level 1 & disables gear bonuses
//
// Pure data + JSON persistence. Never includes entities/entities.h.
#ifndef PLAYER_PROFILE_H
#define PLAYER_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

#define PLAYER_PROFILE_VERSION 2
#define MAX_PROFILE_SKILLS 128
#define PROFILE_SKILL_SLOTS 7
#define PROFILE_STRIKE_SLOTS 5
#define PROFILE_BUFF_SLOTS   2
#define PROFILE_MAX_SETS     16
#define PROFILE_MAX_TAM_PHAP 16
#define PROFILE_STORY_FLAG_WORDS 4
#define PROFILE_POI_FLAG_WORDS   4
#define PROFILE_SKILL_NAME_LEN 48
#define PLAYER_PROFILE_DEFAULT_SAVE_PATH "assets/saves/player_profile.json"

typedef enum {
    CULT_PHAM_NHAN = 0,   // Phàm Nhân (Mortal)
    CULT_LUYEN_KHI,       // Luyện Khí (Qi Awakening)
    CULT_HAU_THIEN,       // Hậu Thiên (Acquired Realm)
    CULT_TIEN_THIEN,      // Tiên Thiên (Innate Realm)
    CULT_TONG_SU,         // Tông Sư (Grandmaster)
    CULT_THAI_CUC,        // Thái Cực Cảnh (Supreme Taiji)
    CULT_REALM_COUNT
} CultivationRealm;

typedef enum {
    POTION_HEAL_HP = 0,      // Hồi Sinh Đan (+45 HP)
    POTION_RESTORE_MANA,     // Tụ Khí Linh Dịch (+60 Mana)
    POTION_EARTH_MIGHT,      // Hoàng Thổ Hộ Thể Đan (+35% PvE Dmg, -30% PvE Dmg Taken)
    POTION_SKILL_XP_BOOST,   // Ngộ Đạo Linh Trà (x2 EXP Skill)
    POTION_QI_ELIXIR,        // Tụ Khí Đan (+65 Chân Khí Nội Công)
    POTION_TYPE_COUNT
} PotionType;

typedef struct {
    int      profileVersion;
    bool     storyModeActive;
    int      gold;
    int      daTauPoints;
    int      daTauTokens;                          // Lệnh Bài Dã Tẩu (đổi nhiệm vụ giữ chuỗi)
    int      herbs;                                // Linh Thảo (nguyên liệu Đan Dược)
    int      potions[POTION_TYPE_COUNT];           // Túi Đan Dược
    int      elementalStones[5];                   // 0=Water,1=Wood,2=Fire,3=Earth,4=Metal
    int      setScrolls[PROFILE_MAX_SETS];         // Tàn Quyển theo bộ võ học
    int      pvpMatchesToday;                      // Đếm trận PvP trong ngày (giới hạn 10 trận 100%)
    uint32_t pvpDayStamp;                          // YYYYMMDD hoặc day index
    int      daTauStreak;
    int      daTauTotalCompleted;
    // --- Nội Công & Cảnh Giới (PvE Open World only; strictly ignored in PvP) ---
    uint8_t  cultivationRealm;                     // CultivationRealm (0..5)
    uint32_t cultivationQi;                        // Chân Khí tích lũy
    int8_t   activeTamPhapMain;                    // -1 = chưa trang bị, 0..15
    int8_t   activeTamPhapSub;                     // -1 = chưa trang bị (mở ở Tiên Thiên)
    uint32_t unlockedTamPhapMask;                  // Bitmask Tâm Pháp đã lĩnh ngộ
    // --- Cốt Truyện & Khám Phá Thế Giới ---
    int      currentStoryQuestId;                  // 0 = Chương Mở Đầu Q01
    int      storyObjectiveProgress;
    uint32_t storyFlags[PROFILE_STORY_FLAG_WORDS]; // 128 bit cờ cốt truyện
    uint32_t discoveredPois[PROFILE_POI_FLAG_WORDS]; // 128 bit Cổ Bi / Linh Mạch / Bí Cảnh
    uint32_t unlockedLoreMask;                     // Bitmask Mật Thư / Giang Hồ Ký Sự
    int      lastRealmId;                          // 0..4 (mặc định 1 = Sông Quao / Bạch Khê Thôn)
    float    lastPosX;
    float    lastPosZ;
    // --- Võ Học ---
    bool     skillUnlocked[MAX_PROFILE_SKILLS];
    uint8_t  skillLevel[MAX_PROFILE_SKILLS];       // 1..10 (PvE mastery)
    uint32_t skillXp[MAX_PROFILE_SKILLS];
    char     equippedSkillNames[PROFILE_SKILL_SLOTS][PROFILE_SKILL_NAME_LEN];
    uint32_t integrityHash;
} PlayerProfile;

void           PlayerProfile_InitGlobal(const char *savePath);
PlayerProfile *PlayerProfile_GetGlobal(void);
// Global writes default to enabled. Disable before InitGlobal for a read-only
// save session with mutable in-memory state; SaveGlobal succeeds in memory.
void           PlayerProfile_SetGlobalPersistenceEnabled(bool enabled);
void           PlayerProfile_SetDevUnlockAll(bool enabled);
bool           PlayerProfile_IsDevUnlockAll(void);
void           PlayerProfile_ResetNewJourney(void);
bool           PlayerProfile_SaveGlobal(void);
void           PlayerProfile_MarkDirty(void);
void           PlayerProfile_FlushIfDirty(float dt, bool forceNow);
bool           PlayerProfile_LoadFromFile(PlayerProfile *out, const char *filePath);
bool           PlayerProfile_SaveToFile(const PlayerProfile *p, const char *filePath);

// Progression helpers
bool PlayerProfile_UnlockSkill(int skillIndex);
bool PlayerProfile_UnlockSkillByName(const char *skillName, bool autoEquip);
bool PlayerProfile_IsSkillUnlocked(int skillIndex);
int  PlayerProfile_CountUnlockedSkills(void);
int  PlayerProfile_GetUnlockedSkillSlotCount(bool isPvP);
bool PlayerProfile_IsSlotUnlocked(int slot, bool isPvP);
bool PlayerProfile_AddSkillXp(int skillIndex, uint32_t xpAmount);
uint32_t PlayerProfile_XpForNextLevel(int currentLevel);
void PlayerProfile_EquipSkillSlot(int slot, int skillIndex);

// Story, POI & Lore bitflag helpers
bool PlayerProfile_HasStoryFlag(int bit);
void PlayerProfile_SetStoryFlag(int bit);
bool PlayerProfile_HasDiscoveredPoi(int bit);
void PlayerProfile_MarkDiscoveredPoi(int bit);
bool PlayerProfile_HasLore(int bit);
void PlayerProfile_UnlockLore(int bit);
bool PlayerProfile_HasTamPhap(int tamPhapId);
bool PlayerProfile_UnlockTamPhap(int tamPhapId);

// Fair-play normalization: returns 1 in PvP regardless of mastery,
// or the unlocked mastery level (1..10) in PvE.
int  PlayerProfile_GetEffectiveSkillLevel(int skillIndex, bool isPvP);

// Computes skill scaling for PvE vs PvP:
// PvE scales level (1..10), milestone (0..3), quantity (1..4), sizeScale (1..1.5),
// damageMult (1.0..2.62), cooldownMult (1.0..0.7). PvP locks all to Lv.1 base.
void PlayerProfile_GetSkillScaling(int skillIndex, bool isPvP,
                                   int *outLevel, int *outMilestone,
                                   int *outQuantity, float *outSizeScale,
                                   float *outDamageMult, float *outCooldownMult);

// Potion inventory helpers
void PlayerProfile_AddPotion(PotionType type, int count);
bool PlayerProfile_ConsumePotion(PotionType type);

#endif // PLAYER_PROFILE_H

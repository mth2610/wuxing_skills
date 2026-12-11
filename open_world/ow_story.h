// open_world/ow_story.h
// Narrative Story Engine for "Ngũ Hành Mật Ấn — Giang Hồ Khởi Phong Vân":
//   - Data-driven 5-Act campaign (Prologue + Act I in Sông Quao, Acts II-V across all 5 realms)
//   - Branching wuxia dialogue runner + Lore Codex (Mật Thư / Giang Hồ Ký Sự)
//   - Ancient Martial Steles (Cổ Bi Ngộ Đạo) comprehension & organic Võ Học discovery
//   - Story-driven encounters (Hắc Diện raids, Boss Mộc Linh, Boss Hắc Diện Tôn Giả)
#ifndef OW_STORY_H
#define OW_STORY_H

#include "open_world/ow_types.h"
#include "sandbox/sandbox_core.h"
#include <stdbool.h>
#include <stdint.h>

// Stable Story Bitflags (stored in PlayerProfile.storyFlags[])
typedef enum {
    SFLAG_PROLOGUE_INTRO_DONE = 0,   // Spoke with Trần Mộc Bá in Bạch Khê Thôn
    SFLAG_DATAU_UNLOCKED      = 1,   // Sứ Giả Dã Tẩu arrives after Q04 raid
    SFLAG_FAST_TRAVEL_OPEN    = 2,   // Dịch Trạm free travel across all 5 realms unlocked
    SFLAG_ACT1_COMPLETED      = 3,   // Mộc Linh purified (Sông Quao)
    SFLAG_ACT2_COMPLETED      = 4,   // Hoàng Thổ seal secured (Ninh Thuận)
    SFLAG_ACT3_COMPLETED      = 5,   // Hàn Sơn mystery & antidote found (Mẫu Sơn)
    SFLAG_ACT4_COMPLETED      = 6,   // Xích Hỏa seal secured (Lý Sơn)
    SFLAG_ACT5_COMPLETED      = 7,   // Hắc Diện Tôn Giả defeated (Phú Quốc)
    SFLAG_CHOSE_MERCY_CULTIST = 8,   // Branching choice flavor flag
    SFLAG_LEARNED_POISON_LORE = 9    // Uncovered Ngũ Độc venom origin
} StoryFlagBit;

// Stable NPC IDs across the 5 Realms
typedef enum {
    NPC_TRAN_MOC_BA = 1,      // Sông Quao: Bạch Khê Thôn Elder
    NPC_A_THANH     = 2,      // Sông Quao: Village Herbalist
    NPC_DATAU       = 3,      // All realms: Sứ Giả Dã Tẩu
    NPC_ALCHEMIST   = 4,      // All realms: Luyện Đan Sư
    NPC_WAYSTONE    = 5,      // All realms: Dịch Trạm Sứ
    NPC_THACH_LAO_HAN = 10,   // Ninh Thuận: Earth Master
    NPC_HAN_SUONG     = 20,   // Mẫu Sơn: Water Master
    NPC_XICH_VIEM     = 30,   // Lý Sơn: Fire Master
    NPC_CAI_BANG      = 31,   // Lý Sơn: Hidden Beggar Hermit (Giáng Long)
    NPC_KIEM_LAO      = 40    // Phú Quốc: Sword Master (Độc Cô)
} StoryNpcId;

typedef enum {
    STORY_OBJ_TALK_NPC = 0,          // Speak with targetNpcId
    STORY_OBJ_HIT_DUMMY,             // Strike the village training stele/dummy N times
    STORY_OBJ_COLLECT_NODE,          // Harvest herbs/ore/chests N times
    STORY_OBJ_MEDITATE_QI,           // Reach targetCount Chân Khí (meditate at Linh Mạch)
    STORY_OBJ_DEFEAT_ENCOUNTER,      // Defeat story ambush/raider pack
    STORY_OBJ_INSPECT_STELE,         // Inspect Cổ Bi Võ Học (targetPoiBit)
    STORY_OBJ_BREAKTHROUGH,          // Reach CultivationRealm >= targetCount
    STORY_OBJ_DEFEAT_BOSS,           // Defeat Act Boss (bossVariant: 0=Hắc Diện, 1=Mộc Linh)
    STORY_OBJ_TRAVEL_REALM           // Travel to targetRealmId
} StoryObjectiveType;

#define STORY_MAX_DIALOGUE_LINES 8
#define STORY_MAX_CHOICES        3

typedef struct {
    const char *speakerName;
    const char *speakerTitle;
    const char *text;
    int         choiceCount;         // 0 = linear continue; 1..3 = branching choices
    const char *choiceLabels[STORY_MAX_CHOICES];
    int         choiceNextLine[STORY_MAX_CHOICES]; // -1 = finish dialogue
    int         setStoryFlag;        // -1 if none
} StoryDialogueLine;

typedef struct {
    int                questId;
    int                actNumber;        // 1..5
    int                realmId;          // 0=Thủy,1=Mộc,2=Hỏa,3=Thổ,4=Kim
    const char        *actTitleVN;
    const char        *titleVN;
    const char        *objectiveTextVN;
    const char        *summaryVN;
    StoryObjectiveType objType;
    int                targetNpcId;      // For TALK_NPC or turn-in
    int                targetPoiBit;     // For INSPECT_STELE
    int                targetCount;      // Count / Qi / Realm / Boss variant
    Vector3            targetPosBase;    // 1x unscaled target position in realm (0,0,0 -> use NPC/zone)
    // Story encounter spawn config (for DEFEAT_ENCOUNTER / DEFEAT_BOSS)
    int                spawnCount;
    int                spawnElement;
    MonsterKind        spawnKind;
    int                bossVariant;      // 0=Hắc Diện Tôn Giả, 1=Mộc Linh
    // Rewards granted upon completion
    int                rewardGold;
    uint32_t           rewardQi;
    const char        *rewardSkill1;     // NULL if none
    const char        *rewardSkill2;     // NULL if none
    int                rewardTamPhapId;  // -1 if none
    int                rewardScrollSet;  // 0 if none (VoHocSetId)
    int                rewardLoreId;     // -1 if none
    int                rewardStoryFlag;  // -1 if none
    // Dialogue played when speaking to targetNpcId (or on quest start/completion)
    int                dialogueCount;
    StoryDialogueLine  dialogue[STORY_MAX_DIALOGUE_LINES];
} StoryQuestDef;

typedef struct {
    int         loreId;
    const char *titleVN;
    const char *actTagVN;
    const char *bodyVN;
} StoryLoreEntry;

// Data catalog accessors (implemented in ow_story_data.c)
int                   OWStoryData_GetQuestCount(void);
const StoryQuestDef  *OWStoryData_GetQuest(int questId);
int                   OWStoryData_GetLoreCount(void);
const StoryLoreEntry *OWStoryData_GetLore(int loreId);
const char           *OWStoryData_GetSkillSourceHint(const char *skillName);

// Engine lifecycle (called from ow_world.c)
void OWStory_Init(const OWRealmDef *realm, bool spawnEncounters);
void OWStory_Update(PlayerEntity *player, float dt);
void OWStory_Draw3D(const PlayerEntity *player, Camera3D cam);
void OWStory_DrawHUD(const PlayerEntity *player, Camera3D cam);

// Queries
const StoryQuestDef *OWStory_GetActiveQuest(void);
bool                 OWStory_IsDialogueOpen(void);
bool                 OWStory_IsTravelMenuOpen(void);
void                 OWStory_OpenTravelMenu(void);
void                 OWStory_CloseTravelMenu(void);
bool                 OWStory_GetGuideTarget(Vector3 playerPos, Vector3 *outPos);
bool                 OWStory_GetWaystonePos(Vector3 *outPos);
bool                 OWStory_GetStelePosByPoi(int poiBit, Vector3 *outPos);
int                  OWStory_GetCurrentRealmId(void);
const char          *OWStory_GetNearbyStelePrompt(Vector3 playerPos);
bool                 OWStory_HasNpcStoryMarker(int npcId, bool *outIsTurnIn);

// Event hooks (called from ow_world, ow_npc, ow_cultivation, ow_loot, game_screen)
bool OWStory_TryInteractNpc(int npcId, const OWNpcSpawnDef *npcDef, PlayerEntity *player);
bool OWStory_TryInteractStele(PlayerEntity *player);
void OWStory_OnDummyHit(void);
void OWStory_OnNodeHarvested(int count);
void OWStory_OnMeditateQi(uint32_t currentQi, bool atLinhMach);
void OWStory_OnBreakthrough(int newRealm);
void OWStory_OnBossDefeated(int bossVariant);
void OWStory_OnEnteredRealm(int realmId);

// Active dialogue accessors for ow_story_ui.c
typedef struct {
    bool               open;
    const char        *speakerName;
    const char        *speakerTitle;
    const char        *fullText;
    float              revealChars;
    int                choiceCount;
    const char        *choiceLabels[STORY_MAX_CHOICES];
    bool               isSteleInscription;
    const char        *rewardPreview;
    bool               timedScene;
} StoryDialogueView;

void OWStory_GetDialogueView(StoryDialogueView *outView);
void OWStory_AdvanceDialogue(int choiceIndex);
void OWStory_CloseDialogue(void);

// Chapter / Revelation cinematic banner
void OWStory_ShowTitleCard(const char *actLabel, const char *title, float durationSec);
bool OWStory_GetTitleCard(const char **outAct, const char **outTitle, float *outAlpha);

// Realm Fast-Travel request (polled by game_screen.c)
void OWStory_RequestTravelToRealm(int realmId);
bool OWStory_ConsumeTravelRequest(int *outRealmId);

#endif // OW_STORY_H

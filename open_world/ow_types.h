// open_world/ow_types.h
// Pure data-contract definitions for the Open-World Engine/Data Split.
// Realm files (open_world/realms/*.c) populate OWRealmDef tables;
// engine modules (ow_world, ow_weather, ow_sandbox_modes, ow_loot, ow_quest_npc)
// consume them with zero hardcoded realm-specific constants.
#ifndef OW_TYPES_H
#define OW_TYPES_H

#include "ai/ai.h"
#include "environment/atmosphere.h"
#include "raylib.h"
#include <stdbool.h>
#include <stdint.h>

#define OW_MAX_ZONES            4
#define OW_MAX_NODE_SPAWNS      24
#define OW_MAX_WIND_SURGES      4
#define OW_MAX_CAMPS            16
#define OW_MAX_WEATHER_PROFILES 4
#define OW_MAX_SPAWNER_PRESETS  6
#define OW_MAX_LINH_MACHS       4
#define OW_MAX_STELES           6
#define OW_MAX_NPCS             12

typedef enum {
    OW_NODE_ORE_VEIN = 0,
    OW_NODE_HERB,
    OW_NODE_BURIED_CHEST,
    OW_NODE_GOLDEN_RELIC_CHEST
} OWNodeKind;

typedef enum {
    OW_LOOT_GOLD = 0,
    OW_LOOT_STONE,
    OW_LOOT_HERB,
    OW_LOOT_POTION_HEAL,
    OW_LOOT_DATAU_TOKEN,
    OW_LOOT_SKILL_XP
} OWLootKind;

typedef struct {
    Vector3     center;
    float       radius;
    const char *label;
} OWZoneDef;

typedef struct {
    OWNodeKind kind;
    float      x, z;
    bool       availableAtStart;
} OWNodeSpawn;

typedef struct {
    Vector3     center;
    int         count;
    int         element;
    MonsterKind kind;
} OWCampSpawn;

// --- Data-Driven Weather Profile (consumed by ow_weather.c) ---
typedef enum {
    OW_WEATHER_CLEAR = 0,     // Trời quang gió nhẹ
    OW_WEATHER_STORM,         // Bão nguyên tố (Bão Cát / Mưa Bão...)
    OW_WEATHER_SPIRIT_PHENOM, // Hiện tượng linh khí (Hải Thị Thận Lâu / Mưa Hoa...)
    OW_WEATHER_CATACLYSM      // Thiên tai khoáng thạch (Mưa Sao Băng / Bão Kiếm...)
} OWWeatherType;

typedef struct {
    OWWeatherType  type;
    const char    *name;                // HUD display label
    const char    *startBanner;         // Banner when weather activates
    float          defaultDurationSec;  // Cycle duration (seconds); <= 0 uses engine default
    AtmosphereMode atmoMode;            // Particle atmosphere mode
    Vector2        windDirection;       // Normalized XZ wind direction
    float          windSpeedMps;        // Macro wind speed (m/s)
    float          windTurbulence;      // Macro turbulence factor
    Color          accentColor;         // Weather HUD/FX accent tint
    float          moveSpeedBonus;      // Optional tailwind speed bonus (e.g. +0.25f)
    float          xpMultiplier;        // Skill XP multiplier during weather (e.g. 1.5f)
    bool           revealHiddenNodes;   // Uncover buried golden relic chests on start
    bool           spawnSpiritOrbs;     // Spawn collectible Mirage/Spirit orbs in field
    bool           spawnMeteorNodes;    // Spawn crackable Meteorite/Mineral nodes
    float          vortexSpawnInterval; // Seconds between wind vortices (0 = disabled)
} OWWeatherProfileDef;

// --- Data-Driven Spawner Preset (consumed by ow_sandbox_modes.c) ---
typedef enum {
    OW_SPAWN_MONSTER_PACK = 0, // Nhả bầy quái (Tiểu Yêu / Pháp Yêu / Tinh Anh)
    OW_SPAWN_WORLD_BOSS,       // Triệu hồi Đại Tinh Linh Boss
    OW_SPAWN_AI_RIVAL_SPAR,    // Triệu hồi Cao Thủ AI để Tỉ Thí 1v1 (không chết)
    OW_SPAWN_AI_RIVAL_PK       // Triệu hồi Ác Nhân AI để Đồ Sát sinh tử
} OWSpawnActionKind;

typedef struct {
    const char       *label;       // Button label in Quick Panel
    const char       *bannerText;  // Banner shown on activation
    OWSpawnActionKind actionKind;
    MonsterKind       monsterKind; // Used for OW_SPAWN_MONSTER_PACK
    int               count;       // Spawn count
    int               element;     // 0..4 element
    int               bossVariant; // 0=Hắc Diện Tôn Giả, 1=Mộc Linh
} OWSpawnerPresetDef;

// --- Data-Driven PvP / PK Tuning (consumed by ow_sandbox_modes.c) ---
typedef struct {
    float sparRingRadius;        // Default 12.0m
    int   sparRewardGold;        // Default 60
    int   sparRewardSkillXp;     // Default 60
    float slaughterDmgBonus;     // Bonus damage per infamy stack (e.g. 0.08f)
    float slaughterSpeedBonus;   // Bonus speed while in Slaughter mode (e.g. 0.15f)
    int   bountyInfamyThreshold; // Infamy level that spawns a Bounty Enforcer (e.g. 2)
} OWPvPConfig;

// --- Settlement Architecture Kind (consumed by ow_settlement.c) ---
typedef enum {
    OW_SETTLEMENT_NONE = 0,
    OW_SETTLEMENT_BACH_KHE_VILLAGE,   // Sông Quao: Bạch Khê Thôn (full starting hamlet)
    OW_SETTLEMENT_OASIS_CARAVAN,      // Ninh Thuận: Ốc Đảo Hoàng Sa
    OW_SETTLEMENT_MOUNTAIN_PAVILION,  // Mẫu Sơn: Hàn Đàm Trà Quán
    OW_SETTLEMENT_VOLCANIC_SHRINE,    // Lý Sơn: Vọng Hỏa Đồn
    OW_SETTLEMENT_SWORD_PAVILION      // Phú Quốc: Suối Tranh Kiếm Đình
} OWSettlementKind;

// --- Linh Mạch Meditation Focal Point ---
typedef struct {
    Vector3     pos;
    float       radius;
    int         element;     // 0..4 element, 5=Taiji
    int         poiBit;      // Persistent discovery bit in PlayerProfile
    const char *nameVN;
} OWLinhMachDef;

// --- Ancient Martial Stele / Bí Kíp Discovery Site ---
typedef struct {
    Vector3     pos;
    int         element;         // 0..4 element, 5=Taiji
    int         poiBit;          // Persistent discovery bit in PlayerProfile
    const char *titleVN;         // e.g. "Cổ Bi Rừng Trúc — Thanh Mộc Đường"
    const char *inscriptionVN;   // Short wuxia lore inscription shown on inspect
    const char *unlockSkillName; // Optional exact RegisterSkill name (NULL if none)
    const char *unlockSkillName2;// Optional 2nd skill unlocked together (NULL if none)
    int         unlockTamPhapId; // -1 if none, else TamPhapId
    int         grantSetScroll;  // 0 if none, else VoHocSetId (+1 Tàn Quyển)
    int         unlockLoreId;    // -1 if none, else lore bit (0..31)
    uint32_t    grantQi;         // Chân Khí earned on first comprehension
} OWSteleDef;

// --- 3D Modular Humanoid NPC Spawn Descriptor ---
typedef enum {
    OW_NPC_ROLE_STORY_MENTOR = 0,
    OW_NPC_ROLE_VILLAGER,
    OW_NPC_ROLE_ALCHEMIST,
    OW_NPC_ROLE_DATAU,
    OW_NPC_ROLE_WAYSTONE,
    OW_NPC_ROLE_MARTIAL_RIVAL
} OWNpcRole;

typedef enum {
    OW_NPC_LOOK_ELDER_WOOD = 0,  // Trần Mộc Bá (male, long white beard, rustic robe)
    OW_NPC_LOOK_HERBALIST_F,     // A Thanh (female_body, long hair)
    OW_NPC_LOOK_DATAU_SAGE,      // Sứ Giả Dã Tẩu (conical hat, sword-sage beard, blue robe)
    OW_NPC_LOOK_ALCHEMIST,       // Luyện Đan Sư (greenish robe, scholar brows)
    OW_NPC_LOOK_WAYSTONE_COURIER,// Dịch Trạm Sứ (conical hat, wuxia tunic)
    OW_NPC_LOOK_EARTH_MASTER,    // Thạch Lão Hán (full beard, robust stance)
    OW_NPC_LOOK_WATER_MASTER_F,  // Hàn Sương Cô Nương (female_body, white/dpbb robe, sword)
    OW_NPC_LOOK_FIRE_MASTER,     // Xích Viêm Tôn Sư (warrior beard, crimson tint)
    OW_NPC_LOOK_BEGGAR_HERMIT,   // Cái Bang Du Hiệp (conical hat, scruffy beard)
    OW_NPC_LOOK_SWORD_MASTER     // Kiếm Lão Độc Cô (sword + scabbard, daoist beard)
} OWNpcLook;

typedef struct {
    int         npcId;           // Unique stable ID across the world (1..63)
    const char *nameVN;
    const char *titleVN;
    OWNpcRole   role;
    OWNpcLook   look;
    Vector3     pos;
    float       yawDeg;
    int         requireStoryFlag;// -1 = always visible, >=0 = visible only if storyFlag set
    const char *ambientLineVN;   // Fallback line when no story quest targets this NPC
    const char *teachSkillName;  // Optional non-story sparring/mentor skill unlock
    int         teachMinRealm;   // Minimum CultivationRealm required to learn teachSkillName
} OWNpcSpawnDef;

// --- Complete Realm Descriptor ---
typedef struct {
    int                 realmId;       // 0=Water,1=Wood,2=Fire,3=Earth,4=Metal
    const char         *realmNameVN;
    const char         *hubNameVN;
    int                 recommendedRealm; // CultivationRealm (0..5)
    float               monsterHpScale;   // <=0 treated as 1.0f
    float               monsterDmgScale;  // <=0 treated as 1.0f
    OWSettlementKind    settlementKind;
    Vector3             safeCenter;
    float               safeRadius;
    Vector3             daTauNpcPos;
    Vector3             alchemistPos;
    Vector3             stelePos;
    Vector3             altarPos;      // Tế Đàn Vạn Yêu (3D world spawner altar)
    Vector3             duelBannerPos; // Cờ Tỉ Thí 3D
    Vector3             waystonePos;   // Dịch Trạm (Fast travel across 5 realms)
    Vector3             defaultStartPos;
    Vector3             dunesCenter;
    Vector3             canyonCenter;
    Vector3             badlandsCenter;
    OWZoneDef           zones[OW_MAX_ZONES];
    int                 zoneCount;
    OWNodeSpawn         nodes[OW_MAX_NODE_SPAWNS];
    int                 nodeCount;
    Vector3             windSurges[OW_MAX_WIND_SURGES];
    int                 windSurgeCount;
    OWCampSpawn         camps[OW_MAX_CAMPS];
    int                 campCount;
    AIHordeZoneDef      hordeZones[OW_MAX_CAMPS];
    int                 hordeZoneCount;
    OWLinhMachDef       linhMachs[OW_MAX_LINH_MACHS];
    int                 linhMachCount;
    OWSteleDef          martialSteles[OW_MAX_STELES];
    int                 steleCount;
    OWNpcSpawnDef       npcs[OW_MAX_NPCS];
    int                 npcCount;
    bool                scaleWithMap;  // true = authored at 1x base coords, scaled by MapManager_GetWorldScaleXZ()
    OWWeatherProfileDef weatherProfiles[OW_MAX_WEATHER_PROFILES];
    int                 weatherProfileCount;
    OWSpawnerPresetDef  spawnerPresets[OW_MAX_SPAWNER_PRESETS];
    int                 spawnerPresetCount;
    OWPvPConfig         pvpConfig;
} OWRealmDef;

#endif // OW_TYPES_H

#include "game_screen.h"
#include "entities/entities.h"
#include "environment/environment_system.h"
#include "environment/env_shadow.h"
#include "skills/skill_manager.h"
#include "skills/skill_helper.h"
#include "core/time_fx.h"
#include "core/wind/wind_system.h"
#include "core/composition/visual_composer.h"
#include "character/character_model.h"
#include "character/wardrobe_system.h"
#include "character/player_profile.h"
#include "control/control.h"
#include "boss/boss_system.h"
#include "maps/map_manager.h"
#include "maps/toolkit/map_props.h"
#include "maps/worlds/bai_dau/bai_dau.h"
#include "game/game_rules.h"
#include "game/bai_dau_episode.h"
#include "game/match_layout.h"
#include "game/quest_datau.h"
#include "game/horde_renderer.h"
#include "ui/ui_dev_drawer.h"
#include "open_world/ow_world.h"
#include "open_world/ow_autonav.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_loot.h"
#include "open_world/ow_npc.h"
#include "open_world/ow_quest_npc.h"
#include "open_world/ow_sandbox_modes.h"
#include "open_world/ow_story.h"
#include "open_world/ow_weather.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "skills/taiji/ngu_hanh_quyen/ngu_hanh_quyen.h"
#include "skills/water/trieu_vu_quyen/trieu_vu_quyen.h"
#include "skills/water/han_bang_chuong_phap/han_bang_chuong_phap.h"
#include "skills/metal/thap_hoan_vu_dieu/thap_hoan_vu_dieu.h"
#include "open_world/realms/ow_desert_earth.h"
#include "open_world/realms/ow_song_quao.h"
#include "open_world/realms/ow_wuxing_realms.h"
#include "ai/ai.h"
#include "net/net_prediction.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "ui/ui_hub.h"
#include "ui/ui_settings.h"
#include "ui/ui_wardrobe.h"
#include "core/gfx_settings.h"
#include "net/net_transport.h"
#include "combat/combat.h"
#include "audio/audio_system.h"
#include "sandbox/sandbox_core.h"
#include "rlgl.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef PI
#define PI 3.14159265358979323846f
#endif

#define GAME_DEFAULT_TILT_DEGREES 35.264f
#define GAME_DEFAULT_ZOOM_RATIO 1.8f

static float s_camAngle = 0.0f;
static float s_camDist = SANDBOX_CAMERA_DEFAULT_DISTANCE / GAME_DEFAULT_ZOOM_RATIO; // Zoom 1.8x default (10.0f)
static float s_camPitch = GAME_DEFAULT_TILT_DEGREES; // Tilt 35.264 deg default
static bool  s_camMouseLook = false;                 // PC Action Mouse-Look (toggle with ~ or MMB tap)
static bool s_backToMenu = false;
static bool s_pauseMenuOpen = false;

// --- Module 7 match state ---
static GameState s_state = GAME_ARENA_INTRO;
static GameMode s_mode = GAME_MODE_BOSS; // Đợt A3 — main.c sets per entry
static int s_exploreRealm = 0;           // 0=Thủy, 1=Mộc, 2=Hỏa, 3=Thổ, 4=Kim
static bool s_exploreLamKinh;
static bool s_exploreLamKinhCitadel;
static bool s_exploreNuiMatRong;
static bool s_exploreCoLoa;
static bool s_exploreDoBan;
static bool s_exploreGiaDinh;
static bool s_exploreHoCitadel;
static bool s_chapterActive;
static bool s_chapterPrewarmed;
static int  s_lastDisplayedEpisode = -1;
static bool s_ch1EpilogueOpen = false;
static char s_chapterSavePath[1024];
static bool s_benchmarkReplay;
static int s_benchmarkReplayFrame;
static char s_onlineCode[16] = {0};      // EOS room code shown while hosting
static float s_introTimer = 0.0f;
static int s_lastBossPhase = -1;      // minion waves trigger on phase change (M8)
static float s_swingSlowTimer = 0.0f; // movement damped while a swing plays
static float s_playerRespawnTimer = 0.0f;
static float s_pvpMatchTimer = 240.0f;
static float s_pillarCapture = 0.0f;
static float s_pillarPulseTimer = 0.0f;
static float s_minionWaveTimer = 18.0f;
static float s_spiritOrbTimer = 40.0f;
static bool  s_spiritOrbActive = false;
static Vector3 s_spiritOrbPos = { 0 };
static float s_spiritOrbBanner = 0.0f;
static float s_worldBossTimer = 75.0f;
static bool  s_worldBossActive = false;
static float s_worldBossBanner = 0.0f;
static int   s_tuongSinhLastElem = -1;
static int   s_tuongSinhChain = 0;
static float s_tuongSinhTimer = 0.0f;
static bool  s_wasExploreClient = false;
static float s_failoverBannerTimer = 0.0f;
static Camera3D s_hudCamera = { 0 };
static UITouchCombatInput s_gameTouchInput = {0};

static struct {
    MapGrassEditSettings pending;
    MapGrassEditSettings defaults;
    unsigned int tierMask;
    unsigned int pendingHiddenLayers;
    int mapIndex;
    int tier;
    int dragRow;
    bool enabled;
    bool open;
    bool appearanceTab;
    bool layersQueued;
    bool dirty;
    bool applyQueued;
    bool timeQueued;
    bool resetTimeQueued;
    float time;
    const char *status;
} s_landscapeEditor;

static const struct {
    unsigned int flag;
    const char *label;
} kLandscapeLayers[] = {
    { MAP_DEV_LAYER_TERRAIN, "Địa hình" },
    { MAP_DEV_LAYER_ROCKS, "Đá" },
    { MAP_DEV_LAYER_DEBRIS, "Vật nhỏ" },
    { MAP_DEV_LAYER_GRASS, "Cỏ" },
    { MAP_DEV_LAYER_FLOWERS, "Hoa" },
    { MAP_DEV_LAYER_REEDS, "Lau sậy" },
    { MAP_DEV_LAYER_SHRUBS, "Bụi cây" },
    { MAP_DEV_LAYER_TREES, "Cây lớn" },
    { MAP_DEV_LAYER_BUILDINGS, "Công trình" },
    { MAP_DEV_LAYER_ROADS, "Đường" },
    { MAP_DEV_LAYER_WATER, "Mặt nước" },
    { MAP_DEV_LAYER_SKY, "Bầu trời" },
    { MAP_DEV_LAYER_CLOUDS, "Biển mây" },
    { MAP_DEV_LAYER_FOG, "Sương mù" },
    { MAP_DEV_LAYER_SHADOWS, "Bóng cảnh quan" }
};

typedef struct {
    bool      active;
    int       agentId;
    AgentTeam team;
    float     respawnTimer;
} MobaBotSlot;
static MobaBotSlot s_mobaBotSlots[AI_MAX_HERO_BOTS];

static void BuildGameTouchSlots(const PlayerEntity *player, UITouchSkillSlot outSlots[7])
{
    const Agent *a = player ? Entity_GetAgent(player->agentId) : NULL;
    for (int k = 0; k < 7; k++)
    {
        outSlots[k].skillIndex = -1;
        outSlots[k].shortLabel[0] = '\0';
        outSlots[k].color = (Color){120, 180, 230, 255};
        outSlots[k].ready = false;
        outSlots[k].cooldownRemain = 0.0f;
        outSlots[k].cooldownTotal = 0.0f;
    }
    if (s_chapterActive) {
        BaiDauEpisodeView chapter = BaiDauEpisode_GetView();
        if (chapter.beatNumber >= 4) {
            outSlots[0] = (UITouchSkillSlot){
                .skillIndex = BASIC_ATTACK_PALM, .shortLabel = "Chưởng",
                .color = WUXIA_JADE, .ready = true,
            };
            outSlots[1] = (UITouchSkillSlot){
                .skillIndex = BASIC_ATTACK_KICK, .shortLabel = "Đạp",
                .color = WUXIA_GOLD, .ready = true,
            };
        }
        return;
    }
    if (!a) return;

    for (int k = 0; k < AGENT_SKILL_SLOTS && k < 7; k++)
    {
        int idx = a->equippedSkills[k];
        if (idx >= 0)
        {
            outSlots[k].skillIndex = idx;
            UI_FormatShortSkillName(GetRegisteredSkillName(idx), outSlots[k].shortLabel, sizeof(outSlots[k].shortLabel));
            outSlots[k].color = GetRegisteredSkillColor(idx);
            outSlots[k].ready = SkillManager_CanCast(idx, player->agentId);
            outSlots[k].cooldownRemain = SkillManager_GetCooldownRemaining(idx, player->agentId);
            outSlots[k].cooldownTotal = Skill_GetCooldown(idx);
        }
    }
}

// Dynamic symmetric match layout (recomputed on ResetMatch / Intro).
static MatchLayout s_matchLayout = { 0 };
static bool        s_matchLayoutReady = false;

// Per-agent render state for OTHER heroes (remote players + bots), so each
// gets its own walk/idle animation + facing on the shared character model.
static CharacterAnimState s_remoteAnim[MAX_AGENTS];
static Vector3 s_remotePrevPos[MAX_AGENTS];
static float s_remoteYaw[MAX_AGENTS];
static bool s_remoteAnimInit[MAX_AGENTS];
static uint64_t s_remoteWardrobeWarmEpoch[MAX_AGENTS];
static bool s_remoteRenderSeen[MAX_AGENTS];
static int s_targetFpsCap;
static ModularInstance s_remoteModular[MAX_AGENTS];
static bool s_remoteModularInit[MAX_AGENTS];
static bool s_desktopMeditateReq = false;
static PlayerEntity *s_animOwnerPlayer = NULL;

static const struct CharacterAnimState* GameScreen_GetAgentAnimState(int agentId)
{
    if (s_animOwnerPlayer && agentId == s_animOwnerPlayer->agentId)
        return &s_animOwnerPlayer->anim;
    if (agentId >= 0 && agentId < MAX_AGENTS && s_remoteAnimInit[agentId])
        return &s_remoteAnim[agentId];
    return NULL;
}

static void EnsureRemoteModularInit(int agentId)
{
    if (agentId < 0 || agentId >= MAX_AGENTS || s_remoteModularInit[agentId])
        return;
    ModularInstance_Init(&s_remoteModular[agentId], MODULAR_TIER_HERO);
    s_remoteModular[agentId].useUniqueGpuBuffers = !CharacterModel_IsGpuSkinningEnabled();
    PlayerWardrobe rw;
    AIBotProfile botProf;
    if (AI_GetHeroBotProfile(agentId, &botProf))
    {
        PlayerWardrobe_Init(&rw, botProf.displayName);
        int catCount = Wardrobe_GetCatalogCount();
        if (catCount > 0)
        {
            const WardrobeCatalogItem *slotChoices[MODULAR_SLOT_COUNT][16];
            int slotCounts[MODULAR_SLOT_COUNT] = {0};
            for (int c = 0; c < catCount; c++)
            {
                const WardrobeCatalogItem *ci = Wardrobe_GetCatalogItemByIndex(c);
                if (!ci || ci->slot < 0 || ci->slot >= MODULAR_SLOT_COUNT) continue;
                if (ci->slot == MODULAR_SLOT_BASE_BODY) continue;
                if (slotCounts[ci->slot] < 16)
                    slotChoices[ci->slot][slotCounts[ci->slot]++] = ci;
            }
            static const ModularSlot kBotWearSlots[] = {
                MODULAR_SLOT_HAIR, MODULAR_SLOT_HEADGEAR, MODULAR_SLOT_TORSO,
                MODULAR_SLOT_LEGS, MODULAR_SLOT_BOOTS, MODULAR_SLOT_BRACERS,
                MODULAR_SLOT_WAIST, MODULAR_SLOT_WEAPON_R
            };
            uint32_t rng = (uint32_t)botProf.outfitSeed * 2654435761u + 17u;
            bool botEquippedTorso = false;
            for (int k = 0; k < (int)(sizeof(kBotWearSlots) / sizeof(kBotWearSlots[0])); k++)
            {
                ModularSlot sl = kBotWearSlots[k];
                if (sl == MODULAR_SLOT_HEADGEAR && (rng % 3u) != 0u) continue; // Some bots bare-headed
                if (sl == MODULAR_SLOT_LEGS && botEquippedTorso) continue; // Under-robe pants hidden by full robe
                if (slotCounts[sl] > 0)
                {
                    rng = rng * 1664525u + 1013904223u;
                    const WardrobeCatalogItem *pick = slotChoices[sl][rng % (uint32_t)slotCounts[sl]];
                    PlayerWardrobe_UnlockItem(&rw, pick->id);
                    PlayerWardrobe_Equip(&rw, pick->id);
                    if (sl == MODULAR_SLOT_TORSO) botEquippedTorso = true;
                }
            }
        }
    }
    else
    {
        PlayerWardrobe_Init(&rw, "Remote_Hero");
    }
    PlayerWardrobe_ApplyToInstance(&rw, &s_remoteModular[agentId]);
    if (s_benchmarkReplay) {
        for (int slot = 0; slot < MODULAR_SLOT_COUNT; ++slot) {
            if (rw.equippedIds[slot][0] != '\0')
                TraceLog(LOG_INFO, "BENCH_REPLAY_OUTFIT agent=%d slot=%d item=%s",
                         agentId, slot, rw.equippedIds[slot]);
        }
    }
    s_remoteWardrobeWarmEpoch[agentId] = 0;
    s_remoteModularInit[agentId] = true;
}

static uint32_t ComputeWardrobeHash(const PlayerWardrobe *pw)
{
    uint32_t h = 2166136261u;
    if (!pw) return h;
    for (int s = 0; s < MODULAR_SLOT_COUNT; s++)
    {
        for (const char *p = pw->equippedIds[s]; *p; p++)
        {
            h ^= (uint8_t)*p;
            h *= 16777619u;
        }
        h ^= (uint32_t)(s + 1) * 31u;
    }
    return h;
}

static void SyncRemoteWardrobeAndCasts(int localAgentId)
{
    if (Net_GetMode() == NET_MODE_OFF)
        return;

    static uint32_t s_lastSentHash = 0;
    static int s_lastPeerCount = -1;
    static int s_lastAgentId = -1;
    const PlayerWardrobe *localPw = Wardrobe_GetGlobalPlayer();
    int peers = Net_GetPeerCount();
    if (localPw && localAgentId >= 0)
    {
        uint32_t h = ComputeWardrobeHash(localPw);
        if (h != s_lastSentHash || peers != s_lastPeerCount || localAgentId != s_lastAgentId)
        {
            uint8_t indices[NET_WARDROBE_SLOTS];
            memset(indices, 0xFF, sizeof(indices));
            int catCount = Wardrobe_GetCatalogCount();
            for (int s = 0; s < MODULAR_SLOT_COUNT && s < NET_WARDROBE_SLOTS; s++)
            {
                const char *id = localPw->equippedIds[s];
                if (!id || !id[0]) continue;
                for (int c = 0; c < catCount && c < 255; c++)
                {
                    const WardrobeCatalogItem *ci = Wardrobe_GetCatalogItemByIndex(c);
                    if (ci && strcmp(ci->id, id) == 0)
                    {
                        indices[s] = (uint8_t)c;
                        break;
                    }
                }
            }
            Net_SendWardrobe(localAgentId, indices, MODULAR_SLOT_COUNT);
            s_lastSentHash = h;
            s_lastPeerCount = peers;
            s_lastAgentId = localAgentId;
        }
    }

    NetWardrobeUpdate wUpdates[8];
    int wn = Net_PollWardrobeUpdates(wUpdates, 8);
    for (int k = 0; k < wn; k++)
    {
        int aid = wUpdates[k].agentId;
        if (aid < 0 || aid >= MAX_AGENTS || aid == localAgentId)
            continue;
        EnsureRemoteModularInit(aid);
        PlayerWardrobe rpw = {0};
        snprintf(rpw.playerId, sizeof(rpw.playerId), "Remote_%d", aid);
        for (int s = 0; s < wUpdates[k].slotCount && s < MODULAR_SLOT_COUNT; s++)
        {
            uint8_t cidx = wUpdates[k].catalogIndices[s];
            if (cidx == 0xFF) continue;
            const WardrobeCatalogItem *ci = Wardrobe_GetCatalogItemByIndex((int)cidx);
            if (ci)
            {
                strncpy(rpw.equippedIds[s], ci->id, WARDROBE_ID_MAX_LEN - 1);
                rpw.equippedIds[s][WARDROBE_ID_MAX_LEN - 1] = '\0';
            }
        }
        if (PlayerWardrobe_ApplyToInstance(&rpw, &s_remoteModular[aid]))
            s_remoteWardrobeWarmEpoch[aid] = 0;
    }

    NetCastEvent casts[16];
    int cn = Net_PollCastEvents(casts, 16);
    for (int k = 0; k < cn; k++)
    {
        int aid = casts[k].agentId;
        if (aid < 0 || aid >= MAX_AGENTS || aid == localAgentId)
            continue;
        if (!s_remoteAnimInit[aid])
        {
            CharacterModel_ResetState(&s_remoteAnim[aid]);
            s_remoteAnimInit[aid] = true;
        }
        const Agent *ca = Entity_GetAgent(aid);
        if (ca)
        {
            float dx = casts[k].aim.x - ca->position.x;
            float dz = casts[k].aim.z - ca->position.z;
            if (dx * dx + dz * dz > 0.001f)
                s_remoteYaw[aid] = atan2f(dx, dz);
        }
        bool hasSword = s_remoteModularInit[aid] && ModularInstance_HasWeapon(&s_remoteModular[aid]);
        if (casts[k].skillIndex >= 250 && casts[k].skillIndex <= 252)
        {
            int bType = casts[k].skillIndex - 250;
            CharacterAnimSlot meleeSlot;
            if (hasSword)
            {
                meleeSlot = (bType == 2) ? CHAR_ANIM_SWORD_THRUST : CHAR_ANIM_SWORD_SLASH;
            }
            else
            {
                meleeSlot = (bType == 0) ? CHAR_ANIM_PUNCH
                          : (bType == 1) ? CHAR_ANIM_KICK
                                         : CHAR_ANIM_PALM;
            }
            float swingSecs = Entity_GetBasicAttackSeconds((BasicAttackType)bType);
            CharacterModel_TriggerAttackTimed(&s_remoteAnim[aid], meleeSlot, swingSecs);
        }
        else
        {
            CharacterModel_Trigger(&s_remoteAnim[aid], hasSword ? CHAR_ANIM_SWORD_CAST : CHAR_ANIM_CAST);
        }
    }
}

// The match runs on SONG_QUAO — the celestial floating island. Ring-out
// bounds + player placement are applied in the INTRO tick (only while this
// screen is ACTIVE — the bounds are global, and the sandbox needs the
// DEFAULT_ARENA circle back; main.c restores it on back-to-menu).
#define MATCH_MAP_NAME "SONG_QUAO"
static const Vector3 MATCH_ARENA_CENTER = {94.15f, 0.0f, 150.0f};
static const float MATCH_ARENA_RADIUS = 75.0f;
static const Vector3 PLAYER_SPAWN = {90.0f, 0.0f, 150.0f};
static const Vector3 BOSS_SPAWN = {98.0f, 0.0f, 150.0f};
static const float INTRO_SECONDS = 2.0f;

static bool GameBareHandCast(int agentId)
{
    return TrieuVuQuyen_IsActive(agentId) || HanBangChuongPhap_IsActive(agentId);
}

static bool GameHideWeapons(int agentId)
{
    return GameBareHandCast(agentId) || Thvd_ShouldWearRings(agentId);
}

static CombatStance GameLocalStance(int agentId)
{
    return HanBangChuongPhap_IsActive(agentId) ? COMBAT_STANCE_UNARMED
                                              : PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer());
}

static int GameSkillElementByName(const char *name)
{
    if (!name || name[0] == '\0') return 0;
    const VoHocSkillDef *vd = VoHoc_FindByName(name);
    if (vd) return vd->element;
    if (strcmp(name, "INFERNO_SURGE") == 0 || strcmp(name, "FIRE") == 0) return 2;
    if (strcmp(name, "ICE_CRYSTAL_LANCE") == 0 || strcmp(name, "TIDAL_STREAM") == 0 ||
        strcmp(name, "WATER_STREAM") == 0) return 0;
    if (strcmp(name, "VINE_SNARE") == 0) return 1;
    if (strcmp(name, "EARTH_DISC_VOLLEY") == 0 || strcmp(name, "EARTH_PILLAR_PRISON") == 0 ||
        strcmp(name, "SAND_STORM") == 0) return 3;
    if (strcmp(name, "METAL_BLADE_STORM") == 0) return 4;
    return 0;
}

static bool IsModePvP(GameMode m)
{
    return m == GAME_MODE_TEAM_BATTLE ||
           m == GAME_MODE_PVP_ESCORT_1V1 ||
           m == GAME_MODE_PVP_ESCORT_2V2;
}

static int GameSkillLevelProvider(int skillIndex)
{
    return PlayerProfile_GetEffectiveSkillLevel(skillIndex, IsModePvP(s_mode));
}

static void GameSkillScalingProvider(int skillIndex, int *outLevel, int *outMilestone,
                                     int *outQuantity, float *outSizeScale,
                                     float *outDamageMult, float *outCooldownMult)
{
    PlayerProfile_GetSkillScaling(skillIndex, IsModePvP(s_mode),
                                  outLevel, outMilestone, outQuantity,
                                  outSizeScale, outDamageMult, outCooldownMult);
}

static void ApplyModeBalanceToPlayer(int agentId)
{
    if (IsModePvP(s_mode)) {
        Entity_SetPvEBonuses(agentId, NULL);
        return;
    }
    const PlayerWardrobe *pw = Wardrobe_GetGlobalPlayer();
    if (!pw) {
        Entity_SetPvEBonuses(agentId, NULL);
        return;
    }
    WardrobeItemStats ws = PlayerWardrobe_GetTotalStats(pw);
    float dmgOut = 1.0f + fmaxf(0.0f, ws.elementalBonus);
    float dmgTaken = fmaxf(0.25f, 1.0f - fmaxf(0.0f, ws.elementalResist));
    float moveSpd = (ws.speedMultiplier > 0.0f) ? ws.speedMultiplier : 1.0f;
    if (s_mode == GAME_MODE_EXPLORE && !GameScreen_IsExploreLamKinh()) {
        if (OW_GetMightTimer() > 0.0f) {
            dmgOut += 0.35f;
            dmgTaken = fmaxf(0.25f, dmgTaken - 0.30f);
        }
        const Agent *pa = Entity_GetAgent(agentId);
        dmgOut *= OWSandbox_GetSlaughterDamageMult(pa);
        moveSpd *= OWWeather_GetMoveSpeedMult() * OWSandbox_GetSlaughterSpeedMult(pa);
    }
    AgentPvEBonuses b = {
        .bonusMaxHealth  = ws.bonusHealth,
        .bonusMaxMana    = ws.bonusMana,
        .moveSpeedMult   = moveSpd,
        .damageOutMult   = dmgOut,
        .damageTakenMult = dmgTaken,
        .manaRegenMult   = 1.0f + fmaxf(0.0f, ws.manaRegenBonus),
    };
    if (s_mode == GAME_MODE_EXPLORE && !GameScreen_IsExploreLamKinh()) {
        OWCultivation_AccumulatePvEBonuses(&b);
    }
    Entity_SetPvEBonuses(agentId, &b);
}

// Default loadout (keys 1-7) from PlayerProfile.
// In Open World Explore (story progression), a nameless character starts with empty
// skill slots until Võ Học skills are organically learned; PvP/Boss/Sandbox always
// retain full Lv.1 fair-play fallback loadouts.
static void EquipDefaultLoadout(int agentId)
{
    static const struct
    {
        const char *name;
        int element;
    } kLoadout[AGENT_SKILL_SLOTS] = {
        {"TVKP_SO_TUYET_DIEM_KIEM", 0},        // Thủy (Đả 1)
        {"TVKP_HAN_MANG_TIET_ANH", 0},     // Thủy (Đả 2)
        {"TVKP_TAP_TUYET_LUOC_ANH", 0},    // Thủy (Đả 3)
        {"TVKP_BANG_LUAN_TOA_DIA", 0},   // Thủy (Đả 4)
        {"TVKP_THIEN_SUONG_TOAI_VUC", 0},     // Thủy (Đả 5)
        {"TVKP_TUYET_KINH_HOAN_KIEM", 0}, // Thủy (Trợ 1)
        {"TVKP_TUYET_VUC_TINH_TAM", 0}, // Thủy (Trợ 2)
    };
    const PlayerProfile *prof = PlayerProfile_GetGlobal();
    bool strictExplore = (s_mode == GAME_MODE_EXPLORE) && !PlayerProfile_IsDevUnlockAll();
    for (int slot = 0; slot < AGENT_SKILL_SLOTS; slot++)
    {
        if (GameScreen_IsExploreLamKinh() &&
            !PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_MASTERED) &&
            !PlayerProfile_IsDevUnlockAll()) {
            Entity_SetEquippedSkill(agentId, slot, -1, 0);
            continue;
        }
        if (strictExplore) {
            if (!PlayerProfile_IsSlotUnlocked(slot, false)) {
                Entity_SetEquippedSkill(agentId, slot, -1, 0);
                continue;
            }
            const char *skName = (prof && prof->equippedSkillNames[slot][0] != '\0')
                ? prof->equippedSkillNames[slot] : NULL;
            int idx = skName ? Skill_GetIndexByName(skName) : -1;
            if (idx >= 0 && PlayerProfile_IsSkillUnlocked(idx)) {
                Entity_SetEquippedSkill(agentId, slot, idx, GameSkillElementByName(skName));
            } else {
                Entity_SetEquippedSkill(agentId, slot, -1, 0);
            }
            continue;
        }
        const char *skName = (prof && prof->equippedSkillNames[slot][0] != '\0')
            ? prof->equippedSkillNames[slot] : kLoadout[slot].name;
        int idx = Skill_GetIndexByName(skName);
        int elem = (prof && prof->equippedSkillNames[slot][0] != '\0')
            ? GameSkillElementByName(skName) : kLoadout[slot].element;
        if (idx < 0) {
            idx = Skill_GetIndexByName(kLoadout[slot].name);
            elem = kLoadout[slot].element;
        }
        if (idx >= 0)
            Entity_SetEquippedSkill(agentId, slot, idx, elem);
    }
}

// Open-world developer toggle (HUD chip / [F9], see GameScreen_DrawHUD):
// ON = every skill counts as learned and all 7 slots open for testing;
// OFF = back to organically learned skills (dev unlocks are runtime-only,
// never written to the save). Re-equips immediately so the hotbar updates
// this frame even in Lam Kinh, where loadout equip is not per-frame.
static void GameScreen_ToggleDevUnlockAll(PlayerEntity *player)
{
    bool on = !PlayerProfile_IsDevUnlockAll();
    PlayerProfile_SetDevUnlockAll(on);
    if (on) UI_SetHudHidden(false);
    if (player && Entity_GetAgent(player->agentId)) {
        EquipDefaultLoadout(player->agentId);
        ApplyModeBalanceToPlayer(player->agentId);
    }
    if (player) {
        AddFloatingText(player->position,
                        on ? "DEV [F9]: Đã Học Hết Võ Học!" : "DEV [F9]: Tắt Học Hết Võ Học",
                        GOLD, 17.0f, 1.6f);
    }
}

static bool GameScreen_LandscapeEditorOpen(void)
{
    return s_landscapeEditor.open && s_mode == GAME_MODE_EXPLORE && !s_benchmarkReplay &&
           s_state == GAME_FIGHTING && PlayerProfile_IsDevUnlockAll() && !UI_IsHudHidden();
}

static void GameScreen_CloseLandscapeEditor(void)
{
    s_landscapeEditor.open = false;
    s_landscapeEditor.dragRow = 0;
}

static void GameScreen_ResetLandscapeEditor(void)
{
    if (s_landscapeEditor.enabled)
    {
        MapManager_ResetDevTime();
        MapManager_SetDevHiddenLayers(0);
    }
    memset(&s_landscapeEditor, 0, sizeof(s_landscapeEditor));
    s_landscapeEditor.mapIndex = -1;
}

static void GameScreen_UpdateLandscapeEditor(void)
{
    const bool enabled = s_mode == GAME_MODE_EXPLORE && !s_benchmarkReplay && PlayerProfile_IsDevUnlockAll();
    if (!enabled)
    {
        if (s_landscapeEditor.enabled) GameScreen_ResetLandscapeEditor();
        return;
    }
    if (!s_landscapeEditor.enabled)
    {
        s_landscapeEditor.enabled = true;
        s_landscapeEditor.open = true;
        s_landscapeEditor.mapIndex = -1;
    }
    if (s_state != GAME_FIGHTING)
        return;

    // A map switch invalidates the previous HUD's pending edits.
    const int mapIndex = MapManager_GetActiveIndex();
    if (s_landscapeEditor.mapIndex != mapIndex)
    {
        s_landscapeEditor.mapIndex = mapIndex;
        s_landscapeEditor.tierMask = 0;
        s_landscapeEditor.layersQueued = false;
        s_landscapeEditor.dragRow = 0;
        s_landscapeEditor.dirty = false;
        s_landscapeEditor.applyQueued = false;
        s_landscapeEditor.timeQueued = false;
        s_landscapeEditor.resetTimeQueued = false;
        s_landscapeEditor.status = NULL;
        if (MapManager_GetGrassEditSettings(&s_landscapeEditor.pending, &s_landscapeEditor.defaults))
        {
            s_landscapeEditor.tierMask = MapManager_GetGrassEditTierMask();
            for (int tier = 0; tier < MAP_GRASS_EDIT_TIER_COUNT; ++tier)
            {
                if ((s_landscapeEditor.tierMask & (1u << tier)) == 0) continue;
                s_landscapeEditor.tier = tier;
                break;
            }
        }
    }

    // Commit edits before the map update and outside scene/UI drawing.
    if (s_landscapeEditor.layersQueued)
    {
        MapManager_SetDevHiddenLayers(s_landscapeEditor.pendingHiddenLayers);
        s_landscapeEditor.layersQueued = false;
    }
    if (s_landscapeEditor.applyQueued)
    {
        s_landscapeEditor.applyQueued = false;
        if (MapManager_ApplyGrassEditSettings(&s_landscapeEditor.pending))
        {
            MapManager_GetGrassEditSettings(&s_landscapeEditor.pending, NULL);
            s_landscapeEditor.dirty = false;
            s_landscapeEditor.status = "Đã cập nhật cỏ";
        }
        else
        {
            s_landscapeEditor.status = "Không áp dụng được";
        }
    }
    if (s_landscapeEditor.resetTimeQueued)
        MapManager_ResetDevTime();
    else if (s_landscapeEditor.timeQueued)
        MapManager_SetDevTime(s_landscapeEditor.time);
    s_landscapeEditor.timeQueued = false;
    s_landscapeEditor.resetTimeQueued = false;
}

static bool GameScreen_DrawLandscapeSlider(const WuxiaUIContext *ctx, Rectangle row,
                                           float scale, int id, const char *label,
                                           const char *readout, float *value,
                                           float minimum, float maximum, float step)
{
    const float labelWidth = WuxiaUI_MeasureText(label, 13.0f * scale) + 12.0f * scale;
    Rectangle track = {row.x + labelWidth, row.y, row.width - labelWidth - 65.0f * scale, row.height};
    const bool hover = CheckCollisionPointRec(ctx->pointerPos, track);
    if (hover && ctx->pointerPressed && !WuxiaUI_IsPointerConsumed())
        s_landscapeEditor.dragRow = id;

    bool changed = false;
    if (s_landscapeEditor.dragRow == id && (ctx->pointerDown || ctx->pointerPressed))
    {
        const float ratio = Clamp((ctx->pointerPos.x - track.x) / track.width, 0.0f, 1.0f);
        const float raw = minimum + (maximum - minimum) * ratio;
        const float next = Clamp(roundf(raw / step) * step, minimum, maximum);
        changed = *value != next;
        *value = next;
        WuxiaUI_ConsumePointer();
    }
    const float centerY = row.y + 0.5f * row.height;
    const float fraction = maximum > minimum ? Clamp((*value - minimum) / (maximum - minimum), 0.0f, 1.0f) : 0.0f;
    const float knobX = track.x + track.width * fraction;
    const Color accent = (hover || s_landscapeEditor.dragRow == id) ? WUXIA_GOLD_BRIGHT : WUXIA_JADE;
    DrawRectangleRec((Rectangle){track.x, centerY - 2.0f * scale, track.width, 4.0f * scale},
                     WUXIA_BRONZE_DEEP);
    DrawRectangleRec((Rectangle){track.x, centerY - 2.0f * scale, knobX - track.x, 4.0f * scale}, accent);
    DrawCircleV((Vector2){knobX, centerY}, 5.0f * scale, accent);
    WuxiaUI_DrawText(label, row.x, centerY - 6.5f * scale, 13.0f * scale, WUXIA_TEXT_PRIMARY);
    WuxiaUI_DrawTextRight(readout, row.x + row.width, centerY - 6.25f * scale, 12.5f * scale, accent);
    return changed;
}

static void GameScreen_DrawLandscapeLayers(unsigned int supported, float frameMs,
                                           float left, float top, float width, float s)
{
    const float right = left + width;
    const unsigned int hidden = (s_landscapeEditor.layersQueued
                                 ? s_landscapeEditor.pendingHiddenLayers
                                 : MapManager_GetDevHiddenLayers()) & supported;
    unsigned int nextHidden = hidden;

    WuxiaUI_DrawTextMedium(TextFormat("%d FPS  ·  %.1f ms", GetFPS(), frameMs),
                           left, top + 83.0f * s, 13.0f * s, WUXIA_GOLD_BRIGHT);
    if (supported == 0)
    {
        WuxiaUI_DrawText("Bản đồ chưa hỗ trợ bật/tắt lớp", left, top + 114.0f * s,
                         13.0f * s, WUXIA_TEXT_MUTED);
        return;
    }

    if (WuxiaUI_DrawTagChip((Rectangle){right - 178.0f * s, top + 77.0f * s, 82.0f * s, 24.0f * s},
                            "Tắt tất cả", (hidden != supported) ? WUXIA_CRIMSON : WUXIA_TEXT_MUTED, false))
        nextHidden = supported;
    if (WuxiaUI_DrawTagChip((Rectangle){right - 90.0f * s, top + 77.0f * s, 90.0f * s, 24.0f * s},
                            "Hiện tất cả", hidden ? WUXIA_JADE : WUXIA_TEXT_MUTED, false))
        nextHidden = 0;

    const float gap = 8.0f * s;
    const float chipWidth = (width - gap) * 0.5f;
    int cell = 0;
    for (size_t i = 0; i < sizeof(kLandscapeLayers) / sizeof(kLandscapeLayers[0]); ++i)
    {
        const unsigned int flag = kLandscapeLayers[i].flag;
        if ((supported & flag) == 0) continue;
        const Rectangle chip = {left + (cell % 2) * (chipWidth + gap),
                                top + (113.0f + (cell / 2) * 32.0f) * s,
                                chipWidth, 28.0f * s};
        const bool shown = (hidden & flag) == 0;
        const char *label = TextFormat("%s · %s", kLandscapeLayers[i].label, shown ? "Bật" : "Tắt");
        const Color accent = shown ? WUXIA_JADE : WUXIA_TEXT_MUTED;
        if (WuxiaUI_DrawTagChip(chip, NULL, accent, shown))
            nextHidden ^= flag;
        WuxiaUI_DrawTextCentered(label, chip, 12.5f * s, shown ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED);
        ++cell;
    }

    if (nextHidden != hidden)
    {
        s_landscapeEditor.pendingHiddenLayers = nextHidden;
        s_landscapeEditor.layersQueued = true;
    }
}

static void GameScreen_DrawLandscapeAppearance(const WuxiaUIContext *ctx,
                                               float left, float top, float width, float s)
{
    const float right = left + width;
    const bool dragging = s_landscapeEditor.dragRow != 0;
    float time;
    if (MapManager_GetDevTime(&time))
    {
        const int minute = (int)(Clamp(time, 0.0f, 1.0f - 1.0f / 1440.0f) * 1440.0f + 0.5f);
        s_landscapeEditor.timeQueued = GameScreen_DrawLandscapeSlider(
            ctx, (Rectangle){left, top + 42.0f * s, width - 76.0f * s, 29.0f * s}, s, 1, "Giờ",
            TextFormat("%02d:%02d", minute / 60, minute % 60), &time,
            0.0f, 1.0f - 1.0f / 1440.0f, 1.0f / 1440.0f);
        if (s_landscapeEditor.timeQueued) s_landscapeEditor.time = time;
        if (WuxiaUI_DrawTagChip((Rectangle){right - 66.0f * s, top + 45.0f * s, 66.0f * s, 23.0f * s},
                                "Theo cảnh", WUXIA_GOLD_DIM, false) && !dragging)
            s_landscapeEditor.resetTimeQueued = true;
    }
    else
    {
        WuxiaUI_DrawText("Bản đồ dùng ánh sáng cố định", left, top + 50.0f * s, 12.0f * s, WUXIA_TEXT_MUTED);
    }
    WuxiaUI_DrawHairlineDivider(left, top + 76.0f * s, width, WUXIA_GOLD_DIM, false);

    if (s_landscapeEditor.tierMask == 0)
    {
        WuxiaUI_DrawText("Bản đồ chưa hỗ trợ chỉnh cỏ", left, top + 92.0f * s, 13.0f * s, WUXIA_TEXT_MUTED);
        return;
    }
    if (s_landscapeEditor.tierMask == 2u)
    {
        WuxiaUI_DrawTextMedium("Cỏ bản địa", left, top + 87.0f * s, 14.0f * s, WUXIA_TEXT_PRIMARY);
    }
    else
    {
        static const char *const labels[] = {"Cỏ thấp", "Cỏ trung", "Cỏ cao"};
        for (int i = 0; i < MAP_GRASS_EDIT_TIER_COUNT; ++i)
        {
            if ((s_landscapeEditor.tierMask & (1u << i)) == 0) continue;
            Rectangle tab = {left + i * width / 3.0f, top + 81.0f * s, width / 3.0f, 26.0f * s};
            if (WuxiaUI_DrawUnderlineTab(tab, labels[i], WUXIA_JADE, i == s_landscapeEditor.tier, 13.0f * s) && !dragging)
                s_landscapeEditor.tier = i;
        }
    }

    MapGrassEditTier limits;
    if (!MapManager_GetGrassEditLimits(s_landscapeEditor.tier, &limits)) return;
    MapGrassEditTier *tier = &s_landscapeEditor.pending.tiers[s_landscapeEditor.tier];
    const struct {
        const char *label;
        const char *format;
        float *value;
        float minimum;
        float maximum;
        float step;
        float units;
    } sliders[] = {
        {"Cao tối thiểu", "%.0f cm", &tier->minHeight, limits.minHeight, tier->maxHeight, 0.01f, 100.0f},
        {"Cao tối đa", "%.0f cm", &tier->maxHeight, tier->minHeight, limits.maxHeight, 0.01f, 100.0f},
        {"Rộng tối thiểu", "%.1f mm", &tier->minWidth, limits.minWidth, tier->maxWidth, 0.0005f, 1000.0f},
        {"Rộng tối đa", "%.1f mm", &tier->maxWidth, tier->minWidth, limits.maxWidth, 0.0005f, 1000.0f},
        {"Mật độ cỏ", "%.0f%%", &s_landscapeEditor.pending.density, 0.0f, 1.0f, 0.01f, 100.0f},
    };
    for (int i = 0; i < 5; ++i)
    {
        const Rectangle row = {left, top + (112.0f + i * 32.0f) * s, width, 29.0f * s};
        if (GameScreen_DrawLandscapeSlider(ctx, row, s, i + 2, sliders[i].label,
                                            TextFormat(sliders[i].format, *sliders[i].value * sliders[i].units),
                                            sliders[i].value, sliders[i].minimum, sliders[i].maximum, sliders[i].step))
        {
            s_landscapeEditor.dirty = true;
            s_landscapeEditor.status = NULL;
        }
    }

    WuxiaUI_DrawHairlineDivider(left, top + 278.0f * s, width, WUXIA_GOLD_DIM, false);
    if (WuxiaUI_DrawButton((Rectangle){left, top + 286.0f * s, 104.0f * s, 32.0f * s},
                            "Mặc định", WUXIA_GOLD_DIM, false, 13.0f * s) && !dragging)
    {
        s_landscapeEditor.pending = s_landscapeEditor.defaults;
        s_landscapeEditor.dirty = true;
        s_landscapeEditor.applyQueued = true;
    }
    if (WuxiaUI_DrawButton((Rectangle){right - 112.0f * s, top + 286.0f * s, 112.0f * s, 32.0f * s},
                            "Áp dụng", s_landscapeEditor.dirty ? WUXIA_JADE : WUXIA_GOLD_DIM,
                            s_landscapeEditor.dirty, 13.0f * s) && !dragging && s_landscapeEditor.dirty)
        s_landscapeEditor.applyQueued = true;
    if (s_landscapeEditor.status)
        WuxiaUI_DrawText(s_landscapeEditor.status, left, top + 328.0f * s, 12.0f * s, WUXIA_TEXT_MUTED);
    else if (s_landscapeEditor.dirty)
        WuxiaUI_DrawText("Có thay đổi chờ áp dụng", left, top + 328.0f * s, 12.0f * s, WUXIA_GOLD_BRIGHT);
}

static void GameScreen_DrawLandscapeEditor(const WuxiaUIContext *ctx, float frameMs)
{
    const bool appearanceTab = s_landscapeEditor.appearanceTab;
    const unsigned int supported = MapManager_GetDevLandscapeLayers();
    float height;
    if (appearanceTab)
        height = (s_landscapeEditor.tierMask == 0 ? 126.0f : 352.0f) + 32.0f;
    else
    {
        int visibleLayers = 0;
        for (size_t i = 0; i < sizeof(kLandscapeLayers) / sizeof(kLandscapeLayers[0]); ++i)
            if (supported & kLandscapeLayers[i].flag) ++visibleLayers;
        height = 121.0f + ((visibleLayers + 1) / 2) * 32.0f;
        if (visibleLayers == 0) height = 146.0f;
    }

    const Rectangle safe = ctx->safeRect;
    const float s = fminf(ctx->scale, fminf(safe.width / 360.0f, safe.height / (height + 16.0f)));
    const Rectangle panel = {safe.x + safe.width - 352.0f * s, safe.y + 8.0f * s, 344.0f * s, height * s};
    const float left = panel.x + 16.0f * s;
    const float top = panel.y;
    const float width = panel.width - 32.0f * s;
    const float right = left + width;
    if (!ctx->pointerDown && !ctx->pointerPressed && !ctx->pointerReleased)
        s_landscapeEditor.dragRow = 0;
    const bool dragging = s_landscapeEditor.dragRow != 0;

    WuxiaUI_DrawPanelAlpha(panel, WUXIA_GOLD, true, 0.95f);
    WuxiaUI_DrawTextTitle("Cảnh quan", left, top + 10.0f * s, 21.0f * s, WUXIA_GOLD_BRIGHT);
    if (WuxiaUI_DrawTagChip((Rectangle){right - 55.0f * s, top + 10.0f * s, 55.0f * s, 23.0f * s},
                            "Đóng", WUXIA_GOLD_DIM, false) && !dragging)
    {
        GameScreen_CloseLandscapeEditor();
        return;
    }
    if (WuxiaUI_DrawUnderlineTab((Rectangle){left, top + 40.0f * s, width * 0.5f, 28.0f * s},
                                  "Lớp hiển thị", WUXIA_JADE, !appearanceTab, 13.0f * s) && !dragging)
        s_landscapeEditor.appearanceTab = false;
    if (WuxiaUI_DrawUnderlineTab((Rectangle){left + width * 0.5f, top + 40.0f * s, width * 0.5f, 28.0f * s},
                                  "Giờ và cỏ", WUXIA_JADE, appearanceTab, 13.0f * s) && !dragging)
        s_landscapeEditor.appearanceTab = true;

    if (appearanceTab)
        GameScreen_DrawLandscapeAppearance(ctx, left, top + 32.0f * s, width, s);
    else
        GameScreen_DrawLandscapeLayers(supported, frameMs, left, top, width, s);
}

static void EquipBotVariedLoadout(int botId, int seed)
{
    static const struct { const char *name; int elem; } kStrikes[8] = {
        {"TVKP_SO_TUYET_DIEM_KIEM", 0},
        {"TVKP_HAN_MANG_TIET_ANH", 0},
        {"TVKP_TAP_TUYET_LUOC_ANH", 0},
        {"ICE_CRYSTAL_LANCE", 0},
        {"INFERNO_SURGE", 2},
        {"VINE_SNARE", 1},
        {"EARTH_DISC_VOLLEY", 3},
        {"METAL_BLADE_STORM", 4}
    };
    static const struct { const char *name; int elem; } kSupports[2] = {
        {"TVKP_TUYET_KINH_HOAN_KIEM", 0},
        {"TVKP_TUYET_VUC_TINH_TAM", 0}
    };
    if ((seed % 3) == 0)
    {
        // Full 7-piece Tuyet Vuc Kiem Phap set
        static const char *kFullSet[AGENT_SKILL_SLOTS] = {
            "TVKP_SO_TUYET_DIEM_KIEM", "TVKP_HAN_MANG_TIET_ANH", "TVKP_TAP_TUYET_LUOC_ANH",
            "TVKP_BANG_LUAN_TOA_DIA", "TVKP_THIEN_SUONG_TOAI_VUC",
            "TVKP_TUYET_KINH_HOAN_KIEM", "TVKP_TUYET_VUC_TINH_TAM"
        };
        for (int s = 0; s < AGENT_SKILL_SLOTS; s++)
        {
            int idx = Skill_GetIndexByName(kFullSet[s]);
            if (idx >= 0) Entity_SetEquippedSkill(botId, s, idx, 0);
        }
        return;
    }
    for (int s = 0; s < AGENT_STRIKE_SLOTS; s++)
    {
        int pick = (seed + s * 3) % 8;
        int idx = Skill_GetIndexByName(kStrikes[pick].name);
        if (idx >= 0) Entity_SetEquippedSkill(botId, s, idx, kStrikes[pick].elem);
    }
    for (int s = 0; s < AGENT_BUFF_SLOTS; s++)
    {
        int idx = Skill_GetIndexByName(kSupports[s].name);
        if (idx >= 0) Entity_SetEquippedSkill(botId, AGENT_STRIKE_SLOTS + s, idx, kSupports[s].elem);
    }
}

static const char *ExploreMapNameForRealm(int realm)
{
    switch (realm) {
        case 0: return "MAU_SON";    // Thủy
        case 1: return "SONG_QUAO";  // Mộc
        case 2: return "LY_SON";     // Hỏa
        case 3: return "NINH_THUAN"; // Thổ
        case 4: return "PHU_QUOC";   // Kim
        default: return "SONG_QUAO";
    }
}

static const char *ExploreRealmTitle(int realm)
{
    if (GameScreen_IsExploreLamKinh()) return "LAM KINH · BÃI DÂU";
    static const char *kTitles[5] = {
        "HÀN THỦY ĐẦM (THỦY)",
        "THANH MỘC LÂM (MỘC)",
        "XÍCH HỎA SƠN (HỎA)",
        "HOÀNG THỔ ĐẠI MẠC (THỔ)",
        "KIM TUYỆT CỐC (KIM)"
    };
    return kTitles[(realm >= 0 && realm < 5) ? realm : 0];
}

static void ResetMatch(PlayerEntity *player)
{
    GameScreen_Shutdown();
    s_state = GAME_ARENA_INTRO;
    s_benchmarkReplayFrame = 0;
    s_introTimer = INTRO_SECONDS;
    s_lastBossPhase = -1;
    s_swingSlowTimer = 0.0f;
    s_playerRespawnTimer = 0.0f;
    s_pvpMatchTimer = 240.0f;
    s_pillarCapture = 0.0f;
    s_pillarPulseTimer = 0.0f;
    s_minionWaveTimer = 18.0f;
    s_spiritOrbTimer = 40.0f;
    s_spiritOrbActive = false;
    s_spiritOrbBanner = 0.0f;
    s_worldBossTimer = 75.0f;
    s_worldBossActive = false;
    s_worldBossBanner = 0.0f;
    s_tuongSinhLastElem = -1;
    s_tuongSinhChain = 0;
    s_tuongSinhTimer = 0.0f;
    s_wasExploreClient = false;
    s_failoverBannerTimer = 0.0f;
    Net_SetExploreMode(s_mode == GAME_MODE_EXPLORE && !GameScreen_IsExploreLamKinh());
    if (UI_IsLoadoutOpen())
        UI_ToggleLoadout();
    if (UI_Hub_IsModalOpen())
        UI_Hub_CloseModal();
    s_pauseMenuOpen = false;
    UI_Settings_Close();
    AI_ClearMonsterCamps();
    AI_ClearHeroBots();
    memset(s_mobaBotSlots, 0, sizeof(s_mobaBotSlots));
    for (int i = 0; i < MAX_AGENTS; i++)
    {
        s_remoteAnimInit[i] = false;
        s_remoteRenderSeen[i] = false;
        s_remoteModularInit[i] = false;
    }

    if (Entity_GetAgent(player->agentId) == NULL)
    {
        Vector3 spawn = PLAYER_SPAWN;
        spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
        player->agentId = Entity_SpawnAgent(spawn, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
        if (s_mode == GAME_MODE_TEAM_BATTLE)
        {
            NetRosterEntry roster[NET_MAX_PLAYERS];
            int rc = Net_GetRoster(roster, NET_MAX_PLAYERS);
            for (int i = 0; i < rc; i++)
            {
                if (!(roster[i].flags & NET_ROSTER_HOST))
                    continue;
                Entity_SetAgentTeam(player->agentId,
                                    roster[i].team == 0 ? TEAM_ALLY : TEAM_ENEMY);
                break;
            }
        }
    }
    Control_Init(player->agentId);
    Control_SetSkillLevelProvider(GameSkillLevelProvider);
    Control_SetSkillScalingProvider(GameSkillScalingProvider);

    EquipDefaultLoadout(player->agentId);
    ApplyModeBalanceToPlayer(player->agentId);

    Boss_ClearAll();
    OWAutoNav_Cancel(NULL);
    // The citadel and Núi Mắt Rồng use the same realm without the chapter.
    if (s_mode == GAME_MODE_EXPLORE && s_exploreLamKinh) {
        BaiDauEpisode_PrewarmAssets();
        s_chapterPrewarmed = true;
    }
    PlayerProfile_FlushIfDirty(0.0f, true);
}

GameState GameScreen_GetState(void)
{
    return s_state;
}

void GameScreen_SetMode(GameMode mode)
{
    s_mode = mode;
    if (mode != GAME_MODE_EXPLORE) {
        GameScreen_ResetLandscapeEditor();
        s_exploreLamKinh = false;
        s_exploreLamKinhCitadel = false;
        s_exploreNuiMatRong = false;
        s_exploreCoLoa = false;
        s_exploreDoBan = false;
        s_exploreGiaDinh = false;
        s_exploreHoCitadel = false;
        s_chapterSavePath[0] = '\0';
        s_ch1EpilogueOpen = false;
    }
}
GameMode GameScreen_GetMode(void) { return s_mode; }
void GameScreen_SetExploreRealm(int realmId)
{
    s_exploreRealm = (realmId >= 0 && realmId < 5) ? realmId : 0;
    GameScreen_SetExploreLamKinh(false, NULL);
    s_exploreLamKinhCitadel = false;
    s_exploreNuiMatRong = false;
    s_exploreCoLoa = false;
    s_exploreDoBan = false;
    s_exploreGiaDinh = false;
    s_exploreHoCitadel = false;
}
int  GameScreen_GetExploreRealm(void) { return s_exploreRealm; }

void GameScreen_SetExploreLamKinh(bool enabled, const char *savePath)
{
    s_exploreLamKinh = enabled;
    if (enabled) {
        s_exploreLamKinhCitadel = false;
        s_exploreNuiMatRong = false;
        s_exploreCoLoa = false;
        s_exploreDoBan = false;
        s_exploreGiaDinh = false;
        s_exploreHoCitadel = false;
    }
    snprintf(s_chapterSavePath, sizeof(s_chapterSavePath), "%s", enabled && savePath ? savePath : "");
}

void GameScreen_SetExploreLamKinhCitadel(bool enabled)
{
    s_exploreLamKinhCitadel = enabled;
    if (enabled) {
        s_exploreLamKinh = false;
        s_exploreNuiMatRong = false;
        s_exploreCoLoa = false;
        s_exploreDoBan = false;
        s_exploreGiaDinh = false;
        s_exploreHoCitadel = false;
        s_chapterSavePath[0] = '\0';
    }
}

void GameScreen_SetExploreNuiMatRong(bool enabled)
{
    s_exploreNuiMatRong = enabled;
    if (enabled) {
        s_exploreLamKinh = false;
        s_exploreLamKinhCitadel = false;
        s_exploreCoLoa = false;
        s_exploreDoBan = false;
        s_exploreGiaDinh = false;
        s_exploreHoCitadel = false;
        s_chapterSavePath[0] = '\0';
    }
}

void GameScreen_SetExploreCoLoa(bool enabled)
{
    s_exploreCoLoa = enabled;
    if (enabled) {
        s_exploreLamKinh = false;
        s_exploreLamKinhCitadel = false;
        s_exploreNuiMatRong = false;
        s_exploreDoBan = false;
        s_exploreGiaDinh = false;
        s_exploreHoCitadel = false;
        s_chapterSavePath[0] = '\0';
    }
}

void GameScreen_SetExploreDoBan(bool enabled)
{
    s_exploreDoBan = enabled;
    if (enabled) {
        s_exploreLamKinh = false;
        s_exploreLamKinhCitadel = false;
        s_exploreNuiMatRong = false;
        s_exploreCoLoa = false;
        s_exploreGiaDinh = false;
        s_exploreHoCitadel = false;
        s_chapterSavePath[0] = '\0';
    }
}

void GameScreen_SetExploreGiaDinh(bool enabled)
{
    s_exploreGiaDinh = enabled;
    if (enabled) {
        s_exploreLamKinh = false;
        s_exploreLamKinhCitadel = false;
        s_exploreNuiMatRong = false;
        s_exploreCoLoa = false;
        s_exploreDoBan = false;
        s_exploreHoCitadel = false;
        s_chapterSavePath[0] = '\0';
    }
}

void GameScreen_SetExploreHoCitadel(bool enabled)
{
    s_exploreHoCitadel = enabled;
    if (enabled) {
        s_exploreLamKinh = false;
        s_exploreLamKinhCitadel = false;
        s_exploreNuiMatRong = false;
        s_exploreCoLoa = false;
        s_exploreDoBan = false;
        s_exploreGiaDinh = false;
        s_chapterSavePath[0] = '\0';
    }
}

bool GameScreen_IsExploreLamKinh(void)
{
    return s_mode == GAME_MODE_EXPLORE && (s_exploreLamKinh || s_exploreLamKinhCitadel || s_exploreNuiMatRong || s_exploreCoLoa || s_exploreDoBan || s_exploreGiaDinh || s_exploreHoCitadel);
}

void GameScreen_Shutdown(void)
{
    GameScreen_ResetLandscapeEditor();
    if (!s_chapterActive && !s_chapterPrewarmed) return;
    BaiDauEpisode_Unload();
    s_chapterPrewarmed = false;
    s_chapterActive = false;
}
void GameScreen_SetBenchmarkReplay(bool enabled) { s_benchmarkReplay = enabled; }

static PlayerIntent BenchmarkReplay_ReadIntent(Vector3 playerPosition)
{
    const int frame = s_benchmarkReplayFrame;
    s_benchmarkReplayFrame = (frame + 1) % 480;
    PlayerIntent intent = {
        .castSkillSlot = -1,
        .aimPoint = {playerPosition.x + 8.0f, playerPosition.y, playerPosition.z}
    };

    if (frame == 0 || frame == 60 || frame == 180)
        TraceLog(LOG_INFO, "[BENCH_REPLAY] phase=%s",
                 frame == 0 ? "idle" : (frame == 60 ? "traverse" : "combat"));
    if (frame >= 60 && frame < 180)
    {
        // Out-and-back along one axis, with a continuous render-camera orbit.
        // Leave the bakery along the yard, away from the wall to the east.
        const float direction = GameScreen_IsExploreLamKinh() ? -1.0f : 1.0f;
        intent.moveDir.x = frame < 120 ? direction : -direction;
        s_camAngle = sinf((float)(frame - 60) * (PI / 120.0f)) * 0.8f;
    }
    else
    {
        s_camAngle = 0.0f;
        if (frame >= 180)
        {
            const int attackFrame = frame - 180;
            if (GameScreen_IsExploreLamKinh()) {
                // The opening chapter uses unarmed actions without equipped spells.
                static const int actions[] = { BASIC_ATTACK_PUNCH, BASIC_ATTACK_PALM, BASIC_ATTACK_KICK };
                if (attackFrame % 45 == 0)
                    intent.basicAttack = actions[(attackFrame / 45) % 3] + 1;
            } else if (attackFrame % 90 == 0)
                intent.castSkillSlot = (attackFrame / 90) % 3;
            else if (attackFrame % 45 == 0)
                intent.basicAttack = BASIC_ATTACK_PUNCH + 1;
        }
    }
    return intent;
}

static void PlaceHeroesAtTeamSpawns(void)
{
    int placed[2] = {0, 0};
    for (int i = 0; i < MAX_AGENTS; i++)
    {
        const Agent *a = Entity_GetAgent(i);
        if (a == NULL || a->archetype != ARCH_HERO)
            continue;
        int t = (a->team == TEAM_ALLY) ? 0 : 1;
        int slot = placed[t] % MATCH_MAX_TEAM_SLOTS;
        Vector3 pos = s_matchLayoutReady
            ? s_matchLayout.heroSpawns[t][slot]
            : (Vector3){ 94.15f + (t == 0 ? -10.0f : 10.0f), 0.0f, 150.0f };
        pos.y = MapManager_GetGroundHeightAt(pos.x, pos.z);
        Entity_SetPosition(i, pos);
        Entity_SetFacingYaw(i, atan2f(s_matchLayout.arenaCenter.x - pos.x,
                                      s_matchLayout.arenaCenter.z - pos.z));
        placed[t]++;
    }
}

void GameScreen_Init(PlayerEntity *player)
{
    GameScreen_ResetLandscapeEditor();
    s_animOwnerPlayer = player;
    SkillManager_SetAgentAnimProvider(GameScreen_GetAgentAnimState);
    s_camAngle = 0.0f;
    s_camDist = SANDBOX_CAMERA_DEFAULT_DISTANCE / GAME_DEFAULT_ZOOM_RATIO; // Zoom 1.8x default (10.0f)
    s_camPitch = GAME_DEFAULT_TILT_DEGREES; // Tilt 35.264 deg default
    s_backToMenu = false;
    UI_Init();
    ResetMatch(player);
}

void GameScreen_Update(PlayerEntity *player, Camera3D *camera, float dt)
{
    const bool lamKinh = GameScreen_IsExploreLamKinh();
    if (s_mode == GAME_MODE_EXPLORE && s_state == GAME_FIGHTING && IsKeyPressed(KEY_F9) &&
        !(s_chapterActive && BaiDauEpisode_IsSceneActive()) && !s_pauseMenuOpen && !s_ch1EpilogueOpen &&
        !UI_Settings_IsOpen() && !UI_Hub_IsModalOpen() && !UI_IsLoadoutOpen() &&
        !UI_DevDrawer_IsOpen() && !OW_IsBlockingGameplayInput())
        GameScreen_ToggleDevUnlockAll(player);
    GameScreen_UpdateLandscapeEditor();
    const bool landscapeOpen = GameScreen_LandscapeEditorOpen();

    if (IsKeyPressed(KEY_ESCAPE))
    {
        if (UI_Settings_IsOpen())
        {
            UI_Settings_Close();
            return;
        }
        if (s_pauseMenuOpen)
        {
            s_pauseMenuOpen = false;
            return;
        }
        if (UI_Hub_IsModalOpen())
        {
            UI_Hub_CloseModal();
            EquipDefaultLoadout(player->agentId);
            ApplyModeBalanceToPlayer(player->agentId);
            return;
        }
        if (landscapeOpen)
        {
            GameScreen_CloseLandscapeEditor();
            return;
        }
        if (UI_IsLoadoutOpen())
        {
            UI_ToggleLoadout(); // ESC closes the panel first, not the match
        }
        else
        {
            s_pauseMenuOpen = true;
            return;
        }
    }

    // TAB opens full Global Hub Modal in Explore Mode, or quick Loadout in PvP
    if (s_state == GAME_FIGHTING && !landscapeOpen && IsKeyPressed(KEY_TAB))
    {
        if (s_mode == GAME_MODE_EXPLORE)
        {
            if (lamKinh && BaiDauEpisode_GetView().inScene) {
                BaiDauEpisode_SkipScene();
            } else if (UI_Hub_IsModalOpen()) {
                UI_Hub_CloseModal();
                EquipDefaultLoadout(player->agentId);
                ApplyModeBalanceToPlayer(player->agentId);
            } else {
                UI_Hub_OpenModal(0);
            }
        }
        else
        {
            UI_ToggleLoadout();
        }
    }

    // --- Match state machine (Module 7) ---
    if (s_state == GAME_ARENA_INTRO)
    {
        static MapScaleMode s_lastAppliedScale = MAP_SCALE_MOBA;
        MapScaleMode wantScale = (s_mode == GAME_MODE_EXPLORE)
            ? MAP_SCALE_OPEN_WORLD : MAP_SCALE_MOBA;
        MapManager_SetScaleMode(wantScale);

        const char *targetMap = s_exploreHoCitadel ? "HO_CITADEL" :
            s_exploreGiaDinh ? "GIA_DINH" :
            s_exploreDoBan ? "DO_BAN" :
            s_exploreCoLoa ? "CO_LOA" :
            s_exploreNuiMatRong ? "NUI_MAT_RONG" :
            lamKinh ? "LAM_KINH" :
            s_mode == GAME_MODE_EXPLORE ? ExploreMapNameForRealm(s_exploreRealm) : MATCH_MAP_NAME;
        if (strcmp(MapManager_GetName(MapManager_GetActiveIndex()), targetMap) != 0 ||
            s_lastAppliedScale != wantScale)
        {
            s_lastAppliedScale = wantScale;
            for (int i = 0; i < MapManager_GetCount(); i++)
            {
                if (strcmp(MapManager_GetName(i), targetMap) == 0)
                {
                    MapManager_SetActiveIndex(i);
                    break;
                }
            }
        }
        if (!lamKinh) {
            if (s_mode == GAME_MODE_EXPLORE || IsModePvP(s_mode))
                Environment_ApplyMoonlightNight();
            else
                Environment_SetNightMode(false);
        }
        if (s_mode == GAME_MODE_EXPLORE)
        {
            Vector3 mc = {0};
            float mr = 30.0f;
            MapManager_GetActiveBounds(&mc, &mr);
            Entity_SetArenaBounds(mc, mr);
            float rMinX, rMaxX, rMinZ, rMaxZ;
            if (MapManager_GetActivePlayableRect(&rMinX, &rMaxX, &rMinZ, &rMaxZ)) {
                Entity_SetPlayableRect(rMinX, rMaxX, rMinZ, rMaxZ);
            } else {
                Entity_ClearPlayableRect();
            }
            Vector3 sp = MapManager_GetActiveSpawnPoint();
            player->position = sp;
            Entity_SetPosition(player->agentId, sp);
        }
        else
        {
            Entity_ClearPlayableRect();
            Entity_SetArenaBounds(MATCH_ARENA_CENTER, MATCH_ARENA_RADIUS);
            bool isEscort = (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2);
            int tSize = (s_mode == GAME_MODE_PVP_ESCORT_2V2) ? 2 : 1;
            MatchLayout_Compute(MATCH_ARENA_CENTER, MATCH_ARENA_RADIUS, isEscort, tSize, &s_matchLayout);
            s_matchLayoutReady = true;
        }
        if (s_mode == GAME_MODE_TEAM_BATTLE)
        {
            // Both sides stand in ranks through the title card. The host
            // owns placement (clients mirror via snapshots).
            if (!Net_ClientDrivesWorld())
            {
                NetRosterEntry roster[NET_MAX_PLAYERS];
                int rc = Net_GetRoster(roster, NET_MAX_PLAYERS);

                // Retire heroes that aren't part of this room — leftover
                // sandbox/test agents would otherwise count toward a side
                // (elimination + handicap both read the pool).
                for (int i = 0; i < MAX_AGENTS; i++)
                {
                    const Agent *a = Entity_GetAgent(i);
                    if (a == NULL || a->archetype != ARCH_HERO)
                        continue;
                    if (i == player->agentId || AI_IsHeroBot(i))
                        continue;
                    bool inRoster = false;
                    for (int r = 0; r < rc; r++)
                        if (roster[r].agentId == (unsigned char)i &&
                            roster[r].agentId != NET_ROSTER_NONE)
                        {
                            inRoster = true;
                            break;
                        }
                    if (!inRoster)
                        Entity_ApplyDamage(i, 1e9f, (Vector3){0});
                }

                // Bots from the lobby roster materialize here (Đợt A4):
                // spawn until each side's living bot count matches it.
                int want[2] = {0, 0};
                for (int i = 0; i < rc; i++)
                    if (roster[i].flags & NET_ROSTER_BOT)
                        want[roster[i].team]++;
                for (int t = 0; t < 2; t++)
                {
                    AgentTeam team = (t == 0) ? TEAM_ALLY : TEAM_ENEMY;
                    while (AI_GetHeroBotCount(team) < want[t])
                    {
                        int botId = AI_SpawnHeroBot(s_matchLayout.heroSpawns[t][0], team);
                        if (botId < 0)
                            break;
                        AIBotProfile bp = {0};
                        AI_GetHeroBotProfile(botId, &bp);
                        EquipBotVariedLoadout(botId, bp.outfitSeed);
                    }
                }
                PlaceHeroesAtTeamSpawns();
                const Agent *pa = Entity_GetAgent(player->agentId);
                if (pa != NULL)
                    player->position = pa->position;
            }
        }
        else if (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2)
        {
            Vector3 spA = s_matchLayout.heroSpawns[0][0];
            spA.y = MapManager_GetGroundHeightAt(spA.x, spA.z);
            player->position = spA;
            Entity_SetPosition(player->agentId, spA);
            Entity_SetPvEBonuses(player->agentId, NULL);
        }
        else if (s_mode != GAME_MODE_EXPLORE)
        {
            // Hold the player at the spawn point through the title card.
            player->position = PLAYER_SPAWN;
            player->position.y = MapManager_GetGroundHeightAt(player->position.x, player->position.z);
            Entity_SetPosition(player->agentId, player->position);
        }
        s_introTimer -= dt;
        if (s_introTimer <= 0.0f)
        {
            if (s_mode == GAME_MODE_BOSS)
            {
                Vector3 bossSpawn = BOSS_SPAWN;
                bossSpawn.y = MapManager_GetGroundHeightAt(bossSpawn.x, bossSpawn.z);
                Boss_Spawn(&BOSS_MOC_LINH, bossSpawn, TEAM_ENEMY);
            }
            else if (lamKinh)
            {
                if (s_benchmarkReplay) {
                    SetRandomSeed(20260814u);
                    srand(20260814u);
                }
                const char *mapName = MapManager_GetName(MapManager_GetActiveIndex());
                if (s_exploreHoCitadel) {
                    if (!mapName || strcmp(mapName, "HO_CITADEL") != 0) {
                        TraceLog(LOG_ERROR, "GAME: Could not start Thành nhà Hồ");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = false;
                    Vector3 spawn = MapManager_GetActiveSpawnPoint();
                    spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitHoCitadel(spawn);
                } else if (s_exploreGiaDinh) {
                    if (!mapName || strcmp(mapName, "GIA_DINH") != 0) {
                        TraceLog(LOG_ERROR, "GAME: Could not start Thành Gia Định");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = false;
                    Vector3 spawn = MapManager_GetActiveSpawnPoint();
                    spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitGiaDinh(spawn);
                } else if (s_exploreDoBan) {
                    if (!mapName || strcmp(mapName, "DO_BAN") != 0) {
                        TraceLog(LOG_ERROR, "GAME: Could not start Thành Đồ Bàn");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = false;
                    Vector3 spawn = MapManager_GetActiveSpawnPoint();
                    spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitDoBan(spawn);
                } else if (s_exploreCoLoa) {
                    if (!mapName || strcmp(mapName, "CO_LOA") != 0) {
                        TraceLog(LOG_ERROR, "GAME: Could not start Thành Cổ Loa");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = false;
                    Vector3 spawn = MapManager_GetActiveSpawnPoint();
                    spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitCoLoa(spawn);
                } else if (s_exploreNuiMatRong) {
                    if (!mapName || strcmp(mapName, "NUI_MAT_RONG") != 0) {
                        TraceLog(LOG_ERROR, "GAME: Could not start Núi Mắt Rồng");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = false;
                    Vector3 spawn = MapManager_GetActiveSpawnPoint();
                    spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitLamKinh(spawn);
                } else if (s_exploreLamKinhCitadel) {
                    if (!mapName || strcmp(mapName, "LAM_KINH") != 0) {
                        TraceLog(LOG_ERROR, "GAME: Could not start Thành Lam Kinh");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = false;
                    BaiDau_SetStoryLighting(1);
                    Vector3 spawn = BaiDau_GetAnchor(LAM_KINH_WHITE_BRIDGE);
                    spawn.z += 22.0f; // South approach before Cầu Bạch facing Ngọ Môn & Chính Điện
                    spawn.y = MapManager_GetGroundHeightAt(spawn.x, spawn.z);
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitLamKinh(spawn);
                } else {
                    const char *savePath = s_chapterSavePath[0] ? s_chapterSavePath : NULL;
                    if (!mapName || strcmp(mapName, "LAM_KINH") != 0 || !BaiDauEpisode_Init(savePath)) {
                        GameScreen_Shutdown();
                        TraceLog(LOG_ERROR, "GAME: Could not start the Lam Kinh story area");
                        s_backToMenu = true;
                        return;
                    }
                    s_chapterActive = true;
                    s_chapterPrewarmed = false;
                    s_lastDisplayedEpisode = -1;
                    s_ch1EpilogueOpen = false;
                    // Auto-equip Bộ Thô Thiển Công Phu onto hotbar keys 1..7 (slots 0..6)
                    {
                        static const char *const kTtcpLoadout[AGENT_SKILL_SLOTS] = {
                            "TTCP_DON_CUI_QUYEN",
                            "TTCP_DAY_MAI_CHEO_CHUONG",
                            "TTCP_DA_GOC_DAU_CUOC",
                            "TTCP_PHONG_TRAN_BO",
                            "TTCP_LIEN_HOAN_THO_QUYEN",
                            "TTCP_THU_TAN_BAI_DAU",
                            "TTCP_DUONG_TUC_KHINH_THAN"
                        };
                        const PlayerProfile *chProf = PlayerProfile_GetGlobal();
                        const bool useSavedLoadout = PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_MASTERED);
                        for (int sl = 0; sl < AGENT_SKILL_SLOTS; ++sl) {
                            int skIdx = -1;
                            int elem = 3;
                            if (useSavedLoadout && chProf && chProf->equippedSkillNames[sl][0] != '\0') {
                                int savedIdx = Skill_GetIndexByName(chProf->equippedSkillNames[sl]);
                                if (savedIdx >= 0 && PlayerProfile_IsSkillUnlocked(savedIdx)) {
                                    skIdx = savedIdx;
                                    elem = GameSkillElementByName(chProf->equippedSkillNames[sl]);
                                }
                            }
                            if (skIdx < 0) skIdx = Skill_GetIndexByName(kTtcpLoadout[sl]);
                            if (skIdx >= 0) {
                                Entity_SetEquippedSkill(player->agentId, sl, skIdx, elem);
                            }
                        }
                    }
                    const char *qBeatEnv = getenv("WUXING_QUEST_BEAT");
                    const char *qEpEnv   = getenv("WUXING_QUEST_EP");
                    if (qBeatEnv && qBeatEnv[0]) {
                        BaiDauEpisode_DevJumpToBeat(atoi(qBeatEnv));
                    } else if (qEpEnv && qEpEnv[0]) {
                        BaiDauEpisode_DevJumpToEpisode(atoi(qEpEnv));
                    }
                    Vector3 spawn = BaiDauEpisode_GetView().player;
                    player->position = spawn;
                    Entity_SetPosition(player->agentId, spawn);
                    OW_InitLamKinh(spawn);
                }
            }
            else if (s_mode == GAME_MODE_EXPLORE)
            {
                if (s_exploreRealm == 2) MapProp_SetGrassState(MAP_GRASS_STATE_SCORCHED, 0.85f);
                else if (s_exploreRealm == 1) MapProp_SetGrassState(MAP_GRASS_STATE_LUSH, 0.0f);

                DaTau_Init(s_exploreRealm);
                const OWRealmDef *rdef = NULL;
                switch (s_exploreRealm) {
                    case 0: rdef = OWRealm_GetMauSonWater();  break;
                    case 1: rdef = OWRealm_GetSongQuao(1);    break;
                    case 2: rdef = OWRealm_GetLySonFire();    break;
                    case 3: rdef = OWRealm_GetDesertEarth();  break;
                    case 4: rdef = OWRealm_GetPhuQuocMetal(); break;
                    default: rdef = OWRealm_GetSongQuao(1);   break;
                }
                // Realm population must be independent of random calls during the intro.
                if (s_benchmarkReplay) {
                    SetRandomSeed(20260814u);
                    srand(20260814u);
                }
                OW_Init(rdef, !Net_ClientDrivesWorld());
            }
            else if (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2)
            {
                int teamSize = (s_mode == GAME_MODE_PVP_ESCORT_2V2) ? 2 : 1;
                if (!Net_ClientDrivesWorld())
                {
                    int mbIdx = 0;
                    while (GameRules_CountAliveHeroes(TEAM_ALLY) < teamSize)
                    {
                        int b = AI_SpawnHeroBotEx(s_matchLayout.heroSpawns[0][1], TEAM_ALLY, AI_PERSONA_GUARDIAN, NULL);
                        if (b < 0) break;
                        AIBotProfile bp = {0};
                        AI_GetHeroBotProfile(b, &bp);
                        EquipBotVariedLoadout(b, bp.outfitSeed);
                        if (mbIdx < AI_MAX_HERO_BOTS)
                            s_mobaBotSlots[mbIdx++] = (MobaBotSlot){ true, b, TEAM_ALLY, 0.0f };
                    }
                    while (GameRules_CountAliveHeroes(TEAM_ENEMY) < teamSize)
                    {
                        int slotIdx = GameRules_CountAliveHeroes(TEAM_ENEMY) % MATCH_MAX_TEAM_SLOTS;
                        AIBotPersona ep = (slotIdx == 0) ? AI_PERSONA_VANGUARD : AI_PERSONA_DUELIST;
                        int b = AI_SpawnHeroBotEx(s_matchLayout.heroSpawns[1][slotIdx], TEAM_ENEMY, ep, NULL);
                        if (b < 0) break;
                        AIBotProfile bp = {0};
                        AI_GetHeroBotProfile(b, &bp);
                        EquipBotVariedLoadout(b, bp.outfitSeed);
                        if (mbIdx < AI_MAX_HERO_BOTS)
                            s_mobaBotSlots[mbIdx++] = (MobaBotSlot){ true, b, TEAM_ENEMY, 0.0f };
                    }
                    PlaceHeroesAtTeamSpawns();

                    Boss_SpawnSlot(0, &BOSS_MOC_LINH, s_matchLayout.bossSpawns[0], TEAM_ALLY);
                    Boss_SetRoute(0, &s_matchLayout.bossRoutes[0]);

                    Boss_SpawnSlot(1, &BOSS_HAC_DIEN_TON_GIA, s_matchLayout.bossSpawns[1], TEAM_ENEMY);
                    Boss_SetRoute(1, &s_matchLayout.bossRoutes[1]);
                }
            }
            else if (!Net_ClientDrivesWorld())
            {
                // Handicap buff (Đợt A4): the side that accepts fighting
                // short-handed gets per-missing-player multipliers — once,
                // at round start. Bots already count, so a bot-filled slot
                // grants nothing.
                int ally = GameRules_CountAliveHeroes(TEAM_ALLY);
                int enemy = GameRules_CountAliveHeroes(TEAM_ENEMY);
                int shortTeam = (ally < enemy) ? 0 : 1;
                int deficit = (ally < enemy) ? (enemy - ally) : (ally - enemy);
                if (deficit > 0)
                {
                    TeamHandicap h = GameRules_HandicapFor(deficit);
                    AgentTeam team = (shortTeam == 0) ? TEAM_ALLY : TEAM_ENEMY;
                    for (int i = 0; i < MAX_AGENTS; i++)
                    {
                        const Agent *a = Entity_GetAgent(i);
                        if (a == NULL || a->archetype != ARCH_HERO || a->team != team)
                            continue;
                        Entity_ScaleMaxHealth(i, h.maxHpMult);
                        Entity_AddModifier(i, h.speedMult, 3600.0f); // whole round
                    }
                    TraceLog(LOG_INFO, "[GAME] handicap +%d cho phe %d (HP x%.2f, speed x%.2f)",
                             deficit, shortTeam, h.maxHpMult, h.speedMult);
                }
            }
            s_state = GAME_FIGHTING;
        }
        // Camera keeps framing the player during the title card (falls
        // through to the camera block at the bottom).
    }
    else if (s_state == GAME_FIGHTING)
    {
        // Connected client: the host owns rules/waves/outcomes — this side
        // only points the camera/HUD at the hero the host assigned us
        // (mirrored 1:1 into the local pool by snapshot sync).
        static int s_syncedClientHeroId = -1;
        if (!Net_ClientDrivesWorld())
            s_syncedClientHeroId = -1;
        if (Net_ClientDrivesWorld())
        {
            s_wasExploreClient = (s_mode == GAME_MODE_EXPLORE);
            int hid = Net_GetLocalHeroAgentId();
            if (hid >= 0)
            {
                player->agentId = hid;
                const Agent *ha = Entity_GetAgent(hid);
                if (ha != NULL)
                {
                    bool allEmpty = true;
                    for (int sl = 0; sl < AGENT_SKILL_SLOTS; sl++)
                    {
                        if (ha->equippedSkills[sl] >= 0) { allEmpty = false; break; }
                    }
                    if (hid != s_syncedClientHeroId || allEmpty)
                    {
                        if (hid != s_syncedClientHeroId)
                            Control_Init(hid);
                        s_syncedClientHeroId = hid;
                        EquipDefaultLoadout(hid);
                        const Agent *syncedA = Entity_GetAgent(hid);
                        if (syncedA != NULL)
                        {
                            for (int sl = 0; sl < AGENT_SKILL_SLOTS; sl++)
                                Net_ClientSendLoadout(sl, syncedA->equippedSkills[sl], syncedA->equippedElements[sl]);
                        }
                    }
                }
            }
            if (s_mode == GAME_MODE_EXPLORE)
            {
                if (Entity_GetAgent(player->agentId) == NULL)
                {
                    s_playerRespawnTimer += dt;
                    if (s_playerRespawnTimer > 5.0f) s_playerRespawnTimer = 5.0f;
                }
                else
                {
                    s_playerRespawnTimer = 0.0f;
                }
                DaTau_Update(dt);
                DaTau_TickZoneHold(dt, Entity_GetAgent(player->agentId) != NULL);
                if (s_exploreRealm >= 0 && s_exploreRealm <= 4) {
                    OW_Update(player, dt);
                }
                if (!Net_IsPeerConnected())
                {
                    // Seamless Host Failover: keep player & local profile intact,
                    // transition to solo local simulation with fresh monster camps!
                    Net_Stop();
                    s_wasExploreClient = false;
                    s_failoverBannerTimer = 4.0f;
                    Vector3 curPos = player->position;
                    player->agentId = Entity_SpawnAgent(curPos, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
                    Control_Init(player->agentId);
                    EquipDefaultLoadout(player->agentId);
                    ApplyModeBalanceToPlayer(player->agentId);
                    Vector3 sp = MapManager_GetActiveSpawnPoint();
                    AI_SpawnMonsterCamp((Vector3){ sp.x + 10.0f, 0, sp.z }, 3, s_exploreRealm, MONSTER_SWARM_MELEE);
                    AI_SpawnMonsterCamp((Vector3){ sp.x - 10.0f, 0, sp.z }, 3, s_exploreRealm, MONSTER_SWARM_MELEE);
                    AI_SpawnMonsterCamp((Vector3){ sp.x, 0, sp.z + 10.0f }, 2, s_exploreRealm, MONSTER_RANGED_CASTER);
                    AI_SpawnMonsterCamp((Vector3){ sp.x, 0, sp.z - 10.0f }, 1, s_exploreRealm, MONSTER_ELITE_GUARD);
                }
                NetKillReward rewards[16];
                int nr = Net_ClientPollKillRewards(rewards, 16);
                if (nr > 0)
                {
                    PlayerProfile *prof = PlayerProfile_GetGlobal();
                    const Agent *me = Entity_GetAgent(player->agentId);
                    for (int r = 0; r < nr; r++)
                    {
                        prof->gold += rewards[r].gold;
                        if (rewards[r].isBoss || rewards[r].monsterKind == MONSTER_ELITE_GUARD)
                            prof->elementalStones[s_exploreRealm % 5] += 1;
                        if (me && me->equippedSkills[0] >= 0)
                            PlayerProfile_AddSkillXp(me->equippedSkills[0], (uint32_t)rewards[r].xp);
                        DaTau_OnMonsterKilled(rewards[r].monsterKind, rewards[r].element, rewards[r].isBoss);
                    }
                    PlayerProfile_MarkDirty();
                }
                PlayerProfile_FlushIfDirty(dt, false);
            }
            // Match outcome comes from the host, stated from the HOST's
            // perspective — map it through team membership: same side as
            // the host → keep it, opposite side → swap.
            // Our own side, cached while our hero lives — the outcome often
            // lands right after we died, when the agent is already gone.
            static int s_mySide = -1;
            const Agent *me = Entity_GetAgent(player->agentId);
            if (me != NULL)
                s_mySide = (me->team == TEAM_ALLY) ? 0 : 1;
            int rs = Net_GetRemoteMatchState();
            if (rs == (int)GAME_VICTORY || rs == (int)GAME_DEFEAT)
            {
                bool sameSide = false; // invasion default: we oppose the host
                if (s_mode == GAME_MODE_TEAM_BATTLE && s_mySide >= 0)
                {
                    NetRosterEntry roster[NET_MAX_PLAYERS];
                    int rc = Net_GetRoster(roster, NET_MAX_PLAYERS);
                    for (int i = 0; i < rc; i++)
                    {
                        if (!(roster[i].flags & NET_ROSTER_HOST))
                            continue;
                        sameSide = (s_mySide == (int)roster[i].team);
                        break;
                    }
                }
                bool hostWon = (rs == (int)GAME_VICTORY);
                s_state = (hostWon == sameSide) ? GAME_VICTORY : GAME_DEFEAT;
            }
        }
        else if (s_mode == GAME_MODE_TEAM_BATTLE)
        {
            AIBotWorldContext bctx = {
                .mode           = AI_BOT_MODE_ARENA_DUEL,
                .primaryHumanId = player->agentId,
                .allyBossId     = -1,
                .enemyBossId    = -1
            };
            AI_SetBotWorldContext(&bctx);
            // Elimination (Đợt A3): a side with no living heroes loses.
            // Bots (A4) and remote players are heroes in the same pool.
            const Agent *pa = Entity_GetAgent(player->agentId);
            if (pa != NULL)
            {
                NatureZoneType zone = Map_QueryZoneAt(pa->position);
                Control_SetCastCooldownMult(GameRules_CooldownMult(pa->currentElement, zone));
                Entity_SetStealth(player->agentId, GameRules_GrantsStealth(pa->currentElement, zone));
            }
            // Remember the host's side while alive — a dead host with
            // living teammates still wins as a team.
            static int s_hostSide = 0;
            if (pa != NULL)
                s_hostSide = (pa->team == TEAM_ALLY) ? 0 : 1;
            int ally = GameRules_CountAliveHeroes(TEAM_ALLY);
            int enemy = GameRules_CountAliveHeroes(TEAM_ENEMY);
            if (ally == 0 || enemy == 0)
            {
                int aliveTeam = (ally > 0) ? 0 : 1;
                s_state = (aliveTeam == s_hostSide) ? GAME_VICTORY : GAME_DEFEAT;
            }
        }
        else if (lamKinh)
        {
            OW_Update(player, dt);
            if (!landscapeOpen && IsKeyPressed(KEY_F10)) UI_SetHudHidden(!UI_IsHudHidden());
            if (!Entity_GetAgent(player->agentId)) {
                Vector3 spawn = MapManager_GetActiveSpawnPoint();
                player->agentId = Entity_SpawnAgent(spawn, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
                if (player->agentId < 0) {
                    s_backToMenu = true;
                    return;
                }
                player->position = spawn;
                Control_Init(player->agentId);
                EquipDefaultLoadout(player->agentId);
                ApplyModeBalanceToPlayer(player->agentId);
            }
        }
        else if (s_mode == GAME_MODE_EXPLORE)
        {
            DaTau_Update(dt);
            if (s_exploreRealm >= 0 && s_exploreRealm <= 4) {
                OW_Update(player, dt);
                int nextRealm = -1;
                if (OW_ConsumeTravelRequest(&nextRealm) && nextRealm >= 0 && nextRealm <= 4) {
                    s_exploreRealm = nextRealm;
                    ResetMatch(player);
                    return;
                }
                if (Entity_GetAgent(player->agentId)) {
                    EquipDefaultLoadout(player->agentId);
                    ApplyModeBalanceToPlayer(player->agentId);
                }
            }
            if (s_worldBossBanner > 0.0f) s_worldBossBanner -= dt;
            if (IsKeyPressed(KEY_N) && !OW_IsBlockingGameplayInput()) {
                DaTau_SkipWithToken();
            }

            // World Boss Kỳ Ngộ Giang Hồ (only after Prologue & when no story boss/trial is active)
            bool allowRandomWorldBoss = (PlayerProfile_HasStoryFlag(SFLAG_ACT1_COMPLETED) ||
                                         PlayerProfile_IsDevUnlockAll()) &&
                                        !OWCultivation_IsTrialActive() &&
                                        !Boss_IsSlotAlive(0);
            if (!s_worldBossActive && allowRandomWorldBoss)
            {
                s_worldBossTimer -= dt;
                if (s_worldBossTimer <= 0.0f)
                {
                    Vector3 sp = MapManager_GetActiveSpawnPoint();
                    Vector3 wbPos = (s_exploreRealm == 3) ? (Vector3){ 65.0f, 0.0f, 95.0f }
                                                          : (Vector3){ sp.x + 8.0f, 0.0f, sp.z + 6.0f };
                    wbPos.y = MapManager_GetGroundHeightAt(wbPos.x, wbPos.z);
                    if (Boss_SpawnSlot(0, &BOSS_HAC_DIEN_TON_GIA, wbPos, TEAM_ENEMY) >= 0)
                    {
                        s_worldBossActive = true;
                        s_worldBossBanner = 4.0f;
                    }
                    s_worldBossTimer = 75.0f;
                }
            }
            else if (s_worldBossActive && !Boss_IsSlotAlive(0))
            {
                s_worldBossActive = false;
                PlayerProfile *prof = PlayerProfile_GetGlobal();
                prof->gold += 400;
                prof->daTauPoints += 100;
                prof->daTauTokens += 1;
                prof->elementalStones[s_exploreRealm % 5] += 2;
                const Agent *pa0 = Entity_GetAgent(player->agentId);
                if (pa0 && pa0->equippedSkills[0] >= 0)
                    PlayerProfile_AddSkillXp(pa0->equippedSkills[0], 250u);
                if (pa0) OWCultivation_OnEnemyKilled(player->agentId, pa0->position, true, true);
                OWStory_OnBossDefeated(-1);
                DaTau_OnMonsterKilled(MONSTER_ELITE_GUARD, s_exploreRealm, true);
                Net_HostNotifyKillReward(MONSTER_ELITE_GUARD, s_exploreRealm, true, 400, 250);
                PlayerProfile_SaveGlobal();
                s_worldBossBanner = 4.0f;
            }

            const Agent *pa = Entity_GetAgent(player->agentId);
            if (s_failoverBannerTimer > 0.0f) s_failoverBannerTimer -= dt;
            DaTau_TickZoneHold(dt, pa != NULL);
            if (pa == NULL)
            {
                s_playerRespawnTimer += dt;
                if (s_playerRespawnTimer >= 5.0f)
                {
                    s_playerRespawnTimer = 0.0f;
                    Vector3 sp = MapManager_GetActiveSpawnPoint();
                    player->agentId = Entity_SpawnAgent(sp, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
                    Control_Init(player->agentId);
                    EquipDefaultLoadout(player->agentId);
                    ApplyModeBalanceToPlayer(player->agentId);
                }
            }
            else
            {
                NatureZoneType zone = Map_QueryZoneAt(pa->position);
                Control_SetCastCooldownMult(GameRules_CooldownMult(pa->currentElement, zone));
                Entity_SetStealth(player->agentId, GameRules_GrantsStealth(pa->currentElement, zone));

                MonsterKillEvent kills[64];
                int nk = AI_PollMonsterKills(kills, 64);
                if (nk > 0)
                {
                    OW_RecordKills(nk);
                    PlayerProfile *prof = PlayerProfile_GetGlobal();
                    int orbBudget = 10;
                    int netGoldTotal = 0;
                    int netXpTotal = 0;
                    int netLastKind = 0;
                    int netLastElem = s_exploreRealm;
                    for (int k = 0; k < nk; k++)
                    {
                        int goldGain = (kills[k].kind == MONSTER_ELITE_GUARD) ? 60 : 12;
                        uint32_t xpGain = (kills[k].kind == MONSTER_ELITE_GUARD) ? 75u : 18u;
                        if (s_exploreRealm >= 0 && s_exploreRealm <= 4) {
                            if (orbBudget > 0) {
                                OWLoot_SpawnOrb(kills[k].pos, OW_LOOT_SKILL_XP, (int)xpGain);
                                if ((k & 1) == 0 || kills[k].kind == MONSTER_ELITE_GUARD) {
                                    OWLoot_SpawnOrb(kills[k].pos, OW_LOOT_GOLD, goldGain);
                                }
                                orbBudget--;
                            } else {
                                prof->gold += goldGain;
                                int skIdx = pa->equippedSkills[k % AGENT_SKILL_SLOTS];
                                if (skIdx >= 0) PlayerProfile_AddSkillXp(skIdx, xpGain);
                            }
                        } else {
                            prof->gold += goldGain;
                            int skIdx = pa->equippedSkills[k % AGENT_SKILL_SLOTS];
                            if (skIdx >= 0) PlayerProfile_AddSkillXp(skIdx, xpGain);
                        }
                        if (kills[k].kind == MONSTER_ELITE_GUARD)
                            prof->elementalStones[s_exploreRealm % 5] += 1;
                        OWCultivation_OnEnemyKilled(player->agentId, kills[k].pos,
                                                    false, kills[k].kind == MONSTER_ELITE_GUARD);
                        DaTau_OnMonsterKilled((int)kills[k].kind, kills[k].element, false);
                        netGoldTotal += goldGain;
                        netXpTotal += (int)xpGain;
                        netLastKind = (int)kills[k].kind;
                        netLastElem = kills[k].element;
                    }
                    if (netGoldTotal > 0 || netXpTotal > 0) {
                        Net_HostNotifyKillReward(netLastKind, netLastElem, false, netGoldTotal, netXpTotal);
                    }
                    PlayerProfile_MarkDirty();
                }
                PlayerProfile_FlushIfDirty(dt, false);
            }
        }
        else if (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2)
        {
            AIBotWorldContext bctx = {
                .mode            = AI_BOT_MODE_MOBA_ESCORT,
                .primaryHumanId  = player->agentId,
                .allyBossId      = Boss_GetSlotAgentId(0),
                .enemyBossId     = Boss_GetSlotAgentId(1),
                .pillarPos       = MATCH_ARENA_CENTER,
                .pillarCapture   = s_pillarCapture,
                .spiritOrbActive = s_spiritOrbActive,
                .spiritOrbPos    = s_spiritOrbPos
            };
            AI_SetBotWorldContext(&bctx);

            if (!Net_ClientDrivesWorld())
            {
                for (int mb = 0; mb < AI_MAX_HERO_BOTS; mb++)
                {
                    MobaBotSlot *ms = &s_mobaBotSlots[mb];
                    if (!ms->active) continue;
                    if (Entity_GetAgent(ms->agentId) == NULL)
                    {
                        if (ms->respawnTimer == 0.0f)
                        {
                            int bossSlot = (ms->team == TEAM_ALLY) ? 0 : 1;
                            int bossId = Boss_GetSlotAgentId(bossSlot);
                            const Agent *ba = Entity_GetAgent(bossId);
                            if (ba)
                            {
                                Entity_ApplyDamage(bossId, ba->maxHealth * 0.05f, (Vector3){ 0 });
                                Entity_ApplyStun(bossId, 2.0f);
                            }
                        }
                        ms->respawnTimer += dt;
                        if (ms->respawnTimer >= 5.0f)
                        {
                            ms->respawnTimer = 0.0f;
                            int tIdx = (ms->team == TEAM_ALLY) ? 0 : 1;
                            Vector3 sp = s_matchLayoutReady
                                ? s_matchLayout.heroSpawns[tIdx][mb % MATCH_MAX_TEAM_SLOTS]
                                : MATCH_ARENA_CENTER;
                            sp.y = MapManager_GetGroundHeightAt(sp.x, sp.z);
                            AIBotPersona rp = (ms->team == TEAM_ALLY) ? AI_PERSONA_GUARDIAN : AI_PERSONA_VANGUARD;
                            int nb = AI_SpawnHeroBotEx(sp, ms->team, rp, NULL);
                            if (nb >= 0)
                            {
                                AIBotProfile bp = {0};
                                AI_GetHeroBotProfile(nb, &bp);
                                EquipBotVariedLoadout(nb, bp.outfitSeed);
                                Entity_SetPvEBonuses(nb, NULL);
                                Entity_AddModifier(nb, 1.5f, 4.0f);
                                ms->agentId = nb;
                            }
                        }
                    }
                    else
                    {
                        ms->respawnTimer = 0.0f;
                    }
                }
            }

            s_pvpMatchTimer -= dt;
            if (s_pvpMatchTimer < 0.0f) s_pvpMatchTimer = 0.0f;

            const Agent *pa = Entity_GetAgent(player->agentId);
            if (pa == NULL)
            {
                if (s_playerRespawnTimer == 0.0f)
                {
                    int allyBoss = Boss_GetSlotAgentId(0);
                    const Agent *ba = Entity_GetAgent(allyBoss);
                    if (ba)
                    {
                        Entity_ApplyDamage(allyBoss, ba->maxHealth * 0.05f, (Vector3){ 0 });
                        Entity_ApplyStun(allyBoss, 2.0f);
                    }
                }
                s_playerRespawnTimer += dt;
                if (s_playerRespawnTimer >= 5.0f)
                {
                    s_playerRespawnTimer = 0.0f;
                    Vector3 sp = s_matchLayoutReady
                        ? s_matchLayout.heroSpawns[0][0]
                        : MATCH_ARENA_CENTER;
                    sp.y = MapManager_GetGroundHeightAt(sp.x, sp.z);
                    player->agentId = Entity_SpawnAgent(sp, 100.0f, 0, TEAM_ALLY, ARCH_HERO);
                    Control_Init(player->agentId);
                    EquipDefaultLoadout(player->agentId);
                    Entity_SetPvEBonuses(player->agentId, NULL);
                    Entity_AddModifier(player->agentId, 1.5f, 4.0f);
                }
            }
            else
            {
                NatureZoneType zone = Map_QueryZoneAt(pa->position);
                Control_SetCastCooldownMult(GameRules_CooldownMult(pa->currentElement, zone));
                Entity_SetStealth(player->agentId, GameRules_GrantsStealth(pa->currentElement, zone));
            }

            int nearIds[16];
            int nc = Entity_GetNearbyTargets(MATCH_ARENA_CENTER, 8.0f, nearIds, 16);
            int allyPresence = 0, enemyPresence = 0;
            for (int i = 0; i < nc; i++)
            {
                const Agent *na = Entity_GetAgent(nearIds[i]);
                if (!na) continue;
                int w = (na->archetype == ARCH_BOSS) ? 3 : (na->archetype == ARCH_HERO ? 1 : 0);
                if (na->team == TEAM_ALLY) allyPresence += w;
                else if (na->team == TEAM_ENEMY) enemyPresence += w;
            }
            if (allyPresence > enemyPresence)
                s_pillarCapture = fminf(100.0f, s_pillarCapture + 14.0f * dt);
            else if (enemyPresence > allyPresence)
                s_pillarCapture = fmaxf(-100.0f, s_pillarCapture - 14.0f * dt);

            s_pillarPulseTimer += dt;
            if (s_pillarPulseTimer >= 3.0f)
            {
                s_pillarPulseTimer = 0.0f;
                if (s_pillarCapture >= 50.0f && Boss_IsSlotAlive(1))
                    Entity_ApplyDamage(Boss_GetSlotAgentId(1), 18.0f, (Vector3){ 0 });
                else if (s_pillarCapture <= -50.0f && Boss_IsSlotAlive(0))
                    Entity_ApplyDamage(Boss_GetSlotAgentId(0), 18.0f, (Vector3){ 0 });
            }

            // Periodic minion waves from both Bosses every 18s
            s_minionWaveTimer -= dt;
            if (s_minionWaveTimer <= 0.0f)
            {
                s_minionWaveTimer = 18.0f;
                if (Boss_IsSlotAlive(0)) AI_SpawnMinionWave(Boss_GetSlotAgentId(0), 2);
                if (Boss_IsSlotAlive(1)) AI_SpawnMinionWave(Boss_GetSlotAgentId(1), 2);
            }

            // 45s Map Twist: Linh Châu (Spirit Orb) near center
            if (s_spiritOrbBanner > 0.0f) s_spiritOrbBanner -= dt;
            if (!s_spiritOrbActive)
            {
                s_spiritOrbTimer -= dt;
                if (s_spiritOrbTimer <= 0.0f)
                {
                    s_spiritOrbActive = true;
                    s_spiritOrbPos = (Vector3){
                        MATCH_ARENA_CENTER.x + ((GetRandomValue(0, 1) == 0) ? 5.0f : -5.0f),
                        0.0f,
                        MATCH_ARENA_CENTER.z + ((GetRandomValue(0, 1) == 0) ? 5.0f : -5.0f)
                    };
                    s_spiritOrbPos.y = MapManager_GetGroundHeightAt(s_spiritOrbPos.x, s_spiritOrbPos.z);
                    s_spiritOrbTimer = 45.0f;
                }
            }
            else
            {
                int orbPickers[8];
                int np = Entity_GetNearbyTargets(s_spiritOrbPos, 2.2f, orbPickers, 8);
                for (int i = 0; i < np; i++)
                {
                    const Agent *picker = Entity_GetAgent(orbPickers[i]);
                    if (!picker || picker->archetype != ARCH_HERO) continue;
                    int bossSlot = (picker->team == TEAM_ALLY) ? 0 : 1;
                    int bossId = Boss_GetSlotAgentId(bossSlot);
                    const Agent *ba = Entity_GetAgent(bossId);
                    if (ba) Entity_ApplyDamage(bossId, -ba->maxHealth * 0.10f, (Vector3){ 0 }); // heal 10%
                    Entity_AddModifier(orbPickers[i], 1.35f, 8.0f);
                    s_spiritOrbActive = false;
                    s_spiritOrbBanner = 3.0f;
                    break;
                }
            }

            if (!Boss_IsSlotAlive(1))
                s_state = GAME_VICTORY;
            else if (!Boss_IsSlotAlive(0))
                s_state = GAME_DEFEAT;
            else if (s_pvpMatchTimer <= 0.0f)
            {
                const Agent *b0 = Entity_GetAgent(Boss_GetSlotAgentId(0));
                const Agent *b1 = Entity_GetAgent(Boss_GetSlotAgentId(1));
                float f0 = (b0 && b0->maxHealth > 0.0f) ? (b0->health / b0->maxHealth) : 0.0f;
                float f1 = (b1 && b1->maxHealth > 0.0f) ? (b1->health / b1->maxHealth) : 0.0f;
                float scoreAlly  = f0 + (s_pillarCapture * 0.002f);
                float scoreEnemy = f1 - (s_pillarCapture * 0.002f);
                s_state = (scoreAlly >= scoreEnemy) ? GAME_VICTORY : GAME_DEFEAT;
            }
        }
        else
        {
            const Agent *pa = Entity_GetAgent(player->agentId);
            if (pa == NULL)
            {
                s_state = GAME_DEFEAT; // HP hit zero or ring-out finished
            }
            else
            {
                // Zone modifier rules (game/game_rules.h — the one rule table):
                // cooldown for the player's element in its current zone, plus
                // forest stealth for Mộc. Combat/ enforces the Thổ projectile
                // penalty itself.
                NatureZoneType zone = Map_QueryZoneAt(pa->position);
                Control_SetCastCooldownMult(GameRules_CooldownMult(pa->currentElement, zone));
                Entity_SetStealth(player->agentId, GameRules_GrantsStealth(pa->currentElement, zone));

                // Module 8: the boss summons a minion wave on every phase
                // change (bigger waves as it gets desperate).
                int phase = Boss_GetPhase();
                if (phase != s_lastBossPhase)
                {
                    if (phase > 0)
                        AI_SpawnMinionWave(Boss_GetAgentId(), 3 + phase);
                    s_lastBossPhase = phase;
                }

                if (!Boss_IsAlive())
                    s_state = GAME_VICTORY;
            }
        }
    }
    else
    { // GAME_VICTORY / GAME_DEFEAT
        if (s_mode == GAME_MODE_TEAM_BATTLE && Net_ClientDrivesWorld())
        {
            // The host decides the rematch — its state dropping back to
            // INTRO/FIGHTING is the signal a new round started.
            int rs = Net_GetRemoteMatchState();
            if (rs == (int)GAME_ARENA_INTRO || rs == (int)GAME_FIGHTING)
                s_state = (GameState)rs;
        }
        if (IsKeyPressed(KEY_ENTER))
        {
            if (s_mode == GAME_MODE_TEAM_BATTLE && !Net_ClientDrivesWorld())
            {
                // Team battle rematch: same room, fresh round. Dead heroes
                // (host's own included, via ResetMatch) come back.
                Net_HostRespawnPeerHeroes();
                ResetMatch(player);
                return;
            }
            s_backToMenu = true;
            ResetMatch(player);
            return;
        }
    }

    // Outcome sync: the host tells the connected client how the match
    // stands (no-op offline / as client — the transport gates by mode).
    Net_HostSetMatchState((int)s_state);

    // One line per state change — the only reliable headless evidence of a
    // round's arc (net tests grep for it) — plus the outcome stinger.
    {
        static GameState s_prevLogged = (GameState)-1;
        if (s_state != s_prevLogged)
        {
            static const char *kNames[] = {"MENU", "INTRO", "FIGHTING", "VICTORY", "DEFEAT"};
            TraceLog(LOG_INFO, "[GAME] state -> %s", kNames[(int)s_state]);
            if (s_state == GAME_VICTORY)
                Audio_PlaySFX(SFX_VICTORY);
            else if (s_state == GAME_DEFEAT)
                Audio_PlaySFX(SFX_DEFEAT);
            if (IsModePvP(s_mode) && (s_state == GAME_VICTORY || s_state == GAME_DEFEAT)) {
                PlayerProfile *prof = PlayerProfile_GetGlobal();
                const Agent *pa = player ? Entity_GetAgent(player->agentId) : NULL;
                if (prof) {
                    bool won = (s_state == GAME_VICTORY);
                    float mult = (prof->pvpMatchesToday < 10) ? 1.0f : 0.25f;
                    prof->gold += (int)((won ? 180.0f : 120.0f) * mult);
                    prof->daTauPoints += (int)((won ? 30.0f : 20.0f) * mult);
                    int el = (pa && pa->currentElement >= 0 && pa->currentElement < 5) ? pa->currentElement : 0;
                    prof->elementalStones[el] += (prof->pvpMatchesToday < 10) ? 2 : 1;
                    prof->pvpMatchesToday++;
                    PlayerProfile_MarkDirty();
                    PlayerProfile_FlushIfDirty(0.0f, true);
                }
            }
            s_prevLogged = s_state;
        }
    }

    // Thái Cực mode disabled in active gameplay per user request (incomplete feature).

    // Combat hits/clashes → SFX (host only; the client mirrors positions,
    // not combat events). Peek is non-draining, one frame's worth.
    if (!Net_ClientDrivesWorld())
    {
        const ClashEvent *evs = NULL;
        int n = Combat_PeekEvents(&evs);
        for (int i = 0; i < n; i++)
        {
            if (evs[i].outcome == CLASH_HIT_AGENT)
                Audio_PlaySFXAt(SFX_SKILL_HIT, evs[i].clashPoint);
            else if (evs[i].outcome == CLASH_A_WINS ||
                     evs[i].outcome == CLASH_B_WINS ||
                     evs[i].outcome == CLASH_MUTUAL_DESTROY)
            {
                Audio_PlaySFXAt(SFX_CLASH, evs[i].clashPoint); // Đấu Pháp
                if (evs[i].outcome == CLASH_A_WINS || evs[i].outcome == CLASH_MUTUAL_DESTROY)
                {
                    int selfElem = (player && Entity_GetAgent(player->agentId))
                                       ? Entity_GetAgent(player->agentId)->currentElement
                                       : 0;
                    VFX_ComposeClashBurst(evs[i].clashPoint, selfElem, (int)evs[i].otherElem,
                                          (evs[i].outcome == CLASH_A_WINS) ? 1 : 0);
                }
                if (evs[i].outcome == CLASH_A_WINS)
                {
                    Entity_RestoreMana(player->agentId, 15.0f);
                    AddFloatingText(evs[i].clashPoint, "Đấu Pháp +15 Chân Khí!", GOLD, 16.0f, 0.8f);
                    if (s_mode == GAME_MODE_EXPLORE) DaTau_OnClashWon();
                }
            }
        }
    }

    const bool chapterScene = s_chapterActive && BaiDauEpisode_IsSceneActive();
    const bool replay = s_benchmarkReplay && s_mode == GAME_MODE_EXPLORE &&
                        Net_GetMode() == NET_MODE_OFF;
    PlayerIntent intent = {.castSkillSlot = -1};
    // Release cursor lock automatically if entering a modal, cutscene, or leaving Open World
    if (s_camMouseLook && (chapterScene || landscapeOpen || UI_IsLoadoutOpen() || UI_Hub_IsModalOpen() ||
                           UI_Settings_IsOpen() || s_pauseMenuOpen ||
                           s_mode != GAME_MODE_EXPLORE || IsKeyPressed(KEY_ESCAPE) ||
                           IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT))) {
        s_camMouseLook = false;
        EnableCursor();
    }

    if (replay)
    {
        if (s_state == GAME_FIGHTING && !chapterScene)
            intent = BenchmarkReplay_ReadIntent(player->position);
    }
    else if (!chapterScene && !landscapeOpen && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() &&
             !UI_Settings_IsOpen() && !s_pauseMenuOpen)
    {
        if (IsKeyDown(KEY_Q) || IsKeyDown(KEY_LEFT))
            s_camAngle -= 1.8f * dt;
        if (IsKeyDown(KEY_E) || IsKeyDown(KEY_RIGHT))
            s_camAngle += 1.8f * dt;

        if (s_mode == GAME_MODE_EXPLORE) {
            // PC + Mobile standard Open World free camera (defaults to Isometric 35.264°):
            // - PC Left-Drag on viewport (after 4px drag threshold), Right-Drag, or Middle-Drag:
            //   free 360° yaw + pitch (6°..78°) — works cleanly on both Mouse and MacBook Trackpad!
            // - PC Action Mouse-Look: press `~` (Grave) to lock/unlock cursor
            // - Keyboard: Q/E or Left/Right (yaw), Up/Down (pitch), Home/Backspace (reset Isometric)
            // - Scroll wheel / Trackpad 2-finger scroll: zoom 2.4m..36.0m
            static bool    s_dragArmed = false;
            static bool    s_dragActive = false;
            static Vector2 s_dragStart = { 0 };
            static Vector2 s_dragPrev  = { 0 };

            if (IsKeyPressed(KEY_GRAVE)) {
                s_camMouseLook = !s_camMouseLook;
                if (s_camMouseLook) DisableCursor();
                else EnableCursor();
            }
            if (IsKeyDown(KEY_UP))
                s_camPitch = Clamp(s_camPitch + 48.0f * dt, 6.0f, 78.0f);
            if (IsKeyDown(KEY_DOWN))
                s_camPitch = Clamp(s_camPitch - 48.0f * dt, 6.0f, 78.0f);

            const bool anyDragBtn = IsMouseButtonDown(MOUSE_BUTTON_LEFT) ||
                                    IsMouseButtonDown(MOUSE_BUTTON_RIGHT) ||
                                    IsMouseButtonDown(MOUSE_BUTTON_MIDDLE);
            const Vector2 curMouse = GetMousePosition();
            if (s_camMouseLook) {
                Vector2 md = GetMouseDelta();
                if (fabsf(md.x) > 0.01f || fabsf(md.y) > 0.01f) {
                    s_camAngle -= md.x * 0.0065f;
                    s_camPitch = Clamp(s_camPitch + md.y * 0.24f, 6.0f, 78.0f);
                }
                s_dragArmed = false;
                s_dragActive = false;
            } else if (anyDragBtn) {
                if (!s_dragArmed) {
                    // Don't start left-drag on top/bottom HUD strips (Right/Middle always allowed)
                    const bool isLeftOnly = IsMouseButtonDown(MOUSE_BUTTON_LEFT) &&
                                            !IsMouseButtonDown(MOUSE_BUTTON_RIGHT) &&
                                            !IsMouseButtonDown(MOUSE_BUTTON_MIDDLE);
                    const float sh = (float)GetScreenHeight();
                    const bool inViewport = !isLeftOnly || (curMouse.y > 72.0f && curMouse.y < sh - 72.0f);
                    if (inViewport) {
                        s_dragArmed = true;
                        s_dragActive = !isLeftOnly;
                        s_dragStart = curMouse;
                        s_dragPrev  = curMouse;
                    }
                } else {
                    if (!s_dragActive) {
                        float moved = fabsf(curMouse.x - s_dragStart.x) + fabsf(curMouse.y - s_dragStart.y);
                        if (moved >= 4.0f) {
                            s_dragActive = true;
                            s_dragPrev = curMouse;
                        }
                    }
                    if (s_dragActive) {
                        Vector2 md = { curMouse.x - s_dragPrev.x, curMouse.y - s_dragPrev.y };
                        if (fabsf(md.x) > 0.01f || fabsf(md.y) > 0.01f) {
                            s_camAngle -= md.x * 0.0075f;
                            s_camPitch = Clamp(s_camPitch + md.y * 0.28f, 6.0f, 78.0f);
                        }
                        s_dragPrev = curMouse;
                    }
                }
            } else {
                s_dragArmed = false;
                s_dragActive = false;
            }

            if (IsKeyPressed(KEY_HOME) || IsKeyPressed(KEY_BACKSPACE)) {
                s_camAngle = 0.0f;
                s_camPitch = GAME_DEFAULT_TILT_DEGREES;
                s_camDist  = SANDBOX_CAMERA_DEFAULT_DISTANCE / GAME_DEFAULT_ZOOM_RATIO;
            }
            s_camDist = Clamp(s_camDist - GetMouseWheelMove() * 0.65f, 2.4f, 36.0f);
        } else {
            s_camDist = Clamp(s_camDist - GetMouseWheelMove() * 0.4f, 3.0f, 22.0f);
        }
    }

    // Module 4: movement/jump/dash/meditate/skill-cast all live in control/
    // now — this screen only forwards the camera and reads back the agent's
    // authoritative position (control writes it via Entity_SetPosition, and
    // entities owns it during jump arcs / dash bursts / knockback).
    // Intents only apply mid-fight — intro/end screens freeze the player.
    Control_SetCamera(s_camAngle, camera);
    UI_SetCamera(camera);
    UI_Update(dt);
    if (!replay && !landscapeOpen) intent = Control_ReadIntent();
    if (!replay && !landscapeOpen && s_desktopMeditateReq)
    {
        intent.meditate = true;
        s_desktopMeditateReq = false;
    }

    UITouchSkillSlot touchSlots[7];
    BuildGameTouchSlots(player, touchSlots);
    int touchExtraSkillIdx = -1;
    bool owModalBlocked = chapterScene || landscapeOpen || s_pauseMenuOpen || UI_Settings_IsOpen() ||
                          (s_mode == GAME_MODE_EXPLORE && OW_IsBlockingGameplayInput());
    if (!replay && s_state == GAME_FIGHTING && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() && !owModalBlocked)
    {
        UI_PollTouchCombat(touchSlots, &s_gameTouchInput);
        if (s_gameTouchInput.joyActive)
        {
            float s = sinf(s_camAngle);
            float c = cosf(s_camAngle);
            intent.moveDir.x += s_gameTouchInput.joyX * c + s_gameTouchInput.joyZ * s;
            intent.moveDir.y += -s_gameTouchInput.joyX * s + s_gameTouchInput.joyZ * c;
        }
        if (s_gameTouchInput.attackPressed && intent.basicAttack == 0)
            intent.basicAttack = 1;
        if (s_gameTouchInput.khinhCongPressed)
        {
            intent.jump = true;
            intent.dash = true;
        }
        if (s_mode == GAME_MODE_EXPLORE) {
            // Apply Mobile / Touch camera gestures (1-finger drag orbit + 2-finger pinch zoom)
            if (fabsf(s_gameTouchInput.camDragDelta.x) > 0.01f || fabsf(s_gameTouchInput.camDragDelta.y) > 0.01f) {
                s_camAngle -= s_gameTouchInput.camDragDelta.x * 0.0075f;
                s_camPitch  = Clamp(s_camPitch + s_gameTouchInput.camDragDelta.y * 0.22f, 6.0f, 78.0f);
            }
            if (fabsf(s_gameTouchInput.camPinchDelta) > 0.01f) {
                s_camDist = Clamp(s_camDist - s_gameTouchInput.camPinchDelta * 0.035f, 2.4f, 36.0f);
            }
            bool manualCam = s_camMouseLook || IsKeyDown(KEY_Q) || IsKeyDown(KEY_E) ||
                             IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT) ||
                             IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) ||
                             fabsf(s_gameTouchInput.camDragDelta.x) > 0.01f;
            OWAutoNav_DriveIntent(player, &intent, &s_camAngle, manualCam, dt);
        }
        if (s_gameTouchInput.dodgePressed) {
            if (lamKinh) intent.parry = true;
            else intent.dash = true;
        }
        if (s_gameTouchInput.meditateHeld)
            intent.meditate = true;
        for (int k = 0; !lamKinh && k < 7; k++)
        {
            if (s_gameTouchInput.skillPressed[k] && intent.castSkillSlot < 0)
            {
                intent.castSkillSlot = k;
                break;
            }
        }
    }
    else
    {
        memset(&s_gameTouchInput, 0, sizeof(s_gameTouchInput));
    }

    // Module 9 auto-targeting: an incoming enemy projectile (đối-đòn) or
    // the boss overrides the raw mouse aim — mobile-first UX (thiết kế §XI).
    if (s_state == GAME_FIGHTING && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() && !owModalBlocked)
    {
        static Vector2 s_worldTapDownPos = {0};
        static bool s_worldTapTracking = false;
        if (!replay && !s_gameTouchInput.pointerOverUI && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            s_worldTapDownPos = GetMousePosition();
            s_worldTapTracking = true;
        }
        if (s_worldTapTracking && IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
        {
            s_worldTapTracking = false;
            Vector2 up = GetMousePosition();
            float tdx = up.x - s_worldTapDownPos.x;
            float tdy = up.y - s_worldTapDownPos.y;
            if (!s_gameTouchInput.pointerOverUI && !WuxiaUI_IsPointInHudExclusion(up) &&
                (tdx * tdx + tdy * tdy) <= 18.0f * 18.0f)
            {
                bool handledTap = false;
                if (s_mode == GAME_MODE_EXPLORE && s_exploreRealm >= 0 && s_exploreRealm <= 4) {
                    handledTap = OWNpc_HandleTap(player, up, *camera);
                    if (lamKinh && !handledTap) {
                        Vector3 target;
                        if (BaiDauEpisode_GetOpenWorldGuide(&target)) {
                            target.y += 0.85f;
                            Vector2 marker = GetWorldToScreen(target, *camera);
                            float dx = marker.x - up.x, dy = marker.y - up.y;
                            if (dx * dx + dy * dy <= 54.0f * 54.0f)
                                handledTap = OWStory_TryInteractStele(player);
                        }
                    } else if (!lamKinh) {
                        if (!handledTap)
                            handledTap = OWQuestNpc_HandleTap(player->position, up, *camera);
                        if (!handledTap)
                            handledTap = OWSandbox_HandleTap(player, up, *camera);
                    }
                }

                if (!handledTap)
                {
                    const Agent *selfA = Entity_GetAgent(player->agentId);
                    int bestPick = -1;
                    float bestPxSq = 68.0f * 68.0f;
                    if (selfA)
                    {
                        for (int idx = 0; idx < MAX_AGENTS; idx++)
                        {
                            if (idx == player->agentId) continue;
                            const Agent *cand = Entity_GetAgent(idx);
                            if (!cand || !Entity_CanDamageTarget(player->agentId, idx)) continue;
                            Vector3 mid = { cand->position.x, cand->position.y + 0.9f, cand->position.z };
                            Vector2 sp = GetWorldToScreen(mid, *camera);
                            float px = sp.x - up.x, py = sp.y - up.y;
                            float d2 = px * px + py * py;
                            if (d2 < bestPxSq) { bestPxSq = d2; bestPick = idx; }
                        }
                    }
                    if (bestPick >= 0)
                        UI_SetManualTarget(bestPick);
                }
            }
        }

        bool hasAuto = false;
        Vector3 autoPt = UI_GetAutoAimPoint(player->agentId, &hasAuto);
        if (hasAuto)
        {
            intent.aimPoint = autoPt;
        }
        else if (UI_IsTouchControlsEnabled())
        {
            // On touch screens, never aim at the corner button where the finger tapped;
            // aim forward in the character's current facing direction.
            float yaw = Control_GetYaw();
            intent.aimPoint = (Vector3){
                player->position.x + sinf(yaw) * 8.0f,
                player->position.y,
                player->position.z + cosf(yaw) * 8.0f
            };
        }

        // Swing damping: while an attack/cast animation plays, walking
        // drops to 35% so the feet stop sliding through the swing — the
        // "vừa đánh vừa chạy" root-motion feel without real root motion.
        if (s_swingSlowTimer > 0.0f)
            s_swingSlowTimer -= dt;
        if (s_tuongSinhTimer > 0.0f)
            s_tuongSinhTimer -= dt;
        Control_SetMoveSpeedMult(s_swingSlowTimer > 0.0f ? 0.35f : 1.0f);

        SyncRemoteWardrobeAndCasts(player->agentId);

        {
            static float s_lastStrikeVfxTime = 0.0f;
            float nowT = (float)GetTime();
            int dustSpawned = 0;
            MonsterStrikeEvent strikes[16];
            int nst = AI_PollMonsterStrikes(strikes, 16);
            for (int si = 0; si < nst; si++)
            {
                float sdx = strikes[si].pos.x - player->position.x;
                float sdz = strikes[si].pos.z - player->position.z;
                if (sdx * sdx + sdz * sdz > 20.0f * 20.0f) continue;
                if (strikes[si].isBite)
                {
                    if (dustSpawned < 1 && (nowT - s_lastStrikeVfxTime) >= 0.16f) {
                        VFX_ComposeImpactDust(strikes[si].pos, VC_MAT_EARTH, 0.55f, 0.40f);
                        Audio_PlaySFXAt(SFX_MELEE_HIT, strikes[si].pos);
                        s_lastStrikeVfxTime = nowT;
                        dustSpawned++;
                    }
                }
                else if (dustSpawned < 2)
                {
                    Audio_PlaySFXAt(SFX_AI_CAST, strikes[si].pos);
                    dustSpawned++;
                }
            }
        }

        if (Net_ClientDrivesWorld())
        {
            if (touchExtraSkillIdx >= 0 && intent.castSkillSlot < 0)
                intent.castSkillSlot = 4;

            // Optimistic 0ms local skill feedback on client: play anim, SFX & visual VFX
            // immediately on press while the host executes authoritative damage/cooldowns.
            if (intent.castSkillSlot >= 0 && intent.castSkillSlot < AGENT_SKILL_SLOTS &&
                !Entity_IsStunned(player->agentId))
            {
                const Agent *pc = Entity_GetAgent(player->agentId);
                int castIdx = pc ? pc->equippedSkills[intent.castSkillSlot] : -1;
                if (castIdx >= 0 && SkillManager_CanCast(castIdx, player->agentId))
                {
                    SkillManager_SetFreeCast(true);
                    SkillParams sp = {.level = 1, .quantity = 1, .sizeScale = 1.0f};
                    bool played = CastSkill(castIdx, player->agentId, player->position, intent.aimPoint, sp);
                    SkillManager_SetFreeCast(false);
                    if (played)
                    {
                        float cdMult = GameRules_CooldownMult(pc->currentElement, Map_QueryZoneAt(player->position));
                        SkillManager_TriggerCooldown(castIdx, player->agentId, Skill_GetCooldown(castIdx) * cdMult);
                        Control_FaceTowards(intent.aimPoint);
                        float castSecs = Skill_GetCastAnimSeconds(castIdx);
                        if (!SkillHelper_PlayRequestedAnimation(player->agentId, &player->anim))
                        {
                            CombatStance castSt = GameLocalStance(player->agentId);
                            CharacterModel_TriggerAttackTimed(&player->anim,
                                                              (castSt == COMBAT_STANCE_SWORD) ? CHAR_ANIM_SWORD_CAST : CHAR_ANIM_CAST,
                                                              castSecs);
                        }
                        s_swingSlowTimer = castSecs * 0.6f;
                        int castElem = GameSkillElementByName(GetRegisteredSkillName(castIdx));
                        int sfxElem = (castElem >= 0) ? castElem : pc->currentElement;
                        Audio_PlaySFXAt(pc->taijiActive ? SFX_CAST_TAIJI : Audio_CastSfxForElement(sfxElem),
                                        player->position);
                    }
                }
            }

            // Apply local jump/dash & facing immediately so Khinh Công and movement feel 60 FPS native.
            Control_UpdateFacingFromIntent(&intent);
            NetPred_OnLocalIntent(player->agentId, &intent);
            NetPred_ApplyLocalPreview(player->agentId, &intent, dt);
            const Agent *curSelf = Entity_GetAgent(player->agentId);
            if (curSelf)
            {
                intent.hasClientPose = true;
                intent.clientPos     = curSelf->position;
                intent.clientYaw     = Control_GetYaw();
                intent.clientInAir   = NetPred_IsLocalAirborne(NULL);
                intent.clientDashing = NetPred_IsLocalDashing();
            }
            Net_ClientSubmitIntent(&intent);
        }
        else
        {
            // Cancel Window + 0.28s Skill Input Buffer:
            // Avoid cutting off active strikes mid-swing; buffer new skill keys until
            // the current one-shot reaches its recovery cancel window (>= 48%).
            static int   s_bufferedSkillSlot = -1;
            static float s_bufferedSkillTimer = 0.0f;
            if (s_bufferedSkillTimer > 0.0f) {
                s_bufferedSkillTimer -= dt;
                if (s_bufferedSkillTimer <= 0.0f) {
                    s_bufferedSkillSlot = -1;
                    s_bufferedSkillTimer = 0.0f;
                }
            }
            if (intent.jump || intent.dash) {
                s_bufferedSkillSlot = -1;
                s_bufferedSkillTimer = 0.0f;
            } else {
                const float animProg = CharacterModel_GetOneShotProgress(&player->anim);
                const bool inActiveStrike = player->anim.oneShotActive && (animProg < 0.48f);
                if (intent.castSkillSlot >= 0) {
                    if (inActiveStrike) {
                        s_bufferedSkillSlot = intent.castSkillSlot;
                        s_bufferedSkillTimer = 0.28f;
                        intent.castSkillSlot = -1;
                    } else {
                        s_bufferedSkillSlot = -1;
                        s_bufferedSkillTimer = 0.0f;
                    }
                } else if (!inActiveStrike && s_bufferedSkillSlot >= 0) {
                    intent.castSkillSlot = s_bufferedSkillSlot;
                    s_bufferedSkillSlot = -1;
                    s_bufferedSkillTimer = 0.0f;
                }
            }

            Control_Apply(&intent, dt);

            // Cast flourish: control casts silently (pure logic) — it
            // reports the fired skill back so the character swings.
            int castIdx = Control_ConsumeCastFired();
            if (castIdx < 0 && touchExtraSkillIdx >= 0 &&
                !Entity_IsStunned(player->agentId) &&
                SkillManager_CanCast(touchExtraSkillIdx, player->agentId))
            {
                SkillParams sp = {.level = 1, .quantity = 1, .sizeScale = 1.0f};
                if (CastSkill(touchExtraSkillIdx, player->agentId, player->position, intent.aimPoint, sp))
                {
                    SkillManager_TriggerCooldown(touchExtraSkillIdx, player->agentId, Skill_GetCooldown(touchExtraSkillIdx));
                    Control_FaceTowards(intent.aimPoint);
                    castIdx = touchExtraSkillIdx;
                }
            }
            if (castIdx >= 0)
            {
                if (replay) TraceLog(LOG_INFO, "[BENCH_REPLAY] cast=%s", GetRegisteredSkillName(castIdx));
                float castSecs = Skill_GetCastAnimSeconds(castIdx);
                if (!SkillHelper_PlayRequestedAnimation(player->agentId, &player->anim))
                {
                    CombatStance castSt = GameLocalStance(player->agentId);
                    CharacterModel_TriggerAttackTimed(&player->anim,
                                                      (castSt == COMBAT_STANCE_SWORD) ? CHAR_ANIM_SWORD_CAST : CHAR_ANIM_CAST,
                                                      castSecs);
                }
                s_swingSlowTimer = castSecs * 0.6f; // free up before the anim tail
                // Đợt A5: connected clients replay this cast as pure VFX.
                Net_HostNotifyCast(player->agentId, castIdx, intent.aimPoint);
                const Agent *pc = Entity_GetAgent(player->agentId);
                // Ngũ Hành Tương Sinh 3-step combo -> Ngộ Đạo Thái Cực!
                const char *castName = GetRegisteredSkillName(castIdx);
                const bool isThoThien = (castName && strncmp(castName, "TTCP_", 5) == 0);
                const bool isKhoMoc   = (castName && strncmp(castName, "KMKP_", 5) == 0);
                int castElem = GameSkillElementByName(castName);
                int trailElem = (pc && pc->taijiActive) ? 5 : castElem;
                ModularInstance *modInst = Wardrobe_GetGlobalModularInstance();
                ModularInstance_SetWeaponTrailElement(modInst, trailElem);
                if (isKhoMoc) {
                    ModularInstance_SetWeaponTrailPreset(modInst, VFX_SLASH_PRESET_AIR_MACH);
                }
                if (!GameHideWeapons(player->agentId) &&
                    PlayerWardrobe_GetCombatStance(Wardrobe_GetGlobalPlayer()) == COMBAT_STANCE_SWORD) {
                    ModularInstance_PushWeaponTrailOverride(modInst,
                                                            isKhoMoc ? VFX_SLASH_PRESET_AIR_MACH : -1,
                                                            1.45f,
                                                            isKhoMoc ? 0.85f : 1.35f,
                                                            castSecs);
                }
                if (pc != NULL) {
                    if (isThoThien) {
                        Audio_PlaySFXAt(SFX_MARTIAL_SWING, player->position);
                    } else {
                        int sfxElem = (castElem >= 0) ? castElem : pc->currentElement;
                        Audio_PlaySFXAt(pc->taijiActive ? SFX_CAST_TAIJI
                                                        : Audio_CastSfxForElement(sfxElem),
                                        player->position);
                    }
                }
                if (s_tuongSinhTimer > 0.0f && s_tuongSinhLastElem >= 0 &&
                    castElem == (s_tuongSinhLastElem + 1) % 5)
                {
                    s_tuongSinhChain++;
                    if (s_tuongSinhChain >= 3 && pc && !pc->taijiActive)
                    {
                        Entity_SetTaijiActive(player->agentId, true);
                        Audio_PlaySFX(SFX_TAIJI_ENTER);
                        AddFloatingText(player->position, "NGỘ ĐẠO THÁI CỰC!", ELEMENT_COLOR_TAIJI, 20.0f, 1.4f);
                        s_tuongSinhChain = 0;
                    }
                }
                else
                {
                    s_tuongSinhChain = 1;
                }
                s_tuongSinhLastElem = castElem;
                s_tuongSinhTimer = 6.0f;
            }
        }
    }
    const Agent *selfAgent = Entity_GetAgent(player->agentId);
    if (selfAgent)
        player->position = selfAgent->position;
    {
        SkillAgentPoseOverride pose = { 0 };
        if (Skill_GetAgentPoseOverride(player->agentId, &pose) && pose.overridePos)
        {
            player->position = pose.position;
            Entity_SetPosition(player->agentId, pose.position);
        }
    }
    s_animOwnerPlayer = player;

    {
        SkillHelper_PlayRequestedAnimation(player->agentId, &player->anim);
        for (int i = 0; i < MAX_AGENTS; i++)
        {
            if (i == player->agentId || !s_remoteAnimInit[i]) continue;
            SkillHelper_PlayRequestedAnimation(i, &s_remoteAnim[i]);
        }
    }

    float predVelY = 0.0f;
    bool netAirborne = Net_ClientDrivesWorld() && NetPred_IsLocalAirborne(&predVelY);
    bool localAirborne = netAirborne ||
                         (selfAgent && (selfAgent->vState == AGENT_JUMPING ||
                                        selfAgent->vState == AGENT_RING_OUT_FALLING));
    float localVelY = netAirborne ? predVelY : (selfAgent ? selfAgent->velocity.y : 0.0f);
    float waterSurfaceY = 0.0f, waterDepth = 0.0f;
    bool inDeepWater = MapManager_GetWaterInfoAt(player->position.x, player->position.z,
                                                 &waterSurfaceY, &waterDepth) &&
                       waterDepth >= 1.10f;
    CombatStance localStance = GameLocalStance(player->agentId);
    float moveLen = sqrtf(intent.moveDir.x * intent.moveDir.x + intent.moveDir.y * intent.moveDir.y);

    if (selfAgent)
    {
        if (selfAgent->dashTimer > 0.12f &&
            (!player->anim.oneShotActive ||
             player->anim.currentSlot == CHAR_ANIM_KC_LAND ||
             player->anim.currentSlot == CHAR_ANIM_KC_TAKEOFF ||
             player->anim.currentSlot == CHAR_ANIM_KC_DOUBLE_JUMP) &&
            player->anim.currentSlot != CHAR_ANIM_DODGE &&
            player->anim.currentSlot != CHAR_ANIM_SWORD_DODGE &&
            player->anim.currentSlot != CHAR_ANIM_KC_AIR_DASH)
        {
            if (localAirborne)
            {
                CharacterModel_TriggerTimed(&player->anim, CHAR_ANIM_KC_AIR_DASH, 0.52f);
            }
            else if (localStance == COMBAT_STANCE_SWORD)
            {
                float yaw = Control_GetYaw();
                float leftDot = intent.moveDir.x * cosf(yaw) - intent.moveDir.y * sinf(yaw);
                int dVar = (leftDot > 0.35f) ? 1 : (leftDot < -0.35f) ? 2 : 0; // 0=back, 1=left, 2=right
                CharacterModel_TriggerVariantTimed(&player->anim, CHAR_ANIM_SWORD_DODGE, dVar, 0.34f);
            }
            else
            {
                CharacterModel_TriggerTimed(&player->anim, CHAR_ANIM_DODGE, 0.30f);
            }
        }
        else if (selfAgent->hitFlashTimer > 0.09f && !player->anim.oneShotActive)
        {
            CharacterAnimSlot hSlot = (localStance == COMBAT_STANCE_SWORD) ? CHAR_ANIM_SWORD_HIT : CHAR_ANIM_HIT;
            CharacterModel_TriggerTimed(&player->anim, hSlot, 0.30f);
        }

        if (intent.parry && selfAgent->parryWindowTimer > 0.40f)
        {
            CharacterAnimSlot pSlot = (localStance == COMBAT_STANCE_SWORD) ? CHAR_ANIM_SWORD_PARRY : CHAR_ANIM_PARRY;
            CharacterModel_TriggerVariantTimed(&player->anim, pSlot, 0, 0.45f);
            s_swingSlowTimer = 0.28f;
        }
        if (selfAgent->parryWindowTimer > 0.23f && !Net_ClientDrivesWorld())
        {
            CombatDeflectInfo hits[4];
            int broken = Combat_DeflectProjectilesInRadiusEx(player->position, 1.85f, player->agentId, 4, hits, 4);
            if (broken > 0)
            {
                if (localStance == COMBAT_STANCE_SWORD)
                    CharacterModel_TriggerVariantTimed(&player->anim, CHAR_ANIM_SWORD_PARRY, 1, 0.45f); // Riposte counter!
                Entity_RestoreMana(player->agentId, 12.0f * (float)broken);
                for (int b = 0; b < broken; b++) {
                    Vector3 n = Vector3Normalize(Vector3Subtract(hits[b].pos, player->position));
                    VFX_ComposeDeflectFlash(hits[b].pos, n, VC_MAT_METAL, 1.0f);
                }
                Audio_PlaySFXAt(SFX_CLASH, player->position);
                AddFloatingText(player->position, "Hóa Giải!", GOLD, 16.0f, 0.75f);
            }
        }
    }

    static int s_localAirAgentId = -1;
    static bool s_localWasAirborne = false;
    if (s_localAirAgentId != player->agentId) {
        s_localAirAgentId = player->agentId;
        s_localWasAirborne = false;
    }

    int jumpFired = Net_ClientDrivesWorld() ? NetPred_ConsumeLocalJumpFired() : Control_ConsumeJumpFired();
    if (jumpFired == 1) {
        CharacterModel_TriggerTimed(&player->anim, CHAR_ANIM_KC_TAKEOFF, 0.56f);
    } else if (jumpFired >= 2) {
        // Seamless Khinh Công double-jump (0.0 deg start/end match with kc_ascend_loop).
        CharacterModel_TriggerTimed(&player->anim, CHAR_ANIM_KC_DOUBLE_JUMP, 0.68f);
    } else if (s_localWasAirborne && !localAirborne && !inDeepWater && !player->anim.oneShotActive) {
        CharacterModel_TriggerTimed(&player->anim, CHAR_ANIM_KC_LAND, 0.72f);
    }
    s_localWasAirborne = localAirborne;

    if (player->anim.currentSlot == CHAR_ANIM_KC_LAND && player->anim.oneShotActive) {
        if (intent.jump || intent.dash || intent.parry || intent.basicAttack > 0 ||
            (moveLen > 0.0001f && CharacterModel_GetOneShotProgress(&player->anim) >= 0.22f)) {
            player->anim.oneShotActive = false;
        }
    }

    CharacterAnimSlot locoSlot = (localStance == COMBAT_STANCE_SWORD) ? CHAR_ANIM_SWORD_IDLE : CHAR_ANIM_IDLE;
    if (localAirborne)
    {
        bool gliding = (selfAgent && Entity_IsGliding(player->agentId)) ||
                       (netAirborne && predVelY < -0.15f && intent.glideHeld);
        locoSlot = gliding ? CHAR_ANIM_KC_GLIDE
                           : ((localVelY > 0.25f) ? CHAR_ANIM_KC_ASCEND : CHAR_ANIM_KC_FALL);
    }
    else if (inDeepWater)
    {
        // Keep character buoyant at chest/neck level so head stays above water surface
        float swimY = waterSurfaceY - 1.25f;
        if (player->position.y < swimY) {
            player->position.y = swimY;
            Entity_SetPosition(player->agentId, player->position);
        }
        locoSlot = (moveLen > 0.0001f) ? CHAR_ANIM_SWIM : CHAR_ANIM_TREAD_WATER;
    }
    else if (selfAgent && selfAgent->isMeditating)
    {
        locoSlot = CHAR_ANIM_MEDITATE;
    }
    else if (moveLen > 0.0001f)
    {
        bool isRunning = (selfAgent && !selfAgent->staminaExhausted);
        if (isRunning)
            locoSlot = CHAR_ANIM_KC_SPRINT;
        else if (localStance == COMBAT_STANCE_SWORD)
            locoSlot = CHAR_ANIM_SWORD_WALK;
        else
            locoSlot = CHAR_ANIM_WALK;
    }
    CharacterModel_UpdateLocomotion(&player->anim, dt, locoSlot);

    // Universal character-to-water interaction across Open World (all maps) & Arena modes:
    // Kelvin V-wake, Mexican-hat ripples, cellular breaking foam, wading/swimming/dash spray & plunge crowns.
    {
        Vector3 pVel = selfAgent ? selfAgent->velocity : (Vector3){0};
        if (netAirborne) pVel.y = predVelY;
        bool isDashing = (selfAgent && selfAgent->dashTimer > 0.02f);
        VFX_WaterContact_Update(0, player->position, pVel, 0.46f, (jumpFired >= 1), isDashing, dt);

        int npcSlot = 1;
        for (int i = 0; i < MAX_AGENTS && npcSlot < 8; i++)
        {
            if (i == player->agentId) continue;
            const Agent *a = Entity_GetAgent(i);
            if (!a || (a->archetype != ARCH_HERO && a->archetype != ARCH_BOSS)) continue;
            float dx = a->position.x - player->position.x;
            float dz = a->position.z - player->position.z;
            if (dx * dx + dz * dz > 26.0f * 26.0f) continue;
            float rad = (a->archetype == ARCH_BOSS) ? 0.85f : 0.45f;
            VFX_WaterContact_Update(npcSlot++, a->position, a->velocity, rad,
                                    false, (a->dashTimer > 0.02f), dt);
        }
    }

    if (GameBareHandCast(player->agentId) || Thvd_IsActive(player->agentId))
        Entity_SetFacingYaw(player->agentId, Control_GetYaw());
    Thvd_SyncWornRings(player->agentId);
    SkillHelper_UpdateMeleeTrails(player->agentId, dt, &player->anim, player->position, Control_GetYaw());

    // 4-Beat Martial Arts Combo (Stance-aware Sword vs Unarmed + Hit-Apex Sync)
    bool basicAttackPressed = !lamKinh && (s_state == GAME_FIGHTING) && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() &&
                              !UI_Settings_IsOpen() && !s_pauseMenuOpen &&
                              !(s_mode == GAME_MODE_EXPLORE && OW_IsBlockingGameplayInput()) &&
                              intent.basicAttack > 0;

    if (basicAttackPressed)
    {
        float yaw = Control_GetYaw();
        Vector3 fallbackDir = { sinf(yaw), 0.0f, cosf(yaw) };
        Vector3 targetPos = { 0 };
        float swingSecs = 0.48f;
        int beat = Entity_StartBasicAttackCombo(player->agentId, fallbackDir, &targetPos, &swingSecs);
        if (beat >= 0)
        {
            if (targetPos.x != 0.0f || targetPos.y != 0.0f || targetPos.z != 0.0f)
                Control_FaceTowards(targetPos);

            if (localStance == COMBAT_STANCE_SWORD)
            {
                ModularInstance *modInst = Wardrobe_GetGlobalModularInstance();
                int trailElem = (selfAgent && selfAgent->taijiActive)
                    ? 5
                    : (selfAgent ? selfAgent->currentElement : 4);
                ModularInstance_SetWeaponTrailElement(modInst, trailElem);
                bool isAirborne = (selfAgent && selfAgent->vState == AGENT_JUMPING);
                bool isDashing  = (selfAgent && selfAgent->dashTimer > 0.02f);
                if (isAirborne || isDashing || beat == 3)
                {
                    ModularInstance_PushWeaponTrailOverride(modInst, -1, 1.55f, 1.40f, swingSecs * 1.1f);
                }
                if (isAirborne)
                {
                    CharacterModel_TriggerVariantTimed(&player->anim, CHAR_ANIM_SWORD_JUMP_SLASH, 0, swingSecs * 1.15f);
                }
                else if (isDashing)
                {
                    CharacterModel_TriggerVariantTimed(&player->anim, CHAR_ANIM_SWORD_SLASH, 7, swingSecs); // dash_slash
                }
                else
                {
                    // Alternate 2 full Wuxia Sword Combo strings so consecutive combos stay rich & varied!
                    static int s_swordComboSet = 0;
                    if (beat == 0)
                        s_swordComboSet = (s_swordComboSet + 1) & 1;
                    static const CharacterAnimSlot kSwordSlots[2][4] = {
                        { CHAR_ANIM_SWORD_SLASH, CHAR_ANIM_SWORD_SLASH, CHAR_ANIM_SWORD_THRUST, CHAR_ANIM_SWORD_SLASH },
                        { CHAR_ANIM_SWORD_SLASH, CHAR_ANIM_SWORD_SLASH, CHAR_ANIM_SWORD_THRUST, CHAR_ANIM_SWORD_SLASH }
                    };
                    // Set 0: r2l -> l2r -> thrust -> heavy_cleave | Set 1: diag -> cross_x -> flurry_thrust -> whirlwind_360
                    static const int kSwordVars[2][4] = {
                        { 0, 1, 0, 3 },
                        { 2, 4, 1, 6 }
                    };
                    CharacterModel_TriggerVariantTimed(&player->anim, kSwordSlots[s_swordComboSet][beat],
                                                       kSwordVars[s_swordComboSet][beat], swingSecs);
                    if (beat == 2)
                    {
                        Vector3 bBase, bTip, sDir, pNorm;
                        Vector3 thrustOrigin = { player->position.x, player->position.y + 1.10f, player->position.z };
                        if (ModularInstance_GetBladeKinematics(modInst, &bBase, &bTip, &sDir, &pNorm))
                            thrustOrigin = bBase;
                        float curYaw = Control_GetYaw();
                        Vector3 thrustDir = { sinf(curYaw), 0.0f, cosf(curYaw) };
                        int pIdx = (modInst && modInst->weaponTrail.slashPreset >= 0 &&
                                    modInst->weaponTrail.slashPreset < VFX_SLASH_PRESET_COUNT)
                                       ? modInst->weaponTrail.slashPreset
                                       : VFX_SLASH_PRESET_AIR_MACH;
                        VFX_Slash_SpawnThrust((VFX_SlashPreset)pIdx, thrustOrigin, thrustDir,
                                              2.85f, 0.0f, swingSecs * 0.72f, 1.0f);
                    }
                }
            }
            else
            {
                static const CharacterAnimSlot kUnarmedSlots[4] = {
                    CHAR_ANIM_PUNCH, CHAR_ANIM_PUNCH, CHAR_ANIM_KICK, CHAR_ANIM_PALM
                };
                static const int kUnarmedVars[4] = { 0, 2, 0, 0 };
                int trailType = (beat == 2) ? BASIC_ATTACK_KICK : (beat == 3) ? BASIC_ATTACK_PALM : BASIC_ATTACK_PUNCH;
                CharacterModel_TriggerVariantTimed(&player->anim, kUnarmedSlots[beat], kUnarmedVars[beat], swingSecs);
                SkillHelper_StartMeleeTrails(player->agentId, &player->anim, player->position,
                                             Control_GetYaw(), trailType, swingSecs);
            }
            s_swingSlowTimer = swingSecs * 0.55f;
            Audio_PlaySFXAt(SFX_MARTIAL_SWING, player->position);
            if (!Net_ClientDrivesWorld())
            {
                Vector3 swingAim = (targetPos.x != 0.0f || targetPos.z != 0.0f)
                    ? targetPos
                    : (Vector3){ player->position.x + sinf(Control_GetYaw()), player->position.y, player->position.z + cosf(Control_GetYaw()) };
                Net_HostNotifyCast(player->agentId, 250 + (beat % 3), swingAim);
            }
        }
    }

    // Consume resolved Hit-Apex events from Entities (true impact timing + Blade-Plane Slash VFX)
    if (!Net_ClientDrivesWorld())
    {
        BasicAttackHitEvent hits[16];
        int nh = Entity_PollBasicAttackHits(hits, 16);
        for (int h = 0; h < nh; h++)
        {
            SkillHelper_SpawnMeleeImpact(hits[h].attackerId, hits[h].hitPos);
            Audio_PlaySFXAt(SFX_MELEE_HIT, hits[h].hitPos);
            if (hits[h].attackerId == player->agentId)
            {
                TimeFX_Hitstop(hits[h].isFinisher ? 0.045f : 0.025f, 0.08f);
                if (localStance == COMBAT_STANCE_SWORD && hits[h].isFinisher)
                {
                    ModularInstance *modInst = Wardrobe_GetGlobalModularInstance();
                    Vector3 bBase, bTip, sDir, pNorm;
                    if (ModularInstance_GetBladeKinematics(modInst, &bBase, &bTip, &sDir, &pNorm))
                    {
                        int pIdx = (modInst && modInst->weaponTrail.slashPreset >= 0 &&
                                    modInst->weaponTrail.slashPreset < VFX_SLASH_PRESET_COUNT)
                                       ? modInst->weaponTrail.slashPreset
                                       : VFX_SLASH_PRESET_AIR_MACH;
                        VFX_Slash_SpawnFromWeapon((VFX_SlashPreset)pIdx, bBase, bTip, sDir, pNorm,
                                                  115.0f, 0.28f, 1.15f);
                    }
                }
            }
            if (hits[h].guardBroken)
                AddFloatingText(hits[h].hitPos, "Phá Phòng!", ELEMENT_COLOR_FIRE, 16.0f, 0.75f);
            else if (hits[h].parryDeflected)
                AddFloatingText(hits[h].hitPos, "Hóa Giải!", GOLD, 16.0f, 0.75f);
        }
    }

    camera->target = (Vector3){
        player->position.x, player->position.y + SANDBOX_CAMERA_TARGET_HEIGHT, player->position.z};
    camera->position = SandboxCamera_OrbitPositionAtPitch(player->position, s_camAngle, s_camDist, s_camPitch);
    if (s_mode == GAME_MODE_EXPLORE) {
        // Keep low-pitch free camera above terrain surface
        float camGroundY = MapManager_GetGroundHeightAt(camera->position.x, camera->position.z) + 0.45f;
        if (camera->position.y < camGroundY) camera->position.y = camGroundY;
    }
    if (s_chapterActive) {
        BaiDauEpisodeView previousChapter = BaiDauEpisode_GetView();
        BaiDauEpisodeInput actions = {0};
        // Trigger cinematic title card whenever entering a new Chapter 1 episode
        {
            int curEp = BaiDauEpisode_GetCurrentEpisode();
            if (!replay && s_state == GAME_FIGHTING && curEp != s_lastDisplayedEpisode && !previousChapter.complete) {
                s_lastDisplayedEpisode = curEp;
                StoryQuestDef eq = {0};
                if (BaiDauEpisode_GetOpenWorldQuest(&eq)) {
                    OWStory_ShowTitleCard(TextFormat("QUYỂN I · MỘC LINH KHỞI SINH  (%d/14)", curEp),
                                          eq.actTitleVN ? eq.actTitleVN : "Sơn Hà Dị Truyện", 4.2f);
                }
            }
        }
        if (BaiDauEpisode_ConsumeChapter1JustCompleted() && !replay) {
            s_ch1EpilogueOpen = true;
        }
        if (!replay && !owModalBlocked && !s_ch1EpilogueOpen && !UI_DevDrawer_IsOpen() &&
            !UI_Hub_IsModalOpen() && !UI_IsLoadoutOpen() && IsKeyPressed(KEY_J)) {
            UI_Hub_OpenModal(2); // Open Story Journal / Novel Reader
        }
        if (s_state == GAME_FIGHTING && !owModalBlocked && !s_ch1EpilogueOpen && !UI_DevDrawer_IsOpen() &&
            !UI_Hub_IsModalOpen() && !UI_IsLoadoutOpen()) {
            // Unlock separate Ngũ Hành Quyền set in PlayerProfile once H11 completes.
            if (s_chapterActive && !replay &&
                PlayerProfile_HasStoryFlag(NHQ_STORY_FLAG_MASTERED)) {
                static const char *const kNhqUnlocks[AGENT_SKILL_SLOTS] = {
                    "NHQ_KIM_PHONG_QUYEN", "NHQ_THUY_BA_CHUONG", "NHQ_MOC_DANG_CHUONG",
                    "NHQ_HOA_DIEM_QUYEN", "NHQ_THO_CHAN_CUOC", "NHQ_DUONG_KHI",
                    "NHQ_NGU_HANH_HO_THE"
                };
                bool unlockedAny = false;
                for (int i = 0; i < AGENT_SKILL_SLOTS; ++i) {
                    int skIdx = Skill_GetIndexByName(kNhqUnlocks[i]);
                    if (skIdx >= 0 && !PlayerProfile_IsSkillUnlocked(skIdx)) {
                        PlayerProfile_UnlockSkillByName(kNhqUnlocks[i], false);
                        unlockedAny = true;
                    }
                }
                if (unlockedAny) {
                    AddFloatingText(player->position, "Lĩnh Ngộ Bộ Ngũ Hành Quyền!",
                                    ELEMENT_COLOR_TAIJI, 18.0f, 1.8f);
                }
            }
            // Fast quest-testing dev hotkeys (gated by Dev Drawer toggle): F5=teleport, F6=skip, F7/F8=ep 1..14
            if (!replay && UI_DevDrawer_IsDevHudEnabled()) {
                if (IsKeyPressed(KEY_F5)) {
                    BaiDauEpisode_DevTeleportToGoal();
                    BaiDauEpisodeView v = BaiDauEpisode_GetView();
                    player->position = v.player;
                    Entity_SetPosition(player->agentId, player->position);
                    AddFloatingText(player->position, "Dịch Chuyển Mục Tiêu (F5)", SKYBLUE, 15.0f, 1.0f);
                } else if (IsKeyPressed(KEY_F6)) {
                    BaiDauEpisode_DevSkipCurrentBeat();
                    BaiDauEpisodeView v = BaiDauEpisode_GetView();
                    player->position = v.player;
                    Entity_SetPosition(player->agentId, player->position);
                    AddFloatingText(player->position, TextFormat("Qua Nhiệm Vụ -> Beat %d/%d (F6)",
                                    v.beatNumber, BaiDauEpisode_GetTotalBeats()), GOLD, 16.0f, 1.2f);
                } else if (IsKeyPressed(KEY_F7)) {
                    int nextEp = BaiDauEpisode_GetCurrentEpisode() + 1;
                    if (nextEp > 14) nextEp = 1;
                    BaiDauEpisode_DevJumpToEpisode(nextEp);
                    BaiDauEpisodeView v = BaiDauEpisode_GetView();
                    player->position = v.player;
                    Entity_SetPosition(player->agentId, player->position);
                    AddFloatingText(player->position, TextFormat("Nhảy tới Hồi %d/14 (F7)", nextEp), GOLD, 17.0f, 1.4f);
                } else if (IsKeyPressed(KEY_F8)) {
                    int prevEp = BaiDauEpisode_GetCurrentEpisode() - 1;
                    if (prevEp < 1) prevEp = 14;
                    BaiDauEpisode_DevJumpToEpisode(prevEp);
                    BaiDauEpisodeView v = BaiDauEpisode_GetView();
                    player->position = v.player;
                    Entity_SetPosition(player->agentId, player->position);
                    AddFloatingText(player->position, TextFormat("Lùi về Hồi %d/14 (F8)", prevEp), GOLD, 17.0f, 1.4f);
                }
            }
            bool touchInteract = !replay && OW_ConsumeTouchInteractRequest();
            if (!replay && (IsKeyPressed(KEY_F) || touchInteract) && !OWNpc_TryInteract(player))
                OWStory_TryInteractStele(player);
            const Agent *heroState = Entity_GetAgent(player->agentId);
            const bool k1 = !replay && (intent.castSkillSlot == 0 || IsKeyPressed(KEY_ONE));
            const bool k2 = !replay && (intent.castSkillSlot == 1 || IsKeyPressed(KEY_TWO));
            const bool k3 = !replay && (intent.castSkillSlot == 2 || IsKeyPressed(KEY_THREE));
            const bool k4 = !replay && (intent.castSkillSlot == 3 || IsKeyPressed(KEY_FOUR));
            const bool k5 = !replay && (intent.castSkillSlot == 4 || IsKeyPressed(KEY_FIVE));
            const bool k6 = !replay && (intent.castSkillSlot == 5 || IsKeyDown(KEY_SIX));
            const bool k7 = !replay && (intent.castSkillSlot == 6 || IsKeyDown(KEY_SEVEN));
            actions.move = intent.moveDir;
            actions.guard = intent.parry || k6 || k7 || (!replay && (IsKeyDown(KEY_F) || s_gameTouchInput.dodgeHeld));
            actions.punch = k1 || intent.basicAttack == BASIC_ATTACK_PUNCH + 1 || (!replay && IsKeyPressed(KEY_Z));
            actions.palm = k2 || intent.basicAttack == BASIC_ATTACK_PALM + 1 || (!replay && (IsKeyPressed(KEY_X) || s_gameTouchInput.skillPressed[0]));
            actions.kick = k3 || k4 || intent.basicAttack == BASIC_ATTACK_KICK + 1 || (!replay && (IsKeyPressed(KEY_C) || s_gameTouchInput.skillPressed[1]));
            actions.finisher = k5 || (!replay && IsKeyPressed(KEY_V));
            actions.jump = intent.jump;
            actions.airJump = intent.jump && heroState && heroState->vState == AGENT_JUMPING && heroState->airJumpsUsed >= 2;
            actions.dash = intent.dash || k4;
            actions.glide = heroState && Entity_IsGliding(player->agentId);

            // Thô Thiển Công Phu — fallback Z/X/C/V animation if not already cast via hotbar 1..5
            const bool fromHotbar = (k1 || k2 || k3 || k4 || k5);
            static int s_punchVar = 0, s_palmVar = 0, s_kickVar = 0;
            if (!fromHotbar && actions.finisher) {
                if (!player->anim.oneShotActive) {
                    CharacterModel_TriggerVariantTimed(&player->anim, CHAR_ANIM_PUNCH, 5, 0.0f); // natural speed
                    s_swingSlowTimer = 0.30f;
                    Audio_PlaySFXAt(SFX_MARTIAL_SWING, player->position);
                    AddFloatingText(player->position, "Liên Hoàn Thô Quyền!", GOLD, 16.0f, 0.85f);
                }
            } else if (!fromHotbar && (actions.punch || actions.palm || actions.kick)) {
                CharacterAnimSlot attack = actions.kick ? CHAR_ANIM_KICK : actions.palm ? CHAR_ANIM_PALM : CHAR_ANIM_PUNCH;
                static const int kPunchVariants[3] = { 7, 2, 0 }; // punching, cross_punch, punch_combo
                static const int kKickVariants[3]  = { 1, 4, 3 }; // mma_kick, roundhouse_kick, flying_kick
                int variant = 0;
                const char *moveLabel = "Đốn Củi Quyền!";
                if (actions.punch) {
                    variant = kPunchVariants[s_punchVar++ % 3];
                    moveLabel = "Đốn Củi Quyền!";
                } else if (actions.palm) {
                    variant = (s_palmVar++ % 2);
                    moveLabel = "Đẩy Mái Chèo Chưởng!";
                } else {
                    variant = kKickVariants[s_kickVar++ % 3];
                    moveLabel = "Đá Gốc Dâu Cước!";
                }
                if (!player->anim.oneShotActive) {
                    CharacterModel_TriggerVariantTimed(&player->anim, attack, variant, 0.0f); // natural speed
                    s_swingSlowTimer = 0.24f;
                    Audio_PlaySFXAt(SFX_MARTIAL_SWING, player->position);
                    AddFloatingText(player->position, moveLabel, (Color){ 245, 224, 170, 255 }, 14.0f, 0.70f);
                }
            }
            if (actions.airJump) {
                AddFloatingText(player->position, "Khinh Công · Nhị Đoạn!", (Color){ 150, 235, 255, 255 }, 14.0f, 0.75f);
            } else if (actions.dash && !k4 && heroState && heroState->vState == AGENT_JUMPING) {
                CharacterModel_TriggerTimed(&player->anim, CHAR_ANIM_KC_AIR_DASH, 0.56f);
                AddFloatingText(player->position, "Khinh Công · Lướt Không!", (Color){ 150, 235, 255, 255 }, 14.0f, 0.75f);
            }
        }
        Vector3 before = player->position;
        BaiDauEpisode_AdvanceOpenWorld(camera, &player->position, actions, dt);
        BaiDauEpisodeView chapter = BaiDauEpisode_GetView();
        Vector3 correction = Vector3Subtract(player->position, before);
        if (Vector3LengthSqr(correction) > 1e-6f) {
            Entity_SetPosition(player->agentId, player->position);
            if (!chapter.inScene) {
                camera->target = Vector3Add(camera->target, correction);
                camera->position = Vector3Add(camera->position, correction);
            }
        }
        const Agent *hero = Entity_GetAgent(player->agentId);
        if (hero && chapter.health < previousChapter.health) {
            float loss = fminf(hero->maxHealth * 0.33f, fmaxf(hero->health - 1.0f, 0.0f));
            if (loss > 0.0f) Entity_ApplyDamage(player->agentId, loss, (Vector3){0});
        } else if (hero && chapter.health > previousChapter.health) {
            Entity_Heal(player->agentId, hero->maxHealth);
        }
    }
    s_hudCamera = *camera;
}

static Color MinionElementColor(int elem)
{
    switch (elem)
    {
    case 0:
        return ELEMENT_COLOR_WATER;
    case 1:
        return ELEMENT_COLOR_WOOD;
    case 2:
        return ELEMENT_COLOR_FIRE;
    case 3:
        return ELEMENT_COLOR_EARTH;
    case 4:
        return ELEMENT_COLOR_METAL;
    default:
        return ELEMENT_COLOR_TAIJI;
    }
}

int GameScreen_GetTargetFPS(void) { return s_targetFpsCap; }

void GameScreen_SetTargetFPS(int fps)
{
    s_targetFpsCap = GfxSettings_SanitizeFpsCap(fps);
}

void GameScreen_CycleTargetFPS(void)
{
    switch (s_targetFpsCap) {
    case 60:  s_targetFpsCap = 120; break;
    case 120: s_targetFpsCap = 45; break;
    case 45:  s_targetFpsCap = 30; break;
    case 30:  s_targetFpsCap = 0; break;
    default:  s_targetFpsCap = 60; break;
    }
    GfxSettings_SetFpsCap(s_targetFpsCap);
}

void GameScreen_PrepareRender(const PlayerEntity *player, float frameDt,
                              uint64_t wardrobeEpoch, ModularPreparedMeshFn visit, void *userData)
{
    if (s_state == GAME_DEFEAT || !CharacterModel_IsLoaded()) return;
    if (s_chapterPrewarmed || s_chapterActive)
        BaiDauEpisode_PrewarmPipelines(wardrobeEpoch, visit, userData);

    for (int i = 0; i < MAX_AGENTS; i++) {
        const Agent *a = Entity_GetAgent(i);
        if (!a || i == player->agentId || a->archetype != ARCH_HERO) continue;
        if (!s_remoteRenderSeen[i]) {
            s_remotePrevPos[i] = a->position;
            s_remoteRenderSeen[i] = true;
        }
        if (!s_remoteAnimInit[i]) {
            CharacterModel_ResetState(&s_remoteAnim[i]);
            s_remoteAnimInit[i] = true;
        }

        float dx = a->position.x - s_remotePrevPos[i].x;
        float dy = a->position.y - s_remotePrevPos[i].y;
        float dz = a->position.z - s_remotePrevPos[i].z;
        float moved = sqrtf(dx * dx + dz * dz);
        if (fabsf(a->facingYaw) > 0.0001f)
            s_remoteYaw[i] = a->facingYaw;
        else if (moved > 0.001f)
            s_remoteYaw[i] = atan2f(dx, dz);

        EnsureRemoteModularInit(i);
        bool remoteHasSword = !HanBangChuongPhap_IsActive(i) && ModularInstance_HasWeapon(&s_remoteModular[i]);
        float groundY = MapManager_GetGroundHeightAt(a->position.x, a->position.z);
        float speed = (frameDt > 0.0001f) ? (moved / frameDt) : 0.0f;
        CharacterAnimSlot remoteSlot = remoteHasSword ? CHAR_ANIM_SWORD_IDLE : CHAR_ANIM_IDLE;
        if (a->position.y > groundY + 0.25f)
        {
            remoteSlot = a->isGliding ? CHAR_ANIM_KC_GLIDE
                                      : ((dy >= -0.005f) ? CHAR_ANIM_KC_ASCEND : CHAR_ANIM_KC_FALL);
        }
        else if (a->isMeditating)
        {
            remoteSlot = CHAR_ANIM_MEDITATE;
        }
        else if (speed > 4.2f)
        {
            remoteSlot = CHAR_ANIM_KC_SPRINT;
        }
        else if (speed > 0.35f)
        {
            remoteSlot = remoteHasSword ? CHAR_ANIM_SWORD_RUN : CHAR_ANIM_RUN;
        }
        CharacterModel_UpdateLocomotion(&s_remoteAnim[i], frameDt, remoteSlot);
        s_remotePrevPos[i] = a->position;
        if (wardrobeEpoch != 0 && s_remoteWardrobeWarmEpoch[i] != wardrobeEpoch) {
            ModularInstance_Prewarm(&s_remoteModular[i], visit, userData);
            s_remoteWardrobeWarmEpoch[i] = wardrobeEpoch;
        }
    }
    if (s_mode == GAME_MODE_EXPLORE) {
        OW_PrepareRender(frameDt, visit, userData);
    }
}

void GameScreen_Draw3D(const PlayerEntity *player)
{
    if (s_state == GAME_DEFEAT)
        return; // the fallen player isn't drawn

    // Minions & Open-World Hordes (instanced batch renderer — < 10 draw calls total).
    // Never run inside EnvShadow_BeginCapture(): HordeRenderer binds its own lit
    // shaders (EndShaderMode() would unbind EnvShadow_GetDepthShader()) and
    // already draws its own instanced ground shadow discs.
    if (!EnvShadow_IsCapturing())
    {
        HordeRenderer_Draw3D(s_hudCamera);
    }

    // Other heroes (teammates + opponents: remote players and bots) and a
    // snapshot-mirrored boss (client has no boss/ module state — draw the
    // ARCH_BOSS agent as a dark core + element ring so the fight reads).
    // Every hero uses the SAME real character model as the local player —
    // an opponent must never read as a minion (a small orb). CharacterModel_
    // Draw updates+renders the shared mesh atomically, so drawing several in
    // a row is safe (each pose renders before the next Draw remaps it).
    const Agent *self = Entity_GetAgent(player->agentId);
    AgentTeam myTeam = self ? self->team : TEAM_ALLY;
    for (int i = 0; i < MAX_AGENTS; i++)
    {
        const Agent *a = Entity_GetAgent(i);
        if (!a || i == player->agentId)
            continue;
        if (a->archetype == ARCH_HERO)
        {
            // Ally = cool tint, enemy = warm tint — reads friend/foe at a
            // glance without labels (No Tutorial).
            Color tint = (a->team == myTeam) ? (Color){150, 200, 255, 255}
                                             : (Color){255, 170, 150, 255};
            if (CharacterModel_IsLoaded())
            {
                CharacterAnimState pose = s_remoteAnim[i];
                Thvd_SyncWornRings(i);
                pose.hideWeapons = GameHideWeapons(i);
                ModularInstance_DrawWithState(&s_remoteModular[i], &pose, a->position, s_remoteYaw[i], 1.0f, tint);
            }
            else
            {
                DrawCharacter3D(a->position, 0.25f,
                                GetColor(0xD9B08CFF), GetColor(0x7A2E2EFF), GetColor(0xAAAAAAFF),
                                true, a->position);
            }
        }
        else if (a->archetype == ARCH_BOSS && !Boss_IsAlive())
        {
            Color c = MinionElementColor(a->currentElement);
            float bob = 0.9f + 0.12f * sinf((float)GetTime() * 1.3f);
            Vector3 core = {a->position.x, a->position.y + bob, a->position.z};
            DrawSphereEx(core, 0.55f, 12, 12,
                         (Color){(unsigned char)(10 + c.r / 8), (unsigned char)(10 + c.g / 8),
                                 (unsigned char)(10 + c.b / 8), 255});
            DrawCircle3D(core, 0.9f, (Vector3){0, 1, 0}, (float)GetTime() * 40.0f, c);
        }
    }

    if (!EnvShadow_IsCapturing() &&
        s_mode == GAME_MODE_EXPLORE && s_exploreRealm >= 0 && s_exploreRealm <= 4 && s_state == GAME_FIGHTING)
    {
        OW_Draw3D(player, s_hudCamera);
        if (s_chapterActive) BaiDauEpisode_DrawOpenWorld3D();
    }
    int lockedTarget = UI_GetManualTarget();
    if (!EnvShadow_IsCapturing() && lockedTarget >= 0)
    {
        const Agent *lt = Entity_GetAgent(lockedTarget);
        if (lt)
        {
            Vector3 rp = { lt->position.x, lt->position.y + 0.12f, lt->position.z };
            DrawCircle3D(rp, 0.95f, (Vector3){ 1, 0, 0 }, 90.0f, (Color){ 255, 90, 75, 235 });
            DrawCircle3D(rp, 1.15f, (Vector3){ 1, 0, 0 }, 90.0f, GOLD);
        }
    }

    if (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2)
    {
        // Convergence Pillar (Trụ Long Mạch Thái Cực) at MATCH_ARENA_CENTER
        Vector3 pBase = MATCH_ARENA_CENTER;
        pBase.y = MapManager_GetGroundHeightAt(pBase.x, pBase.z);
        Color pCol = (s_pillarCapture >= 20.0f) ? (Color){ 80, 190, 255, 255 }
                   : (s_pillarCapture <= -20.0f) ? (Color){ 245, 95, 75, 255 }
                   : (Color){ 235, 215, 130, 255 };
        DrawCylinder((Vector3){ pBase.x, pBase.y + 1.8f, pBase.z }, 0.65f, 0.85f, 3.6f, 12, (Color){ 32, 34, 46, 255 });
        if (!EnvShadow_IsCapturing())
        {
            DrawCylinderWires((Vector3){ pBase.x, pBase.y + 1.8f, pBase.z }, 0.68f, 0.88f, 3.6f, 12, pCol);
            DrawCircle3D((Vector3){ pBase.x, pBase.y + 0.12f, pBase.z }, 8.0f, (Vector3){ 0, 1, 0 }, 0.0f, Fade(pCol, 0.45f));
        }

        if (s_spiritOrbActive)
        {
            float bob = 0.8f + 0.2f * sinf((float)GetTime() * 3.5f);
            Vector3 op = { s_spiritOrbPos.x, s_spiritOrbPos.y + bob, s_spiritOrbPos.z };
            DrawSphere(op, 0.42f, (Color){ 255, 225, 95, 255 });
            DrawCircle3D(op, 0.75f, (Vector3){ 0, 1, 0 }, (float)GetTime() * 120.0f, GOLD);
        }
    }
    if (CharacterModel_IsLoaded())
    {
        SkillAgentPoseOverride drawPose = { 0 };
        bool hasPose = Skill_GetAgentPoseOverride(player->agentId, &drawPose);
        float drawYaw = hasPose ? drawPose.yawRadians : Control_GetYaw();
        if (hasPose)
            CharacterModel_SetBodyTilt(drawPose.pitchRadians, drawPose.rollRadians, drawPose.pivotY);
        CharacterAnimState pose = player->anim;
        pose.hideWeapons = GameHideWeapons(player->agentId);
        CharacterModel_Draw(&pose, player->position, drawYaw, 1.0f, WHITE);
        if (hasPose)
            CharacterModel_SetBodyTilt(0.0f, 0.0f, 0.0f);
    }
    else
    {
        DrawCharacter3D(player->position, 0.25f,
                        GetColor(0xFFD39BFF), GetColor(0x3B5998FF), GetColor(0xCCCCCCFF),
                        true, player->position);
    }

    // Meditation & 3D Combat Readability (Marks 1..3, CC, Debuffs) — never inside shadow pass.
    if (!EnvShadow_IsCapturing())
    {
        float t = (float)GetTime();
        for (int i = 0; i < MAX_AGENTS; i++)
        {
            const Agent *a = Entity_GetAgent(i);
            if (!a) continue;
            float dx = a->position.x - player->position.x;
            float dz = a->position.z - player->position.z;
            if (dx * dx + dz * dz > 28.0f * 28.0f) continue;

            if (a->archetype == ARCH_HERO && Entity_IsMeditating(i))
            {
                Vector3 p = (i == player->agentId) ? player->position : a->position;
                VFX_ComposeMeditateAura(p, Entity_GetMeditateProgress(i), t);
            }

            bool hasAnyStatus = (a->freezeTimer > 0.0f) || (a->rootTimer > 0.0f) ||
                                (a->silenceTimer > 0.0f) || (a->stunTimer > 0.0f) ||
                                Entity_HasStatus(i, STATUS_VULNERABLE) ||
                                Entity_HasStatus(i, STATUS_WEAKEN) ||
                                Entity_HasStatus(i, STATUS_BURN) ||
                                Entity_HasStatus(i, STATUS_BLEED) ||
                                (a->marks[0] > 0) || (a->marks[1] > 0) ||
                                (a->marks[2] > 0) || (a->marks[3] > 0) || (a->marks[4] > 0);
            if (hasAnyStatus)
            {
                VFX_AgentStatusVisual sv = {0};
                sv.position = (i == player->agentId) ? player->position : a->position;
                for (int e = 0; e < 5; e++) sv.marks[e] = a->marks[e];
                sv.frozen     = (a->freezeTimer > 0.0f);
                sv.rooted     = (a->rootTimer > 0.0f);
                sv.silenced   = (a->silenceTimer > 0.0f);
                sv.stunned    = (a->stunTimer > 0.0f);
                sv.vulnerable = Entity_HasStatus(i, STATUS_VULNERABLE);
                sv.weakened   = Entity_HasStatus(i, STATUS_WEAKEN);
                sv.burning    = Entity_HasStatus(i, STATUS_BURN);
                sv.bleeding   = Entity_HasStatus(i, STATUS_BLEED);
                VFX_DrawAgentStatusVisual(&sv, s_hudCamera);
            }
        }
    }
}

void GameScreen_DrawHUD(const PlayerEntity *player)
{
    rlDrawRenderBatchActive();
    EndShaderMode();
    BeginBlendMode(BLEND_ALPHA);
    Camera2D cam2d = {0};
    cam2d.zoom = 1.0f;
    BeginMode2D(cam2d);
    rlSetTexture(0);

    bool touchHud = UI_IsTouchControlsEnabled();
    WuxiaUI_BeginFrame(touchHud);
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    int sw = GetScreenWidth();
    int sh = GetScreenHeight();
    PlayerProfile *prof = PlayerProfile_GetGlobal();
    bool lamKinh = GameScreen_IsExploreLamKinh();
    bool chapterScene = s_chapterActive && BaiDauEpisode_IsSceneActive();
    const bool landscapeOpen = GameScreen_LandscapeEditorOpen();
    bool owModalBlocked = chapterScene || s_ch1EpilogueOpen || s_pauseMenuOpen ||
                          UI_Settings_IsOpen() || UI_DevDrawer_IsOpen() ||
                          (s_mode == GAME_MODE_EXPLORE && OW_IsBlockingGameplayInput());
    const bool drawLandscape = landscapeOpen && !owModalBlocked &&
                               !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen();

    if (UI_IsHudHidden() && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen()) {
        if (chapterScene)
            OW_DrawHUD(player, s_hudCamera);
        if (WuxiaUI_DrawTagChip((Rectangle){ (float)sw - 116.0f * s, ctx->safeRect.y, 100.0f * s, 22.0f * s },
                                "Hiện UI [F10]", WUXIA_GOLD, false)) {
            UI_SetHudHidden(false);
        }
        EndMode2D();
        EndBlendMode();
        return;
    }

    if (s_chapterActive && !chapterScene && UI_DevDrawer_IsDevHudEnabled()) {
        const BaiDauEpisodeView cv = BaiDauEpisode_GetView();
        const int ep = BaiDauEpisode_GetCurrentEpisode();
        const int totalBeats = BaiDauEpisode_GetTotalBeats();
        const char *bar = TextFormat(
            "DEV [F12]  ·  Hồi %d/14 · Bước %d/%d  |  F5 Tới mục tiêu · F6 Qua bước · F7/F8 Đổi hồi 1–14",
            ep, cv.beatNumber, totalBeats);
        float bw = (float)sw - 32.0f * s;
        Rectangle r = { 16.0f * s, (float)sh - 28.0f * s, bw, 22.0f * s };
        DrawRectangleRec(r, (Color){ 10, 14, 20, 195 });
        DrawRectangleLinesEx(r, 1.0f, ColorAlpha(WUXIA_AZURE, 0.65f));
        WuxiaUI_DrawText(bar, r.x + 8.0f * s, r.y + 4.0f * s, 10.5f * s, WUXIA_AZURE);
    }

    // Register HUD corner exclusion zones so 3D projected NPC/Altar tags never collide with UI
    {
        Rectangle excl[4] = {
            { ctx->safeRect.x - 8.0f, ctx->safeRect.y - 8.0f, 410.0f * s, 268.0f * s },
            { (float)sw - 340.0f * s, ctx->safeRect.y - 8.0f, 340.0f * s, 96.0f * s },
            { (float)sw * 0.5f - 210.0f * s, (float)sh - 90.0f * s, 420.0f * s, 90.0f * s },
            { (float)sw - 380.0f * s, (float)sh - 390.0f * s, 380.0f * s, 390.0f * s }
        };
        WuxiaUI_SetHudExclusionRects(excl, 4);
    }

    // --- 1. TOP-LEFT: Circular Compass Minimap + Borderless WWM Region/Weather/Quest Stack ---
    if (!chapterScene)
    {
        bool isExplore = (s_mode == GAME_MODE_EXPLORE);
        bool inSafe = isExplore && OW_IsInSafeZone(player->position);
        Vector3 guideTarget = isExplore ? OW_GetGuideTarget(player->position) : (Vector3){ 0 };
        UI_DrawCompassMinimap(player->position, s_camAngle, guideTarget, isExplore, inSafe);

        if (lamKinh) {
            float qx = ctx->safeRect.x + 92.0f * s;
            float qy = ctx->safeRect.y + 2.0f * s;
            WuxiaUI_DrawGradientScrim((Rectangle){ qx - 8.0f * s, qy - 2.0f * s, 324.0f * s, 102.0f * s },
                                      (Color){ 14, 12, 10, 168 }, true);
            if (s_chapterActive && !chapterScene) {
                int doneB = 0, totalB = 40, curEp = 1, totalEp = 14;
                BaiDauEpisode_GetChapterProgress(&doneB, &totalB, &curEp, &totalEp);
                float progFrac = (totalB > 0) ? fminf(1.0f, (float)doneB / (float)totalB) : 0.0f;
                StoryQuestDef chQ = {0};
                bool hasQ = BaiDauEpisode_GetOpenWorldQuest(&chQ);
                // Group untextured RL_QUADS shapes before text so the quest card batches cleanly.
                WuxiaUI_DrawSleekBar((Rectangle){ qx, qy + 18.0f * s, 232.0f * s, 4.5f * s },
                                     progFrac, progFrac, WUXIA_JADE, WUXIA_GOLD_BRIGHT, true);
                if (hasQ) {
                    WuxiaUI_DrawDiamond((Vector2){ qx + 5.0f * s, qy + 34.0f * s }, 3.8f * s, WUXIA_GOLD, WUXIA_GOLD_BRIGHT);
                    DrawRectangle((int)(qx + 4.0f * s), (int)(qy + 45.0f * s), 2, (int)(13.0f * s), ColorAlpha(WUXIA_JADE, 0.85f));
                }
                if (WuxiaUI_DrawTagChip((Rectangle){ qx + 150.0f * s, qy - 2.0f * s, 86.0f * s, 17.0f * s },
                                        "Ký Sự [J]", WUXIA_GOLD, false)) {
                    UI_Hub_OpenModal(2);
                }
                WuxiaUI_DrawText(TextFormat("QUYỂN I · HỒI %d/%d", curEp, totalEp),
                                 qx, qy, 11.2f * s, WUXIA_GOLD_BRIGHT);
                if (hasQ) {
                    WuxiaUI_DrawText(chQ.titleVN ? chQ.titleVN : "Sơn Hà Dị Truyện",
                                     qx + 14.0f * s, qy + 27.0f * s, 13.0f * s, WUXIA_TEXT_PRIMARY);
                    WuxiaUI_DrawText(chQ.objectiveTextVN ? chQ.objectiveTextVN : "",
                                     qx + 14.0f * s, qy + 44.0f * s, 11.5f * s, WUXIA_JADE);
                } else {
                    WuxiaUI_DrawText("Đã hoàn thành Chương I · MOBA đã mở!",
                                     qx + 2.0f * s, qy + 28.0f * s, 12.2f * s, WUXIA_JADE);
                }
                WuxiaUI_DrawText(TextFormat("%s · Tiến độ %d/%d",
                                            PlayerProfile_GetDisplayName(), doneB, totalB),
                                 qx + 14.0f * s, qy + 62.0f * s, 10.2f * s, WUXIA_TEXT_MUTED);
            } else {
                WuxiaUI_DrawText(ExploreRealmTitle(s_exploreRealm), qx, qy, 12.5f * s, WUXIA_GOLD_BRIGHT);
            }
        } else if (isExplore) {
            const DaTauQuest *dq = DaTau_GetCurrent();
            const Agent *pa = Entity_GetAgent(player->agentId);
            int curZone = pa ? OW_GetZoneAt(pa->position) : 0;
            const OWWeatherProfileDef *wp = OWWeather_GetCurrentProfile();
            float qx = ctx->safeRect.x + 92.0f * s;
            float qy = ctx->safeRect.y + 2.0f * s;

            // Soft ink-wash gradient scrim behind borderless Top-Left stack
            WuxiaUI_DrawGradientScrim((Rectangle){ qx - 8.0f * s, qy - 2.0f * s, 315.0f * s, 108.0f * s },
                                      (Color){ 14, 12, 10, 162 }, true);

            // Line 1: Realm + Zone + Clickable PK Mode Badge
            const char *realmTxt = ExploreRealmTitle(s_exploreRealm);
            WuxiaUI_DrawText(realmTxt, qx, qy, 12.0f * s, WUXIA_GOLD_BRIGHT);
            float rw = WuxiaUI_MeasureText(realmTxt, 12.0f * s);
            if (pa) {
                Color pkCol = (pa->pkMode == PK_MODE_SLAUGHTER) ? WUXIA_CRIMSON
                            : (pa->pkMode == PK_MODE_SPAR)      ? WUXIA_GOLD
                                                                : WUXIA_JADE;
                const char *pkLbl = touchHud
                    ? OWSandbox_GetPkModeLabel(pa->pkMode)
                    : TextFormat("%s [V]", OWSandbox_GetPkModeLabel(pa->pkMode));
                float pkw = WuxiaUI_MeasureText(pkLbl, 10.5f * s) + 14.0f * s;
                if (WuxiaUI_DrawTagChip((Rectangle){ qx + rw + 8.0f * s, qy - 1.0f * s, pkw, 17.0f * s },
                                        pkLbl, pkCol, pa->pkMode != PK_MODE_PEACE)) {
                    OWSandbox_CyclePkMode((PlayerEntity *)player);
                }
            }

            // Line 2: Zone · Weather · Currencies
            const char *wStr = wp ? TextFormat("%s (%.0fs)", wp->name, OWWeather_GetRemainingTime()) : "";
            WuxiaUI_DrawText(TextFormat("%s  ·  %s", OW_GetZoneName(curZone), wStr),
                             qx, qy + 16.0f * s, 10.8f * s,
                             wp ? wp->accentColor : WUXIA_TEXT_MUTED);
            WuxiaUI_DrawText(TextFormat("Vàng: %d  ·  Điểm: %d  ·  Chuỗi: %d",
                                        prof->gold, prof->daTauPoints, prof->daTauStreak),
                             qx, qy + 30.0f * s, 10.5f * s, WUXIA_TEXT_MUTED);

            // Lines 3-4: Clickable Borderless Dã Tẩu Quest Tracker with Jade Accent Hairline
            if (dq) {
                bool dtNavActive = OWAutoNav_IsActive() && (OWAutoNav_GetSource() == AUTONAV_SOURCE_DATAU);
                Rectangle dqRect = { qx - 4.0f * s, qy + 43.0f * s, 306.0f * s, 34.0f * s };
                bool dqHov = CheckCollisionPointRec(ctx->pointerPos, dqRect);
                if (dqHov || dtNavActive) {
                    DrawRectangleRec(dqRect, dtNavActive ? (Color){ 18, 42, 34, 175 } : (Color){ 24, 32, 38, 160 });
                    DrawRectangleLinesEx(dqRect, 1.1f, dtNavActive ? WUXIA_JADE : ColorAlpha(WUXIA_JADE, 0.7f));
                }
                WuxiaUI_DrawDiamond((Vector2){ qx + 5.0f * s, qy + 52.0f * s }, 3.8f * s, WUXIA_GOLD, WUXIA_GOLD_BRIGHT);
                WuxiaUI_DrawText(dq->title, qx + 14.0f * s, qy + 45.0f * s, 13.0f * s, WUXIA_TEXT_PRIMARY);
                WuxiaUI_DrawTextRight(dtNavActive ? "Đang Đi..." : "Tự Đi >",
                                      dqRect.x + dqRect.width - 6.0f * s, qy + 46.0f * s, 10.2f * s,
                                      dtNavActive ? WUXIA_GOLD_BRIGHT : WUXIA_JADE);
                DrawRectangle((int)(qx + 4.0f * s), (int)(qy + 62.0f * s), 2, (int)(13.0f * s), ColorAlpha(WUXIA_JADE, 0.85f));
                WuxiaUI_DrawText(TextFormat("%s (%d/%d)", dq->desc, dq->currentCount, dq->targetCount),
                                 qx + 14.0f * s, qy + 61.0f * s, 11.5f * s, WUXIA_JADE);
                if (dqHov && ctx->pointerReleased && pa) {
                    if (dtNavActive) OWAutoNav_Cancel("Đã dừng Tự Động Tìm Đường.");
                    else OWAutoNav_Start(AUTONAV_SOURCE_DATAU, pa->position);
                }
                if (touchHud) {
                    if (WuxiaUI_DrawTagChip((Rectangle){ qx + 14.0f * s, qy + 79.0f * s, 112.0f * s, 20.0f * s },
                                            TextFormat("Đổi NV (%d)", prof->daTauTokens), WUXIA_GOLD, false)) {
                        DaTau_SkipWithToken();
                    }
                } else {
                    WuxiaUI_DrawText(TextFormat("[N] Đổi NV (%d)  ·  [C] Gió Dẫn", prof->daTauTokens),
                                     qx + 14.0f * s, qy + 78.0f * s, 10.5f * s, WUXIA_TEXT_MUTED);
                }
            }

            // Line 5 (Conditional): Compact Horde Count Pill (replaces Top-Center box)
            int liveSwarm = AI_GetActiveCampMonsterCount();
            if (liveSwarm > 0) {
                WuxiaUI_DrawTagChip((Rectangle){ qx + 14.0f * s, qy + 100.0f * s, 148.0f * s, 19.0f * s },
                                    TextFormat("Bầy quái quanh đây: %d", liveSwarm), WUXIA_CRIMSON, true);
            }
        }
    }

    // --- 2. BOTTOM-CENTER: Minimalist Player Vitals (Sinh Lực, Chân Khí, Thể Lực, Potions) ---
    if (s_state == GAME_FIGHTING && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() && !owModalBlocked) {
        bool useHeal = false, useMana = false;
        int healCnt = (s_mode == GAME_MODE_EXPLORE && !lamKinh) ? prof->potions[POTION_HEAL_HP] : -1;
        int manaCnt = (s_mode == GAME_MODE_EXPLORE && !lamKinh) ? prof->potions[POTION_RESTORE_MANA] : -1;
        UI_DrawPlayerVitals(player->agentId, healCnt, manaCnt, &useHeal, &useMana);
        if (useHeal && PlayerProfile_ConsumePotion(POTION_HEAL_HP)) {
            Entity_ApplyDamage(player->agentId, -45.0f, (Vector3){ 0 });
            AddFloatingText(player->position, "+45 Sinh Lực!", WUXIA_JADE, 16.0f, 1.0f);
        }
        if (useMana && PlayerProfile_ConsumePotion(POTION_RESTORE_MANA)) {
            Entity_RestoreMana(player->agentId, 60.0f);
            AddFloatingText(player->position, "+60 Chân Khí!", WUXIA_AZURE, 16.0f, 1.0f);
        }
    }

    // --- 3. BOTTOM-RIGHT SKILL CLUSTER & AUTO-AIM RETICLE ---
    if (!chapterScene) UI_DrawOverlay(player->agentId);

    // Floating 2D HP bars for nearby enemies
    if (s_state == GAME_FIGHTING && (s_mode == GAME_MODE_EXPLORE || s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2))
    {
        int manualTgt = UI_GetManualTarget();
        for (int i = 0; i < MAX_AGENTS; i++)
        {
            if (i == player->agentId) continue;
            const Agent *ea = Entity_GetAgent(i);
            if (!ea || ea->maxHealth <= 0.0f || ea->isStatic) continue;
            if (ea->archetype == ARCH_MINION && i != manualTgt && ea->health >= ea->maxHealth - 0.1f)
                continue;
            bool isHostileHero = (ea->archetype == ARCH_HERO) && Entity_CanDamageTarget(player->agentId, i);
            AIBotProfile botProf;
            bool isBotHero = (ea->archetype == ARCH_HERO) && AI_GetHeroBotProfile(i, &botProf);
            if (ea->archetype == ARCH_HERO && !isHostileHero && !isBotHero) continue;
            float dx = ea->position.x - player->position.x;
            float dz = ea->position.z - player->position.z;
            if (dx * dx + dz * dz > 24.0f * 24.0f) continue;
            float headOff = (ea->archetype == ARCH_BOSS) ? 2.2f : (ea->archetype == ARCH_HERO) ? 2.05f : 1.1f;
            Vector3 head = { ea->position.x, ea->position.y + headOff, ea->position.z };
            Vector2 sp = GetWorldToScreen(head, s_hudCamera);
            if (sp.x < 0 || sp.x > sw || sp.y < 0 || sp.y > sh) continue;
            float bw = (ea->archetype == ARCH_BOSS) ? 72.0f : (ea->archetype == ARCH_HERO) ? 56.0f : 42.0f;
            float bh = (ea->archetype == ARCH_BOSS) ? 6.0f : (ea->archetype == ARCH_HERO) ? 5.0f : 4.5f;
            float frac = ea->health / ea->maxHealth;
            if (frac < 0.0f) frac = 0.0f;
            if (frac > 1.0f) frac = 1.0f;
            Color barCol = isHostileHero ? WUXIA_CRIMSON
                         : (ea->team == TEAM_ALLY) ? WUXIA_AZURE : WUXIA_CRIMSON;
            WuxiaUI_DrawSleekBar((Rectangle){ sp.x - bw * 0.5f, sp.y, bw, bh }, frac, frac, barCol, barCol, false);
            if (isBotHero)
            {
                Color nameCol = isHostileHero ? (Color){ 255, 165, 150, 255 } : (Color){ 175, 225, 255, 255 };
                WuxiaUI_DrawTextCentered(botProf.displayName,
                                         (Rectangle){ sp.x - 80.0f, sp.y - 16.0f, 160.0f, 14.0f },
                                         11.5f, nameCol);
            }
        }
    }

    // --- 4. TOP-CENTER: PvP Escort / Boss HP / Team Score / Online Status ---
    if (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2)
    {
        const Agent *b0 = Entity_GetAgent(Boss_GetSlotAgentId(0));
        const Agent *b1 = Entity_GetAgent(Boss_GetSlotAgentId(1));
        float f0 = (b0 && b0->maxHealth > 0.0f) ? b0->health / b0->maxHealth : 0.0f;
        float f1 = (b1 && b1->maxHealth > 0.0f) ? b1->health / b1->maxHealth : 0.0f;
        int mins = (int)s_pvpMatchTimer / 60;
        int secs = (int)s_pvpMatchTimer % 60;
        const char *hdr = TextFormat("THANH LONG %.0f%%   [%02d:%02d]   BẠCH HỔ %.0f%%",
                                     f0 * 100.0f, mins, secs, f1 * 100.0f);
        Rectangle topRec = { sw * 0.5f - 200.0f, ctx->safeRect.y, 400.0f, 48.0f };
        WuxiaUI_DrawPanel(topRec, WUXIA_GOLD, true);
        WuxiaUI_DrawTextCentered(hdr, (Rectangle){ topRec.x, topRec.y + 4.0f, topRec.width, 22.0f },
                                 15.5f, WUXIA_TEXT_PRIMARY);
        Rectangle barRec = { sw * 0.5f - 120.0f, topRec.y + 30.0f, 240.0f, 8.0f };
        DrawRectangleRec(barRec, (Color){ 18, 20, 28, 235 });
        int half = 120;
        int delta = (int)((s_pillarCapture / 100.0f) * half);
        if (delta > 0) DrawRectangle((int)barRec.x + half - delta, (int)barRec.y, delta, 8, WUXIA_AZURE);
        else if (delta < 0) DrawRectangle((int)barRec.x + half, (int)barRec.y, -delta, 8, WUXIA_CRIMSON);
        DrawRectangle((int)barRec.x + half - 1, (int)barRec.y - 1, 2, 10, WHITE);
        if (s_playerRespawnTimer > 0.0f)
        {
            const char *rt = TextFormat("HỒI SINH SAU %.1fs...", 5.0f - s_playerRespawnTimer);
            WuxiaUI_DrawTextCentered(rt, (Rectangle){ 0, sh * 0.5f - 24.0f, (float)sw, 36.0f }, 26.0f, WUXIA_GOLD_BRIGHT);
        }
        if (s_spiritOrbBanner > 0.0f)
        {
            const char *ob = "LINH CHÂU HỘ PHÁP! +10% SINH LỰC BOSS & TĂNG TỐC!";
            WuxiaUI_DrawTextCentered(ob, (Rectangle){ 0, 76.0f, (float)sw, 28.0f }, 19.0f, WUXIA_GOLD_BRIGHT);
        }
    }
    // Sleek Where Winds Meet Boss HP bar (top center — Boss mode OR active Explore Boss)
    bool bossBarShown = false;
    if ((s_mode == GAME_MODE_BOSS && Boss_IsAlive()) ||
        (s_mode == GAME_MODE_EXPLORE && Boss_IsSlotAlive(0)))
    {
        const Agent *boss = Entity_GetAgent(Boss_GetSlotAgentId(0));
        if (boss && boss->maxHealth > 0.0f)
        {
            bossBarShown = true;
            float bRatio = boss->health / boss->maxHealth;
            if (bRatio < 0.0f) bRatio = 0.0f;
            if (bRatio > 1.0f) bRatio = 1.0f;
            float bw = fminf(460.0f * s, (float)sw - 440.0f * s);
            if (bw < 240.0f * s) bw = 240.0f * s;
            float bx = sw * 0.5f - bw * 0.5f;
            float by = ctx->safeRect.y + 4.0f * s;
            const char *bTitle = (s_mode == GAME_MODE_EXPLORE) ? "ĐẠI TINH LINH" : "HẮC DIỆN TÔN GIẢ";
            WuxiaUI_DrawTextTitleCentered(bTitle,
                                          (Rectangle){ bx, by, bw, 22.0f * s }, 17.0f * s, WUXIA_GOLD_BRIGHT);
            WuxiaUI_DrawSleekBar((Rectangle){ bx, by + 23.0f * s, bw, 9.5f * s }, bRatio, bRatio,
                                 (Color){ 136, 36, 34, 255 }, (Color){ 198, 76, 62, 255 }, true);
            WuxiaUI_DrawSpecularRule(bx + 12.0f * s, by + 37.0f * s, bw - 24.0f * s, WUXIA_GOLD, true);
        }
    }

    // Single non-overlapping Top-Center transient ribbon slot in Explore mode
    if (s_mode == GAME_MODE_EXPLORE && !lamKinh)
    {
        const char *ribMsg = NULL;
        Color ribCol = WUXIA_GOLD;
        if (s_failoverBannerTimer > 0.0f) {
            ribMsg = "CHỦ PHÒNG RỜI ĐI — CHUYỂN VỀ CHẾ ĐỘ TỰ CHỦ!";
        } else if (s_worldBossBanner > 0.0f) {
            ribMsg = s_worldBossActive ? "KỲ NGỘ GIANG HỒ: ĐẠI TINH LINH XUẤT THẾ!"
                                       : "HẠ ĐẠI TINH LINH! +400 VÀNG +100 ĐIỂM +1 LỆNH BÀI!";
            ribCol = WUXIA_CRIMSON;
        } else if (DaTau_GetCompleteBannerTimer() > 0.0f) {
            ribMsg = DaTau_GetLastRewardText();
        } else {
            ribMsg = OW_GetActiveBanner(NULL);
        }
        if (ribMsg && ribMsg[0] != '\0') {
            float fs = 15.5f * s;
            float rw = fmaxf(340.0f * s, WuxiaUI_MeasureText(ribMsg, fs) + 72.0f * s);
            if (rw > (float)sw - 360.0f * s) rw = (float)sw - 360.0f * s;
            float ry = ctx->safeRect.y + (bossBarShown ? 50.0f : 8.0f) * s;
            Rectangle rr = { (float)sw * 0.5f - rw * 0.5f, ry, rw, 30.0f * s };
            WuxiaUI_DrawRibbon(rr, ribCol);
            WuxiaUI_DrawTextCentered(ribMsg, rr, fs, (ribCol.r == WUXIA_CRIMSON.r) ? WUXIA_CRIMSON : WUXIA_GOLD_BRIGHT);
        }
        if (s_playerRespawnTimer > 0.0f) {
            WuxiaUI_DrawTextCentered(TextFormat("HỒI SINH SAU %.1fs...", 5.0f - s_playerRespawnTimer),
                                     (Rectangle){ 0, sh * 0.5f - 24.0f * s, (float)sw, 36.0f * s }, 26.0f * s, WUXIA_GOLD_BRIGHT);
        }
    }

    if (s_mode == GAME_MODE_TEAM_BATTLE)
    {
        int ally = GameRules_CountAliveHeroes(TEAM_ALLY);
        int enemy = GameRules_CountAliveHeroes(TEAM_ENEMY);
        const char *score = TextFormat("THANH LONG  %d — %d  BẠCH HỔ", ally, enemy);
        WuxiaUI_DrawRibbon((Rectangle){ sw * 0.5f - 170.0f, ctx->safeRect.y, 340.0f, 34.0f }, WUXIA_GOLD);
        WuxiaUI_DrawTextCentered(score, (Rectangle){ sw * 0.5f - 170.0f, ctx->safeRect.y, 340.0f, 34.0f },
                                 19.0f, WUXIA_TEXT_PRIMARY);
    }

    if (s_mode != GAME_MODE_EXPLORE && Net_GetMode() == NET_MODE_HOST && !Net_IsPeerConnected() && s_onlineCode[0] != '\0')
    {
        const char *t = TextFormat("MÃ PHÒNG: %s", s_onlineCode);
        float bw = fmaxf(270.0f, WuxiaUI_MeasureText(t, 20.0f) + 48.0f);
        Rectangle mp = { sw * 0.5f - bw * 0.5f, ctx->safeRect.y + 2.0f, bw, 52.0f };
        WuxiaUI_DrawPanel(mp, WUXIA_GOLD, true);
        WuxiaUI_DrawTextCentered(t, (Rectangle){ mp.x, mp.y + 6.0f, mp.width, 24.0f }, 20.0f, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawTextCentered("Đang chờ đồng đạo vào phòng...",
                                 (Rectangle){ mp.x, mp.y + 30.0f, mp.width, 16.0f }, 12.0f, WUXIA_TEXT_MUTED);
    }
    else if (Net_GetMode() == NET_MODE_CLIENT && Net_GetLocalHeroAgentId() < 0)
    {
        WuxiaUI_DrawTextCentered("Đang kết nối đến Chủ Phòng...",
                                 (Rectangle){ 0, 24.0f, (float)sw, 28.0f }, 18.0f, WUXIA_GOLD_BRIGHT);
    }

    // --- 5. OPEN WORLD HUD (Left 3x3 Toolbox, Interact Prompt, NPC Dialogs) ---
    if (s_mode == GAME_MODE_EXPLORE && s_exploreRealm >= 0 && s_exploreRealm <= 4 &&
        s_state == GAME_FIGHTING && !drawLandscape)
    {
        OW_DrawHUD(player, s_hudCamera);
    }

    // --- 6. TOP-RIGHT: Minimalist WWM Medallion Strip + Subtle Sub-line ---
    static float s_hudFrameMsAvg = 16.6f;
    const float curMs = GetFrameTime() * 1000.0f;
    if (curMs > 0.1f && curMs < 250.0f)
        s_hudFrameMsAvg += (curMs - s_hudFrameMsAvg) * 0.08f;
    if (s_state == GAME_FIGHTING && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() && !owModalBlocked && !landscapeOpen)
    {
        if (IsKeyPressed(KEY_F4))
        {
            GameScreen_CycleTargetFPS();
        }

        float medR = 16.0f * s;
        float stepX = 50.0f * s;
        float cx = (float)sw - 18.0f * s - medR;
        float cy = ctx->safeRect.y + medR + 2.0f * s;

        WuxiaMedallionSpec meds[5];
        int medActions[5];
        int medCount = 0;
        meds[medCount] = (WuxiaMedallionSpec){
            .center = { cx, cy }, .radius = medR, .icon = WUXIA_ICON_CLOSE,
            .label = "Menu", .hotkey = touchHud ? NULL : "ESC", .accent = WUXIA_CRIMSON, .active = false
        };
        medActions[medCount++] = 0;
        cx -= stepX;

        meds[medCount] = (WuxiaMedallionSpec){
            .center = { cx, cy }, .radius = medR, .icon = WUXIA_ICON_GEAR,
            .label = "Đồ Họa", .hotkey = NULL, .accent = WUXIA_GOLD, .active = UI_Settings_IsOpen()
        };
        medActions[medCount++] = 1;
        cx -= stepX;

        if (s_mode == GAME_MODE_EXPLORE) {
            meds[medCount] = (WuxiaMedallionSpec){
                .center = { cx, cy }, .radius = medR, .icon = WUXIA_ICON_SPARK_EVENT,
                .label = "Kỳ Ngộ", .hotkey = touchHud ? NULL : "O", .accent = WUXIA_GOLD, .active = OWSandbox_IsPanelOpen()
            };
            medActions[medCount++] = 2;
            cx -= stepX;

            meds[medCount] = (WuxiaMedallionSpec){
                .center = { cx, cy }, .radius = medR, .icon = WUXIA_ICON_BAG,
                .label = "Tủ Đồ", .hotkey = touchHud ? NULL : "B", .accent = WUXIA_AZURE, .active = false
            };
            medActions[medCount++] = 3;
            cx -= stepX;
        }

        meds[medCount] = (WuxiaMedallionSpec){
            .center = { cx, cy }, .radius = medR, .icon = WUXIA_ICON_SCROLL,
            .label = "Võ Học", .hotkey = touchHud ? NULL : "TAB", .accent = WUXIA_GOLD, .active = false
        };
        medActions[medCount++] = 4;

        int medClicked = WuxiaUI_DrawMedallionBatch(meds, medCount);
        if (medClicked >= 0) {
            switch (medActions[medClicked]) {
                case 0: s_pauseMenuOpen = true; break;
                case 1: UI_Settings_Open(); break;
                case 2: OWSandbox_TogglePanel(); break;
                case 3: UI_Wardrobe_Open(Wardrobe_GetGlobalPlayer(), Wardrobe_GetGlobalModularInstance()); break;
                case 4:
                    if (s_mode == GAME_MODE_EXPLORE) UI_Hub_OpenModal(0);
                    else UI_ToggleLoadout();
                    break;
            }
        }

        // Single clean sub-line below medallions: optional Room Code chip + subtle FPS/ping
        float subY = ctx->safeRect.y + 50.0f * s;
        float rightEdge = (float)sw - 18.0f * s;
        if (OW_IsTelemetryVisible()) {
            int pingMs = Net_GetPingMs();
            const char *teleTxt = (Net_GetMode() == NET_MODE_OFF)
                ? TextFormat("%d FPS · %.1f ms", GetFPS(), s_hudFrameMsAvg)
                : TextFormat("%d FPS · %d ms", GetFPS(), pingMs);
            float tw = WuxiaUI_MeasureText(teleTxt, 10.5f * s);
            WuxiaUI_DrawTextRight(teleTxt, rightEdge, subY + 2.0f * s, 10.5f * s,
                                  ColorAlpha((s_hudFrameMsAvg <= 18.0f) ? WUXIA_JADE : WUXIA_GOLD_BRIGHT, 0.85f));
            rightEdge -= (tw + 10.0f * s);
        }
        if (s_mode == GAME_MODE_EXPLORE && Net_GetMode() == NET_MODE_HOST &&
            !Net_IsPeerConnected() && s_onlineCode[0] != '\0') {
            const char *rcTxt = TextFormat("Phòng: %s", s_onlineCode);
            float rcW = WuxiaUI_MeasureText(rcTxt, 10.5f * s) + 14.0f * s;
            WuxiaUI_DrawTagChip((Rectangle){ rightEdge - rcW, subY, rcW, 17.0f * s },
                                rcTxt, WUXIA_GOLD_DIM, false);
        }

        // Developer mode (open world only): học hết mọi võ học để dễ test.
        // Click chip or press [F9] — same underlying flag as the F12 dev
        // drawer's "Unlock All" button (PlayerProfile_SetDevUnlockAll).
        if (s_mode == GAME_MODE_EXPLORE) {
            bool devAll = PlayerProfile_IsDevUnlockAll();
            const char *devLbl = touchHud
                ? (devAll ? "DEV Học Hết Skill: BẬT" : "DEV Học Hết Skill: TẮT")
                : (devAll ? "DEV Học Hết Skill: BẬT [F9]" : "DEV Học Hết Skill: TẮT [F9]");
            float devW = WuxiaUI_MeasureText(devLbl, 10.5f * s) + 14.0f * s;
            if (WuxiaUI_DrawTagChip((Rectangle){ rightEdge - devW, subY + 22.0f * s, devW, 17.0f * s },
                                    devLbl, devAll ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_MUTED, devAll)) {
                GameScreen_ToggleDevUnlockAll((PlayerEntity *)player);
            }
            if (devAll && !s_benchmarkReplay &&
                WuxiaUI_DrawTagChip((Rectangle){rightEdge - 92.0f * s, subY + 45.0f * s, 92.0f * s, 22.0f * s},
                                    "Cảnh quan", WUXIA_JADE, false))
                s_landscapeEditor.open = true;
        }
    }

    if (drawLandscape)
        GameScreen_DrawLandscapeEditor(ctx, s_hudFrameMsAvg);

    // --- 7. CENTER STATE OVERLAYS ---
    if (s_state == GAME_ARENA_INTRO)
    {
        const char *t = (s_mode == GAME_MODE_EXPLORE) ? ExploreRealmTitle(s_exploreRealm)
                      : (s_mode == GAME_MODE_PVP_ESCORT_1V1 || s_mode == GAME_MODE_PVP_ESCORT_2V2) ? "SONG LINH HỘ PHÁP"
                      : (s_mode == GAME_MODE_TEAM_BATTLE) ? "SONG ĐẤU"
                      : "HẮC DIỆN TÔN GIẢ";
        Rectangle ir = { sw * 0.5f - 290.0f, sh * 0.5f - 78.0f, 580.0f, 68.0f };
        WuxiaUI_DrawRibbon(ir, WUXIA_GOLD);
        WuxiaUI_DrawTextTitleCentered(t, ir, 36.0f, WUXIA_GOLD_BRIGHT);
    }
    else if (s_state == GAME_VICTORY)
    {
        Rectangle vr = { sw * 0.5f - 250.0f, sh * 0.5f - 84.0f, 500.0f, 92.0f };
        WuxiaUI_DrawRibbon(vr, WUXIA_GOLD);
        WuxiaUI_DrawTextTitleCentered("CHIẾN THẮNG", (Rectangle){ vr.x, vr.y + 8.0f, vr.width, 50.0f }, 42.0f, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawTextCentered("Nhấn ENTER để tiếp tục",
                                 (Rectangle){ 0, vr.y + 60.0f, (float)sw, 24.0f }, 14.5f, WUXIA_PARCHMENT);
    }
    else if (s_state == GAME_DEFEAT)
    {
        Rectangle dr = { sw * 0.5f - 250.0f, sh * 0.5f - 84.0f, 500.0f, 92.0f };
        WuxiaUI_DrawRibbon(dr, WUXIA_CRIMSON);
        WuxiaUI_DrawTextTitleCentered("THẤT BẠI", (Rectangle){ dr.x, dr.y + 8.0f, dr.width, 50.0f }, 42.0f, WUXIA_CRIMSON);
        WuxiaUI_DrawTextCentered("Nhấn ENTER để quay lại",
                                 (Rectangle){ 0, dr.y + 60.0f, (float)sw, 24.0f }, 14.5f, WUXIA_PARCHMENT);
    }

    EndMode2D();
    EndBlendMode();

    if (s_state == GAME_FIGHTING && !UI_IsLoadoutOpen() && !UI_Hub_IsModalOpen() && !owModalBlocked && !landscapeOpen)
    {
        UITouchSkillSlot touchSlots[7];
        BuildGameTouchSlots(player, touchSlots);
        UI_DrawTouchCombat(touchSlots, &s_gameTouchInput);
    }
    if (UI_Hub_IsModalOpen())
    {
        UI_Hub_UpdateDrawModal();
        if (!UI_Hub_IsModalOpen())
        {
            EquipDefaultLoadout(player->agentId);
            ApplyModeBalanceToPlayer(player->agentId);
        }
    }

    // Compact In-Game System / Pause Overlay (ESC)
    if (s_pauseMenuOpen && !UI_Settings_IsOpen())
    {
        WuxiaUI_BeginFrame(touchHud);
        const WuxiaUIContext *pctx = WuxiaUI_GetContext();
        float ps = pctx->scale;
        DrawRectangle(0, 0, sw, sh, ColorAlpha(WUXIA_INK_VOID, 0.58f));
        float pw = fminf(370.0f * ps, (float)sw - 36.0f);
        float ph = 286.0f * ps;
        Rectangle box = { (float)sw * 0.5f - pw * 0.5f, (float)sh * 0.5f - ph * 0.5f, pw, ph };
        WuxiaUI_DrawPanelAlpha(box, WUXIA_GOLD, true, 0.94f);

        float px = box.x + 22.0f * ps;
        float pdw = box.width - 44.0f * ps;
        WuxiaUI_DrawInkSeal((Vector2){ px + 15.0f * ps, box.y + 30.0f * ps }, 14.0f * ps, "TẠM\nDỪNG", WUXIA_CRIMSON);
        WuxiaUI_DrawTextTitle("HỆ THỐNG", px + 40.0f * ps, box.y + 15.0f * ps, 22.0f * ps, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawSpecularRule(px, box.y + 54.0f * ps, pdw, WUXIA_GOLD, true);

        float py = box.y + 68.0f * ps;
        if (WuxiaUI_DrawMenuRow((Rectangle){ px, py, pdw, 56.0f * ps },
                                WUXIA_ICON_COMPASS, "Tiếp Tục Hành Trình",
                                "Quay lại trận đấu hiện tại",
                                pctx->isTouchMode ? NULL : "ESC", WUXIA_JADE, true, false)) {
            s_pauseMenuOpen = false;
        }
        py += 66.0f * ps;
        if (WuxiaUI_DrawMenuRow((Rectangle){ px, py, pdw, 56.0f * ps },
                                WUXIA_ICON_GEAR, "Cài Đặt Đồ Họa",
                                "Chỉnh mức chất lượng, FPS, ánh sáng & hậu kỳ",
                                NULL, WUXIA_GOLD, false, false)) {
            s_pauseMenuOpen = false;
            UI_Settings_Open();
        }
        py += 66.0f * ps;
        if (WuxiaUI_DrawMenuRow((Rectangle){ px, py, pdw, 56.0f * ps },
                                WUXIA_ICON_CLOSE, "Về Màn Hình Chính",
                                "Thoát khỏi bản đồ / trận hiện tại",
                                NULL, WUXIA_CRIMSON, false, false)) {
            s_pauseMenuOpen = false;
            s_backToMenu = true;
            ResetMatch((PlayerEntity *)player);
        }
    }

    // Chapter 1 Completion Epilogue & MOBA Unlock Ceremony Overlay
    if (s_ch1EpilogueOpen)
    {
        DrawRectangle(0, 0, sw, sh, (Color){ 6, 8, 13, 224 });
        float pw = fminf(700.0f * s, (float)sw - 40.0f);
        float ph = fminf(470.0f * s, (float)sh - 40.0f);
        Rectangle epBox = { (float)sw * 0.5f - pw * 0.5f, (float)sh * 0.5f - ph * 0.5f, pw, ph };
        WuxiaUI_DrawPanel(epBox, WUXIA_GOLD_BRIGHT, true);

        WuxiaUI_DrawInkSeal((Vector2){ epBox.x + 54.0f * s, epBox.y + 54.0f * s }, 28.0f * s,
                            "CHƯƠNG\nI", WUXIA_CRIMSON);
        WuxiaUI_DrawText("QUYỂN I · MỘC LINH KHỞI SINH", epBox.x + 96.0f * s, epBox.y + 28.0f * s,
                         12.5f * s, WUXIA_GOLD);
        WuxiaUI_DrawTextTitle("KHỞI HÀNH TỚI CỔ LOA", epBox.x + 96.0f * s, epBox.y + 46.0f * s,
                              28.0f * s, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawSpecularRule(epBox.x + 24.0f * s, epBox.y + 92.0f * s, epBox.width - 48.0f * s,
                                 WUXIA_GOLD, true);

        const char *summary = TextFormat(
            "Từ một kẻ làm thuê bên lò bánh gai làng Bãi Dâu, %s đã đi qua 14 hồi đầy biến cố: "
            "giữ lời với bà Hến và ông Bường, lắng nghe Mộc Âm, khoác bộ Lam Sơn Bố Y và lĩnh ngộ "
            "Ngũ Hành Quyền sơ cấp.\n\n"
            "Tiểu Linh đã nếm được vị mặn đầu tiên. A Mây hẹn gặp lại nơi ba vòng thành đất Cổ Loa.",
            PlayerProfile_GetDisplayName());
        WuxiaUI_DrawTextWrapped(summary,
                                (Rectangle){ epBox.x + 32.0f * s, epBox.y + 112.0f * s,
                                             epBox.width - 64.0f * s, 128.0f * s },
                                14.0f * s, WUXIA_TEXT_PRIMARY, 5.0f);

        Rectangle unlockBand = { epBox.x + 28.0f * s, epBox.y + 258.0f * s,
                                 epBox.width - 56.0f * s, 76.0f * s };
        DrawRectangleRec(unlockBand, (Color){ 24, 34, 32, 238 });
        DrawRectangleLinesEx(unlockBand, 1.8f, WUXIA_JADE);
        WuxiaUI_DrawTextCentered("✦ ĐÃ MỞ KHÓA CHẾ ĐỘ MOBA ✦",
                                 (Rectangle){ unlockBand.x, unlockBand.y + 10.0f * s, unlockBand.width, 24.0f * s },
                                 16.5f * s, WUXIA_GOLD_BRIGHT);
        WuxiaUI_DrawTextCentered("SONG LINH HỘ PHÁP (1v1 · 2v2 · ONLINE EOS)",
                                 (Rectangle){ unlockBand.x, unlockBand.y + 38.0f * s, unlockBand.width, 24.0f * s },
                                 14.0f * s, WUXIA_JADE);

        float by = epBox.y + epBox.height - 76.0f * s;
        float bw = (epBox.width - 72.0f * s) / 3.0f;
        if (WuxiaUI_DrawButton((Rectangle){ epBox.x + 24.0f * s, by, bw, 46.0f * s },
                               "Thử MOBA 1v1", WUXIA_GOLD_BRIGHT, true, 14.0f * s)) {
            s_ch1EpilogueOpen = false;
            GameScreen_SetMode(GAME_MODE_PVP_ESCORT_1V1);
            GameScreen_Init((PlayerEntity *)player);
        }
        if (WuxiaUI_DrawButton((Rectangle){ epBox.x + 36.0f * s + bw, by, bw, 46.0f * s },
                               "Du Ngoạn Tiếp", WUXIA_JADE, false, 14.0f * s)) {
            s_ch1EpilogueOpen = false;
        }
        if (WuxiaUI_DrawButton((Rectangle){ epBox.x + 48.0f * s + bw * 2.0f, by, bw, 46.0f * s },
                               "Về Màn Hình Chính", WUXIA_AZURE, false, 13.5f * s)) {
            s_ch1EpilogueOpen = false;
            s_backToMenu = true;
        }
    }
}

bool GameScreen_RequestedBackToMenu(void)
{
    bool req = s_backToMenu;
    s_backToMenu = false;
    if (req) GameScreen_ResetLandscapeEditor();
    return req;
}

void GameScreen_SetOnlineCode(const char *code)
{
    if (code == NULL)
    {
        s_onlineCode[0] = '\0';
        return;
    }
    strncpy(s_onlineCode, code, sizeof(s_onlineCode) - 1);
    s_onlineCode[sizeof(s_onlineCode) - 1] = '\0';
}

void GameScreen_OnBotCast(int agentId, int skillIndex, Vector3 aim)
{
    if (agentId < 0 || agentId >= MAX_AGENTS)
        return;
    if (!s_remoteAnimInit[agentId])
    {
        CharacterModel_ResetState(&s_remoteAnim[agentId]);
        s_remoteAnimInit[agentId] = true;
    }
    const Agent *ca = Entity_GetAgent(agentId);
    if (ca)
    {
        float dx = aim.x - ca->position.x;
        float dz = aim.z - ca->position.z;
        if (dx * dx + dz * dz > 0.001f)
            s_remoteYaw[agentId] = atan2f(dx, dz);
    }
    bool hasSword = !HanBangChuongPhap_IsActive(agentId) && s_remoteModularInit[agentId] &&
                    ModularInstance_HasWeapon(&s_remoteModular[agentId]);
    if (skillIndex >= 250 && skillIndex <= 252)
    {
        int bType = skillIndex - 250;
        CharacterAnimSlot meleeSlot;
        if (hasSword)
        {
            meleeSlot = (bType == 2) ? CHAR_ANIM_SWORD_THRUST : CHAR_ANIM_SWORD_SLASH;
        }
        else
        {
            meleeSlot = (bType == 0) ? CHAR_ANIM_PUNCH
                      : (bType == 1) ? CHAR_ANIM_KICK
                                     : CHAR_ANIM_PALM;
        }
        float swingSecs = Entity_GetBasicAttackSeconds((BasicAttackType)bType);
        CharacterModel_TriggerAttackTimed(&s_remoteAnim[agentId], meleeSlot, swingSecs);
    }
    else
    {
        CharacterModel_Trigger(&s_remoteAnim[agentId], hasSword ? CHAR_ANIM_SWORD_CAST : CHAR_ANIM_CAST);
    }
}

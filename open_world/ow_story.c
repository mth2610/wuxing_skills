// open_world/ow_story.c
#include "open_world/ow_story.h"
#include "open_world/ow_cultivation.h"
#include "open_world/ow_loot.h"
#include "open_world/ow_npc.h"
#include "open_world/ow_world.h"
#include "ai/ai.h"
#include "boss/boss_system.h"
#include "character/player_profile.h"
#include "entities/entities.h"
#include "game/bai_dau_episode.h"
#include "maps/map_manager.h"
#include "net/net_transport.h"
#include "skills/skill_manager.h"
#include "skills/vo_hoc/vo_hoc_codex.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "raymath.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_STORY_ENCOUNTER_AGENTS 8

static int          s_realmId = 1;
static float        s_worldScaleXZ = 1.0f;
static OWSteleDef   s_steles[OW_MAX_STELES];
static int          s_steleCount = 0;
static Vector3      s_waystonePos = { 0 };
static bool         s_hasWaystone = false;
static float        s_clock = 0.0f;

// Story encounter state
static bool         s_encActive = false;
static int          s_encQuestId = -1;
static int          s_encAgentIds[MAX_STORY_ENCOUNTER_AGENTS];
static int          s_encAgentCount = 0;
static bool         s_bossSpawnedForQuest = false;

// Dialogue runner state
static bool              s_dlgOpen = false;
static const StoryDialogueLine *s_dlgLines = NULL;
static int               s_dlgLineCount = 0;
static int               s_dlgIndex = 0;
static float             s_dlgReveal = 0.0f;
static bool              s_dlgIsQuestComplete = false;
static int               s_dlgCompleteQuestId = -1;
static bool              s_dlgIsStele = false;
static StoryDialogueLine s_singleLineBuf = { 0 };
static char              s_rewardPreviewBuf[160] = { 0 };

// Title card & Fast Travel state
static char  s_cardAct[64] = { 0 };
static char  s_cardTitle[96] = { 0 };
static float s_cardTimer = 0.0f;
static float s_cardDuration = 4.0f;

static bool  s_travelMenuOpen = false;
static bool  s_travelReqPending = false;
static int   s_travelReqRealm = 1;

static float DistXZ(Vector3 a, Vector3 b) {
    float dx = a.x - b.x;
    float dz = a.z - b.z;
    return sqrtf(dx * dx + dz * dz);
}

static Vector3 ScalePos(Vector3 base) {
    Vector3 p = { base.x * s_worldScaleXZ, 0.0f, base.z * s_worldScaleXZ };
    p.y = MapManager_GetGroundHeightAt(p.x, p.z);
    return p;
}

static void ClearStoryEncounter(void) {
    for (int i = 0; i < s_encAgentCount; i++) {
        if (s_encAgentIds[i] >= 0 && Entity_GetAgent(s_encAgentIds[i])) {
            Entity_ApplyDamage(s_encAgentIds[i], 1e9f, (Vector3){ 0 });
        }
    }
    s_encAgentCount = 0;
    s_encActive = false;
    s_encQuestId = -1;
    s_bossSpawnedForQuest = false;
}

void OWStory_ShowTitleCard(const char *actLabel, const char *title, float durationSec) {
    snprintf(s_cardAct, sizeof(s_cardAct), "%s", actLabel ? actLabel : "");
    snprintf(s_cardTitle, sizeof(s_cardTitle), "%s", title ? title : "");
    s_cardDuration = (durationSec > 1.0f) ? durationSec : 4.0f;
    s_cardTimer = s_cardDuration;
}

bool OWStory_GetTitleCard(const char **outAct, const char **outTitle, float *outAlpha) {
    if (s_cardTimer <= 0.0f) return false;
    float elapsed = s_cardDuration - s_cardTimer;
    float a = 1.0f;
    if (elapsed < 0.6f) a = elapsed / 0.6f;
    else if (s_cardTimer < 0.9f) a = s_cardTimer / 0.9f;
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    if (outAct) *outAct = s_cardAct;
    if (outTitle) *outTitle = s_cardTitle;
    if (outAlpha) *outAlpha = a;
    return true;
}

static const StoryQuestDef *GetCampaignQuest(void) {
    if (BaiDauEpisode_IsActive()) return NULL;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    return OWStoryData_GetQuest(p->currentStoryQuestId);
}

const StoryQuestDef *OWStory_GetActiveQuest(void) {
    if (BaiDauEpisode_IsActive()) {
        static StoryQuestDef quest;
        if (!BaiDauEpisode_GetOpenWorldQuest(&quest)) return NULL;
        quest.realmId = s_realmId;
        return &quest;
    }
    return GetCampaignQuest();
}

static void CompleteQuest(const StoryQuestDef *q, Vector3 feedbackPos) {
    if (!q) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (p->currentStoryQuestId != q->questId) return;

    if (q->rewardGold > 0) p->gold += q->rewardGold;
    if (q->rewardQi > 0u) OWCultivation_AddQi(q->rewardQi, feedbackPos, true);
    if (q->rewardSkill1 && q->rewardSkill1[0]) {
        bool isNew = PlayerProfile_UnlockSkillByName(q->rewardSkill1, true);
        const VoHocSkillDef *def = VoHoc_FindByName(q->rewardSkill1);
        if (isNew) {
            OW_SetBanner(TextFormat("LĨNH NGỘ VÕ HỌC MỚI: %s!", def ? def->displayName : q->rewardSkill1), 4.2f);
        }
    }
    if (q->rewardSkill2 && q->rewardSkill2[0]) {
        PlayerProfile_UnlockSkillByName(q->rewardSkill2, true);
    }
    if (q->rewardTamPhapId >= 0) {
        if (PlayerProfile_UnlockTamPhap(q->rewardTamPhapId)) {
            const TamPhapDef *tp = OWCultivation_GetTamPhapDef(q->rewardTamPhapId);
            OW_SetBanner(TextFormat("LĨNH NGỘ NỘI CÔNG TÂM PHÁP: %s!", tp ? tp->nameVN : "Tâm Pháp"), 4.2f);
        }
    }
    if (q->rewardScrollSet > 0 && q->rewardScrollSet < PROFILE_MAX_SETS) {
        p->setScrolls[q->rewardScrollSet] += 1;
    }
    if (q->rewardLoreId >= 0) {
        PlayerProfile_UnlockLore(q->rewardLoreId);
    }
    if (q->rewardStoryFlag >= 0) {
        PlayerProfile_SetStoryFlag(q->rewardStoryFlag);
    }

    int prevAct = q->actNumber;
    p->currentStoryQuestId = q->questId + 1;
    p->storyObjectiveProgress = 0;
    PlayerProfile_SaveGlobal();

    ClearStoryEncounter();
    OW_TriggerGuidingWind();

    const StoryQuestDef *nextQ = OWStoryData_GetQuest(p->currentStoryQuestId);
    if (nextQ) {
        if (nextQ->actNumber != prevAct) {
            OWStory_ShowTitleCard(nextQ->actTitleVN, nextQ->titleVN, 4.5f);
        } else {
            OW_SetBanner(TextFormat("NHIỆM VỤ MỚI: %s", nextQ->titleVN), 3.6f);
        }
        // Check if new quest is already satisfied (e.g., player already has realm or stele)
        if (nextQ->objType == STORY_OBJ_BREAKTHROUGH && (int)p->cultivationRealm >= nextQ->targetCount) {
            CompleteQuest(nextQ, feedbackPos);
        } else if (nextQ->objType == STORY_OBJ_TRAVEL_REALM && s_realmId == nextQ->realmId) {
            CompleteQuest(nextQ, feedbackPos);
        } else if (nextQ->objType == STORY_OBJ_INSPECT_STELE &&
                   nextQ->targetPoiBit >= 0 && PlayerProfile_HasDiscoveredPoi(nextQ->targetPoiBit)) {
            CompleteQuest(nextQ, feedbackPos);
        }
    } else {
        OWStory_ShowTitleCard("KẾT THÚC CHÍNH TRUYỆN", "NGŨ HÀNH QUY NHẤT — TÔNG SƯ GIANG HỒ", 5.5f);
    }
}

static void OpenDialogueSequence(const StoryDialogueLine *lines, int count,
                                 bool completesQuest, int questId,
                                 bool isStele, const char *rewardPreview) {
    if (!lines || count <= 0) return;
    s_dlgOpen = true;
    s_dlgLines = lines;
    s_dlgLineCount = count;
    s_dlgIndex = 0;
    s_dlgReveal = 0.0f;
    s_dlgIsQuestComplete = completesQuest;
    s_dlgCompleteQuestId = questId;
    s_dlgIsStele = isStele;
    snprintf(s_rewardPreviewBuf, sizeof(s_rewardPreviewBuf), "%s", rewardPreview ? rewardPreview : "");
    if (lines[0].setStoryFlag >= 0) {
        PlayerProfile_SetStoryFlag(lines[0].setStoryFlag);
    }
}

static void SyncQuestEncounter(Vector3 playerPos) {
    if (Net_ClientDrivesWorld()) return;
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->realmId != s_realmId) {
        if (s_encActive) ClearStoryEncounter();
        return;
    }
    if (q->objType != STORY_OBJ_DEFEAT_ENCOUNTER && q->objType != STORY_OBJ_DEFEAT_BOSS) {
        if (s_encActive) ClearStoryEncounter();
        return;
    }
    if (s_encActive && s_encQuestId == q->questId) return;

    Vector3 center = ScalePos(q->targetPosBase);
    float triggerDist = (q->objType == STORY_OBJ_DEFEAT_BOSS) ? 38.0f : 32.0f;
    if (DistXZ(playerPos, center) > triggerDist) return;

    ClearStoryEncounter();
    s_encActive = true;
    s_encQuestId = q->questId;

    if (q->objType == STORY_OBJ_DEFEAT_ENCOUNTER) {
        int cnt = (q->spawnCount > 0) ? q->spawnCount : 3;
        if (cnt > MAX_STORY_ENCOUNTER_AGENTS) cnt = MAX_STORY_ENCOUNTER_AGENTS;
        for (int i = 0; i < cnt; i++) {
            float ang = (float)i * (2.0f * PI / (float)cnt);
            Vector3 sp = { center.x + cosf(ang) * 5.0f, 0.0f, center.z + sinf(ang) * 5.0f };
            sp.y = MapManager_GetGroundHeightAt(sp.x, sp.z);
            float hp = (q->actNumber <= 1) ? 52.0f : (70.0f + (float)q->actNumber * 28.0f);
            int id = Entity_SpawnAgent(sp, hp, q->spawnElement, TEAM_ENEMY, ARCH_MINION);
            if (id >= 0) s_encAgentIds[s_encAgentCount++] = id;
        }
        OW_SetBanner(TextFormat("BIẾN CỐ: %s — TIÊU DIỆT KẺ ĐỊCH!", q->titleVN), 3.6f);
    } else if (q->objType == STORY_OBJ_DEFEAT_BOSS) {
        if (!Boss_IsSlotAlive(0)) {
            const BossDef *bdef = (q->bossVariant == 1) ? &BOSS_MOC_LINH : &BOSS_HAC_DIEN_TON_GIA;
            Boss_SpawnSlot(0, bdef, center, TEAM_ENEMY);
            s_bossSpawnedForQuest = true;
            OWStory_ShowTitleCard("ĐẠI ĐỊCH XUẤT HIỆN",
                                  (q->bossVariant == 1) ? "MỘC LINH ĐẠI TINH" : "HẮC DIỆN TÔN GIẢ", 3.6f);
        }
    }
}

void OWStory_Init(const OWRealmDef *realm, bool spawnEncounters) {
    (void)spawnEncounters;
    ClearStoryEncounter();
    s_dlgOpen = false;
    s_travelMenuOpen = false;
    s_travelReqPending = false;
    s_clock = 0.0f;
    s_steleCount = 0;
    s_hasWaystone = false;

    if (!realm) return;
    s_realmId = realm->realmId;
    s_worldScaleXZ = realm->scaleWithMap ? MapManager_GetWorldScaleXZ() : 1.0f;
    if (BaiDauEpisode_IsActive()) {
        OWStory_ShowTitleCard("LAM KINH · BÃI DÂU", "Hồi thứ nhất · Người không có tên", 3.5f);
        return;
    }

    int sc = realm->steleCount;
    if (sc > OW_MAX_STELES) sc = OW_MAX_STELES;
    for (int i = 0; i < sc; i++) {
        s_steles[i] = realm->martialSteles[i];
        s_steles[i].pos.y = MapManager_GetGroundHeightAt(s_steles[i].pos.x, s_steles[i].pos.z);
    }
    s_steleCount = sc;

    if (realm->waystonePos.x != 0.0f || realm->waystonePos.z != 0.0f) {
        s_waystonePos = realm->waystonePos;
        s_waystonePos.y = MapManager_GetGroundHeightAt(s_waystonePos.x, s_waystonePos.z);
        s_hasWaystone = true;
    }

    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->lastRealmId = s_realmId;
    PlayerProfile_MarkDirty();

    const StoryQuestDef *q = GetCampaignQuest();
    if (q && q->questId == 0 && s_realmId == 1) {
        OWStory_ShowTitleCard("CHƯƠNG MỞ ĐẦU · BẠCH KHÊ THÔN", "KẺ VÔ DANH GIỮA CƠN PHONG BA", 4.6f);
    } else if (realm->realmNameVN) {
        OWStory_ShowTitleCard(realm->hubNameVN ? realm->hubNameVN : "NGŨ HÀNH GIANG HỒ",
                              realm->realmNameVN, 3.4f);
    }

    OWStory_OnEnteredRealm(s_realmId);
}

void OWStory_Update(PlayerEntity *player, float dt) {
    s_clock += dt;
    if (s_cardTimer > 0.0f) s_cardTimer = fmaxf(0.0f, s_cardTimer - dt);
    if (BaiDauEpisode_IsActive()) return;

    if (s_dlgOpen && s_dlgLines && s_dlgIndex < s_dlgLineCount) {
        const char *txt = s_dlgLines[s_dlgIndex].text;
        float maxC = txt ? (float)strlen(txt) : 0.0f;
        s_dlgReveal = fminf(maxC, s_dlgReveal + dt * 78.0f);
    }

    if (!player) return;
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return;

    SyncQuestEncounter(pa->position);

    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->realmId != s_realmId) return;

    if (q->objType == STORY_OBJ_DEFEAT_ENCOUNTER && s_encActive && s_encQuestId == q->questId) {
        int alive = 0;
        for (int i = 0; i < s_encAgentCount; i++) {
            if (s_encAgentIds[i] >= 0 && Entity_GetAgent(s_encAgentIds[i])) alive++;
        }
        int cleared = s_encAgentCount - alive;
        PlayerProfile *p = PlayerProfile_GetGlobal();
        if (cleared > p->storyObjectiveProgress) {
            p->storyObjectiveProgress = cleared;
        }
        if (s_encAgentCount > 0 && alive == 0) {
            CompleteQuest(q, pa->position);
        }
    } else if (q->objType == STORY_OBJ_DEFEAT_BOSS && s_bossSpawnedForQuest && s_encQuestId == q->questId) {
        if (!Boss_IsSlotAlive(0)) {
            s_bossSpawnedForQuest = false;
            CompleteQuest(q, pa->position);
        }
    }
}

void OWStory_Draw3D(const PlayerEntity *player, Camera3D cam) {
    (void)player;
    if (BaiDauEpisode_IsActive()) {
        Vector3 goal;
        if (BaiDauEpisode_GetOpenWorldGuide(&goal) && DistXZ(goal, cam.position) < 40.0f) {
            DrawCircle3D((Vector3){ goal.x, goal.y + 0.14f, goal.z }, 0.66f,
                         (Vector3){ 1, 0, 0 }, 90.0f, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.73f));
        }
        return;
    }
    // Draw subtle elemental aura rings around undiscovered Martial Steles & Dịch Trạm
    for (int i = 0; i < s_steleCount; i++) {
        Vector3 sp = s_steles[i].pos;
        float dx = sp.x - cam.position.x, dz = sp.z - cam.position.z;
        if (dx * dx + dz * dz > 110.0f * 110.0f) continue;
        bool known = (s_steles[i].poiBit >= 0) && PlayerProfile_HasDiscoveredPoi(s_steles[i].poiBit);
        Color c = known ? ColorAlpha(WUXIA_JADE, 0.35f) : ColorAlpha(WUXIA_GOLD_BRIGHT, 0.72f);
        float pulse = known ? 0.0f : (0.18f * sinf(s_clock * 3.0f + (float)i));
        DrawCircle3D((Vector3){ sp.x, sp.y + 0.16f + pulse, sp.z }, 1.65f,
                     (Vector3){ 1, 0, 0 }, 90.0f, c);
    }

    if (s_hasWaystone) {
        bool open = PlayerProfile_HasStoryFlag(SFLAG_FAST_TRAVEL_OPEN) || PlayerProfile_IsDevUnlockAll();
        Color wc = open ? ColorAlpha(WUXIA_AZURE, 0.75f) : ColorAlpha(WUXIA_TEXT_MUTED, 0.30f);
        DrawCircle3D((Vector3){ s_waystonePos.x, s_waystonePos.y + 0.14f, s_waystonePos.z },
                     1.9f, (Vector3){ 1, 0, 0 }, 90.0f, wc);
    }
}

void OWStory_DrawHUD(const PlayerEntity *player, Camera3D cam) {
    (void)player;
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));

    for (int i = 0; i < s_steleCount; i++) {
        Vector3 lp = { s_steles[i].pos.x, s_steles[i].pos.y + 2.6f, s_steles[i].pos.z };
        Vector3 toS = Vector3Subtract(lp, cam.position);
        if (Vector3LengthSqr(toS) > 55.0f * 55.0f || Vector3DotProduct(camFwd, toS) <= 0.0f) continue;
        Vector2 sp = GetWorldToScreen(lp, cam);
        if (WuxiaUI_IsPointInHudExclusion(sp)) continue;
        bool known = (s_steles[i].poiBit >= 0) && PlayerProfile_HasDiscoveredPoi(s_steles[i].poiBit);
        const char *tag = known ? "Cổ Bi (Đã Ngộ Đạo)" : (s_steles[i].titleVN ? s_steles[i].titleVN : "Cổ Bi Võ Học [F]");
        float fs = 11.5f * s;
        float tw = WuxiaUI_MeasureText(tag, fs);
        Rectangle r = { sp.x - tw * 0.5f - 8.0f * s, sp.y - 9.0f * s, tw + 16.0f * s, 18.0f * s };
        DrawRectangleRec(r, (Color){ 14, 18, 22, 182 });
        DrawLineEx((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width, r.y }, 1.2f,
                   known ? ColorAlpha(WUXIA_JADE, 0.65f) : ColorAlpha(WUXIA_GOLD_BRIGHT, 0.85f));
        WuxiaUI_DrawTextCentered(tag, r, fs, known ? WUXIA_JADE : WUXIA_GOLD_BRIGHT);
    }

    if (s_hasWaystone) {
        Vector3 wp = { s_waystonePos.x, s_waystonePos.y + 2.5f, s_waystonePos.z };
        Vector3 toW = Vector3Subtract(wp, cam.position);
        if (Vector3LengthSqr(toW) <= 55.0f * 55.0f && Vector3DotProduct(camFwd, toW) > 0.0f) {
            Vector2 sp = GetWorldToScreen(wp, cam);
            if (!WuxiaUI_IsPointInHudExclusion(sp)) {
                const char *wtag = "Dịch Trạm Ngũ Hành [F]";
                float fs = 11.5f * s;
                float tw = WuxiaUI_MeasureText(wtag, fs);
                Rectangle r = { sp.x - tw * 0.5f - 8.0f * s, sp.y - 9.0f * s, tw + 16.0f * s, 18.0f * s };
                DrawRectangleRec(r, (Color){ 12, 18, 28, 185 });
                DrawLineEx((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width, r.y }, 1.2f, WUXIA_AZURE);
                WuxiaUI_DrawTextCentered(wtag, r, fs, WUXIA_AZURE);
            }
        }
    }
}

bool OWStory_IsDialogueOpen(void) {
    return BaiDauEpisode_IsActive() ? BaiDauEpisode_IsSceneActive() : s_dlgOpen;
}
bool OWStory_IsTravelMenuOpen(void) { return !BaiDauEpisode_IsActive() && s_travelMenuOpen; }
void OWStory_OpenTravelMenu(void) {
    if (!BaiDauEpisode_IsActive()) s_travelMenuOpen = true;
}
void OWStory_CloseTravelMenu(void) { s_travelMenuOpen = false; }

bool OWStory_GetWaystonePos(Vector3 *outPos) {
    if (!s_hasWaystone) return false;
    if (outPos) *outPos = s_waystonePos;
    return true;
}

bool OWStory_GetStelePosByPoi(int poiBit, Vector3 *outPos) {
    for (int i = 0; i < s_steleCount; i++) {
        if (s_steles[i].poiBit == poiBit) {
            if (outPos) *outPos = s_steles[i].pos;
            return true;
        }
    }
    return false;
}

int OWStory_GetCurrentRealmId(void) { return s_realmId; }

bool OWStory_GetGuideTarget(Vector3 playerPos, Vector3 *outPos) {
    if (BaiDauEpisode_IsActive()) return BaiDauEpisode_GetOpenWorldGuide(outPos);
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q) return false;

    // If active story quest is in a different realm, guide to Dịch Trạm!
    if (q->realmId != s_realmId) {
        if (s_hasWaystone && outPos) { *outPos = s_waystonePos; return true; }
        return false;
    }

    if (q->objType == STORY_OBJ_TALK_NPC && q->targetNpcId > 0) {
        Vector3 np = { 0 };
        if (OWNpc_GetNpcPosition(q->targetNpcId, &np)) {
            if (outPos) *outPos = np;
            return true;
        }
    }
    if (q->objType == STORY_OBJ_COLLECT_NODE) {
        Vector3 nodePos = { 0 };
        if (OWLoot_GetNearestAvailableNodePos(playerPos, &nodePos)) {
            if (outPos) *outPos = nodePos;
            return true;
        }
    }
    if (q->objType == STORY_OBJ_MEDITATE_QI || q->objType == STORY_OBJ_BREAKTHROUGH) {
        Vector3 lmPos = { 0 };
        if (OWCultivation_GetNearestLinhMachPos(playerPos, &lmPos, NULL)) {
            if (outPos) *outPos = lmPos;
            return true;
        }
    }
    if (q->objType == STORY_OBJ_INSPECT_STELE && q->targetPoiBit >= 0) {
        if (OWStory_GetStelePosByPoi(q->targetPoiBit, outPos)) return true;
    }
    if (q->targetPosBase.x != 0.0f || q->targetPosBase.z != 0.0f) {
        if (outPos) *outPos = ScalePos(q->targetPosBase);
        return true;
    }
    return false;
}

const char *OWStory_GetNearbyStelePrompt(Vector3 playerPos) {
    if (BaiDauEpisode_IsActive()) return BaiDauEpisode_GetOpenWorldPrompt(playerPos);
    if (s_hasWaystone && DistXZ(playerPos, s_waystonePos) <= 3.6f) {
        if (PlayerProfile_HasStoryFlag(SFLAG_FAST_TRAVEL_OPEN) || PlayerProfile_IsDevUnlockAll()) {
            return "[F] MỞ BẢN ĐỒ DỊCH TRẠM NGŨ HÀNH";
        }
        return "[F] DỊCH TRẠM BẠCH KHÊ (Mở sau biến cố đêm thôn)";
    }
    for (int i = 0; i < s_steleCount; i++) {
        if (DistXZ(playerPos, s_steles[i].pos) <= 3.5f) {
            bool known = (s_steles[i].poiBit >= 0) && PlayerProfile_HasDiscoveredPoi(s_steles[i].poiBit);
            return known
                ? TextFormat("[F] ĐỌC LẠI %s", s_steles[i].titleVN ? s_steles[i].titleVN : "CỔ BI")
                : TextFormat("[F] NGỘ ĐẠO TẠI %s!", s_steles[i].titleVN ? s_steles[i].titleVN : "CỔ BI VÕ HỌC");
        }
    }
    return NULL;
}

bool OWStory_HasNpcStoryMarker(int npcId, bool *outIsTurnIn) {
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->realmId != s_realmId) return false;
    if (q->objType == STORY_OBJ_TALK_NPC && q->targetNpcId == npcId) {
        if (outIsTurnIn) *outIsTurnIn = true;
        return true;
    }
    return false;
}

bool OWStory_TryInteractNpc(int npcId, const OWNpcSpawnDef *npcDef, PlayerEntity *player) {
    if (!player || BaiDauEpisode_IsActive()) return false;
    const StoryQuestDef *q = GetCampaignQuest();
    if (q && q->realmId == s_realmId && q->objType == STORY_OBJ_TALK_NPC && q->targetNpcId == npcId) {
        if (q->dialogueCount > 0) {
            char rew[160] = { 0 };
            if (q->rewardSkill1) {
                const VoHocSkillDef *sd = VoHoc_FindByName(q->rewardSkill1);
                snprintf(rew, sizeof(rew), "Truyền thụ: %s (+%u Chân Khí · +%d Vàng)",
                         sd ? sd->displayName : q->rewardSkill1, q->rewardQi, q->rewardGold);
            } else if (q->rewardTamPhapId >= 0) {
                const TamPhapDef *tp = OWCultivation_GetTamPhapDef(q->rewardTamPhapId);
                snprintf(rew, sizeof(rew), "Lĩnh ngộ Tâm Pháp: %s (+%u Chân Khí)",
                         tp ? tp->nameVN : "Tâm Pháp", q->rewardQi);
            } else if (q->rewardQi > 0u || q->rewardGold > 0) {
                snprintf(rew, sizeof(rew), "Phần thưởng: +%u Chân Khí · +%d Vàng", q->rewardQi, q->rewardGold);
            }
            OpenDialogueSequence(q->dialogue, q->dialogueCount, true, q->questId, false, rew);
            return true;
        }
        const Agent *pa = Entity_GetAgent(player->agentId);
        CompleteQuest(q, pa ? pa->position : (Vector3){ 0 });
        return true;
    }

    // Optional mentor teaching outside active main story step
    if (npcDef && npcDef->teachSkillName && npcDef->teachSkillName[0]) {
        int sIdx = Skill_GetIndexByName(npcDef->teachSkillName);
        if (sIdx >= 0 && !PlayerProfile_IsSkillUnlocked(sIdx)) {
            const PlayerProfile *prof = PlayerProfile_GetGlobal();
            const VoHocSkillDef *sd = VoHoc_FindByName(npcDef->teachSkillName);
            if ((int)prof->cultivationRealm >= npcDef->teachMinRealm) {
                PlayerProfile_UnlockSkillByName(npcDef->teachSkillName, true);
                PlayerProfile_SaveGlobal();
                s_singleLineBuf = (StoryDialogueLine){
                    .speakerName = npcDef->nameVN,
                    .speakerTitle = npcDef->titleVN,
                    .text = TextFormat("Căn cốt của ngươi đã đạt %s, đủ sức lĩnh hội chiêu [%s]! Hãy giữ lấy bí quyết này mà hành tẩu giang hồ.",
                                       OWCultivation_GetRealmName(npcDef->teachMinRealm),
                                       sd ? sd->displayName : npcDef->teachSkillName),
                    .choiceCount = 0,
                    .setStoryFlag = -1
                };
                OpenDialogueSequence(&s_singleLineBuf, 1, false, -1, false,
                                     TextFormat("Đã học Võ Học: %s!", sd ? sd->displayName : npcDef->teachSkillName));
                return true;
            }
        }
    }

    // Ambient dialogue line
    if (npcDef && npcDef->ambientLineVN && npcDef->ambientLineVN[0]) {
        s_singleLineBuf = (StoryDialogueLine){
            .speakerName = npcDef->nameVN,
            .speakerTitle = npcDef->titleVN,
            .text = npcDef->ambientLineVN,
            .choiceCount = 0,
            .setStoryFlag = -1
        };
        OpenDialogueSequence(&s_singleLineBuf, 1, false, -1, false, NULL);
        return true;
    }
    return false;
}

bool OWStory_TryInteractStele(PlayerEntity *player) {
    if (!player) return false;
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return false;
    if (BaiDauEpisode_IsActive()) return BaiDauEpisode_RequestOpenWorldInteract(pa->position);

    if (s_hasWaystone && DistXZ(pa->position, s_waystonePos) <= 3.6f) {
        if (PlayerProfile_HasStoryFlag(SFLAG_FAST_TRAVEL_OPEN) || PlayerProfile_IsDevUnlockAll()) {
            s_travelMenuOpen = true;
        } else {
            OW_SetBanner("HÃY HOÀN THÀNH CHƯƠNG MỞ ĐẦU TẠI BẠCH KHÊ THÔN ĐỂ MỞ DỊCH TRẠM!", 3.2f);
        }
        return true;
    }

    for (int i = 0; i < s_steleCount; i++) {
        if (DistXZ(pa->position, s_steles[i].pos) > 3.5f) continue;
        const OWSteleDef *st = &s_steles[i];
        bool firstTime = (st->poiBit < 0) || !PlayerProfile_HasDiscoveredPoi(st->poiBit);
        char rew[160] = { 0 };
        if (firstTime) {
            if (st->poiBit >= 0) PlayerProfile_MarkDiscoveredPoi(st->poiBit);
            if (st->grantQi > 0u) OWCultivation_AddQi(st->grantQi, st->pos, true);
            if (st->unlockSkillName && st->unlockSkillName[0]) {
                PlayerProfile_UnlockSkillByName(st->unlockSkillName, true);
                const VoHocSkillDef *sd = VoHoc_FindByName(st->unlockSkillName);
                snprintf(rew, sizeof(rew), "Lĩnh ngộ: %s (+%u Chân Khí)",
                         sd ? sd->displayName : st->unlockSkillName, st->grantQi);
            }
            if (st->unlockSkillName2 && st->unlockSkillName2[0]) {
                PlayerProfile_UnlockSkillByName(st->unlockSkillName2, true);
            }
            if (st->unlockTamPhapId >= 0) {
                PlayerProfile_UnlockTamPhap(st->unlockTamPhapId);
                const TamPhapDef *tp = OWCultivation_GetTamPhapDef(st->unlockTamPhapId);
                if (rew[0] == '\0') {
                    snprintf(rew, sizeof(rew), "Lĩnh ngộ Tâm Pháp: %s!", tp ? tp->nameVN : "Tâm Pháp");
                }
            }
            if (st->grantSetScroll > 0 && st->grantSetScroll < PROFILE_MAX_SETS) {
                PlayerProfile_GetGlobal()->setScrolls[st->grantSetScroll] += 1;
            }
            if (st->unlockLoreId >= 0) PlayerProfile_UnlockLore(st->unlockLoreId);
            PlayerProfile_SaveGlobal();

            const StoryQuestDef *q = GetCampaignQuest();
            if (q && q->objType == STORY_OBJ_INSPECT_STELE && q->targetPoiBit == st->poiBit) {
                CompleteQuest(q, st->pos);
            }
        }

        s_singleLineBuf = (StoryDialogueLine){
            .speakerName = st->titleVN ? st->titleVN : "Cổ Bi Võ Học",
            .speakerTitle = "Bia Đá Cổ Truyền Thừa",
            .text = st->inscriptionVN ? st->inscriptionVN : "Trên mặt bia khắc chi chít đồ hình vận kình Ngũ Hành...",
            .choiceCount = 0,
            .setStoryFlag = -1
        };
        OpenDialogueSequence(&s_singleLineBuf, 1, false, -1, true, firstTime ? rew : "Đã khắc ghi tâm pháp trên bia đá này.");
        return true;
    }
    return false;
}

void OWStory_OnDummyHit(void) {
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->realmId != s_realmId || q->objType != STORY_OBJ_HIT_DUMMY) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->storyObjectiveProgress++;
    if (p->storyObjectiveProgress >= q->targetCount) {
        CompleteQuest(q, (Vector3){ 0 });
    }
}

void OWStory_OnNodeHarvested(int count) {
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->realmId != s_realmId || q->objType != STORY_OBJ_COLLECT_NODE) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->storyObjectiveProgress += count;
    if (p->storyObjectiveProgress >= q->targetCount) {
        CompleteQuest(q, (Vector3){ 0 });
    }
}

void OWStory_OnMeditateQi(uint32_t currentQi, bool atLinhMach) {
    (void)atLinhMach;
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->objType != STORY_OBJ_MEDITATE_QI) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    p->storyObjectiveProgress = (int)currentQi;
    if ((int)currentQi >= q->targetCount) {
        CompleteQuest(q, (Vector3){ 0 });
    }
}

void OWStory_OnBreakthrough(int newRealm) {
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->objType != STORY_OBJ_BREAKTHROUGH) return;
    if (newRealm >= q->targetCount) {
        CompleteQuest(q, (Vector3){ 0 });
    }
}

void OWStory_OnBossDefeated(int bossVariant) {
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->realmId != s_realmId || q->objType != STORY_OBJ_DEFEAT_BOSS) return;
    if (q->bossVariant == bossVariant || bossVariant < 0) {
        s_bossSpawnedForQuest = false;
        CompleteQuest(q, (Vector3){ 0 });
    }
}

void OWStory_OnEnteredRealm(int realmId) {
    const StoryQuestDef *q = GetCampaignQuest();
    if (!q || q->objType != STORY_OBJ_TRAVEL_REALM) return;
    if (q->realmId == realmId) {
        CompleteQuest(q, (Vector3){ 0 });
    }
}

void OWStory_GetDialogueView(StoryDialogueView *outView) {
    if (!outView) return;
    memset(outView, 0, sizeof(*outView));
    if (BaiDauEpisode_IsActive()) {
        BaiDauEpisode_GetOpenWorldDialogue(outView);
        return;
    }
    if (!s_dlgOpen || !s_dlgLines || s_dlgIndex < 0 || s_dlgIndex >= s_dlgLineCount) return;
    const StoryDialogueLine *ln = &s_dlgLines[s_dlgIndex];
    outView->open = true;
    outView->speakerName = ln->speakerName;
    outView->speakerTitle = ln->speakerTitle;
    outView->fullText = ln->text;
    outView->revealChars = s_dlgReveal;
    outView->choiceCount = ln->choiceCount;
    for (int i = 0; i < ln->choiceCount && i < STORY_MAX_CHOICES; i++) {
        outView->choiceLabels[i] = ln->choiceLabels[i];
    }
    outView->isSteleInscription = s_dlgIsStele;
    outView->rewardPreview = (s_dlgIndex == s_dlgLineCount - 1) ? s_rewardPreviewBuf : NULL;
}

void OWStory_AdvanceDialogue(int choiceIndex) {
    if (BaiDauEpisode_IsActive()) {
        BaiDauEpisode_SkipScene();
        return;
    }
    if (!s_dlgOpen || !s_dlgLines || s_dlgIndex >= s_dlgLineCount) return;
    const StoryDialogueLine *ln = &s_dlgLines[s_dlgIndex];
    int fullLen = ln->text ? (int)strlen(ln->text) : 0;

    // First press finishes typewriter if still mid-reveal
    if (s_dlgReveal + 2.0f < (float)fullLen && ln->choiceCount == 0) {
        s_dlgReveal = (float)fullLen;
        return;
    }

    int nextIdx = s_dlgIndex + 1;
    if (ln->choiceCount > 0) {
        if (choiceIndex < 0 || choiceIndex >= ln->choiceCount) choiceIndex = 0;
        nextIdx = ln->choiceNextLine[choiceIndex];
        if (nextIdx < 0) nextIdx = s_dlgLineCount;
    }

    if (nextIdx >= s_dlgLineCount) {
        bool shouldComplete = s_dlgIsQuestComplete;
        int compId = s_dlgCompleteQuestId;
        OWStory_CloseDialogue();
        if (shouldComplete) {
            const StoryQuestDef *q = OWStoryData_GetQuest(compId);
            if (q) CompleteQuest(q, (Vector3){ 0 });
        }
        return;
    }

    s_dlgIndex = nextIdx;
    s_dlgReveal = 0.0f;
    if (s_dlgLines[s_dlgIndex].setStoryFlag >= 0) {
        PlayerProfile_SetStoryFlag(s_dlgLines[s_dlgIndex].setStoryFlag);
    }
}

void OWStory_CloseDialogue(void) {
    if (BaiDauEpisode_IsActive()) {
        BaiDauEpisode_SkipScene();
        return;
    }
    s_dlgOpen = false;
    s_dlgLines = NULL;
    s_dlgLineCount = 0;
    s_dlgIndex = 0;
    s_dlgIsQuestComplete = false;
    s_dlgCompleteQuestId = -1;
}

void OWStory_RequestTravelToRealm(int realmId) {
    if (realmId < 0 || realmId > 4) return;
    s_travelReqRealm = realmId;
    s_travelReqPending = true;
}

bool OWStory_ConsumeTravelRequest(int *outRealmId) {
    if (!s_travelReqPending) return false;
    s_travelReqPending = false;
    if (outRealmId) *outRealmId = s_travelReqRealm;
    return true;
}

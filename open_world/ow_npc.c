// open_world/ow_npc.c
// Real 3D Modular Humanoid NPCs for Open World settlements, mentors, Dã Tẩu & Dịch Trạm.
#include "open_world/ow_npc.h"
#include "open_world/ow_quest_npc.h"
#include "open_world/ow_story.h"
#include "open_world/ow_world.h"
#include "character/player_profile.h"
#include "character/wardrobe_system.h"
#include "game/quest_datau.h"
#include "maps/map_manager.h"
#include "ui/ui.h"
#include "ui/ui_hub.h"
#include "ui/ui_theme.h"
#include "raymath.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    OWNpcSpawnDef   def;
    Vector3         worldPos;
    float           currentYaw;
    ModularInstance modular;
    bool            modularReady;
    bool            prewarmed;
    Color           tint;
} OWNpcActor;

static OWNpcActor s_npcs[OW_MAX_NPCS];
static int        s_npcCount = 0;

static float DistXZ(Vector3 a, Vector3 b) {
    float dx = a.x - b.x;
    float dz = a.z - b.z;
    return sqrtf(dx * dx + dz * dz);
}

static bool IsNpcVisible(const OWNpcActor *n) {
    if (!n) return false;
    if (n->def.requireStoryFlag >= 0) {
        if (!PlayerProfile_HasStoryFlag(n->def.requireStoryFlag) && !PlayerProfile_IsDevUnlockAll()) {
            return false;
        }
    }
    return true;
}

static void EquipIfPresent(PlayerWardrobe *rw, const char *itemId) {
    if (!rw || !itemId || itemId[0] == '\0') return;
    if (Wardrobe_GetCatalogItem(itemId) != NULL) {
        PlayerWardrobe_UnlockItem(rw, itemId);
        PlayerWardrobe_Equip(rw, itemId);
    }
}

static void BuildNpcModularLook(OWNpcActor *actor) {
    if (!actor) return;
    ModularInstance_Init(&actor->modular, MODULAR_TIER_HERO);
    actor->modular.useUniqueGpuBuffers = !CharacterModel_IsGpuSkinningEnabled();
    actor->modular.scale = 1.0f;
    actor->tint = WHITE;

    PlayerWardrobe rw;
    PlayerWardrobe_Init(&rw, actor->def.nameVN ? actor->def.nameVN : "NPC");

    switch (actor->def.look) {
        case OW_NPC_LOOK_ELDER_WOOD:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "ao_so_nhap_nam");
            EquipIfPresent(&rw, "toc_co_trang_kiem_hiep");
            EquipIfPresent(&rw, "rau_tien_ong");
            EquipIfPresent(&rw, "long_may_dao_nhan");
            actor->tint = (Color){ 215, 225, 200, 255 };
            break;
        case OW_NPC_LOOK_HERBALIST_F:
            EquipIfPresent(&rw, "female_body");
            EquipIfPresent(&rw, "dpbb");
            EquipIfPresent(&rw, "toc_nu_hiep_truong_phat");
            EquipIfPresent(&rw, "long_may_lieu_diep");
            actor->tint = (Color){ 220, 245, 228, 255 };
            break;
        case OW_NPC_LOOK_DATAU_SAGE:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "ao_so_nhap_nam");
            EquipIfPresent(&rw, "non_la_hiep_khach");
            EquipIfPresent(&rw, "rau_tam_chom");
            EquipIfPresent(&rw, "long_may_thu_sinh");
            actor->tint = (Color){ 210, 228, 245, 255 };
            break;
        case OW_NPC_LOOK_ALCHEMIST:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "dpbb");
            EquipIfPresent(&rw, "toc_co_trang_kiem_hiep");
            EquipIfPresent(&rw, "rau_son_duong");
            EquipIfPresent(&rw, "long_may_thu_sinh");
            actor->tint = (Color){ 195, 240, 210, 255 };
            break;
        case OW_NPC_LOOK_WAYSTONE_COURIER:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "ao_so_nhap_nam");
            EquipIfPresent(&rw, "non_la_hiep_khach");
            EquipIfPresent(&rw, "vo_kiem_son_mai");
            actor->tint = (Color){ 205, 232, 255, 255 };
            break;
        case OW_NPC_LOOK_EARTH_MASTER:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "ao_so_nhap_nam");
            EquipIfPresent(&rw, "rau_quai_non");
            EquipIfPresent(&rw, "long_may_tuong_quan");
            EquipIfPresent(&rw, "toc_co_trang_kiem_hiep");
            actor->tint = (Color){ 242, 220, 185, 255 };
            break;
        case OW_NPC_LOOK_WATER_MASTER_F:
            EquipIfPresent(&rw, "female_body");
            EquipIfPresent(&rw, "dpbb");
            EquipIfPresent(&rw, "toc_nu_hiep_truong_phat");
            EquipIfPresent(&rw, "long_may_phuong_vi");
            EquipIfPresent(&rw, "kiem_thuan_thien");
            actor->tint = (Color){ 215, 238, 255, 255 };
            break;
        case OW_NPC_LOOK_FIRE_MASTER:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "dpbb");
            EquipIfPresent(&rw, "rau_kiem_khach");
            EquipIfPresent(&rw, "long_may_tuong_quan");
            EquipIfPresent(&rw, "toc_co_trang_kiem_hiep");
            actor->tint = (Color){ 255, 205, 185, 255 };
            break;
        case OW_NPC_LOOK_BEGGAR_HERMIT:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "ao_so_nhap_nam");
            EquipIfPresent(&rw, "non_la_hiep_khach");
            EquipIfPresent(&rw, "rau_lang_tu");
            actor->tint = (Color){ 235, 215, 180, 255 };
            break;
        case OW_NPC_LOOK_SWORD_MASTER:
        default:
            EquipIfPresent(&rw, "male_body");
            EquipIfPresent(&rw, "dpbb");
            EquipIfPresent(&rw, "toc_co_trang_kiem_hiep");
            EquipIfPresent(&rw, "rau_tien_ong");
            EquipIfPresent(&rw, "kiem_thuan_thien");
            EquipIfPresent(&rw, "vo_kiem_son_mai");
            actor->tint = (Color){ 235, 240, 250, 255 };
            break;
    }

    PlayerWardrobe_ApplyToInstance(&rw, &actor->modular);
    actor->modular.position = actor->worldPos;
    actor->modular.yaw = actor->currentYaw;
    actor->modular.tint = actor->tint;
    actor->modularReady = true;
    actor->prewarmed = false;
}

void OWNpc_Shutdown(void) {
    for (int i = 0; i < s_npcCount; i++) {
        if (s_npcs[i].modularReady) {
            ModularInstance_ReleaseRenderCache(&s_npcs[i].modular);
            s_npcs[i].modularReady = false;
        }
    }
    s_npcCount = 0;
}

void OWNpc_Init(const OWRealmDef *realm) {
    OWNpc_Shutdown();
    if (!realm) return;

    int cnt = realm->npcCount;
    if (cnt > OW_MAX_NPCS) cnt = OW_MAX_NPCS;
    for (int i = 0; i < cnt; i++) {
        OWNpcActor *a = &s_npcs[i];
        memset(a, 0, sizeof(*a));
        a->def = realm->npcs[i];
        a->worldPos = a->def.pos;
        a->worldPos.y = MapManager_GetGroundHeightAt(a->worldPos.x, a->worldPos.z);
        a->currentYaw = a->def.yawDeg * DEG2RAD;
        BuildNpcModularLook(a);
    }
    s_npcCount = cnt;
}

void OWNpc_Update(const Agent *playerAgent, float dt) {
    for (int i = 0; i < s_npcCount; i++) {
        OWNpcActor *a = &s_npcs[i];
        if (!a->modularReady || !IsNpcVisible(a)) continue;

        if (playerAgent && DistXZ(playerAgent->position, a->worldPos) <= 7.0f) {
            float dx = playerAgent->position.x - a->worldPos.x;
            float dz = playerAgent->position.z - a->worldPos.z;
            if (dx * dx + dz * dz > 0.04f) {
                float targetYaw = atan2f(dx, dz);
                float diff = targetYaw - a->currentYaw;
                while (diff > PI) diff -= 2.0f * PI;
                while (diff < -PI) diff += 2.0f * PI;
                a->currentYaw += diff * fminf(1.0f, dt * 5.0f);
            }
        }

        a->modular.position = a->worldPos;
        a->modular.yaw = a->currentYaw;
        a->modular.tint = a->tint;
        ModularInstance_Update(&a->modular, dt, false);
    }
}

void OWNpc_PrepareRender(float dt, ModularPreparedMeshFn visit, void *userData) {
    for (int i = 0; i < s_npcCount; i++) {
        OWNpcActor *a = &s_npcs[i];
        if (!a->modularReady || !IsNpcVisible(a)) continue;
        if (!a->prewarmed) {
            ModularInstance_Prewarm(&a->modular, visit, userData);
            a->prewarmed = true;
        }
        ModularInstance_UpdateCloth(&a->modular, dt);
    }
}

void OWNpc_Draw3D(Camera3D cam) {
    for (int i = 0; i < s_npcCount; i++) {
        OWNpcActor *a = &s_npcs[i];
        if (!a->modularReady || !IsNpcVisible(a)) continue;

        float dx = a->worldPos.x - cam.position.x;
        float dz = a->worldPos.z - cam.position.z;
        if (dx * dx + dz * dz > 110.0f * 110.0f) continue;

        // Subtle role ground aura ring under feet
        Color ringCol = WUXIA_GOLD;
        if (a->def.role == OW_NPC_ROLE_ALCHEMIST) ringCol = WUXIA_JADE;
        else if (a->def.role == OW_NPC_ROLE_WAYSTONE) ringCol = WUXIA_AZURE;
        else if (a->def.role == OW_NPC_ROLE_VILLAGER) ringCol = (Color){ 195, 225, 190, 150 };
        DrawCircle3D((Vector3){ a->worldPos.x, a->worldPos.y + 0.07f, a->worldPos.z },
                     0.85f, (Vector3){ 1, 0, 0 }, 90.0f, ColorAlpha(ringCol, 0.55f));

        ModularInstance_Draw(&a->modular);
    }
}

void OWNpc_DrawHUD(const Agent *playerAgent, Camera3D cam) {
    (void)playerAgent;
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
    const DaTauQuest *dq = DaTau_GetCurrent();

    for (int i = 0; i < s_npcCount; i++) {
        OWNpcActor *a = &s_npcs[i];
        if (!IsNpcVisible(a)) continue;

        Vector3 lp = { a->worldPos.x, a->worldPos.y + 2.25f, a->worldPos.z };
        Vector3 toN = Vector3Subtract(lp, cam.position);
        float d2 = Vector3LengthSqr(toN);
        if (d2 > 60.0f * 60.0f || Vector3DotProduct(camFwd, toN) <= 0.0f) continue;

        float dist = sqrtf(d2);
        float alpha = (dist <= 42.0f) ? 1.0f : (1.0f - (dist - 42.0f) / 18.0f);
        if (alpha <= 0.05f) continue;

        Vector2 sp = GetWorldToScreen(lp, cam);
        if (WuxiaUI_IsPointInHudExclusion(sp)) continue;

        bool storyTurnIn = false;
        bool hasStory = OWStory_HasNpcStoryMarker(a->def.npcId, &storyTurnIn);
        const char *tag = a->def.nameVN ? a->def.nameVN : "Nhân Vật";
        Color col = WUXIA_TEXT_PRIMARY;
        Color barCol = WUXIA_GOLD;

        if (hasStory) {
            tag = TextFormat("[!] %s (Chính Truyện)", a->def.nameVN);
            col = WUXIA_GOLD_BRIGHT;
            barCol = WUXIA_GOLD_BRIGHT;
        } else if (a->def.role == OW_NPC_ROLE_DATAU && dq) {
            tag = (dq->phase == DATAU_PHASE_READY_RETURN) ? "[?] Sứ Giả Dã Tẩu (Trả NV)" :
                  (dq->phase == DATAU_PHASE_WAIT_ACCEPT)  ? "[!] Sứ Giả Dã Tẩu (Nhận NV)" :
                                                            "Sứ Giả Dã Tẩu";
            col = (dq->phase != DATAU_PHASE_IN_PROGRESS) ? WUXIA_GOLD_BRIGHT : WUXIA_TEXT_PRIMARY;
        } else if (a->def.role == OW_NPC_ROLE_ALCHEMIST) {
            tag = TextFormat("%s · Luyện Đan", a->def.nameVN);
            col = (Color){ 140, 240, 175, 255 };
            barCol = WUXIA_JADE;
        } else if (a->def.role == OW_NPC_ROLE_WAYSTONE) {
            tag = TextFormat("%s · Dịch Trạm", a->def.nameVN);
            col = WUXIA_AZURE;
            barCol = WUXIA_AZURE;
        }

        col.a = (unsigned char)(255.0f * alpha);
        float fs = 12.2f * s;
        float tw = WuxiaUI_MeasureText(tag, fs);
        Rectangle r = { sp.x - tw * 0.5f - 9.0f * s, sp.y - 10.0f * s, tw + 18.0f * s, 20.0f * s };
        DrawRectangleRec(r, (Color){ 12, 16, 22, (unsigned char)(192.0f * alpha) });
        DrawLineEx((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width, r.y }, 1.4f,
                   ColorAlpha(barCol, 0.80f * alpha));
        WuxiaUI_DrawTextCentered(tag, r, fs, col);
    }
}

static int FindNearestNpc(Vector3 playerPos, float maxRadius) {
    int best = -1;
    float bestD = maxRadius;
    for (int i = 0; i < s_npcCount; i++) {
        if (!IsNpcVisible(&s_npcs[i])) continue;
        float d = DistXZ(playerPos, s_npcs[i].worldPos);
        if (d <= bestD) {
            bestD = d;
            best = i;
        }
    }
    return best;
}

const char *OWNpc_GetNearbyPrompt(Vector3 playerPos) {
    int idx = FindNearestNpc(playerPos, 3.6f);
    if (idx < 0) return NULL;
    const OWNpcActor *a = &s_npcs[idx];
    if (OWStory_HasNpcStoryMarker(a->def.npcId, NULL)) {
        return TextFormat("[F] ĐỐI THOẠI CHÍNH TRUYỆN VỚI %s", a->def.nameVN);
    }
    if (a->def.role == OW_NPC_ROLE_ALCHEMIST) {
        return TextFormat("[F] MỞ TIỆM ĐAN DƯỢC & TÀN QUYỂN (%s)", a->def.nameVN);
    }
    if (a->def.role == OW_NPC_ROLE_WAYSTONE) {
        return "[F] DỊCH TRẠM NGŨ HÀNH — KHỞI HÀNH DU NGOẠN";
    }
    if (a->def.role == OW_NPC_ROLE_DATAU) {
        const DaTauQuest *dq = DaTau_GetCurrent();
        if (dq && dq->phase == DATAU_PHASE_WAIT_ACCEPT)  return "[F] NHẬN ỦY THÁC GIANG HỒ TỪ DÃ TẨU";
        if (dq && dq->phase == DATAU_PHASE_READY_RETURN) return "[F] TRẢ NHIỆM VỤ DÃ TẨU & NHẬN THƯỞNG";
        return "[F] NÓI CHUYỆN VỚI SỨ GIẢ DÃ TẨU";
    }
    return TextFormat("[F] NÓI CHUYỆN VỚI %s", a->def.nameVN);
}

bool OWNpc_TryInteract(PlayerEntity *player) {
    if (!player) return false;
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return false;
    int idx = FindNearestNpc(pa->position, 3.6f);
    if (idx < 0) return false;

    const OWNpcActor *a = &s_npcs[idx];
    // Story dialogue always takes top priority when an NPC is the active story target
    if (OWStory_HasNpcStoryMarker(a->def.npcId, NULL)) {
        return OWStory_TryInteractNpc(a->def.npcId, &a->def, player);
    }

    if (a->def.role == OW_NPC_ROLE_ALCHEMIST) {
        UI_Hub_OpenModal(3); // Hành Trang & Đan Dược / Tiệm
        return true;
    }
    if (a->def.role == OW_NPC_ROLE_WAYSTONE) {
        if (PlayerProfile_HasStoryFlag(SFLAG_FAST_TRAVEL_OPEN) || PlayerProfile_IsDevUnlockAll()) {
            OWStory_OpenTravelMenu();
        } else {
            OW_SetBanner("DỊCH TRẠM MỞ SAU KHI HOÀN THÀNH BIẾN CỐ BẠCH KHÊ THÔN!", 3.2f);
        }
        return true;
    }
    if (a->def.role == OW_NPC_ROLE_DATAU) {
        return OWQuestNpc_TryInteract(pa->position);
    }

    return OWStory_TryInteractNpc(a->def.npcId, &a->def, player);
}

bool OWNpc_HandleTap(PlayerEntity *player, Vector2 tapScreenPos, Camera3D cam) {
    if (!player) return false;
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return false;
    for (int i = 0; i < s_npcCount; i++) {
        if (!IsNpcVisible(&s_npcs[i])) continue;
        Vector3 mid = { s_npcs[i].worldPos.x, s_npcs[i].worldPos.y + 1.1f, s_npcs[i].worldPos.z };
        Vector2 sp = GetWorldToScreen(mid, cam);
        float dx = sp.x - tapScreenPos.x, dy = sp.y - tapScreenPos.y;
        if (dx * dx + dy * dy <= 62.0f * 62.0f) {
            if (DistXZ(pa->position, s_npcs[i].worldPos) <= 5.5f) {
                return OWNpc_TryInteract(player);
            } else {
                OW_SetBanner("LẠI GẦN NHÂN VẬT HƠN ĐỂ ĐỐI THOẠI!", 2.2f);
                return true;
            }
        }
    }
    return false;
}

bool OWNpc_GetNpcPosition(int npcId, Vector3 *outPos) {
    for (int i = 0; i < s_npcCount; i++) {
        if (s_npcs[i].def.npcId == npcId) {
            if (outPos) *outPos = s_npcs[i].worldPos;
            return true;
        }
    }
    return false;
}

// open_world/ow_cultivation.c
#include "open_world/ow_cultivation.h"
#include "open_world/ow_world.h"
#include "ai/ai.h"
#include "core/composition/visual_composer.h"
#include "maps/map_manager.h"
#include "net/net_transport.h"
#include "skills/skill_manager.h"
#include "ui/ui.h"
#include "ui/ui_theme.h"
#include "raymath.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define LINH_MACH_INTERACT_RADIUS 4.5f
#define TRIAL_RING_RADIUS         14.0f
#define BASE_MEDITATE_QI_PER_SEC  6.5f
#define VEIN_MEDITATE_QI_PER_SEC  26.0f

static const CultivationRealmDef kRealmDefs[CULT_REALM_COUNT] = {
    {
        .realm = CULT_PHAM_NHAN,
        .nameVN = "Phàm Nhân",
        .subtitleVN = "Kẻ vô danh mới bước chân vào giang hồ",
        .qiRequiredToBreak = 100u,
        .bonusHp = 0.0f, .bonusMana = 0.0f,
        .dmgOutBonus = 0.0f, .dmgTakenReduction = 0.0f,
        .manaRegenBonus = 0.0f, .moveSpeedBonus = 0.0f,
        .trialEnemyHp = 85.0f, .trialEnemyTier = 0
    },
    {
        .realm = CULT_LUYEN_KHI,
        .nameVN = "Luyện Khí",
        .subtitleVN = "Khai mở đan điền, cảm nhận linh khí Ngũ Hành",
        .qiRequiredToBreak = 260u,
        .bonusHp = 22.0f, .bonusMana = 25.0f,
        .dmgOutBonus = 0.08f, .dmgTakenReduction = 0.04f,
        .manaRegenBonus = 0.15f, .moveSpeedBonus = 0.03f,
        .trialEnemyHp = 140.0f, .trialEnemyTier = 1
    },
    {
        .realm = CULT_HAU_THIEN,
        .nameVN = "Hậu Thiên",
        .subtitleVN = "Kinh mạch thông suốt, kình lực hộ thân",
        .qiRequiredToBreak = 520u,
        .bonusHp = 50.0f, .bonusMana = 55.0f,
        .dmgOutBonus = 0.18f, .dmgTakenReduction = 0.09f,
        .manaRegenBonus = 0.30f, .moveSpeedBonus = 0.06f,
        .trialEnemyHp = 220.0f, .trialEnemyTier = 2
    },
    {
        .realm = CULT_TIEN_THIEN,
        .nameVN = "Tiên Thiên",
        .subtitleVN = "Tiên thiên chân khí tự sinh, mở ô Tâm Pháp phụ",
        .qiRequiredToBreak = 900u,
        .bonusHp = 85.0f, .bonusMana = 85.0f,
        .dmgOutBonus = 0.30f, .dmgTakenReduction = 0.14f,
        .manaRegenBonus = 0.45f, .moveSpeedBonus = 0.09f,
        .trialEnemyHp = 320.0f, .trialEnemyTier = 3
    },
    {
        .realm = CULT_TONG_SU,
        .nameVN = "Tông Sư",
        .subtitleVN = "Nhất đại tông sư, chấn nhiếp quần hùng",
        .qiRequiredToBreak = 1450u,
        .bonusHp = 130.0f, .bonusMana = 125.0f,
        .dmgOutBonus = 0.44f, .dmgTakenReduction = 0.20f,
        .manaRegenBonus = 0.60f, .moveSpeedBonus = 0.12f,
        .trialEnemyHp = 440.0f, .trialEnemyTier = 4
    },
    {
        .realm = CULT_THAI_CUC,
        .nameVN = "Thái Cực Cảnh",
        .subtitleVN = "Âm dương viên mãn, Ngũ Hành quy nhất",
        .qiRequiredToBreak = 0u,
        .bonusHp = 185.0f, .bonusMana = 165.0f,
        .dmgOutBonus = 0.60f, .dmgTakenReduction = 0.26f,
        .manaRegenBonus = 0.80f, .moveSpeedBonus = 0.15f,
        .trialEnemyHp = 500.0f, .trialEnemyTier = 4
    }
};

static const TamPhapDef kTamPhapDefs[TAM_PHAP_COUNT] = {
    {
        .id = TP_THANH_TAM_DAN_KHI,
        .nameVN = "Thanh Tâm Dẫn Khí Quyết",
        .elementLabelVN = "Vô Hệ",
        .element = 5,
        .descVN = "Tâm pháp nhập môn của Bạch Khê Thôn: điều hòa hơi thở, tăng tốc tụ Chân Khí (+25%) và hồi phục nội lực.",
        .sourceHintVN = "Trần Mộc Bá truyền thụ tại Bạch Khê Thôn (Sông Quao)",
        .bonusHp = 12.0f, .bonusMana = 15.0f, .dmgOutBonus = 0.03f,
        .dmgTakenReduction = 0.02f, .manaRegenBonus = 0.18f, .moveSpeedBonus = 0.02f,
        .qiGainMult = 1.25f, .healOnKill = 2.0f
    },
    {
        .id = TP_MOC_SINH_HOI_XUAN,
        .nameVN = "Mộc Sinh Hồi Xuân Công",
        .elementLabelVN = "Mộc",
        .element = 1,
        .descVN = "Dẫn sinh cơ thảo mộc dưỡng thương: tăng mạnh sinh lực tối đa và hồi +7 HP mỗi khi hạ địch.",
        .sourceHintVN = "Lĩnh ngộ bên Hồ Sông Quao (Nhiệm vụ Chương I)",
        .bonusHp = 35.0f, .bonusMana = 15.0f, .dmgOutBonus = 0.05f,
        .dmgTakenReduction = 0.04f, .manaRegenBonus = 0.12f, .moveSpeedBonus = 0.02f,
        .qiGainMult = 1.10f, .healOnKill = 7.0f
    },
    {
        .id = TP_HAU_THO_BAT_DONG,
        .nameVN = "Hậu Thổ Bất Động Tâm Kinh",
        .elementLabelVN = "Thổ",
        .element = 3,
        .descVN = "Tấn vững như Thái Sơn: tăng giáp nội công (-10% sát thương nhận) và +45 HP tối đa.",
        .sourceHintVN = "Thạch Lão Hán truyền thụ tại Ốc Đảo Hoàng Sa (Ninh Thuận)",
        .bonusHp = 45.0f, .bonusMana = 10.0f, .dmgOutBonus = 0.06f,
        .dmgTakenReduction = 0.10f, .manaRegenBonus = 0.08f, .moveSpeedBonus = 0.0f,
        .qiGainMult = 1.10f, .healOnKill = 3.0f
    },
    {
        .id = TP_HAN_DAM_TINH_THUY,
        .nameVN = "Hàn Đàm Tĩnh Thủy Quyết",
        .elementLabelVN = "Thủy",
        .element = 0,
        .descVN = "Tâm tĩnh như băng hồ: +40 Nội lực, +32% tốc độ hồi mana và thân pháp linh hoạt.",
        .sourceHintVN = "Hàn Sương Cô Nương truyền thụ tại Hàn Đàm Mẫu Sơn",
        .bonusHp = 18.0f, .bonusMana = 40.0f, .dmgOutBonus = 0.07f,
        .dmgTakenReduction = 0.05f, .manaRegenBonus = 0.32f, .moveSpeedBonus = 0.05f,
        .qiGainMult = 1.20f, .healOnKill = 3.0f
    },
    {
        .id = TP_LIET_DUONG_PHAN_HUYET,
        .nameVN = "Liệt Dương Phần Huyết Quyết",
        .elementLabelVN = "Hỏa",
        .element = 2,
        .descVN = "Đốt cháy dương khí để công phá cực mạnh: +16% sát thương PvE và +7% tốc độ di chuyển.",
        .sourceHintVN = "Xích Viêm Tôn Sư truyền thụ tại Xích Hỏa Sơn (Lý Sơn)",
        .bonusHp = 15.0f, .bonusMana = 25.0f, .dmgOutBonus = 0.16f,
        .dmgTakenReduction = 0.0f, .manaRegenBonus = 0.15f, .moveSpeedBonus = 0.07f,
        .qiGainMult = 1.15f, .healOnKill = 4.0f
    },
    {
        .id = TP_CANH_KIM_DOAN_COT,
        .nameVN = "Canh Kim Đoạn Cốt Kinh",
        .elementLabelVN = "Kim",
        .element = 4,
        .descVN = "Kiếm ý tôi luyện gân cốt: +14% sát thương sắc bén, -7% sát thương nhận và +5% tốc độ.",
        .sourceHintVN = "Kiếm Lão Độc Cô truyền thụ tại Kim Tuyệt Cốc (Phú Quốc)",
        .bonusHp = 28.0f, .bonusMana = 25.0f, .dmgOutBonus = 0.14f,
        .dmgTakenReduction = 0.07f, .manaRegenBonus = 0.16f, .moveSpeedBonus = 0.05f,
        .qiGainMult = 1.15f, .healOnKill = 4.0f
    },
    {
        .id = TP_NGU_HANH_QUY_NGUYEN,
        .nameVN = "Ngũ Hành Quy Nguyên Quyết",
        .elementLabelVN = "Ngũ Hành",
        .element = 5,
        .descVN = "Cổ quyết của Ngũ Hành Minh: tăng toàn diện công thủ và tăng +35% tốc độ tụ Chân Khí.",
        .sourceHintVN = "Khám phá Cổ Bi ẩn tại Cổng Tò Vò (Lý Sơn)",
        .bonusHp = 32.0f, .bonusMana = 35.0f, .dmgOutBonus = 0.12f,
        .dmgTakenReduction = 0.08f, .manaRegenBonus = 0.25f, .moveSpeedBonus = 0.05f,
        .qiGainMult = 1.35f, .healOnKill = 5.0f
    },
    {
        .id = TP_THAI_CUC_HON_NGUYEN,
        .nameVN = "Thái Cực Hỗn Nguyên Công",
        .elementLabelVN = "Thái Cực",
        .element = 5,
        .descVN = "Tuyệt thế nội công thất truyền: cân bằng Âm Dương, nâng cao toàn bộ thuộc tính võ đạo.",
        .sourceHintVN = "Hạ gục Hắc Diện Tôn Giả tại Chương V (Phú Quốc)",
        .bonusHp = 55.0f, .bonusMana = 55.0f, .dmgOutBonus = 0.20f,
        .dmgTakenReduction = 0.12f, .manaRegenBonus = 0.40f, .moveSpeedBonus = 0.08f,
        .qiGainMult = 1.40f, .healOnKill = 8.0f
    }
};

// Runtime realm Linh Mạch & Breakthrough Trial state
static OWLinhMachDef s_linhMachs[OW_MAX_LINH_MACHS];
static int           s_linhMachCount = 0;
static float         s_clock = 0.0f;
static float         s_qiAccumFrac = 0.0f;
static float         s_meditateFxTimer = 0.0f;

static bool          s_trialActive = false;
static int           s_trialAgentId = -1;
static Vector3       s_trialCenter = { 0 };
static float         s_trialTimer = 0.0f;
static int           s_trialTargetRealm = 0;

// Hook into story module without circular header dependency
extern void OWStory_OnBreakthrough(int newRealm);
extern void OWStory_OnMeditateQi(uint32_t currentQi, bool atLinhMach);

static float DistXZ(Vector3 a, Vector3 b) {
    float dx = a.x - b.x;
    float dz = a.z - b.z;
    return sqrtf(dx * dx + dz * dz);
}

static Color ElemAccent(int elem) {
    switch (elem) {
        case 0: return ELEMENT_COLOR_WATER;
        case 1: return ELEMENT_COLOR_WOOD;
        case 2: return ELEMENT_COLOR_FIRE;
        case 3: return ELEMENT_COLOR_EARTH;
        case 4: return ELEMENT_COLOR_METAL;
        default: return WUXIA_GOLD_BRIGHT;
    }
}

static float ComputeQiGainMultiplier(void) {
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    float mult = 1.0f;
    if (p->activeTamPhapMain >= 0 && p->activeTamPhapMain < TAM_PHAP_COUNT) {
        float m = kTamPhapDefs[p->activeTamPhapMain].qiGainMult;
        if (m > 0.0f) mult *= m;
    }
    if (p->cultivationRealm >= CULT_TIEN_THIEN &&
        p->activeTamPhapSub >= 0 && p->activeTamPhapSub < TAM_PHAP_COUNT &&
        p->activeTamPhapSub != p->activeTamPhapMain) {
        float subM = kTamPhapDefs[p->activeTamPhapSub].qiGainMult;
        if (subM > 1.0f) mult *= (1.0f + (subM - 1.0f) * 0.5f);
    }
    return mult;
}

static void EquipTamMaLoadout(int botId, int tier) {
    static const struct { const char *name; int elem; } kPool[10] = {
        { "TTC_BE_CAN_CHUONG", 1 },
        { "TTC_DAN_CAN_CHUONG", 1 },
        { "BTBC_KHAI_SON_THACH_DAN", 3 },
        { "BTBC_THIET_SON_KHAO", 3 },
        { "TTQP_PHA_LANG_QUYEN", 0 },
        { "TTQP_BANG_TRIEU_DAO_HAI", 0 },
        { "LHPT_XICH_DIEM_TRAC_CUOC", 2 },
        { "LHPT_PHI_HOA_XUNG_CUOC", 2 },
        { "TCDK_LUU_TINH_THU", 4 },
        { "TCDK_TOAI_GIAP_TRAM", 4 }
    };
    int start = (tier * 2) % 10;
    int slotCount = (tier <= 0) ? 2 : (tier == 1 ? 3 : 5);
    for (int s = 0; s < AGENT_SKILL_SLOTS; s++) {
        Entity_SetEquippedSkill(botId, s, -1, 0);
    }
    for (int s = 0; s < slotCount && s < AGENT_STRIKE_SLOTS; s++) {
        int pick = (start + s) % 10;
        int idx = Skill_GetIndexByName(kPool[pick].name);
        if (idx >= 0) Entity_SetEquippedSkill(botId, s, idx, kPool[pick].elem);
    }
    if (tier >= 2) {
        int sup = Skill_GetIndexByName("TTQP_THUY_KINH_QUYEN_THUAN");
        if (sup >= 0) Entity_SetEquippedSkill(botId, AGENT_STRIKE_SLOTS, sup, 0);
    }
}

const CultivationRealmDef *OWCultivation_GetRealmDef(CultivationRealm realm) {
    int idx = (int)realm;
    if (idx < 0) idx = 0;
    if (idx >= CULT_REALM_COUNT) idx = CULT_REALM_COUNT - 1;
    return &kRealmDefs[idx];
}

const TamPhapDef *OWCultivation_GetTamPhapDef(int tamPhapId) {
    if (tamPhapId < 0 || tamPhapId >= TAM_PHAP_COUNT) return NULL;
    return &kTamPhapDefs[tamPhapId];
}

int OWCultivation_GetTamPhapCount(void) { return TAM_PHAP_COUNT; }

const char *OWCultivation_GetRealmName(int realm) {
    return OWCultivation_GetRealmDef((CultivationRealm)realm)->nameVN;
}

uint32_t OWCultivation_GetQiRequiredNext(int realm) {
    return OWCultivation_GetRealmDef((CultivationRealm)realm)->qiRequiredToBreak;
}

bool OWCultivation_CanBreakthrough(void) {
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    if (p->cultivationRealm >= CULT_THAI_CUC) return false;
    uint32_t req = OWCultivation_GetQiRequiredNext((int)p->cultivationRealm);
    return (req > 0u && p->cultivationQi >= req);
}

bool OWCultivation_IsTrialActive(void) { return s_trialActive; }

bool OWCultivation_IsAtLinhMach(Vector3 pos, int *outIndex) {
    for (int i = 0; i < s_linhMachCount; i++) {
        float r = (s_linhMachs[i].radius > 1.0f) ? s_linhMachs[i].radius : LINH_MACH_INTERACT_RADIUS;
        if (DistXZ(pos, s_linhMachs[i].pos) <= r) {
            if (outIndex) *outIndex = i;
            return true;
        }
    }
    if (outIndex) *outIndex = -1;
    return false;
}

bool OWCultivation_GetNearestLinhMachPos(Vector3 fromPos, Vector3 *outPos, const char **outName) {
    if (s_linhMachCount <= 0) return false;
    int best = 0;
    float bestD = DistXZ(fromPos, s_linhMachs[0].pos);
    for (int i = 1; i < s_linhMachCount; i++) {
        float d = DistXZ(fromPos, s_linhMachs[i].pos);
        if (d < bestD) { bestD = d; best = i; }
    }
    if (outPos) *outPos = s_linhMachs[best].pos;
    if (outName) *outName = s_linhMachs[best].nameVN;
    return true;
}

void OWCultivation_Init(const OWRealmDef *realm) {
    s_linhMachCount = 0;
    s_clock = 0.0f;
    s_qiAccumFrac = 0.0f;
    s_meditateFxTimer = 0.0f;
    s_trialActive = false;
    s_trialAgentId = -1;
    s_trialTimer = 0.0f;
    s_trialTargetRealm = 0;

    if (!realm) return;
    int cnt = realm->linhMachCount;
    if (cnt > OW_MAX_LINH_MACHS) cnt = OW_MAX_LINH_MACHS;
    for (int i = 0; i < cnt; i++) {
        s_linhMachs[i] = realm->linhMachs[i];
        s_linhMachs[i].pos.y = MapManager_GetGroundHeightAt(s_linhMachs[i].pos.x, s_linhMachs[i].pos.z);
        if (s_linhMachs[i].radius < 2.0f) s_linhMachs[i].radius = LINH_MACH_INTERACT_RADIUS;
    }
    s_linhMachCount = cnt;
}

void OWCultivation_AddQi(uint32_t baseAmount, Vector3 feedbackPos, bool showFloatingText) {
    if (baseAmount == 0u) return;
    PlayerProfile *p = PlayerProfile_GetGlobal();
    float mult = ComputeQiGainMultiplier();
    uint32_t gain = (uint32_t)fmaxf(1.0f, roundf((float)baseAmount * mult));
    if (gain > UINT32_MAX - p->cultivationQi) p->cultivationQi = UINT32_MAX;
    else p->cultivationQi += gain;
    PlayerProfile_MarkDirty();

    if (showFloatingText) {
        Vector3 tp = { feedbackPos.x, feedbackPos.y + 1.5f, feedbackPos.z };
        AddFloatingText(tp, TextFormat("+%u Chân Khí", gain), (Color){ 125, 245, 210, 255 }, 14.0f, 1.25f);
    }
    if (OWCultivation_CanBreakthrough() && !s_trialActive) {
        uint32_t req = OWCultivation_GetQiRequiredNext((int)p->cultivationRealm);
        if (p->cultivationQi - gain < req) {
            OW_SetBanner("CHÂN KHÍ ĐÃ VIÊN MÃN! TỚI LINH MẠCH [F] HOẶC MỞ [TAB] ĐỂ ĐỘT PHÁ!", 4.2f);
        }
    }
}

bool OWCultivation_EquipTamPhap(int tamPhapId, bool subSlot) {
    PlayerProfile *p = PlayerProfile_GetGlobal();
    if (tamPhapId < 0) {
        if (subSlot) p->activeTamPhapSub = -1;
        else p->activeTamPhapMain = -1;
        PlayerProfile_SaveGlobal();
        return true;
    }
    if (tamPhapId >= TAM_PHAP_COUNT || !PlayerProfile_HasTamPhap(tamPhapId)) return false;
    if (subSlot) {
        if (p->cultivationRealm < CULT_TIEN_THIEN) return false;
        if (p->activeTamPhapMain == tamPhapId) p->activeTamPhapMain = -1;
        p->activeTamPhapSub = (int8_t)tamPhapId;
    } else {
        if (p->activeTamPhapSub == tamPhapId) p->activeTamPhapSub = -1;
        p->activeTamPhapMain = (int8_t)tamPhapId;
    }
    PlayerProfile_SaveGlobal();
    return true;
}

bool OWCultivation_StartBreakthroughTrial(PlayerEntity *player) {
    if (!player || s_trialActive || Net_ClientDrivesWorld()) return false;
    if (!OWCultivation_CanBreakthrough()) {
        OW_SetBanner("CHƯA ĐỦ CHÂN KHÍ ĐỂ ĐỘT PHÁ CẢNH GIỚI!", 2.8f);
        return false;
    }
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return false;

    PlayerProfile *p = PlayerProfile_GetGlobal();
    const CultivationRealmDef *curDef = OWCultivation_GetRealmDef((CultivationRealm)p->cultivationRealm);
    s_trialTargetRealm = (int)p->cultivationRealm + 1;
    s_trialCenter = pa->position;
    s_trialCenter.y = MapManager_GetGroundHeightAt(s_trialCenter.x, s_trialCenter.z);

    // First breakthrough (Phàm Nhân -> Luyện Khí) is a calm Inner Qi Awakening if no combat skill yet,
    // or a light Tâm Ma sparring test so a brand-new unarmed villager can reliably beat it with melee+parry.
    Vector3 spawnPos = { s_trialCenter.x + 5.5f, 0.0f, s_trialCenter.z + 2.0f };
    spawnPos.y = MapManager_GetGroundHeightAt(spawnPos.x, spawnPos.z);

    int botId = AI_SpawnHeroBotEx(spawnPos, TEAM_ENEMY, AI_PERSONA_DUELIST, "Tâm Ma");
    if (botId < 0) return false;

    EquipTamMaLoadout(botId, curDef->trialEnemyTier);
    AgentPvEBonuses tmStats = {
        .bonusMaxHealth  = fmaxf(0.0f, curDef->trialEnemyHp - 100.0f),
        .bonusMaxMana    = 40.0f,
        .moveSpeedMult   = 0.92f + 0.04f * (float)curDef->trialEnemyTier,
        .damageOutMult   = 0.55f + 0.12f * (float)curDef->trialEnemyTier,
        .damageTakenMult = 1.0f,
        .manaRegenMult   = 1.0f
    };
    Entity_SetPvEBonuses(botId, &tmStats);
    Entity_ApplyDamage(botId, -500.0f, (Vector3){ 0 }); // Fill up to new maxHealth

    s_trialAgentId = botId;
    s_trialActive = true;
    s_trialTimer = 90.0f;

    OW_SetBanner(TextFormat("ĐỘT PHÁ %s! ĐÁNH BẠI TÂM MA ĐỂ KHAI MỞ KINH MẠCH!",
                            OWCultivation_GetRealmName(s_trialTargetRealm)), 4.5f);
    VFX_ComposeImpactDust(s_trialCenter, VC_MAT_EARTH, 1.2f, 0.8f);
    return true;
}

const char *OWCultivation_GetNearbyPrompt(Vector3 playerPos) {
    int idx = -1;
    if (!OWCultivation_IsAtLinhMach(playerPos, &idx)) return NULL;
    if (s_trialActive) return NULL;
    const OWLinhMachDef *lm = &s_linhMachs[idx];
    if (OWCultivation_CanBreakthrough()) {
        return TextFormat("[F] ĐỘT PHÁ CẢNH GIỚI TẠI %s!", lm->nameVN ? lm->nameVN : "LINH MẠCH");
    }
    return TextFormat("[F] TỌA THIỀN TỤ KHÍ TẠI %s (x4 CHÂN KHÍ)", lm->nameVN ? lm->nameVN : "LINH MẠCH");
}

bool OWCultivation_TryInteract(PlayerEntity *player) {
    if (!player) return false;
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return false;
    int idx = -1;
    if (!OWCultivation_IsAtLinhMach(pa->position, &idx)) return false;

    if (s_linhMachs[idx].poiBit >= 0 && !PlayerProfile_HasDiscoveredPoi(s_linhMachs[idx].poiBit)) {
        PlayerProfile_MarkDiscoveredPoi(s_linhMachs[idx].poiBit);
        OWCultivation_AddQi(25u, pa->position, true);
        OW_SetBanner(TextFormat("KHÁM PHÁ LINH MẠCH: %s (+25 Chân Khí)",
                                s_linhMachs[idx].nameVN ? s_linhMachs[idx].nameVN : "Linh Mạch"), 3.2f);
    }

    if (OWCultivation_CanBreakthrough()) {
        return OWCultivation_StartBreakthroughTrial(player);
    }

    Entity_StartMeditate(player->agentId);
    OW_SetBanner("ĐANG TỌA THIỀN HẤP THU LINH KHÍ (x4 CHÂN KHÍ)...", 2.6f);
    return true;
}

void OWCultivation_OnEnemyKilled(int playerAgentId, Vector3 enemyPos, bool isBoss, bool isElite) {
    uint32_t qi = isBoss ? 80u : (isElite ? 22u : 6u);
    OWCultivation_AddQi(qi, enemyPos, isBoss || isElite);

    const PlayerProfile *p = PlayerProfile_GetGlobal();
    float heal = 0.0f;
    if (p->activeTamPhapMain >= 0 && p->activeTamPhapMain < TAM_PHAP_COUNT) {
        heal += kTamPhapDefs[p->activeTamPhapMain].healOnKill;
    }
    if (p->cultivationRealm >= CULT_TIEN_THIEN &&
        p->activeTamPhapSub >= 0 && p->activeTamPhapSub < TAM_PHAP_COUNT &&
        p->activeTamPhapSub != p->activeTamPhapMain) {
        heal += kTamPhapDefs[p->activeTamPhapSub].healOnKill * 0.5f;
    }
    if (heal > 0.1f && playerAgentId >= 0) {
        Entity_ApplyDamage(playerAgentId, -heal, (Vector3){ 0 });
    }
}

void OWCultivation_Update(PlayerEntity *player, float dt) {
    s_clock += dt;
    if (!player) return;
    const Agent *pa = Entity_GetAgent(player->agentId);
    if (!pa) return;

    // 1. Passive Linh Mạch discovery on walk-in
    int lmIdx = -1;
    bool atVein = OWCultivation_IsAtLinhMach(pa->position, &lmIdx);
    if (atVein && s_linhMachs[lmIdx].poiBit >= 0 &&
        !PlayerProfile_HasDiscoveredPoi(s_linhMachs[lmIdx].poiBit)) {
        PlayerProfile_MarkDiscoveredPoi(s_linhMachs[lmIdx].poiBit);
        OWCultivation_AddQi(25u, pa->position, true);
        OW_SetBanner(TextFormat("PHÁT HIỆN LINH MẠCH: %s!",
                                s_linhMachs[lmIdx].nameVN ? s_linhMachs[lmIdx].nameVN : "Linh Mạch"), 3.2f);
    }

    // 2. Meditation Chân Khí accumulation
    if (pa->isMeditating && !s_trialActive) {
        float rate = atVein ? VEIN_MEDITATE_QI_PER_SEC : BASE_MEDITATE_QI_PER_SEC;
        s_qiAccumFrac += rate * dt;
        if (s_qiAccumFrac >= 4.0f) {
            uint32_t whole = (uint32_t)floorf(s_qiAccumFrac);
            s_qiAccumFrac -= (float)whole;
            OWCultivation_AddQi(whole, pa->position, true);
            OWStory_OnMeditateQi(PlayerProfile_GetGlobal()->cultivationQi, atVein);
        }
        s_meditateFxTimer -= dt;
        if (s_meditateFxTimer <= 0.0f) {
            s_meditateFxTimer = atVein ? 0.55f : 1.1f;
            VFX_ComposeImpactDust(pa->position, VC_MAT_EARTH, atVein ? 0.55f : 0.30f, 0.35f);
        }
    } else {
        s_qiAccumFrac = 0.0f;
    }

    // 3. Breakthrough Trial (Tâm Ma duel) resolution
    if (s_trialActive) {
        s_trialTimer -= dt;
        const Agent *tm = (s_trialAgentId >= 0) ? Entity_GetAgent(s_trialAgentId) : NULL;
        if (!tm) {
            // Victory!
            s_trialActive = false;
            s_trialAgentId = -1;
            PlayerProfile *p = PlayerProfile_GetGlobal();
            uint32_t req = OWCultivation_GetQiRequiredNext((int)p->cultivationRealm);
            if (p->cultivationQi >= req) p->cultivationQi -= req;
            else p->cultivationQi = 0u;
            if (s_trialTargetRealm < CULT_REALM_COUNT) {
                p->cultivationRealm = (uint8_t)s_trialTargetRealm;
            }
            PlayerProfile_SaveGlobal();

            Entity_ApplyDamage(player->agentId, -500.0f, (Vector3){ 0 });
            Entity_RestoreMana(player->agentId, 500.0f);
            VFX_ComposeImpactDust(pa->position, VC_MAT_EARTH, 1.8f, 1.0f);
            const char *rName = OWCultivation_GetRealmName((int)p->cultivationRealm);
            OW_SetBanner(TextFormat("ĐỘT PHÁ THÀNH CÔNG! ĐẠT CẢNH GIỚI: %s!", rName), 5.0f);
            AddFloatingText((Vector3){ pa->position.x, pa->position.y + 2.0f, pa->position.z },
                            TextFormat("CẢNH GIỚI: %s!", rName), WUXIA_GOLD_BRIGHT, 22.0f, 2.8f);
            OWStory_OnBreakthrough((int)p->cultivationRealm);
        } else {
            bool failed = (s_trialTimer <= 0.0f) ||
                          (pa->health <= 2.0f) ||
                          (DistXZ(pa->position, s_trialCenter) > TRIAL_RING_RADIUS + 4.0f);
            if (failed) {
                Entity_ApplyDamage(s_trialAgentId, 1e9f, (Vector3){ 0 });
                s_trialActive = false;
                s_trialAgentId = -1;
                PlayerProfile *p = PlayerProfile_GetGlobal();
                p->cultivationQi = (uint32_t)((float)p->cultivationQi * 0.85f);
                PlayerProfile_MarkDirty();
                if (pa->health < pa->maxHealth * 0.35f) {
                    Entity_ApplyDamage(player->agentId, -(pa->maxHealth * 0.35f - pa->health), (Vector3){ 0 });
                }
                OW_SetBanner("TÂM MA PHẢN PHỆ! HÃY ĐIỀU TỨC RỒI THỬ ĐỘT PHÁ LẠI.", 3.6f);
            }
        }
    }
}

void OWCultivation_Draw3D(const PlayerEntity *player, Camera3D cam) {
    (void)player;
    for (int i = 0; i < s_linhMachCount; i++) {
        Vector3 lp = s_linhMachs[i].pos;
        float dx = lp.x - cam.position.x;
        float dz = lp.z - cam.position.z;
        if (dx * dx + dz * dz > 110.0f * 110.0f) continue;

        Color ec = ElemAccent(s_linhMachs[i].element);
        float r = s_linhMachs[i].radius;
        float pulse = 0.5f + 0.5f * sinf(s_clock * 2.4f + (float)i);
        DrawCircle3D((Vector3){ lp.x, lp.y + 0.14f, lp.z }, r * 0.65f, (Vector3){ 1, 0, 0 }, 90.0f,
                     ColorAlpha(ec, 0.55f + 0.25f * pulse));
        DrawCircle3D((Vector3){ lp.x, lp.y + 0.45f + 0.35f * pulse, lp.z }, r * 0.35f,
                     (Vector3){ 1, 0, 0 }, 90.0f, ColorAlpha(WUXIA_GOLD_BRIGHT, 0.50f));
    }

    if (s_trialActive) {
        DrawCircle3D((Vector3){ s_trialCenter.x, s_trialCenter.y + 0.2f, s_trialCenter.z },
                     TRIAL_RING_RADIUS, (Vector3){ 1, 0, 0 }, 90.0f, (Color){ 215, 70, 240, 210 });
    }
}

void OWCultivation_DrawHUD(const PlayerEntity *player, Camera3D cam) {
    const WuxiaUIContext *ctx = WuxiaUI_GetContext();
    float s = ctx->scale;
    Vector3 camFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));

    for (int i = 0; i < s_linhMachCount; i++) {
        Vector3 lp = { s_linhMachs[i].pos.x, s_linhMachs[i].pos.y + 2.2f, s_linhMachs[i].pos.z };
        Vector3 toL = Vector3Subtract(lp, cam.position);
        float d2 = Vector3LengthSqr(toL);
        if (d2 > 55.0f * 55.0f || Vector3DotProduct(camFwd, toL) <= 0.0f) continue;
        Vector2 sp = GetWorldToScreen(lp, cam);
        if (WuxiaUI_IsPointInHudExclusion(sp)) continue;
        const char *tag = s_linhMachs[i].nameVN ? s_linhMachs[i].nameVN : "Linh Mạch";
        float fs = 11.5f * s;
        float tw = WuxiaUI_MeasureText(tag, fs);
        Rectangle r = { sp.x - tw * 0.5f - 8.0f * s, sp.y - 9.0f * s, tw + 16.0f * s, 18.0f * s };
        DrawRectangleRec(r, (Color){ 10, 20, 24, 178 });
        DrawLineEx((Vector2){ r.x, r.y }, (Vector2){ r.x + r.width, r.y }, 1.2f,
                   ColorAlpha(ElemAccent(s_linhMachs[i].element), 0.85f));
        WuxiaUI_DrawTextCentered(tag, r, fs, (Color){ 155, 245, 225, 255 });
    }

    // Active meditation Qi bar near bottom-center
    const Agent *pa = player ? Entity_GetAgent(player->agentId) : NULL;
    if (pa && pa->isMeditating) {
        const PlayerProfile *p = PlayerProfile_GetGlobal();
        uint32_t req = OWCultivation_GetQiRequiredNext((int)p->cultivationRealm);
        float frac = (req > 0u) ? fminf(1.0f, (float)p->cultivationQi / (float)req) : 1.0f;
        float bw = 300.0f * s;
        float bh = 38.0f * s;
        Rectangle box = { ctx->screenW * 0.5f - bw * 0.5f, ctx->screenH - 178.0f * s, bw, bh };
        WuxiaUI_DrawPanel(box, WUXIA_JADE, false);
        bool atVein = OWCultivation_IsAtLinhMach(pa->position, NULL);
        const char *lbl = atVein
            ? TextFormat("TỌA THIỀN LINH MẠCH (x4) · %u / %u Chân Khí", p->cultivationQi, req)
            : TextFormat("ĐIỀU TỨC TỤ KHÍ · %u / %u Chân Khí", p->cultivationQi, req);
        WuxiaUI_DrawText(lbl, box.x + 12.0f * s, box.y + 6.0f * s, 11.5f * s, WUXIA_GOLD_BRIGHT);
        Rectangle bar = { box.x + 12.0f * s, box.y + 23.0f * s, box.width - 24.0f * s, 8.0f * s };
        DrawRectangleRec(bar, (Color){ 16, 28, 30, 220 });
        DrawRectangleRec((Rectangle){ bar.x, bar.y, bar.width * frac, bar.height }, (Color){ 90, 235, 195, 255 });
    }

    // Active Breakthrough Trial indicator
    if (s_trialActive) {
        float bw = 340.0f * s;
        Rectangle box = { ctx->screenW * 0.5f - bw * 0.5f, 92.0f * s, bw, 42.0f * s };
        WuxiaUI_DrawPanel(box, (Color){ 210, 90, 240, 255 }, true);
        WuxiaUI_DrawTextCentered(
            TextFormat("KIẾP TÂM MA — ĐỘT PHÁ %s (%.0fs)",
                       OWCultivation_GetRealmName(s_trialTargetRealm), fmaxf(0.0f, s_trialTimer)),
            box, 13.5f * s, WUXIA_GOLD_BRIGHT);
    }
}

void OWCultivation_AccumulatePvEBonuses(AgentPvEBonuses *inOutBonuses) {
    if (!inOutBonuses) return;
    const PlayerProfile *p = PlayerProfile_GetGlobal();
    const CultivationRealmDef *rd = OWCultivation_GetRealmDef((CultivationRealm)p->cultivationRealm);

    inOutBonuses->bonusMaxHealth += rd->bonusHp;
    inOutBonuses->bonusMaxMana   += rd->bonusMana;
    inOutBonuses->damageOutMult   = fmaxf(0.1f, inOutBonuses->damageOutMult + rd->dmgOutBonus);
    inOutBonuses->damageTakenMult = fmaxf(0.25f, inOutBonuses->damageTakenMult - rd->dmgTakenReduction);
    inOutBonuses->manaRegenMult   = fmaxf(0.1f, inOutBonuses->manaRegenMult + rd->manaRegenBonus);
    inOutBonuses->moveSpeedMult   = fmaxf(0.5f, inOutBonuses->moveSpeedMult + rd->moveSpeedBonus);

    if (p->activeTamPhapMain >= 0 && p->activeTamPhapMain < TAM_PHAP_COUNT &&
        PlayerProfile_HasTamPhap(p->activeTamPhapMain)) {
        const TamPhapDef *tp = &kTamPhapDefs[p->activeTamPhapMain];
        inOutBonuses->bonusMaxHealth += tp->bonusHp;
        inOutBonuses->bonusMaxMana   += tp->bonusMana;
        inOutBonuses->damageOutMult  += tp->dmgOutBonus;
        inOutBonuses->damageTakenMult = fmaxf(0.25f, inOutBonuses->damageTakenMult - tp->dmgTakenReduction);
        inOutBonuses->manaRegenMult  += tp->manaRegenBonus;
        inOutBonuses->moveSpeedMult  += tp->moveSpeedBonus;
    }

    if (p->cultivationRealm >= CULT_TIEN_THIEN &&
        p->activeTamPhapSub >= 0 && p->activeTamPhapSub < TAM_PHAP_COUNT &&
        p->activeTamPhapSub != p->activeTamPhapMain &&
        PlayerProfile_HasTamPhap(p->activeTamPhapSub)) {
        const TamPhapDef *tp = &kTamPhapDefs[p->activeTamPhapSub];
        inOutBonuses->bonusMaxHealth += tp->bonusHp * 0.5f;
        inOutBonuses->bonusMaxMana   += tp->bonusMana * 0.5f;
        inOutBonuses->damageOutMult  += tp->dmgOutBonus * 0.5f;
        inOutBonuses->damageTakenMult = fmaxf(0.25f, inOutBonuses->damageTakenMult - tp->dmgTakenReduction * 0.5f);
        inOutBonuses->manaRegenMult  += tp->manaRegenBonus * 0.5f;
        inOutBonuses->moveSpeedMult  += tp->moveSpeedBonus * 0.5f;
    }
}
